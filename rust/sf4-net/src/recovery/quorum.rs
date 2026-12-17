//! One slow quorum read does not take a healthy room's control away.
//!
//! `RecoverySession::state` proves quorum about once a second under the
//! read's deadline (`ReadDeadline`), and a read that misses reports room control
//! lost: the game shows "Room control is recovering", pauses room actions
//! and marks the match's verification lost at that frame. A read can run
//! out of time in a room that is fine. In a room of two the follower's read
//! is one Authority RPC to the leader over the coordination connection, and
//! the leader, its only voter, answers it without any RPC of its own; a loss
//! on that connection, or the leader's Raft core or state machine busy with
//! a stored entry, holds it past the limit, and the next read answers.
//!
//! So a read that ran out of time is excused once, and only right after a
//! read that answered: it ends within the grace (`slow_read_grace`: two of
//! the read's deadlines, at most `SLOW_READ_PROOF_MAX`) of the start of the
//! read that answered, and the room as it stands when it ends has a leader,
//! the term and the leader that answer proved, and the committed revision it
//! proved or a later one. A read that came back with an error is never
//! excused, nor is a second slow read in a row: either reports the quorum
//! lost, as every miss did before. An answer holds, and leaves a proof, only
//! if the room it ends in is the room it began in, so the term, leader and
//! `writable` reported always describe one moment that a read proved.
//! `state()` awaits nothing after the read is judged, so that moment is also
//! when the state is reported.
//!
//! What the read protects is unchanged. `writable` gates what this helper
//! offers the native side; every Raft write still runs its own linearizable
//! read (`Coordinator::propose`) and commits through Raft. An excused
//! `writable` stands on a quorum confirmed at most `SLOW_READ_PROOF_MAX`
//! (10 s) before it is reported, and OpenRaft voters refuse a vote for its
//! leader lease, `election_timeout_max` (12 s), after their leader last
//! reached them, so no other leader can have been elected meanwhile. The
//! proof is dated from the start of the read that answered, the earliest the
//! leader's confirming round can have reached the voters, except that the
//! leader serves a claim it finished within the last 500 ms to every read
//! (`authority_claim`'s coalescing), so the round behind an answer can be up to
//! a read and those 500 ms older. That still leaves it far inside the earliest
//! a rival can be elected: a voter that stops hearing from the leader waits
//! out the lease and then its own election timeout (at least 22 s) before it
//! stands. The grace follows the
//! read's deadline (`ReadDeadline`) because a read after an answer may run
//! its whole deadline: on the 2 s floor it is the 4 s it always was, and a
//! slow route's longer deadline earns a longer grace, never past the cap.
use std::{future::Future, io, sync::Mutex, time::Duration};

use tokio::time::Instant;

use crate::coordination::{ReadOutcome, Standing};

/// The oldest quorum proof an excused slow read may stand on: inside OpenRaft's
/// leader lease (`leader_lease` = `election_timeout_max`, 12 s, during which a
/// voter the leader reached refuses any vote), with 2 s to spare.
pub(super) const SLOW_READ_PROOF_MAX: Duration = Duration::from_secs(10);

/// How long after the start of a read that answered one slow read under
/// `deadline` may end and still be excused: the answered read and the slow
/// one can each take about a deadline (the deadline moves only with the
/// measured round trip), so two of them, at most `SLOW_READ_PROOF_MAX`.
pub(super) fn slow_read_grace(deadline: Duration) -> Duration {
    deadline.saturating_mul(2).min(SLOW_READ_PROOF_MAX)
}

/// The start of the last read that answered and the room it proved, until a
/// slow read uses it up. Shared by every clone of a session.
#[derive(Debug, Default)]
pub(super) struct SlowReadGrace {
    proof: Mutex<Option<(Instant, Standing)>>,
}

impl SlowReadGrace {
    /// Runs `read` under `deadline`: whether this helper holds a quorum proof
    /// when it ends, and the room as it stands then. `standing` reads the
    /// room; it is called as the read starts and as it ends.
    pub(super) async fn read(
        &self,
        deadline: Duration,
        standing: impl Fn() -> Standing,
        read: impl Future<Output = io::Result<()>>,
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
        let quorum = self.judge(outcome, before, after, started, Instant::now(), deadline);
        (quorum, after)
    }

