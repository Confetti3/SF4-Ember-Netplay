//! The schema: the SQL files under `migrations/`, applied in order, each once,
//! and recorded in `schema_migrations` by number, file name and a SHA-256 of
//! the file. A file that shipped keeps its name and its contents; a change is
//! a new file at the end.
//!
//! The bridge refuses to start on a database whose record of a migration
//! names another file or another checksum than its own, or that recorded a
//! number below its newest that it does not have. Either means the database
//! ran a migration from another line, and applying this bridge's on top of it
//! would skip one or break on one. A number above its newest is a newer
//! bridge's, which a bridge rolled back to leaves alone.
//!
//! Bridges before this recorded only the number. Their records, up to 059,
//! take this bridge's file for that number, once, when it first opens the
//! database: 057 to 059 are the shared library's files, which its bridge ran
//! on production and staging and this bridge carries unchanged. An unnamed
//! record above 059 is refused, not adopted. A record of 055 to 059 is taken
//! only when the schema shows its migration ran (`schema_shows`).
//!
//! Four numbers have meant other files than they mean now: 055, 067, and the
//! shared library's own 067 and 068. A record of the file that was
//! renumbered moves to its new number (`settle_unnamed_055`,
//! `settle_renumbered`), so the file that kept the number still runs. The
//! move is one way: a bridge rolled back to before it refuses the settled
//! database, so a rollback is the database backup taken before the deploy.
//!
//! On this line every read of a table that carries `game` is scoped by game,
//! so a database may hold rows of every game in `rooms::GAMES` (SFV Ember's
//! own bridge holds SFV's; docs/design/SFV_BRIDGE.md). SF4 Ember's own line
//! refuses such a database instead (its `refuse_other_games`).
use rusqlite::{Connection, Transaction, TransactionBehavior, params};
use sha2::{Digest, Sha256};

use super::OpenError;
use crate::util::hex;

/// One file under `migrations/`; its name starts with its number.
#[derive(Clone, Copy)]
pub(super) struct Migration {
    pub version: i64,
    pub name: &'static str,
    pub sql: &'static str,
}

impl Migration {
    /// SHA-256 of the file without its carriage returns, so a Windows
    /// checkout and a Linux one record the same file alike.
    pub fn checksum(&self) -> String {
        let mut hash = Sha256::new();
        for part in self.sql.split('\r') {
            hash.update(part.as_bytes());
        }
        hex(&hash.finalize())
    }
}

/// The number a migration's file name starts with: three digits, then `_`.
/// A name without them fails the build.
const fn version_of(name: &str) -> i64 {
    let bytes = name.as_bytes();
    assert!(
        bytes.len() > 4 && bytes[3] == b'_',
        "a migration's name is its three-digit number, `_`, then what it does"
    );
    let mut version = 0;
    let mut at = 0;
    while at < 3 {
        assert!(
            bytes[at].is_ascii_digit(),
            "a migration's name starts with its number"
        );
        version = version * 10 + (bytes[at] - b'0') as i64;
        at += 1;
    }
    version
}

macro_rules! migrations {
    ($($name:literal),* $(,)?) => {
        &[$(Migration {
            version: version_of($name),
            name: $name,
            sql: include_str!(concat!("../../migrations/", $name)),
        }),*]
    };
}

