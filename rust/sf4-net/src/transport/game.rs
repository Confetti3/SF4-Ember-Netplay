//! Gameplay links: admission proofs, stream purpose markers, the dialer and
//! listener handshakes, and the connection a match's game runs over.
use std::{io, time::Duration};

use iroh::{
    Endpoint, EndpointAddr, EndpointId,
    endpoint::{Connection, ConnectionError, RecvStream, SendStream},
};
use serde::{Deserialize, Serialize};
use subtle::ConstantTimeEq;
use tokio::time::{Instant, timeout};

use super::{
    GAME_PLAY_MAGIC, GAME_PROBE_MAGIC, HANDSHAKE_TIMEOUT, PendingConnection, failed, failed_at,
    guarded, guarded_handshake, read_handshake, send_handshake,
};
use crate::wire::{self, GAME_ALPN, GAME_HEADER, MatchKey, VERSION};

/// Written by a gameplay dialer, after it has read and validated the
/// listener's reply, to say that it chose this connection. The end of the
/// stream alone never counts: a dropped stream finishes implicitly.
const GAME_CONFIRM: [u8; 4] = *b"GCF1";
const GAME_DIAL_ABANDONED: u32 = 2;

/// The dialer's send half of a gameplay handshake. Dropping it before
/// `confirm` completes resets the stream instead of letting the transport
/// finish it, so an abandoned attempt can never look like a confirmation to
/// the listener, whatever order the connection and stream are torn down in.
pub struct GameDialSend {
    send: SendStream,
    armed: bool,
}

impl GameDialSend {
    fn new(send: SendStream) -> Self {
        Self { send, armed: true }
    }

    /// Send the confirmation and finish the stream. The write is the last
    /// suspension point, so a dial that completes it returns without yielding.
    pub async fn confirm(&mut self) -> io::Result<()> {
        self.send
            .write_all(&GAME_CONFIRM)
            .await
            .map_err(|error| failed_at("write confirmation", error))?;
        self.send.finish().map_err(|_| failed())?;
        self.armed = false;
        Ok(())
    }
}

impl std::ops::Deref for GameDialSend {
    type Target = SendStream;
    fn deref(&self) -> &SendStream {
        &self.send
    }
}

impl std::ops::DerefMut for GameDialSend {
    fn deref_mut(&mut self) -> &mut SendStream {
        &mut self.send
    }
}

impl Drop for GameDialSend {
    fn drop(&mut self) {
        if self.armed {
            let _ = self.send.reset(GAME_DIAL_ABANDONED.into());
        }
    }
}

/// Supplied over authenticated control IPC for a single authorized peer/match.
/// A new capability and generation must be allocated on every rematch.
#[derive(Clone)]
pub struct GameAuthorization {
    pub peer: EndpointId,
    pub key: MatchKey,
    pub capability: [u8; 32],
    pub max_packet: usize,
}

#[derive(Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
struct GameProof {
    version: u16,
    room: [u8; 16],
    generation: u64,
    capability: [u8; 32],
    max_packet: usize,
}

impl GameAuthorization {
    fn proof(&self) -> GameProof {
        GameProof {
            version: VERSION,
            room: self.key.room,
            generation: self.key.generation,
            capability: self.capability,
            max_packet: self.max_packet,
        }
    }
    fn validate(&self, connection: &Connection, proof: &GameProof) -> io::Result<()> {
        if connection.alpn() != GAME_ALPN
            || connection.remote_id() != self.peer
            || proof.version != VERSION
            || proof.room != self.key.room
            || proof.generation != self.key.generation
            || proof.max_packet != self.max_packet
            || self.capability == [0; 32]
            || !bool::from(proof.capability.ct_eq(&self.capability))
            || self.key.room == [0; 16]
            || self.key.generation == 0
            || self.max_packet == 0
            || self.max_packet > wire::MAX_UDP_PAYLOAD
            || connection.max_datagram_size().unwrap_or(0) < self.max_packet + GAME_HEADER
        {
            return Err(failed());
        }
        Ok(())
    }
}

pub struct GameConnection {
    pub(crate) connection: Connection,
    pub(crate) authorization: GameAuthorization,
}
impl GameConnection {
    pub fn max_packet(&self) -> usize {
        self.authorization.max_packet
    }
    pub fn close(&self) {
        end_game(&self.connection);
    }
}
impl Drop for GameConnection {
    fn drop(&mut self) {
        self.close();
    }
}

