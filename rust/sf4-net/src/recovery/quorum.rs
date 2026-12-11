//! One slow quorum read does not take a healthy room's control away.
//!
//! `RecoverySession::state` proves quorum about once a second under
//! `AUTHORITY_READ_TIMEOUT`, and a read that misses reports room control
//! lost: the game shows "Room control is recovering", pauses room actions
//! and marks the match's verification lost at that frame. A read can run
//! out of time in a room that is fine. In a room of two the follower's read
//! is one Authority RPC to the leader over the coordination connection, and
//! the leader, its only voter, answers it without any RPC of its own; a loss
//! on that connection, or the leader's Raft core or state machine busy with
//! a stored entry, holds it past the limit, and the next read answers.
//!
//! So a read that ran out of time is excused once, and only right after a
//! read that answered: that answer is at most `SLOW_READ_GRACE` old, and the
//! term and the leader are the ones it proved, with the committed revision
//! the same or later. A read that came back with an error is never excused,
//! nor is a second slow read in a row: either reports the quorum lost, as
//! every miss did before.
//!
//! What the read protects is unchanged. `writable` gates what this helper
//! offers the native side; every Raft write still runs its own linearizable
//! read (`Coordinator::propose`) and commits through Raft. OpenRaft voters
//! refuse a vote for `election_timeout_max` (12 s) after their leader last
//! reached them, so no other leader can have been elected within the grace
//! of an answer.
use std::{io, time::Duration};

use tokio::time::{Instant, error::Elapsed};

/// How long after a read that answered one slow read is excused.
pub(super) const SLOW_READ_GRACE: Duration = Duration::from_secs(4);

/// How a quorum read ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum ReadOutcome {
    Answered,
    /// It came back with an error: the quorum, the leader or the proof is
    /// gone, or the route to the leader failed.
    Failed,
    /// No answer within `AUTHORITY_READ_TIMEOUT`.
    TimedOut,
}

impl ReadOutcome {
    pub(super) fn of(read: Result<io::Result<()>, Elapsed>) -> Self {
        match read {
            Ok(Ok(())) => Self::Answered,
            Ok(Err(_)) => Self::Failed,
            Err(_) => Self::TimedOut,
        }
    }
}

/// The room as this helper saw it: what a read proves, and what an excused
/// read must still find.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) struct Standing {
    pub(super) term: u64,
    pub(super) leader: Option<u64>,
    pub(super) revision: u64,
}

/// The last read that answered, until a slow read uses it up.
#[derive(Debug, Default)]
pub(super) struct SlowReadGrace {
    proof: Option<(Instant, Standing)>,
}

impl SlowReadGrace {
    /// Whether this helper holds a quorum proof after a read that started
    /// in `before` and ended `outcome` at `now`, in `after`.
    pub(super) fn quorum(
        &mut self,
        outcome: ReadOutcome,
        before: Standing,
        after: Standing,
        now: Instant,
    ) -> bool {
        match outcome {
            ReadOutcome::Answered => {
                self.proof = Some((now, before));
                true
            }
            ReadOutcome::Failed => {
                self.proof = None;
                false
            }
            ReadOutcome::TimedOut => self.proof.take().is_some_and(|(answered, proven)| {
                now.saturating_duration_since(answered) <= SLOW_READ_GRACE
                    && after.term == proven.term
                    && after.leader == proven.leader
                    && after.revision >= proven.revision
            }),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const ROOM: Standing = Standing {
        term: 3,
        leader: Some(7),
        revision: 58,
    };

    /// A grace that has just seen a read answer at `at`.
    fn answered_at(at: Instant) -> SlowReadGrace {
        let mut grace = SlowReadGrace::default();
        assert!(grace.quorum(ReadOutcome::Answered, ROOM, ROOM, at));
        grace
    }

    #[test]
    fn a_slow_read_right_after_an_answer_keeps_the_quorum() {
        let start = Instant::now();
        let mut grace = answered_at(start);
        assert!(grace.quorum(ReadOutcome::TimedOut, ROOM, ROOM, start + Duration::from_secs(3)));
    }

    #[test]
    fn a_second_slow_read_in_a_row_loses_the_quorum() {
        let start = Instant::now();
        let mut grace = answered_at(start);
        let slow = start + Duration::from_secs(3);
        assert!(grace.quorum(ReadOutcome::TimedOut, ROOM, ROOM, slow));
        assert!(!grace.quorum(ReadOutcome::TimedOut, ROOM, ROOM, slow + Duration::from_millis(10)));
        // An answer earns the next slow read its grace again.
        let again = slow + Duration::from_secs(1);
        assert!(grace.quorum(ReadOutcome::Answered, ROOM, ROOM, again));
        assert!(grace.quorum(ReadOutcome::TimedOut, ROOM, ROOM, again + Duration::from_secs(2)));
    }

    #[test]
    fn a_read_that_failed_is_never_excused() {
        let start = Instant::now();
        let mut grace = answered_at(start);
        assert!(!grace.quorum(ReadOutcome::Failed, ROOM, ROOM, start + Duration::from_secs(1)));
        // Nor is a slow read after it: the failure ended the last proof.
        assert!(!grace.quorum(ReadOutcome::TimedOut, ROOM, ROOM, start + Duration::from_secs(2)));
    }

    #[test]
    fn a_slow_read_without_a_recent_answer_loses_the_quorum() {
        let start = Instant::now();
        assert!(!SlowReadGrace::default().quorum(ReadOutcome::TimedOut, ROOM, ROOM, start));
        let mut grace = answered_at(start);
        let late = start + SLOW_READ_GRACE + Duration::from_millis(1);
        assert!(!grace.quorum(ReadOutcome::TimedOut, ROOM, ROOM, late));
    }

    #[test]
    fn a_slow_read_keeps_the_quorum_only_under_the_term_and_leader_proven() {
        let start = Instant::now();
        let slow = start + Duration::from_secs(3);
        let moved = [
            Standing { term: 4, ..ROOM },
            Standing { leader: Some(8), ..ROOM },
            Standing { leader: None, ..ROOM },
            Standing { revision: 57, ..ROOM },
        ];
        for after in moved {
            let mut grace = answered_at(start);
            assert!(!grace.quorum(ReadOutcome::TimedOut, ROOM, after, slow), "{after:?}");
        }
        // Commits applied since the answer came from the same leader.
        let mut grace = answered_at(start);
        let later = Standing { revision: 60, ..ROOM };
        assert!(grace.quorum(ReadOutcome::TimedOut, ROOM, later, slow));
    }

    #[test]
    fn an_answer_proves_the_room_as_it_was_when_the_read_began() {
        let start = Instant::now();
        let mut grace = SlowReadGrace::default();
        let next_term = Standing { term: 4, ..ROOM };
        // The term moved while the read ran: the answer proved term 3 only.
        assert!(grace.quorum(ReadOutcome::Answered, ROOM, next_term, start));
        assert!(!grace.quorum(
            ReadOutcome::TimedOut,
            next_term,
            next_term,
            start + Duration::from_secs(3)
        ));
    }
}
