//! A game link's direct paths fail fast. iroh leaves an IP path to time out
//! after 15 s without a packet (relay paths 30 s), and GGPO gives up on a
//! peer after 8 s, so a direct path that died mid-game ended the game before
//! the connection moved to its relay path. Every IP path of a game
//! connection gets a 3 s idle timeout and a 1 s keep-alive instead, so a dead
//! one closes, and the game moves to the relay, inside GGPO's 8 s. Relay
//! paths keep iroh's settings, and room control, coordination and latency
//! connections never come here.
use std::{collections::BTreeSet, time::Duration};

use iroh::{
    EndpointId, TransportAddr,
    endpoint::{Connection, PathEvent, PathId, WeakConnectionHandle},
};
use n0_future::StreamExt;

/// A direct path with no packet for this long closes. noq never times a
/// path out sooner than three probe timeouts, whatever this says.
const DIRECT_IDLE_TIMEOUT: Duration = Duration::from_secs(3);
/// A direct path that received nothing for this long sends a ping, and the
/// peer's acknowledgement keeps a live but quiet path from timing out. noq
/// starts this timer at the path's next received packet, so a path already
/// silent when the timers are set times out without a ping first.
const DIRECT_KEEP_ALIVE: Duration = Duration::from_secs(1);

/// The timers a game connection's path gets in place of iroh's.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Timers {
    idle_timeout: Duration,
    keep_alive: Duration,
}

/// Direct paths get the game's timers; relay paths keep iroh's.
fn timers(remote: &TransportAddr) -> Option<Timers> {
    remote.is_ip().then_some(Timers {
        idle_timeout: DIRECT_IDLE_TIMEOUT,
        keep_alive: DIRECT_KEEP_ALIVE,
    })
}

/// Follows `connection`'s paths until it closes: the game's timers on its
/// direct paths, those open now and those it opens later, and (when a helper
/// log is open) their lines. Each path is set once while open: setting the
/// idle timeout again would restart it and keep a dying path alive. This is
/// the link's only path-events consumer, and its task holds the connection
/// weakly: it never keeps a dropped link open.
pub(crate) fn observe_game_paths(
    connection: &Connection,
    peer: EndpointId,
    generation: u64,
) -> tokio::task::JoinHandle<()> {
    // Subscribed before the paths are read, so a path opened in between is
    // still seen (iroh's path watcher).
    let mut events = connection.path_events();
    let watched = connection.weak_handle();
    let mut set = BTreeSet::new();
    set_new_paths(&watched, &mut set);
    let mut log =
        crate::helper_log::paths::Log::started(crate::helper_log::game_tag(peer, generation));
    tokio::spawn(async move {
        loop {
            let event = if let Some(log) = log.as_mut() {
                tokio::select! {
                    event = events.next() => event,
                    () = log.sample_tick(&watched) => continue,
                }
            } else {
                events.next().await
            };
            let Some(event) = event else { break };
            match &event {
                PathEvent::Opened { .. } => {
                    set_new_paths(&watched, &mut set);
                }
                PathEvent::Closed { id, .. } => {
                    set.remove(id);
                }
                PathEvent::Lagged { .. } => {
                    forget_closed_paths(&watched, &mut set);
                    set_new_paths(&watched, &mut set);
                }
                _ => {}
            }
            if let Some(log) = log.as_mut() {
                log.event(&watched, &event);
            }
        }
    })
}

/// Forgets paths that closed while the consumer was lagging; still-open
/// paths stay in `set` so their timers are not restarted.
fn forget_closed_paths(watched: &WeakConnectionHandle, set: &mut BTreeSet<PathId>) {
    let Some(connection) = watched.upgrade() else {
        return;
    };
    let open: BTreeSet<PathId> = connection.paths().iter().map(|path| path.id()).collect();
    set.retain(|id| open.contains(id));
}

/// Sets timers on the direct paths open now that have not been set before,
/// returning how many it set.
pub(crate) fn set_new_paths(watched: &WeakConnectionHandle, set: &mut BTreeSet<PathId>) -> usize {
    let Some(connection) = watched.upgrade() else {
        return 0;
    };
    let mut set_now = 0;
    for path in connection.paths().iter() {
        let Some(timers) = timers(path.remote_addr()) else {
            continue;
        };
        if !set.insert(path.id()) {
            continue;
        }
        // A path that closed meanwhile needs no timers: both calls then
        // fail with `ClosedPath`, and there is nothing to do about it.
        let _ = path.set_keep_alive_interval(Some(timers.keep_alive));
        let _ = path.set_max_idle_timeout(Some(timers.idle_timeout));
        set_now += 1;
    }
    set_now
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_direct_paths_get_the_game_timers() {
        let direct = TransportAddr::Ip("198.51.100.7:40000".parse().unwrap());
        assert_eq!(
            timers(&direct),
            Some(Timers {
                idle_timeout: Duration::from_secs(3),
                keep_alive: Duration::from_secs(1),
            })
        );
        let relay = TransportAddr::Relay("https://relay.example.com".parse().unwrap());
        assert_eq!(timers(&relay), None);
    }
}
