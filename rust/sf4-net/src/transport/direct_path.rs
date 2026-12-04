//! The wait for a direct path at the start of each game connection.

use std::time::Duration;

use iroh::endpoint::Connection;
use tokio::time::Instant;

use super::GameConnection;
use crate::invite::Route;

/// How long a new game connection waits for a direct path before its game
/// starts on whatever path it has. Every game dials a new connection, which
/// starts on the relay and holepunches beside it; on 2026-12-02 two games
/// of a LAN set started on the relay that way and stayed on it for minutes.
/// Short enough that a pair that cannot go direct barely notices it.
pub const DIRECT_PATH_WAIT: Duration = Duration::from_millis(2500);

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

/// How a game connection's path stood when its game was allowed to start.
#[derive(Clone, Copy, Debug)]
pub struct DirectWait {
    /// The selected path when the handshake ended.
    pub first: Route,
    pub waited: Duration,
}

/// The last step of a game handshake: log `game`'s path events from here on
/// and give it `DIRECT_PATH_WAIT` to go direct.
pub(super) async fn settle(mut game: GameConnection) -> GameConnection {
    let auth = &game.authorization;
    let tag = crate::helper_log::game_tag(auth.peer, auth.key.generation);
    crate::helper_log::watch_paths(&game.connection, tag);
    let first = Route::selected(&game.connection);
    let started = Instant::now();
    wait_for_direct(&game.connection, DIRECT_PATH_WAIT).await;
    game.path = Some(DirectWait {
        first,
        waited: started.elapsed(),
    });
    game
}
