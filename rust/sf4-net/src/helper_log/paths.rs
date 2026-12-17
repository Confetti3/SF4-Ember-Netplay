//! A game connection's paths in the helper log: each path that opens, carries
//! the game or closes while the link lives, with what a closed path sent and
//! received frame by frame, and once a minute what the path carrying the
//! game sent, received and lost in that minute.
use std::{collections::BTreeMap, fmt::Write, time::Duration};

use iroh::{
    TransportAddr,
    endpoint::{Connection, FrameStats, PathEvent, PathId, PathStats, WeakConnectionHandle},
};
use tokio::time::{Instant, Interval, MissedTickBehavior};

use super::Limit;

/// Path events of one game connection: at most this many lines a minute.
const PATH_LINES_PER_MINUTE: u32 = 30;
/// How often the path carrying the game is sampled.
const SAMPLE_EVERY: Duration = Duration::from_secs(60);

/// The helper log's view of one game connection's paths. It is driven by the
/// link's single path observer, which also owns the game timers; there is no
/// log view (and nothing logged) while no helper log is open.
pub(crate) struct Log {
    tag: String,
    limit: Limit,
    sample: Interval,
    sampler: Sampler,
}

impl Log {
    /// The log view of `tag`'s paths, or `None` while no log is open.
    pub(crate) fn started(tag: String) -> Option<Self> {
        if !super::active() {
            return None;
        }
        let mut sample = tokio::time::interval_at(Instant::now() + SAMPLE_EVERY, SAMPLE_EVERY);
        sample.set_missed_tick_behavior(MissedTickBehavior::Delay);
        Some(Self {
            tag,
            limit: Limit::new(Duration::from_secs(60), PATH_LINES_PER_MINUTE),
            sample,
            sampler: Sampler::default(),
        })
    }

    /// Logs one path event (opened, selected, closed, or missed events).
    pub(crate) fn event(&mut self, watched: &WeakConnectionHandle, event: &PathEvent) {
        let Some(line) = event_line(watched, event) else {
            return;
        };
        match self.limit.admit(Instant::now()) {
            Some(0) => crate::helper_log!("{}: {line}", self.tag),
            Some(left_out) => crate::helper_log!(
                "{}: {line} ({left_out} earlier path lines left out)",
                self.tag
            ),
            None => {}
        }
    }

    /// Logs the selected path's minute when the next sample is due. A closed
    /// connection has no selected path to sample; the caller keeps draining
    /// the event stream so its buffered close lines are not lost.
    pub(crate) async fn sample_tick(&mut self, watched: &WeakConnectionHandle) {
        self.sample.tick().await;
        let Some(connection) = watched.upgrade() else {
            return;
        };
        if let Some(line) = self.sampler.sample(&connection) {
            crate::helper_log!("{}: {line}", self.tag);
        }
    }
}

fn route(remote: &TransportAddr) -> String {
    crate::invite::Route::of(Some(remote)).detail()
}

fn event_line(watched: &WeakConnectionHandle, event: &PathEvent) -> Option<String> {
    Some(match event {
        PathEvent::Opened { remote_addr, .. } => format!("path opened {}", route(remote_addr)),
        PathEvent::Selected {
            id, remote_addr, ..
        } => {
            let rtt = watched.upgrade().map_or(0, |connection| {
                connection
                    .paths()
                    .get(*id)
                    .map_or(0, |path| path.rtt().as_millis())
            });
            format!("path selected {} rtt={rtt}ms", route(remote_addr))
        }
        PathEvent::Closed {
            remote_addr,
            last_stats,
            ..
        } => closed_line(&route(remote_addr), last_stats),
        PathEvent::Lagged { missed, .. } => format!("path events missed={missed}"),
        _ => return None,
    })
}

/// A closed path's totals, with every frame kind it sent (`tx`) and
/// received (`rx`) at least once.
fn closed_line(route: &str, stats: &PathStats) -> String {
    format!(
        "path closed {route} rtt={}ms lost={} congestion={} sent={} received={} \
         sent_bytes={} received_bytes={} tx={} rx={}",
        stats.rtt.as_millis(),
        stats.lost_packets,
        stats.congestion_events,
        stats.udp_tx.datagrams,
        stats.udp_rx.datagrams,
        stats.udp_tx.bytes,
        stats.udp_rx.bytes,
        frames(&stats.frame_tx),
        frames(&stats.frame_rx),
    )
}

/// All nonzero frame counts in one direction, `-` when there are none.
fn frames(stats: &FrameStats) -> String {
    let counts = [
        ("datagram", stats.datagram),
        ("stream", stats.stream),
        ("acks", stats.acks),
        ("path_acks", stats.path_acks),
        ("immediate_ack", stats.immediate_ack),
        ("ping", stats.ping),
        ("path_challenge", stats.path_challenge),
        ("path_response", stats.path_response),
        ("observed_addr", stats.observed_addr),
        ("add_address", stats.add_address),
        ("reach_out", stats.reach_out),
        ("remove_address", stats.remove_address),
        ("path_abandon", stats.path_abandon),
        ("ack_frequency", stats.ack_frequency),
        ("crypto", stats.crypto),
        ("connection_close", stats.connection_close),
        ("data_blocked", stats.data_blocked),
        ("handshake_done", u64::from(stats.handshake_done)),
        ("max_data", stats.max_data),
        ("max_stream_data", stats.max_stream_data),
        ("max_streams_bidi", stats.max_streams_bidi),
        ("max_streams_uni", stats.max_streams_uni),
        ("new_connection_id", stats.new_connection_id),
        ("path_new_connection_id", stats.path_new_connection_id),
        ("new_token", stats.new_token),
        ("reset_stream", stats.reset_stream),
        ("retire_connection_id", stats.retire_connection_id),
        ("path_retire_connection_id", stats.path_retire_connection_id),
        ("stream_data_blocked", stats.stream_data_blocked),
        ("streams_blocked_bidi", stats.streams_blocked_bidi),
        ("streams_blocked_uni", stats.streams_blocked_uni),
        ("stop_sending", stats.stop_sending),
        ("path_status_available", stats.path_status_available),
        ("path_status_backup", stats.path_status_backup),
        ("max_path_id", stats.max_path_id),
        ("paths_blocked", stats.paths_blocked),
        ("path_cids_blocked", stats.path_cids_blocked),
    ];
    let mut out = String::new();
    for (name, count) in counts {
        if count == 0 {
            continue;
        }
        if !out.is_empty() {
            out.push(',');
        }
        write!(out, "{name}:{count}").expect("writing to a String");
    }
    if out.is_empty() {
        out.push('-');
    }
    out
}