pub(super) const MIGRATIONS: &[Migration] = migrations![
    "001_identity.sql",
    "002_matches.sql",
    "003_lobbies.sql",
    "004_records.sql",
    "005_tournaments.sql",
    "006_play.sql",
    "007_handoffs.sql",
    "008_discord.sql",
    "009_blumint.sql",
    "010_discord_consent.sql",
    "011_discord_moves.sql",
    "012_rooms.sql",
    "013_connection_settings.sql",
    "014_room_details.sql",
    "015_match_expiry.sql",
    "016_discord_confirm_owner.sql",
    "017_creator_region.sql",
    "018_room_own_delay.sql",
    "019_blumint_progress.sql",
    "020_match_starting_wins.sql",
    "021_blumint_status.sql",
    "022_match_claim_refusals.sql",
    "023_claim_liveness.sql",
    "024_blumint_keys.sql",
    "025_claim_ready.sql",
    "026_blumint_refused_keys_dropped.sql",
    "027_sign_in_sites.sql",
    "028_match_watch.sql",
    "029_skill_ratings.sql",
    "030_ranking_choices.sql",
    "031_delivery_order.sql",
    "032_organizer_grants.sql",
    "033_organizer_events.sql",
    "034_tournament_drafts.sql",
    "035_desk_sessions.sql",
    "036_desk_sets.sql",
    "037_match_replays.sql",
    "038_desk_marks.sql",
    "039_desk_calls.sql",
    "040_event_sign_ups.sql",
    "041_desk_session_seen.sql",
    "042_desk_handoffs.sql",
    "043_desk_devices.sql",
    "044_desk_device_checks.sql",
    "045_organizer_events_created.sql",
    "046_desk_dms.sql",
    "047_site_request_shares.sql",
    "048_organizer_invites.sql",
    "049_archive_games.sql",
    "050_archive_identity.sql",
    "051_archive_late_names.sql",
    "052_room_type.sql",
    "053_room_creator_in.sql",
    "054_archive_games_once.sql",
    "055_archive_listing.sql",
    "056_room_wired_only.sql",
    // The shared library's files, as it deployed them (LAST_UNNAMED_VERSION).
    "057_room_game.sql",
    "058_ranking_games.sql",
    "059_match_games.sql",
    "060_fighter_levels.sql",
    "061_friends.sql",
    "062_account_points.sql",
    "063_award_counters.sql",
    "064_player_cards.sql",
    "065_points_class_bonus.sql",
    "066_areas.sql",
    "067_archive_rounds.sql",
    "068_room_quick_join.sql",
    "069_moderation.sql",
    "070_moderation_people.sql",
    "071_steam_accounts.sql",
    // The shared library's own, after SF4 Ember's: every game's fighters
    // (SFV's 45th), and the friend code a card shows where friends are kept
    // on another bridge. They ran as 067 and 068 on SFV Ember's bridge, until
    // SF4 Ember took those numbers (`RENUMBERED`).
    "072_fighter_rosters.sql",
    "073_card_friend_codes.sql",
    // Numbered past SF4 Ember's own 074 (074_claimed_seats.sql), which this
    // line does not carry yet, so the two lines never give one number two files.
    "075_private_game_reports.sql",
    // Also past SF4 Ember's 074, and free on every line.
    "076_room_pairs.sql",
    "077_archive_product.sql",
    "078_steam_room_keys.sql",
    "079_private_partners.sql",
    "080_archive_partners.sql",
];

/// Checks what the database recorded against `migrations`, then applies each
/// one it has not, in order, each in its own transaction.
pub(super) fn migrate(
    connection: &mut Connection,
    migrations: &[Migration],
) -> Result<(), OpenError> {
    let transaction = connection.transaction_with_behavior(TransactionBehavior::Immediate)?;
    record_table(&transaction)?;
    settle_unnamed_055(&transaction)?;
    settle_renumbered(&transaction, migrations)?;
    check_records(&transaction, migrations)?;
    transaction.commit()?;
    for migration in migrations {
        let transaction = connection.transaction_with_behavior(TransactionBehavior::Immediate)?;
        if !recorded(&transaction, migration.version)? {
            transaction.execute_batch(migration.sql).map_err(|error| {
                OpenError::Migration(format!("migration {} failed: {error}", migration.name))
            })?;
            transaction.execute(
                "INSERT INTO schema_migrations (version, applied_at, name, checksum)
                 VALUES (?1, strftime('%s','now'), ?2, ?3)",
                params![migration.version, migration.name, migration.checksum()],
            )?;
        }
        transaction.commit()?;
    }
    Ok(())
}

/// The record, with a file's name and checksum, which are NULL on what a
/// bridge from before them recorded (also after a rollback to one).
fn record_table(tx: &Transaction<'_>) -> rusqlite::Result<()> {
    tx.execute_batch(
        "CREATE TABLE IF NOT EXISTS schema_migrations (version INTEGER PRIMARY KEY, applied_at INTEGER NOT NULL)",
    )?;
    if !has_column(tx, "schema_migrations", "name")? {
        tx.execute_batch(
            "ALTER TABLE schema_migrations ADD COLUMN name TEXT;
             ALTER TABLE schema_migrations ADD COLUMN checksum TEXT;",
        )?;
    }
    Ok(())
}

