//! What keeping a room's replicas in step costs this helper, in the helper
//! log once a minute: entries its state machine applied, the request bytes it
//! sent and received for each coordination method (appends, heartbeats among
//! them, snapshots, authority reads), and the quorum reads, with those that
//! failed, those that ran past `recovery::AUTHORITY_READ_TIMEOUT` (one of
//! which right after an answer is excused, `recovery::quorum`) and the
//! slowest. A minute in
//! which none of it happened writes nothing; a live room's heartbeats and
//! authority reads give one line a minute. The counters are the process's,
//! every room it takes part in together.
use std::{
    sync::{
        Once,
        atomic::{AtomicU64, Ordering},
    },
    time::Duration,
};

use super::Method;
use crate::recovery::quorum::ReadOutcome;

static COST: Cost = Cost::new();

/// How often the cost is written.
const EVERY: Duration = Duration::from_secs(60);

/// Request bytes, one counter per method in `Method::ALL` order.
type ByMethod<T> = [T; Method::ALL.len()];

/// `method`'s place in a `ByMethod`: `Method::ALL` is in wire-byte order
/// from 1.
fn slot(method: Method) -> usize {
    usize::from(method.byte()) - 1
}

struct Cost {
    applied: AtomicU64,
    sent: ByMethod<AtomicU64>,
    received: ByMethod<AtomicU64>,
    reads: AtomicU64,
    read_failures: AtomicU64,
    read_timeouts: AtomicU64,
    slowest_read_ms: AtomicU64,
}

impl Cost {
    const fn new() -> Self {
        Self {
            applied: AtomicU64::new(0),
            sent: [const { AtomicU64::new(0) }; Method::ALL.len()],
            received: [const { AtomicU64::new(0) }; Method::ALL.len()],
            reads: AtomicU64::new(0),
            read_failures: AtomicU64::new(0),
            read_timeouts: AtomicU64::new(0),
            slowest_read_ms: AtomicU64::new(0),
        }
    }

    /// The minute so far, and a new one started.
    fn take(&self) -> RoomMinute {
        let take = |counter: &AtomicU64| counter.swap(0, Ordering::Relaxed);
        RoomMinute {
            applied: take(&self.applied),
            sent: self.sent.each_ref().map(take),
            received: self.received.each_ref().map(take),
            reads: take(&self.reads),
            read_failures: take(&self.read_failures),
            read_timeouts: take(&self.read_timeouts),
            slowest_read_ms: take(&self.slowest_read_ms),
        }
    }
}

/// `entries` the state machine applied.
pub(crate) fn applied(entries: usize) {
    COST.applied.fetch_add(entries as u64, Ordering::Relaxed);
}

/// A request body of `bytes` this helper sent.
pub(crate) fn sent(method: Method, bytes: usize) {
    COST.sent[slot(method)].fetch_add(bytes as u64, Ordering::Relaxed);
}

/// A request body of `bytes` this helper received.
pub(crate) fn received(method: Method, bytes: usize) {
    COST.received[slot(method)].fetch_add(bytes as u64, Ordering::Relaxed);
}

/// A quorum read that took `took` and ended `outcome`.
pub(crate) fn quorum_read(took: Duration, outcome: ReadOutcome) {
    COST.reads.fetch_add(1, Ordering::Relaxed);
    match outcome {
        ReadOutcome::Answered => {}
        ReadOutcome::Failed => {
            COST.read_failures.fetch_add(1, Ordering::Relaxed);
        }
        ReadOutcome::TimedOut => {
            COST.read_timeouts.fetch_add(1, Ordering::Relaxed);
        }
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
struct RoomMinute {
    applied: u64,
    sent: ByMethod<u64>,
    received: ByMethod<u64>,
    reads: u64,
    read_failures: u64,
    read_timeouts: u64,
    slowest_read_ms: u64,
}

/// The methods with bytes, `append:18432,snapshot:301120`, or `-`.
fn bytes(by_method: &ByMethod<u64>) -> String {
    let listed: Vec<String> = Method::ALL
        .iter()
        .zip(by_method)
        .filter(|(_, bytes)| **bytes > 0)
        .map(|(method, bytes)| format!("{}:{bytes}", method.name()))
        .collect();
    if listed.is_empty() {
        "-".into()
    } else {
        listed.join(",")
    }
}

impl RoomMinute {
    /// Nothing when nothing at all happened in the minute.
    fn line(&self) -> Option<String> {
        (*self != Self::default()).then(|| {
            format!(
                "applied={} sent_bytes={} received_bytes={} \
                 quorum_reads={} failed={} timed_out={} slowest_read={}ms",
                self.applied,
                bytes(&self.sent),
                bytes(&self.received),
                self.reads,
                self.read_failures,
                self.read_timeouts,
                self.slowest_read_ms
            )
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_method_has_its_own_slot() {
        for (index, method) in Method::ALL.into_iter().enumerate() {
            assert_eq!(slot(method), index, "{}", method.name());
            assert_eq!(Method::from_byte(method.byte()), Some(method));
        }
    }

    #[test]
    fn a_minute_with_nothing_writes_nothing() {
        assert_eq!(RoomMinute::default().line(), None);
    }

    #[test]
    fn a_minute_names_the_bytes_of_each_method() {
        let mut busy = RoomMinute {
            applied: 12,
            reads: 60,
            read_failures: 1,
            read_timeouts: 2,
            slowest_read_ms: 2001,
            ..RoomMinute::default()
        };
        busy.sent[slot(Method::Append)] = 18_432;
        busy.sent[slot(Method::Snapshot)] = 301_120;
        busy.received[slot(Method::Authority)] = 60;
        assert_eq!(
            busy.line().as_deref(),
            Some(
                "applied=12 sent_bytes=append:18432,snapshot:301120 \
                 received_bytes=authority:60 quorum_reads=60 failed=1 timed_out=2 \
                 slowest_read=2001ms"
            )
        );
    }

    #[test]
    fn taking_a_minute_starts_the_next_from_zero() {
        let cost = Cost::new();
        cost.applied.fetch_add(3, Ordering::Relaxed);
        cost.sent[slot(Method::Snapshot)].fetch_add(900, Ordering::Relaxed);
        cost.slowest_read_ms.fetch_max(70, Ordering::Relaxed);
        cost.slowest_read_ms.fetch_max(20, Ordering::Relaxed);
        let minute = cost.take();
        assert_eq!(
            (
                minute.applied,
                minute.sent[slot(Method::Snapshot)],
                minute.slowest_read_ms
            ),
            (3, 900, 70)
        );
        assert_eq!(cost.take(), RoomMinute::default());
    }
}
