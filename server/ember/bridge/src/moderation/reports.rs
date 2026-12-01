//! Players' reports of each other in public rooms (docs/design/MODERATION.md).
//! A report names a room and a player it admitted with the reporter; it is
//! open until a moderator sets it aside or opens a case on the reported
//! player after it. Moderators see how many players reported someone and
//! why, never who: a report is a pointer for a moderator, not evidence.
use ember_protocol::{
    api::ErrorCode,
    moderation::ReasonCode,
    moderation_people::{NOT_TOGETHER, ReasonCount, Reported},
};
use rusqlite::{Transaction, named_params, params};

use super::{Moderator, admissions, log, people::person};
use crate::{
    audit::audit,
    db,
    error::{ApiFailure, Result},
    routes::reason,
};

/// A report names players who were in the room together at most this long
/// before it (`admissions::together`).
pub const TOGETHER_SECS: u64 = 2 * 3600;
/// How long a report is kept.
const KEPT_SECS: u64 = 30 * 24 * 3600;
/// How long a report nobody answered stays in the queue.
pub const OPEN_SECS: u64 = 14 * 24 * 3600;
/// The most players the queue lists.
const MOST_QUEUED: u32 = 50;

/// Whether report `r` is open at `:now`: not set aside, not too old, and no
/// case opened on its player since.
const OPEN: &str = "r.dismissed_at IS NULL AND r.created_at > :now - :open
    AND NOT EXISTS (SELECT 1 FROM sanctions s
                    WHERE s.ember_id = r.reported AND s.issued_at >= r.created_at)";

/// `reporter` reports `reported` in `room_id`, which admitted both lately.
/// A second report of the same player in the same room changes nothing.
pub fn file(
    tx: &Transaction<'_>,
    reporter: &str,
    reported: &str,
    room_id: &str,
    code: ReasonCode,
    now: u64,
) -> Result<()> {
    if reporter == reported {
        return Err(ApiFailure::invalid("A report names another player."));
    }
    let since = now.saturating_sub(TOGETHER_SECS);
    if !admissions::together(tx, room_id, (reporter, reported), since)? {
        return Err(ApiFailure::new(
            ErrorCode::Forbidden,
            "A report names a player of a public room you were both in lately.",
        )
        .detail("reason", NOT_TOGETHER));
    }
    tx.execute(
        "DELETE FROM player_reports WHERE created_at <= ?1",
        [now.saturating_sub(KEPT_SECS)],
    )?;
    tx.execute(
        "INSERT INTO player_reports (reporter, reported, room_id, reason_code, created_at)
         VALUES (?1, ?2, ?3, ?4, ?5)
         ON CONFLICT (reporter, reported, room_id) DO NOTHING",
        params![reporter, reported, room_id, code.as_str(), now],
    )?;
    Ok(())
}

/// The players with open reports at `now`: the one most players reported
/// first, then the latest.
pub fn queue(tx: &Transaction<'_>, now: u64) -> Result<Vec<Reported>> {
    let rows: Vec<(String, u32, u32, u64)> = tx
        .prepare_cached(&format!(
            "SELECT r.reported, COUNT(DISTINCT r.reporter), COUNT(*), MAX(r.created_at)
             FROM player_reports r WHERE {OPEN}
             GROUP BY r.reported
             ORDER BY 2 DESC, 4 DESC, 1 LIMIT :most"
        ))?
        .query_map(
            named_params! { ":now": now, ":open": OPEN_SECS, ":most": MOST_QUEUED },
            |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?, row.get(3)?)),
        )?
        .collect::<rusqlite::Result<_>>()?;
    rows.into_iter()
        .map(|(reported, reporters, reports, latest_at)| {
            let reasons = tx
                .prepare_cached(&format!(
                    "SELECT r.reason_code, COUNT(*) FROM player_reports r
                     WHERE r.reported = :reported AND {OPEN}
                     GROUP BY r.reason_code ORDER BY 2 DESC, 1"
                ))?
                .query_map(
                    named_params! { ":reported": reported, ":now": now, ":open": OPEN_SECS },
                    |row| {
                        Ok(ReasonCount {
                            reason_code: db::known(row, 0, ReasonCode::parse)?,
                            count: row.get(1)?,
                        })
                    },
                )?
                .collect::<rusqlite::Result<_>>()?;
            let room_id = tx.query_row(
                &format!(
                    "SELECT r.room_id FROM player_reports r
                     WHERE r.reported = :reported AND {OPEN}
                     ORDER BY r.created_at DESC, r.id DESC LIMIT 1"
                ),
                named_params! { ":reported": reported, ":now": now, ":open": OPEN_SECS },
                |row| row.get(0),
            )?;
            Ok(Reported {
                player: person(tx, &reported, now)?,
                reporters,
                reports,
                latest_at,
                room_id,
                reasons,
            })
        })
        .collect()
}

/// `details.reason` of a moderator refused their own reports.
pub const OWN_REPORTS: &str = "own_reports";

/// Whether a report names room `room_id`.
pub fn names(tx: &Transaction<'_>, room_id: &str) -> Result<bool> {
    Ok(tx.query_row(
        "SELECT EXISTS (SELECT 1 FROM player_reports WHERE room_id = ?1)",
        [room_id],
        |row| row.get(0),
    )?)
}

/// Moderator `by` sets aside every open report of `reported` because of
/// `why`. Not found when there is none; no moderator sets aside reports of
/// their own Ember ID or of the Ember ID their Discord account is on.
pub fn dismiss(
    tx: &Transaction<'_>,
    reported: &str,
    by: &Moderator,
    why: &str,
    now: u64,
) -> Result<()> {
    reason::check(why)?;
    let own: bool = tx.query_row(
        "SELECT ?1 = ?2 OR EXISTS (SELECT 1 FROM discord_accounts
                                   WHERE ember_id = ?1 AND user_id = ?3)",
        params![reported, by.ember_id, by.discord],
        |row| row.get(0),
    )?;
    if own {
        return Err(ApiFailure::new(
            ErrorCode::Forbidden,
            "Moderators do not set aside reports of themselves.",
        )
        .detail("reason", OWN_REPORTS));
    }
    let dismissed = tx.execute(
        &format!(
            "UPDATE player_reports AS r SET dismissed_by = :by, dismissed_at = :now, dismiss_reason = :why
             WHERE r.reported = :reported AND {OPEN}"
        ),
        named_params! {
            ":by": by.discord, ":now": now, ":why": why, ":reported": reported, ":open": OPEN_SECS,
        },
    )?;
    if dismissed == 0 {
        return Err(ApiFailure::not_found());
    }
    audit(
        tx,
        now,
        ("moderator", by.discord.clone()),
        log::SET_ASIDE_REPORTS,
        reported,
        "ok",
        Some(why),
    )
}