/// Each open path's counters at the last sample, so a sample can say what
/// the selected path did since then.
#[derive(Default)]
struct Sampler {
    last: BTreeMap<PathId, PathStats>,
}

impl Sampler {
    /// The selected path's minute, or nothing while no path is selected.
    fn sample(&mut self, connection: &Connection) -> Option<String> {
        let paths = connection.paths();
        let now: BTreeMap<PathId, PathStats> =
            paths.iter().map(|path| (path.id(), path.stats())).collect();
        let line = paths.iter().find(|path| path.is_selected()).map(|path| {
            let before = self.last.get(&path.id()).copied().unwrap_or_default();
            minute_line(&route(path.remote_addr()), &now[&path.id()], &before)
        });
        self.last = now;
        line
    }
}

/// What a path did between two samples of its counters. A path opened since
/// the last sample counts from zero.
fn minute_line(route: &str, now: &PathStats, before: &PathStats) -> String {
    format!(
        "minute {route} rtt={}ms sent={} sent_bytes={} received={} received_bytes={} lost={}",
        now.rtt.as_millis(),
        now.udp_tx.datagrams.saturating_sub(before.udp_tx.datagrams),
        now.udp_tx.bytes.saturating_sub(before.udp_tx.bytes),
        now.udp_rx.datagrams.saturating_sub(before.udp_rx.datagrams),
        now.udp_rx.bytes.saturating_sub(before.udp_rx.bytes),
        now.lost_packets.saturating_sub(before.lost_packets),
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_closed_path_lists_only_the_frames_it_used() {
        let mut stats = PathStats::default();
        stats.rtt = Duration::from_millis(31);
        stats.lost_packets = 4;
        stats.congestion_events = 1;
        stats.udp_tx.datagrams = 5210;
        stats.udp_tx.bytes = 611_204;
        stats.udp_rx.datagrams = 5188;
        stats.udp_rx.bytes = 598_311;
        stats.frame_tx.datagram = 5100;
        stats.frame_tx.ping = 12;
        stats.frame_tx.reach_out = 3;
        stats.frame_rx.path_challenge = 2;
        assert_eq!(
            closed_line("direct v4 public", &stats),
            "path closed direct v4 public rtt=31ms lost=4 congestion=1 sent=5210 \
             received=5188 sent_bytes=611204 received_bytes=598311 \
             tx=datagram:5100,ping:12,reach_out:3 rx=path_challenge:2"
        );
    }

    #[test]
    fn a_closed_path_lists_block_limits_asymmetrically() {
        let mut stats = PathStats::default();
        stats.frame_tx.paths_blocked = 3_000_000;
        stats.frame_rx.path_cids_blocked = 7;
        stats.frame_rx.max_path_id = 4;
        stats.frame_rx.handshake_done = 1;
        assert_eq!(
            closed_line("relay usw1", &stats),
            "path closed relay usw1 rtt=0ms lost=0 congestion=0 sent=0 received=0 \
             sent_bytes=0 received_bytes=0 tx=paths_blocked:3000000 \
             rx=handshake_done:1,max_path_id:4,path_cids_blocked:7"
        );
    }

    #[test]
    fn a_path_that_sent_no_frames_says_so() {
        assert_eq!(frames(&PathStats::default().frame_tx), "-");
    }

    #[test]
    fn a_minute_counts_only_what_happened_since_the_last_sample() {
        let mut before = PathStats::default();
        before.udp_tx.datagrams = 1000;
        before.udp_tx.bytes = 90_000;
        before.udp_rx.datagrams = 990;
        before.udp_rx.bytes = 88_000;
        before.lost_packets = 2;
        let mut now = before;
        now.rtt = Duration::from_millis(48);
        now.udp_tx.datagrams = 4600;
        now.udp_tx.bytes = 414_000;
        now.udp_rx.datagrams = 4580;
        now.udp_rx.bytes = 410_000;
        now.lost_packets = 5;
        assert_eq!(
            minute_line("relay usw1", &now, &before),
            "minute relay usw1 rtt=48ms sent=3600 sent_bytes=324000 received=3590 \
             received_bytes=322000 lost=3"
        );
        // A path opened since the last sample counts from zero.
        assert_eq!(
            minute_line("relay usw1", &now, &PathStats::default()),
            "minute relay usw1 rtt=48ms sent=4600 sent_bytes=414000 received=4580 \
             received_bytes=410000 lost=5"
        );
    }
}
