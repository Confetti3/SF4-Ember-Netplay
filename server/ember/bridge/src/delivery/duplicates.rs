//! The archive's games kept before it knew them by `Replay::game`
//! (`archive::duplicates`): each copy is read back from the bucket to learn
//! which game it is, and each copy folding left over is deleted from the
//! bucket, then its row. A copy whose upload is still leased
//! (`next_attempt_at` ahead) is not deleted before that attempt is over, so
//! its file cannot land after the delete. The leases are kept in the columns
//! the upload queue leased the row by, which it no longer uses for it;
//! `attempts` goes on counting from the upload's, so a lease still fences
//! the one before it.
use std::sync::Arc;

use rusqlite::{ToSql, Transaction, params};

use super::{
    BATCH, Leased, Outcome, Queue, Record, Table,
    archive::{GAMES, key, read_back, retry, settled},
};
use crate::{AppState, archive::duplicates::identified, error::Result, s3::Bucket};

/// A copy waiting for the bucket, by its digest.
pub enum Copy {
    /// Stored, and not yet known by `game`.
    Unread(String),
    /// Folded into another copy of its game, its file still in the bucket.
    Duplicate(String),
}

impl Copy {
    fn digest(&self) -> &str {
        match self {
            Self::Unread(digest) | Self::Duplicate(digest) => digest,
        }
    }

    /// The state its row was leased in, which a later attempt's record
    /// needs it still to be in: a set's copy may have taken a duplicate's
    /// row back since.
    fn state(&self) -> &'static str {
        match self {
            Self::Unread(_) => "stored",
            Self::Duplicate(_) => "duplicate",
        }
    }
}

pub struct Duplicates(pub Arc<Bucket>);

impl Duplicates {
    /// Reads the unread copy `digest` back and records which game it is.
    async fn read(
        &self,
        state: &AppState,
        secret: &str,
        digest: &str,
    ) -> std::result::Result<(), String> {
        let replay = read_back(state, &self.0, secret, digest)
            .await?
            .ok_or_else(|| format!("{}: not the replay it was stored as", key(digest)))?;
        let (digest, game) = (digest.to_owned(), replay.game_hex());
        state
            .db
            .write(move |tx| identified(tx, &digest, &game))
            .await
            .map_err(|error| format!("{error:?}"))
    }
}

/// The copies due, read off migration 054's index of them alone. Left to
/// itself the planner takes `state = ?` on another index as selective,
/// though nearly every game is `stored`, and walks the whole archive on
/// every pass of the queue, holding the database the while.
const DUE: &str = "SELECT digest, attempts, state = 'duplicate' FROM archive_games INDEXED BY archive_games_unsettled
     WHERE ((game IS NULL AND state = 'stored') OR state = 'duplicate') AND next_attempt_at <= ?1
     ORDER BY next_attempt_at LIMIT ?2";

impl Queue for Duplicates {
    type Item = Copy;

    const TABLE: Table = GAMES;

    fn due(&self, tx: &Transaction<'_>, now: u64) -> Result<Vec<Leased<Copy>>> {
        Ok(tx
            .prepare(DUE)?
            .query_map(params![now, BATCH], |row| {
                let digest = row.get(0)?;
                Ok(Leased {
                    item: if row.get(2)? {
                        Copy::Duplicate(digest)
                    } else {
                        Copy::Unread(digest)
                    },
                    attempt: row.get::<_, u32>(1)? + 1,
                    // The first attempt was the upload's: these never give up.
                    first_attempt_at: None,
                })
            })?
            .collect::<rusqlite::Result<Vec<_>>>()?)
    }

    fn key(copy: &Copy) -> Vec<&dyn ToSql> {
        match copy {
            Copy::Unread(digest) | Copy::Duplicate(digest) => vec![digest],
        }
    }

    /// An unread copy is known only by the whole replay its digest names
    /// (`read`); anything else the bucket gives back is tried again. A
    /// duplicate's file is deleted.
    async fn attempt(&self, state: &AppState, copy: &Copy) -> Outcome {
        let Some(secret) = &state.integrations.archive_secret_key else {
            return retry("no archive secret key".into());
        };
        let done = match copy {
            Copy::Unread(digest) => self.read(state, secret, digest).await,
            Copy::Duplicate(digest) => self.0.delete(secret, &key(digest), state.now()).await,
        };
        match done {
            Ok(()) => Outcome::Delivered,
            Err(error) => retry(error),
        }
    }

    /// A deleted duplicate's row goes; any other attempt ends its lease, due
    /// again when the attempt says (at once after a read).
    fn record(&self, tx: &Transaction<'_>, leased: &Leased<Copy>, record: &Record) -> Result<()> {
        let (settled, next, error) = settled(record);
        let digest = leased.item.digest();
        if settled && matches!(leased.item, Copy::Duplicate(_)) {
            tx.execute(
                "DELETE FROM archive_games WHERE digest = ?1 AND state = 'duplicate' AND attempts = ?2",
                params![digest, leased.attempt],
            )?;
            return Ok(());
        }
        if let Some(error) = error {
            eprintln!("archive: {digest} not settled yet: {error}");
        }
        tx.execute(
            "UPDATE archive_games SET next_attempt_at = ?1, last_error = ?2
             WHERE digest = ?3 AND attempts = ?4 AND state = ?5",
            params![next, error, digest, leased.attempt, leased.item.state()],
        )?;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::Db;

    /// One search of the queue's own index, in its order: never a walk of
    /// every stored game, never a sort.
    #[tokio::test]
    async fn the_queue_reads_only_the_copies_it_owes() {
        let db = Db::open(std::path::Path::new(":memory:")).unwrap();
        let plan = db
            .read(|tx| Ok(crate::db::query_plan(tx, DUE)?))
            .await
            .unwrap();
        assert_eq!(
            plan,
            ["SEARCH archive_games USING INDEX archive_games_unsettled (next_attempt_at<?)"],
            "{plan:?}"
        );
    }
}
