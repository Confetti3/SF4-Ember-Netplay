//! Iroh connections with bounded framing and explicit application admission.
//! The C++ room owner decides membership/roles; this module checks credentials
//! before handing it a connection. Control and gameplay close independently.
use std::{
    io,
    time::{Duration, SystemTime, UNIX_EPOCH},
};

use ember_protocol::{EmberId, rooms::RoomTicket};
use iroh::{
    Endpoint, EndpointAddr, EndpointId, RelayMode,
    endpoint::{
        Builder, Connection, ConnectionError, PortmapperConfig, QuicTransportConfig, RecvStream,
        SendStream, presets,
    },
};
use serde::{Deserialize, Serialize};
use subtle::ConstantTimeEq;
use tokio::time::{Instant, timeout};

use crate::{
    invite::{Invite, RoomProof},
    wire::{self, CONTROL_ALPN, ControlFrame, GAME_ALPN, GAME_HEADER, MatchKey, VERSION},
};

pub mod fixed_port;
mod direct_path;
mod os_dns;
mod with_proof;
pub(crate) use with_proof::{accept_control_with, connect_public_on_proof};
pub(crate) use direct_path::DirectWait;

pub const HANDSHAKE_TIMEOUT: Duration = Duration::from_secs(10);
/// A prepared listener precedes the separately committed game-connect phase.
/// Keep that authorization bounded, while allowing the room journal enough
/// time to replicate every participant's prepared acknowledgement.
pub const PREPARED_GAME_TIMEOUT: Duration = Duration::from_secs(60);
/// The first bytes on a GAME_ALPN stream identify its purpose. They tell a
/// probe stream from a gameplay stream; both use the same ALPN.
pub const GAME_PROBE_MAGIC: [u8; 4] = *b"PRB2";
pub const GAME_PLAY_MAGIC: [u8; 4] = *b"GME1";
/// Written by a gameplay dialer, after it has read and validated the
/// listener's reply, to say that it chose this connection. The end of the
/// stream alone never counts: a dropped stream finishes implicitly.
const GAME_CONFIRM: [u8; 4] = *b"GCF1";
const GAME_DIAL_ABANDONED: u32 = 2;

fn failed() -> io::Error {
    io::Error::new(
        io::ErrorKind::ConnectionAborted,
        "peer connection or admission failed",
    )
}
/// A failure that keeps the stage and the underlying error text. Callers report
/// it to the native log; the generic `failed()` hides which step went wrong.
fn failed_at(stage: &str, detail: impl std::fmt::Display) -> io::Error {
    io::Error::new(
        io::ErrorKind::ConnectionAborted,
        format!("{stage}: {detail}"),
    )
}
fn now() -> io::Result<u64> {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .map_err(|_| failed())
}

/// Relay-only is a diagnostic/test policy, never an alternate gameplay protocol.
pub async fn bind_endpoint_with_policy(relay_only: bool) -> io::Result<Endpoint> {
    // Port mapping was switched off to demonstrate the transport did not
    // depend on it. Leaving it off in the shipping endpoint also removed a
    // NAT-traversal aid: iroh documents the cost of Disabled as "potentially
    // worse direct connectivity behind some NATs", which is what players who
    // cannot reach each other directly are hitting. Take iroh's default
    // (enabled) for gameplay; relay-only keeps it off, where it is moot
    // because that diagnostic clears the IP transports anyway.
    let builder = production_builder;
    let bound = if relay_only {
        builder()
            .clear_ip_transports()
            .portmapper_config(PortmapperConfig::Disabled)
            .bind()
            .await
    } else {
        fixed_port::bind(builder, &fixed_port::PORTS).await
    };
    bound.map_err(|_| failed())
}

/// Every production endpoint starts here: the N0 preset's address lookup
/// with this build's relays (`invite::relay_map`) in place of iroh's,
/// `ActiveRelays` beside that lookup, and host addresses through the OS
/// resolver (`os_dns`).
pub(crate) fn endpoint_builder() -> Builder {
    Endpoint::builder(presets::N0)
        .dns_resolver(os_dns::resolver())
        .relay_mode(RelayMode::Custom(crate::invite::relay_map()))
        .address_lookup(ActiveRelays)
}