/// Closes a game connection at its game's end. A connection the peer already
/// closed keeps the peer's reason, which closing it again would replace with
/// our own.
pub(crate) fn end_game(connection: &Connection) {
    if connection.close_reason().is_none() {
        connection.close(0u32.into(), b"match ended");
    }
}

pub async fn connect_game(
    endpoint: &Endpoint,
    address: EndpointAddr,
    auth: GameAuthorization,
) -> io::Result<GameConnection> {
    if address.id != auth.peer {
        return Err(failed());
    }
    let deadline = Instant::now() + HANDSHAKE_TIMEOUT;
    let mut attempts = 0u32;
    let mut last = String::from("no attempt finished");
    loop {
        let remaining = deadline.saturating_duration_since(Instant::now());
        if remaining.is_zero() {
            return Err(dial_timed_out(attempts, &last));
        }
        attempts += 1;
        let Ok((result, connection)) = timeout(
            remaining,
            connect_game_once(endpoint, address.clone(), auth.clone()),
        )
        .await
        else {
            return Err(dial_timed_out(attempts, &last));
        };
        match result {
            Ok(game) => return Ok(game),
            Err(error) => {
                last = match connection.as_ref().and_then(Connection::close_reason) {
                    Some(reason) => format!("{error} (closed: {reason})"),
                    None => error.to_string(),
                };
                let retry = if let Some(connection) = &connection {
                    game_listener_pending(connection).await
                } else {
                    Instant::now() < deadline
                };
                if !retry {
                    if let Some(connection) = &connection {
                        connection.close(1u32.into(), b"admission ended");
                    }
                    return Err(failed_at(&format!("game dial attempt {attempts}"), last));
                }
            }
        }
        // Listener and dial commands are delivered to separate helper
        // processes. A dial may reach GAME_ALPN before the peer installs its
        // matching generation; retry only within the original handshake bound.
        tokio::time::sleep(Duration::from_millis(25)).await;
    }
}

fn dial_timed_out(attempts: u32, last: &str) -> io::Error {
    io::Error::new(
        io::ErrorKind::TimedOut,
        format!(
            "game dial timed out after {}s and {attempts} attempt(s), last: {last}",
            HANDSHAKE_TIMEOUT.as_secs()
        ),
    )
}

async fn connect_game_once(
    endpoint: &Endpoint,
    address: EndpointAddr,
    auth: GameAuthorization,
) -> (io::Result<GameConnection>, Option<Connection>) {
    let connection = match endpoint.connect(address, GAME_ALPN).await {
        Ok(connection) => connection,
        Err(error) => return (Err(failed_at("connect", error)), None),
    };
    let observed = connection.clone();
    let mut pending = PendingConnection(Some(connection.clone()));
    let result = async {
        let (send, mut recv) = connection
            .open_bi()
            .await
            .map_err(|error| failed_at("open stream", error))?;
        let mut send = GameDialSend::new(send);
        auth.validate(&connection, &auth.proof())?;
        send.write_all(&GAME_PLAY_MAGIC)
            .await
            .map_err(|error| failed_at("write marker", error))?;
        send_handshake(&mut send, &auth.proof()).await?;
        let proof: GameProof = read_handshake(&mut recv)
            .await
            .map_err(|error| failed_at("read reply", error))?;
        auth.validate(&connection, &proof)?;
        send.confirm().await?;
        Ok(GameConnection {
            connection,
            authorization: auth,
        })
    }
    .await;
    // The caller owns a failed connection long enough to distinguish the
    // peer's explicit listener-not-ready close from an authentication error.
    // Cancellation before this point still runs the guard and closes it.
    pending.0 = None;
    (result, Some(observed))
}

async fn game_listener_pending(connection: &Connection) -> bool {
    let reason = if let Some(reason) = connection.close_reason() {
        reason
    } else {
        let Ok(reason) = timeout(Duration::from_millis(100), connection.closed()).await else {
            return false;
        };
        reason
    };
    matches!(reason,
        ConnectionError::ApplicationClosed(close)
            if close.reason.as_ref() == b"gameplay not authorized")
}

