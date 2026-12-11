//! What keeping a room's replicas in step costs this helper, in the helper
//! log once a minute: entries its state machine applied, the bytes of Raft
//! appends it sent and received, and the quorum reads that missed
//! `recovery::AUTHORITY_READ_TIMEOUT`, with the slowest read. A minute in
//! which none of it happened writes nothing. The counters are the process's,
//! every room it takes part in together.
use std::{
    sync::{
        Once,
        atomic::{AtomicU64, Ordering},
    },
    time::Duration,
};

use super::Method;

static COST: Cost = Cost::new();

/// How often the cost is written.
const EVERY: Duration = Duration::from_secs(60);

struct Cost {
    applied: AtomicU64,
    append_sent: AtomicU64,
    append_received: AtomicU64,
    reads: AtomicU64,
    read_misses: AtomicU64,
    slowest_read_ms: AtomicU64,
}

impl Cost {
    const fn new() -> Self {
        Self {
            applied: AtomicU64::new(0),
            append_sent: AtomicU64::new(0),
            append_received: AtomicU64::new(0),
            reads: AtomicU64::new(0),
            read_misses: AtomicU64::new(0),
            slowest_read_ms: AtomicU64::new(0),
        }
    }

    /// The minute so far, and a new one started.
    fn take(&self) -> Minute {
        Minute {
            applied: self.applied.swap(0, Ordering::Relaxed),
            append_sent: self.append_sent.swap(0, Ordering::Relaxed),
            append_received: self.append_received.swap(0, Ordering::Relaxed),
            reads: self.reads.swap(0, Ordering::Relaxed),
            read_misses: self.read_misses.swap(0, Ordering::Relaxed),
            slowest_read_ms: self.slowest_read_ms.swap(0, Ordering::Relaxed),
        }
    }
}

/// `entries` the state machine applied.
pub(crate) fn applied(entries: usize) {
    COST.applied.fetch_add(entries as u64, Ordering::Relaxed);
}

/// A request body of `bytes` this helper sent; only appends count.
pub(crate) fn sent(method: Method, bytes: usize) {
    if method == Method::Append {
        COST.append_sent.fetch_add(bytes as u64, Ordering::Relaxed);
    }
}

/// A request body of `bytes` this helper received; only appends count.
pub(crate) fn received(method: Method, bytes: usize) {
    if method == Method::Append {
        COST.append_received
            .fetch_add(bytes as u64, Ordering::Relaxed);
    }
}

/// A quorum read that took `took` and answered (`true`) or missed its
/// deadline or failed (`false`).
pub(crate) fn quorum_read(took: Duration, answered: bool) {
    COST.reads.fetch_add(1, Ordering::Relaxed);
    if !answered {
        COST.read_misses.fetch_add(1, Ordering::Relaxed);
    }
    let millis = u64::try_from(took.as_millis()).unwrap_or(u64::MAX);
    COST.slowest_read_ms.fetch_max(millis, Ordering::Relaxed);
}

/// Starts the minute line, once per process, when there is a log.
pub(crate) fn log_each_minute() {
    static STARTED: Once = Once::new();
    if !crate::helper_log::active() {
        return;
    }
    STARTED.call_once(|| {
        tokio::spawn(async {
            let mut minute = tokio::time::interval(EVERY);
            minute.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Delay);
            minute.tick().await;
            loop {
                minute.tick().await;
                if let Some(line) = COST.take().line() {
                    crate::helper_log!("room minute {line}");
                }
            }
        });
    });
}

/// One minute of the cost.
#[derive(Debug, Default, PartialEq)]
struct Minute {
    applied: u64,
    append_sent: u64,
    append_received: u64,
    reads: u64,
    read_misses: u64,
    slowest_read_ms: u64,
}

impl Minute {
    /// Nothing when nothing replicated and no read missed: a room that is
    /// only polled for its leader each second writes no line.
    fn line(&self) -> Option<String> {
        let quiet = self.applied == 0
            && self.append_sent == 0
            && self.append_received == 0
            && self.read_misses == 0;
        (!quiet).then(|| {
            format!(
                "applied={} append_sent_bytes={} append_received_bytes={} \
                 quorum_reads={} quorum_read_misses={} slowest_read={}ms",
                self.applied,
                self.append_sent,
                self.append_received,
                self.reads,
                self.read_misses,
                self.slowest_read_ms
            )
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_quiet_minute_writes_nothing() {
        let polled = Minute {
            reads: 60,
            slowest_read_ms: 40,
            ..Minute::default()
        };
        assert_eq!(polled.line(), None);
    }

    #[test]
    fn a_minute_with_replication_or_a_missed_read_is_written() {
        let busy = Minute {
            applied: 12,
            append_sent: 18_432,
            append_received: 0,
            reads: 60,
            read_misses: 2,
            slowest_read_ms: 2001,
        };
        assert_eq!(
            busy.line().as_deref(),
            Some(
                "applied=12 append_sent_bytes=18432 append_received_bytes=0 \
                 quorum_reads=60 quorum_read_misses=2 slowest_read=2001ms"
            )
        );
        let missed_only = Minute {
            reads: 60,
            read_misses: 1,
            slowest_read_ms: 2000,
            ..Minute::default()
        };
        assert!(missed_only.line().is_some());
    }

    #[test]
    fn taking_a_minute_starts_the_next_from_zero() {
        let cost = Cost::new();
        cost.applied.fetch_add(3, Ordering::Relaxed);
        cost.slowest_read_ms.fetch_max(70, Ordering::Relaxed);
        cost.slowest_read_ms.fetch_max(20, Ordering::Relaxed);
        let minute = cost.take();
        assert_eq!((minute.applied, minute.slowest_read_ms), (3, 70));
        assert_eq!(cost.take(), Minute::default());
    }
}
