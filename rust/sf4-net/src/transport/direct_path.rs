//! The wait for a direct path between a game link's handshake and its game.

use std::{fmt, io, time::Duration};

use iroh::{Endpoint, endpoint::Connection};
use serde::{Deserialize, Serialize};
use tokio::time::Instant;

use super::GameConnection;
use crate::invite::Route;

/// How long a new fighter link waits for a direct path before its game
/// starts on whatever path it has. Every game dials a new connection, which
/// starts on the relay and holepunches beside it; on 2026-12-02 two games
/// of a LAN set started on the relay that way and stayed on it for minutes.
/// Short enough that a pair that cannot go direct barely notices it.
pub const DIRECT_PATH_WAIT: Duration = Duration::from_millis(2500);

/// The part a game link plays in its match, as the game names it in
/// `prepare_game`.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum LinkRole {
    /// Between the two fighters.
    Fighter,
    /// Between P1 and a spectator. It holds no seat: P1 starts the game
    /// without a spectator whose link is not up within its grace
    /// (IrohMatchSession's SpectatorGraceMs, 1.5 s).
    Spectator,
}

/// Whether a game link holds its game back for a direct path.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PathWait {
    /// Up to `DIRECT_PATH_WAIT`.
    ForDirect,
    /// Not at all.
    Skip,
}

impl PathWait {
    /// Only a fighter link waits, and only on an endpoint with an IP
    /// transport. The wait would cost a spectator its game (`LinkRole`), and
    /// a relay-only endpoint has no direct path to find.
    pub fn for_link(role: LinkRole, endpoint: &Endpoint) -> Self {
        match role {
            LinkRole::Fighter if !endpoint.bound_sockets().is_empty() => Self::ForDirect,
            LinkRole::Fighter | LinkRole::Spectator => Self::Skip,
        }
    }
}

/// How a game link's path stood when its game was allowed to start.
#[derive(Clone, Copy, Debug)]
pub enum PathStart {
    /// It started on the path it had (`PathWait::Skip`).
    AtOnce(Route),
    /// It waited `waited` for a direct path, from `first`.
    Waited { first: Route, waited: Duration },
}

/// The helper log's form.
impl fmt::Display for PathStart {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::AtOnce(route) => write!(f, "at once on {}", route.detail()),
            Self::Waited { first, waited } => write!(
                f,
                "after a {} ms wait for a direct path, first path {}",
                waited.as_millis(),
                first.detail()
            ),
        }
    }
}

/// A game link whose game may start.
pub struct SettledGame {
    pub game: GameConnection,
    pub start: PathStart,
}

/// Fails if `connection` closed before its game was published as ready.
pub(crate) fn require_open(connection: &Connection) -> io::Result<()> {
    match connection.close_reason() {
        Some(reason) => Err(io::Error::new(
            io::ErrorKind::ConnectionAborted,
            format!("game connection closed before ready: {reason}"),
        )),
        None => Ok(()),
    }
}

/// Waits until `connection` has a direct path selected, at most `wait`, and
/// says whether it has. A closed connection ends the wait at once.
pub async fn wait_for_direct(connection: &Connection, wait: Duration) -> bool {
    use n0_future::StreamExt;
    let deadline = Instant::now() + wait;
    let mut changes = connection.paths_stream();
    loop {
        if connection.close_reason().is_some() {
            return false;
        }
        if matches!(Route::selected(connection), Route::Direct { .. }) {
            return true;
        }
        match tokio::time::timeout_at(deadline, changes.next()).await {
            Ok(Some(_)) => {}
            Ok(None) | Err(_) => return false,
        }
    }
}

/// The step between a game handshake and its game: as `wait` says, give
/// `game` `DIRECT_PATH_WAIT` to go direct. A connection that closes during
/// the wait is an error, so a dead link is never settled for its game.
/// Timers and path logging start only once the link is validated as ready.
pub async fn settle(game: GameConnection, wait: PathWait) -> io::Result<SettledGame> {
    let connection = &game.connection;
    require_open(connection)?;
    let first = Route::selected(connection);
    let start = match wait {
        PathWait::Skip => PathStart::AtOnce(first),
        PathWait::ForDirect => {
            let started = Instant::now();
            wait_for_direct(connection, DIRECT_PATH_WAIT).await;
            PathStart::Waited {
                first,
                waited: started.elapsed(),
            }
        }
    };
    require_open(connection)?;
    Ok(SettledGame { game, start })
}
