//! One slow quorum read does not take a healthy room's control away.
//!
//! `RecoverySession::refresh_snapshot` proves quorum about once a second under
//! adaptive `ReadDeadline` (never below `AUTHORITY_READ_FLOOR`), and a read that misses reports room control
//! lost: the game shows "Room control is recovering", pauses room actions
//! and marks the match's verification lost at that frame. A read can run
//! out of time in a room that is fine. In a room of two the follower's read
//! is one Authority RPC to the leader over the coordination connection, and
//! the leader, its only voter, answers it without any RPC of its own; a loss
//! on that connection, or the leader's Raft core or state machine busy with
//! a stored entry, holds it past the limit, and the next read answers.
//!
//! This grace belongs to the periodic refresh alone (`refresh_snapshot`, run
//! by the actor's single serialized refresh worker). Probes and departure
//! take a strict `snapshot()`: they neither consume nor enjoy the proof.
//!
//! So a refresh read that ran out of time is excused once, and only right
//! after a refresh read that answered: it ends within `SLOW_READ_GRACE` of
//! the start of the read that answered, and the room as it stands when it
//! ends has a leader, the term and the leader that answer proved, and the
//! committed revision it proved or a later one. A read that came back with
//! an error is never excused, nor is a second slow refresh read in a row:
//! either reports the quorum lost, as every miss did before. An answer holds,
//! and leaves a proof, only if the room it ends in is the room it began in,
//! so the term, leader and `writable` reported always describe one moment
//! that a read proved. A snapshot awaits nothing after the read is judged,
//! so that moment is also when the state is reported. A late answer or
//! failure from a read that started earlier never replaces or consumes the
//! proof a newer read left.
//!
//! What the read protects is unchanged. `writable` gates what this helper
//! offers the native side; every Raft write still runs its own linearizable
//! read (`Coordinator::propose`) and commits through Raft. An excused
//! `writable` stands on a quorum confirmed at most `SLOW_READ_GRACE` (4 s)
//! before it is reported, and OpenRaft voters refuse a vote for
//! `election_timeout_max` (12 s) after their leader last reached them, so
//! no other leader can have been elected meanwhile.
//! A slow route gets more time to return a fresh answer, not more time to
//! reuse an old one. A deadline of four seconds or more consumes the entire
//! grace: a timeout then reports quorum lost, even on the first miss. The
//! previous leader might have last reached a voter when the earlier read
//! started, not when its delayed response arrived.
use std::{io, sync::Mutex, time::Duration};

use tokio::time::Instant;

use crate::coordination::{ReadOutcome, Standing};

/// How long after the start of a read that answered one slow read may end
/// and still be excused.
pub(super) const SLOW_READ_GRACE: Duration = Duration::from_secs(4);

/// The start of the last read that answered and the room it proved, until a
/// slow read uses it up. Shared by every clone of a session.
#[derive(Debug, Default)]
pub(super) struct SlowReadGrace {
    proof: Mutex<Option<(Instant, Standing)>>,
}

impl SlowReadGrace {
    /// Runs `read` under `deadline` (the adaptive quorum-read deadline):
    /// whether this helper holds a quorum proof when it ends, and the room as
    /// it stands then.
    /// `standing` reads the room; it is called as the read starts and as it
    /// ends.
    #[cfg(test)]
    async fn read(
        &self,
        deadline: Duration,
        standing: impl Fn() -> Standing,
        read: impl std::future::Future<Output = io::Result<()>>,
    ) -> (bool, Standing) {
        let before = standing();
        let started = Instant::now();
        let outcome = match tokio::time::timeout(deadline, read).await {
            Ok(Ok(())) => ReadOutcome::Answered,
            Ok(Err(_)) => ReadOutcome::Failed,
            Err(_) => ReadOutcome::TimedOut,
        };
        crate::coordination::cost::quorum_read(started.elapsed(), outcome);
        let after = standing();
        let quorum = self.judge(outcome, before, after, started, Instant::now());
        (quorum, after)
    }