/// Answers any endpoint id with every relay this build uses. A match, a probe
/// or a member dials a peer by id alone, and n0's lookup service
/// (dns.iroh.link) is blocked by the same US router filters as n0's relays
/// (2026-11-08): a filtered player can neither publish nor resolve there, and
/// the dial failed with "No addressing information available". Every peer of
/// this build sits on one of these relays as its home relay, so naming them
/// all reaches it through whichever it holds; the others drop the packets.
#[derive(Debug)]
struct ActiveRelays;

impl iroh::address_lookup::AddressLookup for ActiveRelays {
    fn resolve(
        &self,
        endpoint_id: EndpointId,
    ) -> Option<
        n0_future::boxed::BoxStream<
            Result<iroh::address_lookup::Item, iroh::address_lookup::Error>,
        >,
    > {
        let info = crate::invite::relay_map()
            .urls::<Vec<_>>()
            .into_iter()
            .fold(iroh::address_lookup::EndpointInfo::new(endpoint_id), |info, relay| {
                info.with_relay_url(relay)
            });
        let item = iroh::address_lookup::Item::new(info, "ember-active-relays", None);
        Some(Box::pin(n0_future::stream::once(Ok(item))))
    }
}

fn production_builder() -> Builder {
    primary_builder(endpoint_builder())
}

/// The primary endpoint's ALPNs and transport limits on top of `builder`.
/// Tests bind their local endpoints through this too.
pub(crate) fn primary_builder(builder: Builder) -> Builder {
    builder
        .alpns(vec![CONTROL_ALPN.to_vec(), GAME_ALPN.to_vec()])
        .transport_config(primary_transport())
}

/// Bytes of datagrams a connection may hold unsent. Quinn's default is 1 MiB:
/// when the path cannot keep up, as a lossy relay could not on 2026-12-02,
/// GGPO packets waited there for seconds and the game's ping grew to 13 s.
/// Each GGPO packet repeats every unacknowledged input, so an old one is worth
/// nothing once a newer one is queued; a full buffer drops the oldest. It
/// holds a few packets and must fit the largest datagram, or sending fails:
/// datagrams stay under the 1452-byte path MTU bound.
pub(crate) const DATAGRAM_SEND_BUFFER: usize = 2048;

/// Only gameplay and probe connections (GAME_ALPN) send datagrams; control
/// uses streams, which this does not touch. Everything else is iroh's default.
fn primary_transport() -> QuicTransportConfig {
    QuicTransportConfig::builder()
        .datagram_send_buffer_size(DATAGRAM_SEND_BUFFER)
        .build()
}

/// Binds the primary endpoint's IPv4 socket on exactly this UDP port, with no
/// fallback to another one. The headless room host passes the port it was
/// given, so an unusable port must stop the helper rather than move it.
pub async fn bind_endpoint_on_port(port: u16) -> io::Result<Endpoint> {
    // A headless room host runs on a server with a public address: there is
    // no gateway to map a port on, and the periodic probes for one only cost.
    production_builder()
        .portmapper_config(PortmapperConfig::Disabled)
        .bind_addr((std::net::Ipv4Addr::UNSPECIFIED, port))
        .map_err(|error| failed_at("bind address", error))?
        .bind()
        .await
        .map_err(|error| failed_at(&format!("cannot bind UDP port {port}"), error))
}

pub struct ControlChannel {
    pub connection: Connection,
    pub sender: ControlSender,
    pub receiver: ControlReceiver,
    /// The verified ticket a public room admitted it with, kept so the room
    /// can decide again before the channel is installed. A private room has
    /// none.
    pub ticket: Option<RoomTicket>,
}

impl ControlChannel {
    /// The Ember ID the ticket named for this connection.
    pub fn account(&self) -> Option<&EmberId> {
        self.ticket.as_ref().map(|ticket| &ticket.ember_id)
    }
}

pub struct ControlSender {
    stream: SendStream,
    last_id: u64,
    poisoned: bool,
}
pub struct ControlReceiver {
    stream: RecvStream,
    last_id: u64,
    poisoned: bool,
}

impl ControlSender {
    pub async fn send(&mut self, frame: &ControlFrame) -> io::Result<()> {
        if self.poisoned || frame.message_id <= self.last_id {
            return Err(failed());
        }
        // Any interrupted write invalidates this stream. Callers close the
        // channel instead of retrying a partially written frame on it.
        self.poisoned = true;
        wire::write_control(&mut self.stream, frame).await?;
        self.last_id = frame.message_id;
        self.poisoned = false;
        Ok(())
    }
}