/// Number 055 has meant two files. `055_room_wired_only.sql` was committed
/// under it and renumbered to 056 the same day, as 055 went to the archive
/// listing index the production bridge had already run. A bridge built in
/// between recorded the wired-only column as 55: left so, it would never run
/// the index, and 056 would fail on a column it already has.
///
/// An unnamed 55 is the index when its table is there; when only the column
/// is, and 56 is not recorded, it was the old file, whose record moves to 56
/// (the same file, byte for byte) so the index runs as 55. Anything else is
/// refused.
fn settle_unnamed_055(tx: &Transaction<'_>) -> Result<(), OpenError> {
    let unnamed: bool = tx.query_row(
        "SELECT EXISTS (SELECT 1 FROM schema_migrations WHERE version = 55 AND name IS NULL)",
        [],
        |row| row.get(0),
    )?;
    if !unnamed || table_exists(tx, "archive_keys")? {
        return Ok(());
    }
    if has_column(tx, "rooms", "wired_only")? && !recorded(tx, 56)? {
        let wired_only = MIGRATIONS
            .iter()
            .find(|migration| migration.version == 56)
            .expect("056 is listed");
        tx.execute(
            "UPDATE schema_migrations SET version = 56, name = ?1, checksum = ?2 WHERE version = 55",
            params![wired_only.name, wired_only.checksum()],
        )?;
        return Ok(());
    }
    Err(OpenError::Migration(
        "migration 055 is recorded without a file name, and the database has neither the \
         archive listing index of 055_archive_listing.sql nor only the column of the old \
         055_room_wired_only.sql. Nothing was changed: start the bridge build that ran \
         before this deploy again, or restore the database backup taken just before it"
            .into(),
    ))
}

/// Files recorded under a number they no longer have, as (the old number,
/// the old name, the number the same file has now):
///
/// * Number 067 has meant three files. Nightly committed the quick-join
///   columns as `067_room_quick_join.sql` while production had already run
///   `067_archive_rounds.sql`, from the site's branch. The quick-join columns
///   are 068 now, the same file byte for byte, so a database that recorded
///   them as 67 (staging's, a developer's) runs the archive's rounds as 67.
/// * The shared library's two files were 067 and 068 on SFV Ember's bridge
///   until SF4 Ember's own 067 to 071 came onto this line. They are 072 and
///   073 now, the same files byte for byte, so 067 to 071 run on SFV's
///   database as on one that never had them. 073 is listed before the
///   quick-join file, whose 068 it frees.
const RENUMBERED: [(i64, &str, i64); 3] = [
    (68, "068_card_friend_codes.sql", 73),
    (67, "067_fighter_rosters.sql", 72),
    (67, "067_room_quick_join.sql", 68),
];

/// Moves each record of `RENUMBERED` to the number its file has now, matched
/// by name and checksum, so no other file's record is touched: a record of
/// that name with other contents, or under a number already recorded, is left
/// for `check_records` to take or refuse. Only a file `migrations` lists is
/// moved to, since `check_records` reads the same list. The move is one way:
/// a bridge rolled back to before it refuses the settled database, and a
/// rollback is the database backup taken before the deploy.
fn settle_renumbered(tx: &Transaction<'_>, migrations: &[Migration]) -> rusqlite::Result<()> {
    for (old_version, old_name, version) in RENUMBERED {
        let Some(file) = migrations
            .iter()
            .find(|migration| migration.version == version)
        else {
            continue;
        };
        tx.execute(
            "UPDATE schema_migrations SET version = ?1, name = ?2
             WHERE version = ?3 AND name = ?4 AND checksum = ?5
               AND NOT EXISTS (SELECT 1 FROM schema_migrations WHERE version = ?1)",
            params![version, file.name, old_version, old_name, file.checksum()],
        )?;
    }
    Ok(())
}

/// The newest number a bridge from before the ledger could have recorded, and
/// so the newest an unnamed record can be taken for this bridge's own file.
/// The shared library's bridge records numbers only. Its 057 to 059 ran on
/// production and staging on 2026-11-09, and this bridge carries those three
/// files byte for byte (057_room_game, 058_ranking_games, 059_match_games),
/// so their unnamed records are this bridge's too. This line's own files
/// start at 060 and are always recorded by name, so an unnamed record above
/// 059 was written by a bridge this one does not know, and naming it would
/// mark a migration it never ran as applied: such a database is refused.
const LAST_UNNAMED_VERSION: i64 = 59;

