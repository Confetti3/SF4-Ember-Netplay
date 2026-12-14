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

use ember_protocol::game::Game;
use rusqlite::{ToSql, Transaction, params};

use super::{
    BATCH, Leased, Outcome, Queue, Record, Table,
    archive::{GAMES, key, read_back, retry, settled},
};
use crate::{AppState, archive::duplicates::identified, error::Result, s3::Bucket};

/// A copy waiting for the bucket, by its digest and product.
pub enum Copy {
    /// Stored, and not yet known by `game`.
    Unread { digest: String, product: Game },
    /// Folded into another copy of its game, its file still in the bucket.
    Duplicate { digest: String, product: Game },
}

impl Copy {
    fn digest(&self) -> &str {
        match self {
            Self::Unread { digest, .. } | Self::Duplicate { digest, .. } => digest,
        }
    }

    fn product(&self) -> Game {
        match self {
            Self::Unread { product, .. } | Self::Duplicate { product, .. } => *product,
        }
    }

    /// The state its row was leased in, which a later attempt's record
    /// needs it still to be in: a set's copy may have taken a duplicate's
    /// row back since.
    fn state(&self) -> &'static str {
        match self {
            Self::Unread { .. } => "stored",
            Self::Duplicate { .. } => "duplicate",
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
        product: Game,
    ) -> std::result::Result<(), String> {
        let replay = read_back(state, &self.0, secret, digest, product)
            .await?
            .ok_or_else(|| format!("{}: not the replay it was stored as", key(digest, product)))?;
        let (digest, game) = (digest.to_owned(), replay.game);
        state
            .db
            .write(move |tx| identified(tx, &digest, &game))
            .await
            .map_err(|error| format!("{error:?}"))
    }
}

impl Queue for Duplicates {
    type Item = Copy;

    const TABLE: Table = GAMES;

    fn due(&self, tx: &Transaction<'_>, now: u64) -> Result<Vec<Leased<Copy>>> {
        Ok(tx
            .prepare(
                "SELECT digest, attempts, state = 'duplicate', product FROM archive_games
                 WHERE ((game IS NULL AND state = 'stored') OR state = 'duplicate') AND next_attempt_at <= ?1
                 ORDER BY next_attempt_at LIMIT ?2",
            )?
            .query_map(params![now, BATCH], |row| {
                let digest = row.get(0)?;
                let product = crate::archive::stored_product(row, 3)?;
                Ok(Leased {
                    item: if row.get(2)? {
                        Copy::Duplicate { digest, product }
                    } else {
                        Copy::Unread { digest, product }
                    },
                    attempt: row.get::<_, u32>(1)? + 1,
                    // The first attempt was the upload's: these never give up.
                    first_attempt_at: None,
                })
            })?
            .collect::<rusqlite::Result<Vec<_>>>()?)
    }

    fn key(copy: &Copy) -> Vec<&dyn ToSql> {
        vec![match copy {
            Copy::Unread { digest, .. } | Copy::Duplicate { digest, .. } => digest,
        }]
    }

    /// An unread copy is known only by the whole replay its digest names
    /// (`read`); anything else the bucket gives back is tried again. A
    /// duplicate's file is deleted.
    async fn attempt(&self, state: &AppState, copy: &Copy) -> Outcome {
        let Some(secret) = &state.integrations.archive_secret_key else {
            return retry("no archive secret key".into());
        };
        let done = match copy {
            Copy::Unread { digest, .. } => self.read(state, secret, digest, copy.product()).await,
            Copy::Duplicate { digest, .. } => {
                self.0
                    .delete(secret, &key(digest, copy.product()), state.now())
                    .await
            }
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
        if settled && matches!(leased.item, Copy::Duplicate { .. }) {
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