impl ControlSender {
    /// End the stream and wait until the peer has acknowledged every byte
    /// written to it, so a following connection close cannot discard them.
    /// The caller bounds the wait.
    pub async fn finish(&mut self) {
        if !self.poisoned && self.stream.finish().is_ok() {
            let _ = self.stream.stopped().await;
        }
    }
}

impl ControlReceiver {
    pub async fn receive(&mut self) -> io::Result<ControlFrame> {
        if self.poisoned {
            return Err(failed());
        }
        self.poisoned = true;
        let frame = wire::read_control(&mut self.stream).await?;
        if frame.message_id <= self.last_id {
            return Err(failed());
        }
        self.last_id = frame.message_id;
        self.poisoned = false;
        Ok(frame)
    }
}

fn control_channel(connection: Connection, stream: (SendStream, RecvStream)) -> ControlChannel {
    ControlChannel {
        connection,
        sender: ControlSender {
            stream: stream.0,
            last_id: 1,
            poisoned: false,
        },
        receiver: ControlReceiver {
            stream: stream.1,
            last_id: 1,
            poisoned: false,
        },
        ticket: None,
    }
}

async fn send_handshake<T: Serialize>(send: &mut SendStream, value: &T) -> io::Result<()> {
    let payload = serde_json::to_vec(value).map_err(|_| failed())?;
    wire::write_control(
        send,
        &ControlFrame {
            message_id: 1,
            payload,
        },
    )
    .await
}

async fn read_handshake<T: serde::de::DeserializeOwned>(recv: &mut RecvStream) -> io::Result<T> {
    let frame = wire::read_control(recv).await?;
    if frame.message_id != 1 {
        return Err(failed());
    }
    serde_json::from_slice(&frame.payload).map_err(|_| failed())
}

#[derive(Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
struct Accepted {
    version: u16,
}

/// What a public host sends in place of `Accepted` when its admission policy
/// refuses a well-formed proof. It names no reason. The wire name differs from
/// `Accepted`'s so that neither parses as the other.
#[derive(Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
struct PublicRefused {
    #[serde(rename = "refused")]
    version: u16,
}

/// What a joiner presenting a public proof reads: the host's answer.
#[derive(Deserialize)]
#[serde(untagged)]
enum PublicReply {
    Accepted(Accepted),
    Refused(PublicRefused),
}

/// Drops an in-flight connection on timeout, cancellation, or admission failure.
/// A successful operation explicitly disarms this guard.
struct PendingConnection(Option<Connection>);
impl Drop for PendingConnection {
    fn drop(&mut self) {
        if let Some(connection) = &self.0 {
            connection.close(1u32.into(), b"admission ended");
        }
    }
}

/// Runs `handshake` and closes `connection` unless it ends in Ok: on an
/// error, and when the caller drops it before it ends.
async fn close_unless_ok<T>(
    connection: Connection,
    handshake: impl Future<Output = io::Result<T>>,
) -> io::Result<T> {
    let mut pending = PendingConnection(Some(connection));
    let result = handshake.await;
    if result.is_ok() {
        pending.0 = None;
    }
    result
}

/// `close_unless_ok` with `handshake` bounded by `deadline`; running out of
/// time is the error `late` makes, and closes the connection too.
async fn guarded<T>(
    connection: Connection,
    deadline: Instant,
    late: fn() -> io::Error,
    handshake: impl Future<Output = io::Result<T>>,
) -> io::Result<T> {
    close_unless_ok(connection, async {
        tokio::time::timeout_at(deadline, handshake)
            .await
            .map_err(|_| late())?
    })
    .await
}

/// `guarded` until `HANDSHAKE_TIMEOUT` from now, as the generic failure.
async fn guarded_handshake<T>(
    connection: Connection,
    handshake: impl Future<Output = io::Result<T>>,
) -> io::Result<T> {
    guarded(
        connection,
        Instant::now() + HANDSHAKE_TIMEOUT,
        failed,
        handshake,
    )
    .await
}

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

/// The message of the error `connect_control` returns when no connection to
/// the host ever opened, as opposed to one that opened and was then refused.
pub const HOST_UNREACHABLE: &str = "host_unreachable";

