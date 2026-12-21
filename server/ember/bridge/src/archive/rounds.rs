//! Each archived game's final round score (`Replay::rounds`, migration 067),
//! which the listing shows so the page can say who won. `admit` keeps a new
//! game's with it. The games kept before migration 067 have none yet:
//! `delivery::rounds` reads each back from the bucket and records what its
//! replay says (`read`), a few games a pass, newest first, until no stored
//! game is left `unread`.
//!
//! A game is read once: one whose replay says nothing of its rounds, or that
//! the bucket no longer holds, is read as having none. One the bucket does
//! not answer for stays unread and is tried again on the backfill's next
//! sweep. Migration 080 shares the same sweep for SFxT tag partners. Reading
//! those back never replaces a score already settled by `claim`.
//!
//! The winner of a deciding round is in the slot record, which neither the
//! replay's CRC nor its `game` covers, so one copy of a game can name the
//! other winner than another. Every copy's word on a game's rounds is a
//! `claim`: the first is the game's rounds, and a later one that differs
//! leaves it none, because the archive cannot tell which is true. That holds
//! for a game not read yet too: the claim of a copy that arrives first is
//! kept, unread, for the stored copy's own claim to meet.
use ember_protocol::game::Game;
use rusqlite::{OptionalExtension, Transaction, params};

use crate::error::Result;

/// A stored game missing replay metadata, by its place in the
/// backfill's order: newest first, then by digest.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Unread {
    pub saved_at: i64,
    pub digest: String,
    pub product: Game,
}

/// The stored games still missing metadata, after `below` in the
/// backfill's order (from the newest when none), at most `limit` of them.
/// Read off migration 067's index of them alone, never the index of every
/// stored game by time, which would walk past the games read already.
pub fn unread(tx: &Transaction<'_>, below: Option<&Unread>, limit: i64) -> Result<Vec<Unread>> {
    let (saved_at, digest) = below
        .map(|game| (game.saved_at, game.digest.as_str()))
        .unzip();
    Ok(tx
        .prepare(
            "SELECT saved_at, digest, product FROM archive_games INDEXED BY archive_games_rounds_unread
             WHERE state = 'stored' AND (rounds_read_at IS NULL OR (product = 'sfxt' AND partners_read_at IS NULL))
               AND (?1 IS NULL OR (saved_at, digest) < (?1, ?2))
             ORDER BY saved_at DESC, digest DESC LIMIT ?3",
        )?
        .query_map(params![saved_at, digest, limit], |row| {
            Ok(Unread {
                saved_at: row.get(0)?,
                digest: row.get(1)?,
                product: super::stored_product(row, 2)?,
            })
        })?
        .collect::<rusqlite::Result<Vec<_>>>()?)
}

/// Record both pieces of metadata from a single verified bucket read. A missing
/// object ends the sweep for this game; transient errors never reach this step.
pub fn record_stored(
    tx: &Transaction<'_>,
    digest: &str,
    facts: Option<&super::Facts>,
    now: u64,
) -> Result<()> {
    let [a, b] = facts.map_or([None; 2], |game| game.partners);
    tx.execute(
        "UPDATE archive_games SET partner_a = ?2, partner_b = ?3, partners_read_at = ?4
         WHERE digest = ?1 AND product = 'sfxt' AND partners_read_at IS NULL",
        params![digest, a, b, now],
    )?;
    claim(
        tx,
        digest,
        facts.and_then(|game| game.rounds),
        Claimant::Stored,
        now,
    )
}

/// Whose word a `claim` is.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Claimant {
    /// A copy of the game that reached the bridge (`archive::admit`, or
    /// folded into the kept copy by `duplicates::fold`).
    Copy,
    /// The stored copy itself, read back from the bucket by the backfill
    /// (`delivery::rounds`), which reads the game.
    Stored,
}