    /// Whether a read under `deadline` that started at `started` in `before`
    /// and ended `outcome` at `now` in `after` leaves a quorum proof.
    fn judge(
        &self,
        outcome: ReadOutcome,
        before: Standing,
        after: Standing,
        started: Instant,
        now: Instant,
        deadline: Duration,
    ) -> bool {
        let mut proof = self.proof.lock().unwrap_or_else(|e| e.into_inner());
        match outcome {
            ReadOutcome::Answered => {
                // An answer whose room moved under it proves nothing, and
                // leaves nothing for a slow read to stand on.
                let held = proves(before, after);
                *proof = held.then_some((started, before));
                held
            }
            ReadOutcome::Failed => {
                *proof = None;
                false
            }
            ReadOutcome::TimedOut => proof.take().is_some_and(|(answered, proven)| {
                now.saturating_duration_since(answered) <= slow_read_grace(deadline)
                    && proves(proven, after)
            }),
        }
    }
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
    use super::super::{AUTHORITY_READ_CAP, AUTHORITY_READ_FLOOR};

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
        assert!(grace.judge(ReadOutcome::Answered, ROOM, ROOM, at, at, AUTHORITY_READ_FLOOR));
        grace
    }

    #[test]
    fn a_slow_read_right_after_an_answer_keeps_the_quorum() {
        let start = Instant::now();
        let grace = answered_at(start);
        let slow = start + Duration::from_secs(3);
        assert!(grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, slow, AUTHORITY_READ_FLOOR));
    }

    #[test]
    fn a_second_slow_read_in_a_row_loses_the_quorum() {
        let start = Instant::now();
        let grace = answered_at(start);
        let slow = start + Duration::from_secs(3);
        assert!(grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, slow, AUTHORITY_READ_FLOOR));
        assert!(!grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, slow, AUTHORITY_READ_FLOOR));
        // An answer earns the next slow read its grace again.
        let again = slow + Duration::from_secs(1);
        assert!(grace.judge(ReadOutcome::Answered, ROOM, ROOM, again, again, AUTHORITY_READ_FLOOR));
        let later = again + Duration::from_secs(2);
        assert!(grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, again, later, AUTHORITY_READ_FLOOR));
    }

    #[test]
    fn a_read_that_failed_is_never_excused() {
        let start = Instant::now();
        let grace = answered_at(start);
        let soon = start + Duration::from_secs(1);
        assert!(!grace.judge(ReadOutcome::Failed, ROOM, ROOM, start, soon, AUTHORITY_READ_FLOOR));
        // Nor is a slow read after it: the failure ended the last proof.
        let later = start + Duration::from_secs(2);
        assert!(!grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, later, AUTHORITY_READ_FLOOR));
    }

    #[test]
    fn a_slow_read_without_a_recent_answer_loses_the_quorum() {
        let start = Instant::now();
        let none = SlowReadGrace::default();
        assert!(!none.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, start, AUTHORITY_READ_FLOOR));
        let grace = answered_at(start);
        let late = start + slow_read_grace(AUTHORITY_READ_FLOOR) + Duration::from_millis(1);
        assert!(!grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, late, AUTHORITY_READ_FLOOR));
    }

    #[test]
    fn a_slow_read_keeps_the_quorum_only_in_the_room_proven() {
        let start = Instant::now();
        let slow = start + Duration::from_secs(3);
        for after in MOVED {
            let grace = answered_at(start);
            assert!(
                !grace.judge(ReadOutcome::TimedOut, ROOM, after, start, slow, AUTHORITY_READ_FLOOR),
                "{after:?}"
            );
        }
        // Commits applied since the answer came from the same leader.
        let grace = answered_at(start);
        let later = Standing {
            revision: 60,
            ..ROOM
        };
        assert!(grace.judge(ReadOutcome::TimedOut, ROOM, later, start, slow, AUTHORITY_READ_FLOOR));
    }

    #[test]
    fn an_answer_holds_only_in_the_room_it_began_in() {
        let start = Instant::now();
        let slow = start + Duration::from_secs(3);
        for after in MOVED {
            let grace = SlowReadGrace::default();
            assert!(
                !grace.judge(ReadOutcome::Answered, ROOM, after, start, start, AUTHORITY_READ_FLOOR),
                "{after:?}"
            );
            // Nor does it leave a proof of the room it began in: a slow read
            // ending back there is not excused.
            assert!(
                !grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, slow, AUTHORITY_READ_FLOOR),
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
        grace.read(AUTHORITY_READ_FLOOR, || room.standing(), read).await.0
    }

    /// A read that never answers, the room moving to `next` meanwhile.
    async fn hang(grace: &SlowReadGrace, room: &Room, next: Option<Standing>) -> (bool, Standing) {
        let read = async {
            if let Some(standing) = next {
                room.moves_to(standing);
            }
            std::future::pending::<io::Result<()>>().await
        };
        grace.read(AUTHORITY_READ_FLOOR, || room.standing(), read).await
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
                grace.read(AUTHORITY_READ_FLOOR, || room.standing(), read).await,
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

    #[test]
    fn the_grace_is_two_deadlines_and_never_past_the_cap() {
        assert_eq!(slow_read_grace(AUTHORITY_READ_FLOOR), Duration::from_secs(4));
        assert_eq!(slow_read_grace(Duration::from_secs(3)), Duration::from_secs(6));
        assert_eq!(slow_read_grace(Duration::from_secs(4)), Duration::from_secs(8));
        assert_eq!(slow_read_grace(Duration::from_secs(5)), SLOW_READ_PROOF_MAX);
        assert_eq!(slow_read_grace(AUTHORITY_READ_CAP), SLOW_READ_PROOF_MAX);
    }

    #[tokio::test(start_paused = true)]
    async fn a_slow_route_s_deadline_earns_its_slow_read_the_grace() {
        // A 480 ms route: a 3.5 s deadline. An answer that took 1.5 s, a
        // second's pause, then a read that runs its whole deadline: it ends
        // 6 s after the answered read began, inside two deadlines (7 s).
        let deadline = Duration::from_millis(3500);
        let (grace, room) = (SlowReadGrace::default(), Room::new());
        let read = async {
            tokio::time::sleep(Duration::from_millis(1500)).await;
            Ok(())
        };
        assert!(grace.read(deadline, || room.standing(), read).await.0);
        tokio::time::advance(Duration::from_secs(1)).await;
        let hung = std::future::pending::<io::Result<()>>();
        assert_eq!(grace.read(deadline, || room.standing(), hung).await, (true, ROOM));
    }

    #[tokio::test(start_paused = true)]
    async fn at_the_capped_deadline_a_quick_answer_still_earns_the_grace() {
        // An 8 s deadline (a route of 1.2 s or more). An answer that took 1 s,
        // a second's pause, then a read that runs all 8 s: it ends 10 s after
        // the answered read began, on the cap.
        let (grace, room) = (SlowReadGrace::default(), Room::new());
        let read = async {
            tokio::time::sleep(Duration::from_secs(1)).await;
            Ok(())
        };
        assert!(grace.read(AUTHORITY_READ_CAP, || room.standing(), read).await.0);
        tokio::time::advance(Duration::from_secs(1)).await;
        let hung = std::future::pending::<io::Result<()>>();
        assert_eq!(grace.read(AUTHORITY_READ_CAP, || room.standing(), hung).await, (true, ROOM));
        // A slower answer leaves a proof the slow read would outlive: not excused.
        let read = async {
            tokio::time::sleep(Duration::from_millis(1500)).await;
            Ok(())
        };
        assert!(grace.read(AUTHORITY_READ_CAP, || room.standing(), read).await.0);
        tokio::time::advance(Duration::from_secs(1)).await;
        let hung = std::future::pending::<io::Result<()>>();
        assert_eq!(grace.read(AUTHORITY_READ_CAP, || room.standing(), hung).await, (false, ROOM));
    }

    #[test]
    fn no_slow_read_stands_on_a_proof_older_than_the_cap() {
        let start = Instant::now();
        let grace = SlowReadGrace::default();
        let answered = grace.judge(ReadOutcome::Answered, ROOM, ROOM, start, start, AUTHORITY_READ_CAP);
        assert!(answered);
        let late = start + SLOW_READ_PROOF_MAX + Duration::from_millis(1);
        assert!(!grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, late, AUTHORITY_READ_CAP));
        let answered = grace.judge(ReadOutcome::Answered, ROOM, ROOM, start, start, AUTHORITY_READ_CAP);
        assert!(answered);
        let inside = start + SLOW_READ_PROOF_MAX;
        assert!(grace.judge(ReadOutcome::TimedOut, ROOM, ROOM, start, inside, AUTHORITY_READ_CAP));
    }
}