/// The message of the error a joiner gets when a public host read its proof
/// and answered with `PublicRefused`: the connection opened and the host's
/// admission policy turned it away. A silent close, a timeout and an
/// unreachable host are never this.
pub const ADMISSION_REFUSED: &str = "admission_refused";

/// The message of the error a join gets when the connection opened and the
/// handshake then ran out of time.
pub const HANDSHAKE_TIMED_OUT: &str = "handshake_timeout";

/// The handshake outcomes a join tells apart. Each travels inside the
/// `io::Error` it ends in, whose message and kind are what they always were:
/// the native side reads the message.
#[derive(Clone, Copy, PartialEq, Eq)]
enum Handshake {
    HostUnreachable,
    AdmissionRefused,
    TimedOut,
}

impl Handshake {
    fn message(self) -> &'static str {
        match self {
            Self::HostUnreachable => HOST_UNREACHABLE,
            Self::AdmissionRefused => ADMISSION_REFUSED,
            Self::TimedOut => HANDSHAKE_TIMED_OUT,
        }
    }

    fn error(self) -> io::Error {
        let kind = match self {
            Self::HostUnreachable | Self::AdmissionRefused => io::ErrorKind::ConnectionAborted,
            Self::TimedOut => io::ErrorKind::TimedOut,
        };
        io::Error::new(kind, self)
    }

    fn of(error: &io::Error) -> Option<Self> {
        error.get_ref()?.downcast_ref::<Self>().copied()
    }
}

impl std::fmt::Display for Handshake {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(self.message())
    }
}

/// As the message string's, so an error prints as it did.
impl std::fmt::Debug for Handshake {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        std::fmt::Debug::fmt(self.message(), f)
    }
}

impl std::error::Error for Handshake {}

pub(crate) fn host_unreachable() -> io::Error {
    Handshake::HostUnreachable.error()
}

pub fn is_host_unreachable(error: &io::Error) -> bool {
    Handshake::of(error) == Some(Handshake::HostUnreachable)
}

pub(crate) fn admission_refused() -> io::Error {
    Handshake::AdmissionRefused.error()
}

pub fn is_admission_refused(error: &io::Error) -> bool {
    Handshake::of(error) == Some(Handshake::AdmissionRefused)
}

pub(crate) fn timed_out() -> io::Error {
    Handshake::TimedOut.error()
}

pub fn is_handshake_timeout(error: &io::Error) -> bool {
    Handshake::of(error) == Some(Handshake::TimedOut)
}

pub async fn connect_control(endpoint: &Endpoint, invite: &Invite) -> io::Result<ControlChannel> {
    connect_control_with(endpoint, invite, &invite.proof(), false).await
}

/// `connect_control` presenting `proof` in place of the invitation's own.
/// `public` is whether `proof` is a public room's, whose host may answer with
/// `PublicRefused`.
pub(crate) async fn connect_control_with<P: Serialize + Sync>(
    endpoint: &Endpoint,
    invite: &Invite,
    proof: &P,
    public: bool,
) -> io::Result<ControlChannel> {
    connect_control_at(endpoint, invite.address(), invite, proof, public).await
}

/// `connect_control_with` dialing `address` in place of the invitation's own,
/// which the local harness uses to reach a loopback host. The invitation still
/// names the endpoint the connection must end at.
pub(crate) async fn connect_control_at<P: Serialize + Sync>(
    endpoint: &Endpoint,
    address: EndpointAddr,
    invite: &Invite,
    proof: &P,
    public: bool,
) -> io::Result<ControlChannel> {
    // Set once the connection opens, so a timeout says which stage ran out.
    let dialed = std::sync::atomic::AtomicBool::new(false);
    let result = timeout(HANDSHAKE_TIMEOUT, async {
        let connection = endpoint
            .connect(address, CONTROL_ALPN)
            .await
            .map_err(|_| host_unreachable())?;
        dialed.store(true, std::sync::atomic::Ordering::Relaxed);
        let expected = Some(invite.endpoint());
        close_unless_ok(connection.clone(), async {
            if public {
                connect_public_on_proof(connection, proof, expected).await
            } else {
                connect_control_on_proof(connection, proof, expected).await
            }
        })
        .await
    })
    .await;
    match result {
        Ok(result) => result,
        Err(_) if !dialed.load(std::sync::atomic::Ordering::Relaxed) => Err(host_unreachable()),
        // Only a public join says the handshake timed out; a private room's
        // host keeps the generic failure.
        Err(_) if public => Err(timed_out()),
        Err(_) => Err(failed()),
    }
}