    /// Whether a read that started at `started` in `before` and ended
    /// `outcome` at `now` in `after` leaves a quorum proof.
    pub(super) fn judge(
        &self,
        outcome: ReadOutcome,
        before: Standing,
        after: Standing,
        started: Instant,
        now: Instant,
    ) -> bool {
        let mut proof = self.proof.lock().unwrap_or_else(|e| e.into_inner());
        // A completion from an older read must not overwrite or consume the
        // proof a newer read left, whatever order their answers arrive in.
        let newest = proof
            .as_ref()
            .is_none_or(|(answered, _)| started >= *answered);
        match outcome {
            ReadOutcome::Answered => {
                // An answer whose room moved under it proves nothing, and
                // leaves nothing for a slow read to stand on.
                let held = proves(before, after);
                if newest {
                    *proof = held.then_some((started, before));
                }
                held
            }
            ReadOutcome::Failed => {
                if newest {
                    *proof = None;
                }
                false
            }
            ReadOutcome::TimedOut => {
                let excused = proof.as_ref().is_some_and(|(answered, proven)| {
                    started >= *answered
                        && now.saturating_duration_since(*answered) <= SLOW_READ_GRACE
                        && proves(*proven, after)
                });
                if excused {
                    *proof = None;
                }
                excused
            }
        }
    }
}

/// Whether a read that began in `before` and ended `outcome` in `after`
/// proves quorum without any grace: only an answer in the room it began in.
pub(super) fn strict(outcome: ReadOutcome, before: Standing, after: Standing) -> bool {
    outcome == ReadOutcome::Answered && proves(before, after)
}