/// A claim of `claimant`, at `now`, that game `digest` has `rounds` (none
/// when the copy says nothing of them, or could not be read).
///
/// * The first claim is the game's rounds. One from a copy on a game not
///   read yet is held for the stored copy's, and the game stays unread; one
///   from the stored copy reads the game.
/// * A later claim that differs leaves the game none, read all the same, so
///   no later claim gives it back either copy's.
/// * A claim that says nothing contradicts nothing, and a game read as having
///   none keeps none. The stored copy's claim on a game read already is the
///   same copy again, and changes nothing.
pub fn claim(
    tx: &Transaction<'_>,
    digest: &str,
    rounds: Option<[u8; 2]>,
    claimant: Claimant,
    now: u64,
) -> Result<()> {
    let Some((held, read_at)): Option<(Option<[u8; 2]>, Option<u64>)> = tx
        .query_row(
            "SELECT rounds_a, rounds_b, rounds_read_at FROM archive_games WHERE digest = ?1",
            [digest],
            |row| Ok((from_columns(row.get(0)?, row.get(1)?), row.get(2)?)),
        )
        .optional()?
    else {
        return Ok(());
    };
    if claimant == Claimant::Stored && read_at.is_some() {
        return Ok(());
    }
    let (rounds, read_at): (Option<[u8; 2]>, Option<u64>) = match (read_at, held, rounds) {
        (read_at, Some(held), Some(said)) if held != said => (None, read_at.or(Some(now))),
        (None, held, said) => (held.or(said), (claimant == Claimant::Stored).then_some(now)),
        (read_at, held, _) => (held, read_at),
    };
    let [a, b] = columns(rounds);
    tx.execute(
        "UPDATE archive_games SET rounds_a = ?2, rounds_b = ?3, rounds_read_at = ?4 WHERE digest = ?1",
        params![digest, a, b, read_at],
    )?;
    Ok(())
}

/// `rounds` as the game's row keeps them: `rounds_a` and `rounds_b`, both
/// or neither.
pub fn columns(rounds: Option<[u8; 2]>) -> [Option<u8>; 2] {
    rounds.map_or([None; 2], |rounds| rounds.map(Some))
}