// Also used by the deterministic local harness with explicit loopback routing.
pub async fn connect_control_on(
    connection: Connection,
    invite: &Invite,
) -> io::Result<ControlChannel> {
    connect_control_on_proof(connection, &invite.proof(), Some(invite.endpoint())).await
}

/// Rebind a control route to an already admitted room member. The invitation
/// authenticates the room capability; the expected endpoint binds the new
/// socket to the member selected by the committed coordination record.
pub async fn connect_control_to(
    endpoint: &Endpoint,
    address: EndpointAddr,
    invite: &Invite,
) -> io::Result<ControlChannel> {
    connect_control_to_with(endpoint, address, &invite.proof(), false).await
}

pub(crate) async fn connect_control_to_with<P: Serialize + Sync>(
    endpoint: &Endpoint,
    address: EndpointAddr,
    proof: &P,
    public: bool,
) -> io::Result<ControlChannel> {
    timeout(HANDSHAKE_TIMEOUT, async {
        let connection = endpoint
            .connect(address.clone(), CONTROL_ALPN)
            .await
            .map_err(|_| failed())?;
        if public {
            connect_public_on_proof(connection, proof, Some(address.id)).await
        } else {
            connect_control_on_proof(connection, proof, Some(address.id)).await
        }
    })
    .await
    .map_err(|_| failed())?
}

pub(crate) async fn connect_control_on_proof<P: Serialize + Sync>(
    connection: Connection,
    proof: &P,
    expected: Option<EndpointId>,
) -> io::Result<ControlChannel> {
    guarded_handshake(connection.clone(), async {
        if connection.alpn() != CONTROL_ALPN
            || expected.is_some_and(|expected| connection.remote_id() != expected)
        {
            return Err(failed());
        }
        let (mut send, mut recv) = connection.open_bi().await.map_err(|_| failed())?;
        send_handshake(&mut send, proof).await?;
        let accepted: Accepted = read_handshake(&mut recv).await?;
        if accepted.version != VERSION {
            return Err(failed());
        }
        Ok(control_channel(connection, (send, recv)))
    })
    .await
}

/// What a room takes on a control's handshake.
#[derive(Clone, Copy, Default)]
pub(crate) struct Accepting {
    /// A returning member's endpoint, the only one the control may come from.
    pub member: Option<EndpointId>,
    /// Whether a joiner that only watches is taken, which only a room bound
    /// to a tournament match does.
    pub watchers: bool,
}

/// Accept a control into a room that takes no watchers.
pub async fn accept_control(connection: Connection, room: &Invite) -> io::Result<ControlChannel> {
    accept_control_for(connection, room, Accepting::default()).await
}

pub(crate) async fn accept_control_for(
    connection: Connection,
    room: &Invite,
    accepting: Accepting,
) -> io::Result<ControlChannel> {
    accept_control_policy(connection, room, accepting, now()?).await
}

async fn accept_control_policy(
    connection: Connection,
    room: &Invite,
    accepting: Accepting,
    clock: u64,
) -> io::Result<ControlChannel> {
    guarded_handshake(connection.clone(), async {
        if connection.alpn() != CONTROL_ALPN {
            return Err(failed());
        }
        let (mut send, mut recv) = connection.accept_bi().await.map_err(|_| failed())?;
        let proof: RoomProof = read_handshake(&mut recv).await?;
        if proof.observer && !accepting.watchers {
            return Err(failed());
        }
        if let Some(member) = accepting.member {
            if connection.remote_id() != member {
                return Err(failed());
            }
            room.admit_member(&proof)?;
        } else {
            room.admit(&proof, clock)?;
        }
        send_handshake(&mut send, &Accepted { version: VERSION }).await?;
        Ok(control_channel(connection, (send, recv)))
    })
    .await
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
    /// Set once the handshake's last step (`direct_path::settle`) ran.
    pub(crate) path: Option<DirectWait>,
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
            Ok(game) => return Ok(direct_path::settle(game).await),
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
            path: None,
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
    let game = guarded(connection.clone(), deadline, failed, async {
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
            path: None,
        })
    })
    .await?;
    Ok(direct_path::settle(game).await)
}

#[cfg(test)]
mod tests;