pub enum GameStream {
    Probe(SendStream, RecvStream),
    Gameplay(SendStream, RecvStream),
}

/// Consume the purpose marker while leaving the application handshake in the
/// stream for the caller that owns that mode.
#[cfg(test)]
pub async fn accept_game_stream(connection: &Connection) -> io::Result<GameStream> {
    accept_game_stream_until(connection, Instant::now() + HANDSHAKE_TIMEOUT).await
}

pub async fn accept_game_stream_until(
    connection: &Connection,
    deadline: Instant,
) -> io::Result<GameStream> {
    guarded(connection.clone(), deadline, failed, async {
        if connection.alpn() != GAME_ALPN {
            return Err(failed());
        }
        let (send, recv) = connection.accept_bi().await.map_err(|_| failed())?;
        classify_game_stream(send, recv).await
    })
    .await
}

async fn classify_game_stream(send: SendStream, mut recv: RecvStream) -> io::Result<GameStream> {
    let mut marker = [0u8; GAME_PROBE_MAGIC.len()];
    recv.read_exact(&mut marker).await.map_err(|_| failed())?;
    if marker == GAME_PROBE_MAGIC {
        Ok(GameStream::Probe(send, recv))
    } else if marker == GAME_PLAY_MAGIC {
        Ok(GameStream::Gameplay(send, recv))
    } else {
        Err(failed())
    }
}

/// The dialer's half of `connect_game_once` up to the reply, without the
/// confirmation. It models a reply that reaches the dialer only after the
/// dialer has stopped waiting: the caller holds the returned stream open and
/// decides when, or whether, to `confirm`.
#[cfg(test)]
pub async fn connect_game_unconfirmed(
    connection: &Connection,
    auth: &GameAuthorization,
) -> io::Result<GameDialSend> {
    let (send, mut recv) = connection.open_bi().await.map_err(|_| failed())?;
    let mut send = GameDialSend::new(send);
    send.write_all(&GAME_PLAY_MAGIC)
        .await
        .map_err(|_| failed())?;
    send_handshake(&mut send, &auth.proof()).await?;
    let proof: GameProof = read_handshake(&mut recv).await?;
    auth.validate(connection, &proof)?;
    Ok(send)
}

#[cfg(test)]
pub async fn accept_game(
    connection: Connection,
    auth: GameAuthorization,
) -> io::Result<GameConnection> {
    guarded_handshake(connection.clone(), async {
        if connection.alpn() != GAME_ALPN || connection.remote_id() != auth.peer {
            return Err(failed());
        }
        match accept_game_stream(&connection).await? {
            GameStream::Gameplay(send, recv) => {
                accept_game_stream_with(connection, auth, send, recv).await
            }
            GameStream::Probe(_, _) => Err(failed()),
        }
    })
    .await
}

pub async fn accept_game_stream_with(
    connection: Connection,
    auth: GameAuthorization,
    send: SendStream,
    recv: RecvStream,
) -> io::Result<GameConnection> {
    accept_game_stream_with_until(
        connection,
        auth,
        send,
        recv,
        Instant::now() + HANDSHAKE_TIMEOUT,
    )
    .await
}

pub async fn accept_game_stream_with_until(
    connection: Connection,
    auth: GameAuthorization,
    mut send: SendStream,
    mut recv: RecvStream,
    deadline: Instant,
) -> io::Result<GameConnection> {
    guarded(connection.clone(), deadline, failed, async {
        let proof: GameProof = read_handshake(&mut recv).await?;
        auth.validate(&connection, &proof)?;
        send_handshake(&mut send, &auth.proof()).await?;
        send.finish().map_err(|_| failed())?;
        // The dialer writes the confirmation only after it has read and
        // validated this reply. Bare end of stream is not enough, because a
        // dropped send stream finishes implicitly; an abandoned dial resets its
        // stream or closes the connection instead, and the caller can still
        // accept another connection for the same generation.
        let mut confirmation = [0u8; GAME_CONFIRM.len()];
        recv.read_exact(&mut confirmation)
            .await
            .map_err(|_| failed())?;
        if confirmation != GAME_CONFIRM {
            return Err(failed());
        }
        Ok(GameConnection {
            connection,
            authorization: auth,
        })
    })
    .await
}