/// The rounds a game's row keeps in `rounds_a` and `rounds_b`.
pub fn from_columns(a: Option<u8>, b: Option<u8>) -> Option<[u8; 2]> {
    a.zip(b).map(|(a, b)| [a, b])
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Inserts a game as a bridge before migration 067 kept it: no rounds
    /// read, in `state`.
    fn kept_before(tx: &Transaction<'_>, digest: &str, saved_at: i64, state: &str) {
        tx.execute(
            "INSERT INTO archive_games (digest, crc, saved_at, size, fighter_a, fighter_b, sent_by, priority,
                state, next_attempt_at, received_at)
             VALUES (?1, '00000000', ?2, 100, 1, 2, 'emb_player1', 1, ?3, 0, 0)",
            params![digest, saved_at, state],
        )
        .unwrap();
    }

    fn digests(games: Vec<Unread>) -> Vec<String> {
        games.into_iter().map(|game| game.digest).collect()
    }

    type Row = (Option<u8>, Option<u8>, Option<u64>);

    fn row(tx: &Transaction<'_>, digest: &str) -> Row {
        tx.query_row(
            "SELECT rounds_a, rounds_b, rounds_read_at FROM archive_games WHERE digest = ?1",
            [digest],
            |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?)),
        )
        .unwrap()
    }

    /// Only stored games are read back, newest first (then by digest), a
    /// bounded number at a time from where the last left off, and each once.
    #[tokio::test]
    async fn the_backfill_reads_each_stored_game_once_newest_first() {
        let db = crate::Db::open(std::path::Path::new(":memory:")).unwrap();
        db.write(|tx| {
            for (digest, saved_at, state) in [
                ("old", 10, "stored"),
                ("new", 30, "stored"),
                ("middle", 20, "stored"),
                ("middle2", 20, "stored"),
                ("waiting", 40, "pending"),
                ("folded", 50, "duplicate"),
            ] {
                kept_before(tx, digest, saved_at, state);
            }
            let first = unread(tx, None, 2)?;
            assert_eq!(digests(first.clone()), ["new", "middle2"]);
            // Going on below the last game taken, read or not.
            assert_eq!(digests(unread(tx, first.last(), 2)?), ["middle", "old"]);
            claim(tx, "new", Some([2, 1]), Claimant::Stored, 100)?;
            claim(tx, "middle", None, Claimant::Stored, 100)?;
            assert_eq!(digests(unread(tx, None, 5)?), ["middle2", "old"]);
            // A game read already keeps what it was read as.
            claim(tx, "new", Some([0, 2]), Claimant::Stored, 200)?;
            assert_eq!(row(tx, "new"), (Some(2), Some(1), Some(100)));
            claim(tx, "old", None, Claimant::Stored, 100)?;
            claim(tx, "middle2", None, Claimant::Stored, 100)?;
            assert!(unread(tx, None, 2)?.is_empty());
            // Once stored, a game a bridge before 067 took is read too.
            tx.execute(
                "UPDATE archive_games SET state = 'stored' WHERE digest = 'waiting'",
                [],
            )?;
            assert_eq!(digests(unread(tx, None, 2)?), ["waiting"]);
            Ok(())
        })
        .await
        .unwrap();
    }

    /// A copy that agrees, or says nothing, leaves a game's rounds; one that
    /// disagrees leaves it none, still read, and later copies give none back.
    #[tokio::test]
    async fn copies_that_disagree_leave_a_game_no_rounds() {
        let db = crate::Db::open(std::path::Path::new(":memory:")).unwrap();
        db.write(|tx| {
            kept_before(tx, "game", 10, "stored");
            claim(tx, "game", Some([2, 1]), Claimant::Stored, 100)?;
            claim(tx, "game", Some([2, 1]), Claimant::Copy, 150)?;
            claim(tx, "game", None, Claimant::Copy, 150)?;
            assert_eq!(row(tx, "game"), (Some(2), Some(1), Some(100)));
            claim(tx, "game", Some([1, 2]), Claimant::Copy, 150)?;
            assert_eq!(row(tx, "game"), (None, None, Some(100)));
            claim(tx, "game", Some([2, 1]), Claimant::Copy, 150)?;
            claim(tx, "game", Some([2, 1]), Claimant::Stored, 200)?;
            assert_eq!(row(tx, "game"), (None, None, Some(100)));
            Ok(())
        })
        .await
        .unwrap();
    }

    /// A copy that came before the stored copy was read is held unread; the
    /// stored copy's claim then reads the game, or disputes the copy's.
    #[tokio::test]
    async fn a_copys_claim_on_an_unread_game_waits_for_the_stored_copys() {
        let db = crate::Db::open(std::path::Path::new(":memory:")).unwrap();
        db.write(|tx| {
            for digest in ["agrees", "differs", "twice", "silent"] {
                kept_before(tx, digest, 10, "stored");
            }
            claim(tx, "agrees", Some([2, 1]), Claimant::Copy, 100)?;
            claim(tx, "differs", Some([2, 1]), Claimant::Copy, 100)?;
            claim(tx, "silent", None, Claimant::Copy, 100)?;
            assert_eq!(row(tx, "agrees"), (Some(2), Some(1), None));
            assert_eq!(row(tx, "silent"), (None, None, None));
            // Two copies that differ settle it before the stored copy speaks.
            claim(tx, "twice", Some([2, 1]), Claimant::Copy, 100)?;
            claim(tx, "twice", Some([1, 2]), Claimant::Copy, 110)?;
            assert_eq!(row(tx, "twice"), (None, None, Some(110)));
            claim(tx, "agrees", Some([2, 1]), Claimant::Stored, 200)?;
            claim(tx, "differs", Some([1, 2]), Claimant::Stored, 200)?;
            claim(tx, "silent", Some([0, 2]), Claimant::Stored, 200)?;
            claim(tx, "twice", Some([2, 1]), Claimant::Stored, 200)?;
            assert_eq!(row(tx, "agrees"), (Some(2), Some(1), Some(200)));
            assert_eq!(row(tx, "differs"), (None, None, Some(200)));
            assert_eq!(row(tx, "silent"), (Some(0), Some(2), Some(200)));
            assert_eq!(row(tx, "twice"), (None, None, Some(110)));
            assert!(unread(tx, None, 10)?.is_empty());
            Ok(())
        })
        .await
        .unwrap();
    }
}
