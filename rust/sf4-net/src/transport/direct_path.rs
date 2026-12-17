//! The wait for a direct path between a game link's handshake and its game.

use std::{fmt, time::Duration};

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

/// The step between a game handshake and its game: give `game`'s direct
/// paths the game's timers (`game_paths`), log its path events from here on
/// and, as `wait` says, give it `DIRECT_PATH_WAIT` to go direct.
pub async fn settle(game: GameConnection, wait: PathWait) -> SettledGame {
    super::game_paths::apply(&game.connection);
    let auth = &game.authorization;
    let tag = crate::helper_log::game_tag(auth.peer, auth.key.generation);
    crate::helper_log::paths::watch(&game.connection, tag);
    let first = Route::selected(&game.connection);
    let start = match wait {
        PathWait::Skip => PathStart::AtOnce(first),
        PathWait::ForDirect => {
            let started = Instant::now();
            wait_for_direct(&game.connection, DIRECT_PATH_WAIT).await;
            PathStart::Waited {
                first,
                waited: started.elapsed(),
            }
        }
    };
    SettledGame { game, start }
}
