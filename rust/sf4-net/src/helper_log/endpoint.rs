//! An endpoint in the helper log: each of its relay connections going up or
//! down, home relay or not, and once a minute the endpoint's own counters
//! that moved in that minute.
use std::time::Duration;

use iroh::{Endpoint, Watcher as _, endpoint::RelayStatus, metrics::SocketMetrics};
use tokio::time::{Instant, MissedTickBehavior};

use super::Limit;

/// Relay lines of one endpoint: at most this many a minute.
const RELAY_LINES_PER_MINUTE: u32 = 20;
/// How often the endpoint's counters are read.
const COUNT_EVERY: Duration = Duration::from_secs(60);

/// Logs `endpoint`'s relay connections and counters as `label` until it
/// closes. Nothing is spawned without a log.
pub fn watch(endpoint: &Endpoint, label: &'static str) {
    if !super::active() {
        return;
    }
    let mut statuses = endpoint.relay_statuses();
    let metrics = endpoint.metrics().socket.clone();
    let closed = endpoint.closed();
    tokio::spawn(async move {
        tokio::pin!(closed);
        let mut relays = Relays::default();
        let mut limit = Limit::new(Duration::from_secs(60), RELAY_LINES_PER_MINUTE);
        let mut log_relays = |statuses: &[RelayStatus]| {
            for line in relays.update(&links(statuses), Instant::now()) {
                match limit.admit(Instant::now()) {
                    Some(0) => crate::helper_log!("{label}: {line}"),
                    Some(left_out) => crate::helper_log!(
                        "{label}: {line} ({left_out} earlier relay lines left out)"
                    ),
                    None => {}
                }
            }
        };
        log_relays(statuses.get().as_slice());
        let mut counts = Counts::of(&metrics);
        let mut minute = tokio::time::interval_at(Instant::now() + COUNT_EVERY, COUNT_EVERY);
        minute.set_missed_tick_behavior(MissedTickBehavior::Delay);
        loop {
            tokio::select! {
                _ = &mut closed => break,
                changed = statuses.updated() => match changed {
                    Ok(current) => log_relays(current.as_slice()),
                    Err(_) => break,
                },
                _ = minute.tick() => {
                    let now = Counts::of(&metrics);
                    if let Some(line) = now.since(&counts) {
                        crate::helper_log!("{label}: minute {line}");
                    }
                    counts = now;
                }
            }
        }
    });
}

/// One relay as the endpoint last reported it.
struct Link {
    url: String,
    name: &'static str,
    up: bool,
}

fn links(statuses: &[RelayStatus]) -> Vec<Link> {
    statuses
        .iter()
        .map(|status| Link {
            url: status.url().to_string(),
            name: crate::invite::relay_name(status.url()),
            up: status.is_connected(),
        })
        .collect()
}

/// What the log last said of each relay: up or down, and since when.
#[derive(Default)]
struct Relays {
    known: Vec<Relay>,
}

struct Relay {
    url: String,
    name: &'static str,
    up: bool,
    since: Instant,
}

fn state(up: bool) -> &'static str {
    if up { "up" } else { "down" }
}

impl Relays {
    /// The lines `links` gives rise to: a relay that changed between up and
    /// down says how long it was in its previous state, one first seen up
    /// says so, and one no longer reported says it is gone. A relay first
    /// seen while it dials says nothing until it comes up.
    fn update(&mut self, links: &[Link], now: Instant) -> Vec<String> {
        let mut lines = Vec::new();
        self.known.retain(|relay| {
            let reported = links.iter().any(|link| link.url == relay.url);
            if !reported {
                lines.push(format!(
                    "relay {} gone after {}s {}",
                    relay.name,
                    now.duration_since(relay.since).as_secs(),
                    state(relay.up)
                ));
            }
            reported
        });
        for link in links {
            match self.known.iter_mut().find(|relay| relay.url == link.url) {
                Some(relay) if relay.up != link.up => {
                    lines.push(format!(
                        "relay {} {} after {}s {}",
                        link.name,
                        state(link.up),
                        now.duration_since(relay.since).as_secs(),
                        state(relay.up)
                    ));
                    relay.up = link.up;
                    relay.since = now;
                }
                Some(_) => {}
                None => {
                    if link.up {
                        lines.push(format!("relay {} up", link.name));
                    }
                    self.known.push(Relay {
                        url: link.url.clone(),
                        name: link.name,
                        up: link.up,
                        since: now,
                    });
                }
            }
        }
        lines
    }
}