/// Gives each record without a name this bridge's file for its number (up to
/// `LAST_UNNAMED_VERSION`), then refuses a record of another file, of another
/// checksum, of an unnamed number above that, or of a number below the newest
/// of `migrations` that they do not have.
fn check_records(tx: &Transaction<'_>, migrations: &[Migration]) -> Result<(), OpenError> {
    let newest = migrations.last().map_or(0, |migration| migration.version);
    let records: Vec<(i64, Option<String>, Option<String>)> = tx
        .prepare("SELECT version, name, checksum FROM schema_migrations ORDER BY version")?
        .query_map([], |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?)))?
        .collect::<rusqlite::Result<_>>()?;
    for (version, name, checksum) in records {
        if name.is_none() && version > LAST_UNNAMED_VERSION {
            return Err(OpenError::Migration(format!(
                "the database recorded migration {version:03} without a file name, which only a \
                 bridge of another line writes: this bridge's files above \
                 {LAST_UNNAMED_VERSION:03} are always recorded by name. Nothing was changed: \
                 start the bridge build that ran before this deploy again, or restore the \
                 database backup taken just before it"
            )));
        }
        let Some(migration) = migrations
            .iter()
            .find(|migration| migration.version == version)
        else {
            if version < newest {
                return Err(OpenError::Migration(format!(
                    "the database recorded migration {version:03}, which this bridge does not have"
                )));
            }
            continue;
        };
        let expected = migration.checksum();
        let Some(name) = name else {
            if let Some(shown) = schema_shows(tx, version)?
                && !shown.1
            {
                return Err(OpenError::Migration(format!(
                    "the database recorded migration {version:03} without a file name, but \
                     its schema lacks {}: that migration did not run as {} does",
                    shown.0, migration.name
                )));
            }
            tx.execute(
                "UPDATE schema_migrations SET name = ?2, checksum = ?3 WHERE version = ?1",
                params![version, migration.name, expected],
            )?;
            continue;
        };
        if name != migration.name || checksum.as_deref() != Some(expected.as_str()) {
            return Err(OpenError::Migration(format!(
                "migration {:03} is recorded as {name} with checksum {}, but this bridge's is {} with checksum {expected}",
                version,
                checksum.as_deref().unwrap_or("none"),
                migration.name,
            )));
        }
    }
    Ok(())
}

/// What the schema must show of a migration that ran as this bridge's file
/// does, for the unnamed records of 056 to 059 (056 is this line's own; 057 to 059 are the
/// library's files):
/// what is looked for, and whether it is there. `None` for the others.
fn schema_shows(
    tx: &Transaction<'_>,
    version: i64,
) -> rusqlite::Result<Option<(&'static str, bool)>> {
    Ok(match version {
        56 => Some(("the column rooms.wired_only", has_column(tx, "rooms", "wired_only")?)),
        57 => Some(("the column rooms.game", has_column(tx, "rooms", "game")?)),
        58 => Some((
            "a key on skill_ratings that includes game",
            tx.query_row(
                "SELECT EXISTS (SELECT 1 FROM pragma_table_info('skill_ratings') WHERE name = 'game' AND pk > 0)",
                [],
                |row| row.get(0),
            )?,
        )),
        59 => Some(("the column matches.game", has_column(tx, "matches", "game")?)),
        _ => None,
    })
}

fn recorded(tx: &Transaction<'_>, version: i64) -> rusqlite::Result<bool> {
    tx.query_row(
        "SELECT EXISTS (SELECT 1 FROM schema_migrations WHERE version = ?1)",
        [version],
        |row| row.get(0),
    )
}

fn table_exists(tx: &Transaction<'_>, table: &str) -> rusqlite::Result<bool> {
    tx.query_row(
        "SELECT EXISTS (SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = ?1)",
        [table],
        |row| row.get(0),
    )
}

fn has_column(tx: &Transaction<'_>, table: &str, column: &str) -> rusqlite::Result<bool> {
    tx.query_row(
        "SELECT EXISTS (SELECT 1 FROM pragma_table_info(?1) WHERE name = ?2)",
        [table, column],
        |row| row.get(0),
    )
}

#[cfg(test)]
#[path = "migrations_ledger_tests.rs"]
mod ledger_tests;
#[cfg(test)]
#[path = "migrations_library_tests.rs"]
mod library_tests;
#[cfg(test)]
#[path = "migrations_tests.rs"]
mod tests;
