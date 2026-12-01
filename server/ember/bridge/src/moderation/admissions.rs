//! Who a public room admitted (docs/design/MODERATION.md): written when the
//! bridge issues a ticket, read by moderators looking into a room and by a
//! report, which must name two players the room admitted. Being admitted is
//! not being there still: the bridge is not told who left. An open room's
//! admissions stay however old they are, since its players may still be in it.
use std::collections::HashMap;

use ember_protocol::{moderation::Kind, moderation_people::Admitted, rooms::MAX_SILENCED};
use rusqlite::{Transaction, params};

use super::people::person;
use crate::error::Result;

/// How long an admission is kept once its room has closed, and at least.
pub const KEPT_SECS: u64 = 7 * 24 * 3600;

/// Whether the room of admission `a` is open, as a condition on
/// `room_admissions a`.
const ROOM_OPEN: &str = "EXISTS (SELECT 1 FROM rooms r
    WHERE r.room_id = a.room_id AND r.closed_at IS NULL)";
/// The most players one room's list answers.
const MOST_LISTED: u32 = 64;

/// `room_id` admitted `ember_id` at `now`. Admissions past `KEPT_SECS` to
/// rooms no longer open go.
pub fn record(tx: &Transaction<'_>, room_id: &str, ember_id: &str, now: u64) -> Result<()> {
    tx.execute(
        &format!("DELETE FROM room_admissions AS a WHERE a.admitted_at <= ?1 AND NOT {ROOM_OPEN}"),
        [now.saturating_sub(KEPT_SECS)],
    )?;
    tx.execute(
        "INSERT INTO room_admissions (room_id, ember_id, admitted_at) VALUES (?1, ?2, ?3)
         ON CONFLICT (room_id, ember_id) DO UPDATE SET admitted_at = excluded.admitted_at",
        params![room_id, ember_id, now],
    )?;
    Ok(())
}

/// The players `room_id` admitted, the latest first.
pub fn admitted(tx: &Transaction<'_>, room_id: &str, now: u64) -> Result<Vec<Admitted>> {
    let rows: Vec<(String, u64)> = tx
        .prepare_cached(&format!(
            "SELECT a.ember_id, a.admitted_at FROM room_admissions a
             WHERE a.room_id = ?1 AND (a.admitted_at > ?2 OR {ROOM_OPEN})
             ORDER BY a.admitted_at DESC, a.ember_id LIMIT ?3"
        ))?
        .query_map(
            params![room_id, now.saturating_sub(KEPT_SECS), MOST_LISTED],
            |row| Ok((row.get(0)?, row.get(1)?)),
        )?
        .collect::<rusqlite::Result<_>>()?;
    rows.into_iter()
        .map(|(ember_id, admitted_at)| {
            Ok(Admitted {
                player: person(tx, &ember_id, now)?,
                admitted_at,
            })
        })
        .collect()
}

/// The players each open room admitted whom a case silences at `now`, by
/// room, sorted: whom the room's host is told to take no chat from. A case
/// of a kind that silences (`Kind::silences`), in force on any identifier of
/// theirs, does it. A room with nobody silenced is not in it; past
/// `MAX_SILENCED` a room's latest admitted are the ones named.
pub fn silenced(tx: &Transaction<'_>, now: u64) -> Result<HashMap<String, Vec<String>>> {
    let silencing = Kind::ALL
        .into_iter()
        .filter(|kind| kind.silences())
        .map(|kind| format!("'{}'", kind.as_str()))
        .collect::<Vec<_>>()
        .join(", ");
    let mut statement = tx.prepare_cached(&format!(
        "SELECT room_id, ember_id FROM (
             SELECT a.room_id, a.ember_id, ROW_NUMBER() OVER (
                 PARTITION BY a.room_id ORDER BY a.admitted_at DESC, a.ember_id) AS place
             FROM room_admissions a
             WHERE {ROOM_OPEN} AND EXISTS (
                 SELECT 1 FROM sanction_subjects j
                 WHERE (j.kind, j.value) IN ({mine})
                     AND j.sanction_id IN (
                         SELECT id FROM sanctions
                         WHERE kind IN ({silencing}) AND {in_force})))
         WHERE place <= ?2 ORDER BY room_id, ember_id",
        mine = subjects_of!("a.ember_id"),
        in_force = in_force!("?1"),
    ))?;
    let rows = statement.query_map(params![now, MAX_SILENCED], |row| {
        Ok((row.get::<_, String>(0)?, row.get::<_, String>(1)?))
    })?;
    let mut silenced = HashMap::<_, Vec<_>>::new();
    for row in rows {
        let (room_id, ember_id) = row?;
        silenced.entry(room_id).or_default().push(ember_id);
    }
    Ok(silenced)
}

/// Whether the two players can have been in `room_id` together after
/// `since`: it admitted both, and each of them after `since` unless the room
/// was still open then. A player seated for hours was admitted hours ago.
pub fn together(
    tx: &Transaction<'_>,
    room_id: &str,
    (one, other): (&str, &str),
    since: u64,
) -> Result<bool> {
    let admitted: u32 = tx.query_row(
        "SELECT COUNT(*) FROM room_admissions a
         WHERE a.room_id = ?1 AND a.ember_id IN (?2, ?3)
             AND (a.admitted_at > ?4 OR EXISTS (SELECT 1 FROM rooms r
                 WHERE r.room_id = a.room_id AND (r.closed_at IS NULL OR r.closed_at > ?4)))",
        params![room_id, one, other, since],
        |row| row.get(0),
    )?;
    Ok(one != other && admitted == 2)
}

/// Whether `room_id` is one moderation still holds players of.
pub fn names(tx: &Transaction<'_>, room_id: &str) -> Result<bool> {
    Ok(tx.query_row(
        "SELECT EXISTS (SELECT 1 FROM room_admissions WHERE room_id = ?1)",
        [room_id],
        |row| row.get(0),
    )?)
}