/// The endpoint's counters the minute line reports.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
struct Counts {
    /// NAT traversal rounds this endpoint started, every connection together.
    holepunch: u64,
    path_open_no_ids: u64,
    path_open_no_cids: u64,
    /// Failed relay dials, every relay together.
    relay_dial_failures: u64,
    /// Relay datagrams dropped because a relay queue was full.
    relay_dropped: u64,
}

impl Counts {
    fn of(metrics: &SocketMetrics) -> Self {
        Self {
            holepunch: metrics.holepunch_attempts.get(),
            path_open_no_ids: metrics.path_open_no_ids.get(),
            path_open_no_cids: metrics.path_open_no_cids.get(),
            relay_dial_failures: metrics.relay_conns_failed.get(),
            relay_dropped: metrics.send_relay_dropped.get(),
        }
    }

    /// The counters that moved since `before`, or nothing when none did.
    fn since(&self, before: &Self) -> Option<String> {
        let moved = [
            ("holepunch", self.holepunch.saturating_sub(before.holepunch)),
            (
                "path_open_no_ids",
                self.path_open_no_ids.saturating_sub(before.path_open_no_ids),
            ),
            (
                "path_open_no_cids",
                self.path_open_no_cids.saturating_sub(before.path_open_no_cids),
            ),
            (
                "relay_dial_failures",
                self.relay_dial_failures
                    .saturating_sub(before.relay_dial_failures),
            ),
            (
                "relay_dropped",
                self.relay_dropped.saturating_sub(before.relay_dropped),
            ),
        ];
        let listed: Vec<String> = moved
            .iter()
            .filter(|(_, count)| *count > 0)
            .map(|(name, count)| format!("{name}={count}"))
            .collect();
        (!listed.is_empty()).then(|| listed.join(" "))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn link(url: &str, name: &'static str, up: bool) -> Link {
        Link {
            url: url.into(),
            name,
            up,
        }
    }

    #[test]
    fn a_relay_says_how_long_it_was_up_or_down() {
        let start = Instant::now();
        let mut relays = Relays::default();
        let home = "https://home.example/";
        let other = "https://other.example/";
        // A relay still dialing says nothing; one that is up says so.
        assert_eq!(
            relays.update(&[link(home, "usw1", false)], start),
            Vec::<String>::new()
        );
        assert_eq!(
            relays.update(
                &[link(home, "usw1", true), link(other, "use1", true)],
                start + Duration::from_secs(2)
            ),
            ["relay usw1 up after 2s down", "relay use1 up"]
        );
        assert_eq!(
            relays.update(
                &[link(home, "usw1", false), link(other, "use1", true)],
                start + Duration::from_secs(302)
            ),
            ["relay usw1 down after 300s up"]
        );
        assert_eq!(
            relays.update(&[link(home, "usw1", true)], start + Duration::from_secs(310)),
            ["relay use1 gone after 308s up", "relay usw1 up after 8s down"]
        );
        // An unchanged report says nothing.
        assert!(
            relays
                .update(&[link(home, "usw1", true)], start + Duration::from_secs(400))
                .is_empty()
        );
    }

    #[test]
    fn a_minute_names_only_the_counters_that_moved() {
        let before = Counts {
            holepunch: 4,
            path_open_no_ids: 2,
            path_open_no_cids: 3,
            relay_dial_failures: 1,
            relay_dropped: 0,
        };
        assert_eq!(before.since(&before), None);
        let now = Counts {
            holepunch: 61,
            ..before
        };
        assert_eq!(now.since(&before).as_deref(), Some("holepunch=57"));
        let now = Counts {
            holepunch: 5,
            path_open_no_ids: 11,
            path_open_no_cids: 5,
            relay_dial_failures: 3,
            relay_dropped: 140,
        };
        assert_eq!(
            now.since(&before).as_deref(),
            Some("holepunch=1 path_open_no_ids=9 path_open_no_cids=2 relay_dial_failures=2 relay_dropped=140")
        );
    }
}