/// Whether the room at `after` is one a read proved at `proven`: it has a
/// leader, the same term and leader, and the same revision or a later one.
fn proves(proven: Standing, after: Standing) -> bool {
    after.leader.is_some()
        && after.term == proven.term
        && after.leader == proven.leader
        && after.revision >= proven.revision
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::recovery::AUTHORITY_READ_FLOOR;

    const ROOM: Standing = Standing {
        term: 3,
        leader: Some(7),
        revision: 58,
    };

    /// The room's standing moves when other room changes would.
    const MOVED: [Standing; 4] = [
        Standing { term: 4, ..ROOM },
        Standing {
            leader: Some(8),
            ..ROOM
        },
        Standing {
            leader: None,
            ..ROOM
        },
        Standing {
            revision: 57,
            ..ROOM
        },
    ];

    /// A grace that has just seen a read that started at `at` answer.
    fn answered_at(at: Instant) -> SlowReadGrace {
        let grace = SlowReadGrace::default();
        assert!(grace.judge(ReadOutcome::Answered, ROOM, ROOM, at, at));
        grace
    }

    #[test]
    fn a_slow_read_right_after_an_answer_keeps_the_quorum() {
        let start = Instant::now();
        let grace = answered_at(start);
        let slow = start + Duration::from_secs(3);
        assert!(grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, slow));
    }

    #[test]
    fn a_second_slow_read_in_a_row_loses_the_quorum() {
        let start = Instant::now();
        let grace = answered_at(start);
        let slow = start + Duration::from_secs(3);
        assert!(grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, slow));
        assert!(!grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, slow));
        // An answer earns the next slow read its grace again.
        let again = slow + Duration::from_secs(1);
        assert!(grace.judge(ReadOutcome::Answered, ROOM, ROOM, again, again));
        let later = again + Duration::from_secs(2);
        assert!(grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, again, later));
    }

    #[test]
    fn a_read_that_failed_is_never_excused() {
        let start = Instant::now();
        let grace = answered_at(start);
        let soon = start + Duration::from_secs(1);
        assert!(!grace.judge(ReadOutcome::Failed, ROOM, ROOM, start, soon));
        // Nor is a slow read after it: the failure ended the last proof.
        let later = start + Duration::from_secs(2);
        assert!(!grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, later));
    }

    #[test]
    fn a_strict_read_is_never_excused_and_never_needs_the_grace() {
        assert!(strict(ReadOutcome::Answered, ROOM, ROOM));
        for after in MOVED {
            assert!(!strict(ReadOutcome::Answered, ROOM, after), "{after:?}");
        }
        assert!(!strict(ReadOutcome::Failed, ROOM, ROOM));
        assert!(!strict(ReadOutcome::TimedOut, ROOM, ROOM));
    }

    #[test]
    fn a_late_older_read_cannot_replace_or_clear_a_newer_proof() {
        let early = Instant::now();
        let late = early + Duration::from_secs(1);
        let grace = SlowReadGrace::default();
        assert!(grace.judge(ReadOutcome::Answered, ROOM, ROOM, late, late));
        // An answer from a read that started earlier still answers for
        // itself, but must not overwrite the newer proof.
        let now = late + Duration::from_millis(100);
        assert!(grace.judge(ReadOutcome::Answered, ROOM, ROOM, early, now));
        // Nor may its failure clear the newer proof.
        assert!(!grace.judge(ReadOutcome::Failed, ROOM, ROOM, early, now));
        // The newer proof is still there for a slow refresh read that
        // started after it.
        let slow = late + Duration::from_millis(10);
        let now = late + Duration::from_secs(3);
        assert!(grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, slow, now));
        assert!(!grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, slow, now));
    }

    #[test]
    fn an_older_slow_read_cannot_consume_a_newer_proof() {
        let early = Instant::now();
        let late = early + Duration::from_secs(1);
        let grace = answered_at(late);
        let now = late + Duration::from_millis(500);
        // A slow read that started before the newer answered read ended
        // does not use up its proof.
        assert!(!grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, early, now));
        // The proof is still there for the next refresh read.
        let after = late + Duration::from_millis(10);
        assert!(grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, after, now));
    }

    #[test]
    fn a_slow_read_without_a_recent_answer_loses_the_quorum() {
        let start = Instant::now();
        let none = SlowReadGrace::default();
        assert!(!none.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, start));
        let grace = answered_at(start);
        let late = start + SLOW_READ_GRACE + Duration::from_millis(1);
        assert!(!grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, late));
    }

    #[test]
    fn a_slow_read_keeps_the_quorum_only_in_the_room_proven() {
        let start = Instant::now();
        let slow = start + Duration::from_secs(3);
        for after in MOVED {
            let grace = answered_at(start);
            assert!(
                !grace.judge(ReadOutcome::TimedOut, ROOM, after, start, slow),
                "{after:?}"
            );
        }
        // Commits applied since the answer came from the same leader.
        let grace = answered_at(start);
        let later = Standing {
            revision: 60,
            ..ROOM
        };
        assert!(grace.judge(ReadOutcome::TimedOut, ROOM, later, start, slow));
    }

    #[test]
    fn an_answer_holds_only_in_the_room_it_began_in() {
        let start = Instant::now();
        let slow = start + Duration::from_secs(3);
        for after in MOVED {
            let grace = SlowReadGrace::default();
            assert!(
                !grace.judge(ReadOutcome::Answered, ROOM, after, start, start),
                "{after:?}"
            );
            // Nor does it leave a proof of the room it began in: a slow read
            // ending back there is not excused.
            assert!(
                !grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, slow),
                "{after:?}"
            );
        }
    }

    /// A room whose standing a test moves while a read runs.
    struct Room(Mutex<Standing>);

    impl Room {
        fn new() -> Self {
            Self(Mutex::new(ROOM))
        }

        fn standing(&self) -> Standing {
            *self.0.lock().unwrap()
        }

        fn moves_to(&self, standing: Standing) {
            *self.0.lock().unwrap() = standing;
        }
    }

    /// A read that answers after `took`.
    async fn answer(grace: &SlowReadGrace, room: &Room, took: Duration) -> bool {
        let read = async {
            tokio::time::sleep(took).await;
            Ok(())
        };
        grace
            .read(AUTHORITY_READ_FLOOR, || room.standing(), read)
            .await
            .0
    }

    /// A read that never answers, the room moving to `next` meanwhile.
    async fn hang(grace: &SlowReadGrace, room: &Room, next: Option<Standing>) -> (bool, Standing) {
        let read = async {
            if let Some(standing) = next {
                room.moves_to(standing);
            }
            std::future::pending::<io::Result<()>>().await
        };
        grace
            .read(AUTHORITY_READ_FLOOR, || room.standing(), read)
            .await
    }

    #[tokio::test(start_paused = true)]
    async fn a_read_that_times_out_in_an_unchanged_room_is_excused_once() {
        let (grace, room) = (SlowReadGrace::default(), Room::new());
        assert!(answer(&grace, &room, Duration::ZERO).await);
        assert_eq!(hang(&grace, &room, None).await, (true, ROOM));
        assert_eq!(hang(&grace, &room, None).await, (false, ROOM));
    }

    #[tokio::test(start_paused = true)]
    async fn a_read_that_times_out_while_the_room_moves_loses_the_quorum() {
        for moved in MOVED {
            let (grace, room) = (SlowReadGrace::default(), Room::new());
            assert!(answer(&grace, &room, Duration::ZERO).await);
            // The room as it stands when the read ends is what is judged
            // and reported.
            assert_eq!(hang(&grace, &room, Some(moved)).await, (false, moved));
        }
    }

    #[tokio::test(start_paused = true)]
    async fn a_read_that_answers_while_the_room_moves_proves_nothing() {
        for moved in MOVED {
            let (grace, room) = (SlowReadGrace::default(), Room::new());
            let read = async {
                room.moves_to(moved);
                Ok(())
            };
            assert_eq!(
                grace
                    .read(AUTHORITY_READ_FLOOR, || room.standing(), read)
                    .await,
                (false, moved)
            );
            // The room goes back to where that answer began, and a slow read
            // there finds no proof to stand on.
            assert_eq!(hang(&grace, &room, Some(ROOM)).await, (false, ROOM));
        }
    }

    #[tokio::test(start_paused = true)]
    async fn the_grace_runs_from_the_start_of_the_read_that_answered() {
        let (grace, room) = (SlowReadGrace::default(), Room::new());
        // An answer that took 1.5 s, a second's pause, then a read that runs
        // out of time: it ends 4.5 s after the answered read began, past the
        // grace, though only 3 s after that answer came.
        assert!(answer(&grace, &room, Duration::from_millis(1500)).await);
        tokio::time::advance(Duration::from_secs(1)).await;
        assert!(!hang(&grace, &room, None).await.0);
        // The same with a quick answer ends 3 s after it began: excused.
        assert!(answer(&grace, &room, Duration::ZERO).await);
        tokio::time::advance(Duration::from_secs(1)).await;
        assert!(hang(&grace, &room, None).await.0);
    }

    #[tokio::test(start_paused = true)]
    async fn adaptive_deadlines_do_not_extend_the_lifetime_of_a_quorum_proof() {
        for (seconds, excused) in [(3, true), (4, false), (8, false)] {
            let (grace, room) = (SlowReadGrace::default(), Room::new());
            assert!(answer(&grace, &room, Duration::from_millis(100)).await);
            let deadline = Duration::from_secs(seconds);
            for expected in [excused, false] {
                let stalled = std::future::pending::<io::Result<()>>();
                let result = grace.read(deadline, || room.standing(), stalled).await;
                assert_eq!(result, (expected, ROOM), "deadline {seconds}s");
            }
        }
    }

    #[tokio::test(start_paused = true)]
    async fn a_read_uses_the_deadline_it_is_given() {
        let (grace, room) = (SlowReadGrace::default(), Room::new());
        // Two and a half seconds is past the floor but inside a three-second
        // budget: the read answers, proves quorum, and earns the next slow
        // read its grace. A fixed two-second timeout would report no quorum.
        let read = async {
            tokio::time::sleep(Duration::from_millis(2500)).await;
            Ok(())
        };
        assert!(
            grace
                .read(Duration::from_secs(3), || room.standing(), read)
                .await
                .0
        );
    }
}
