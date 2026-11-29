//! Who a public room admitted (docs/design/MODERATION.md): written when the
//! bridge issues a ticket, read by moderators looking into a room and by a
//! report, which must name two players the room admitted. Being admitted is
//! not being there still: the bridge is not told who left.
use ember_protocol::moderation_people::Admitted;
use rusqlite::{Transaction, params};

use super::people::person;
use crate::error::Result;

/// How long an admission is kept.
pub const KEPT_SECS: u64 = 7 * 24 * 3600;
/// The most players one room's list answers.
const MOST_LISTED: u32 = 64;

/// `room_id` admitted `ember_id` at `now`. Admissions past `KEPT_SECS` go.
pub fn record(tx: &Transaction<'_>, room_id: &str, ember_id: &str, now: u64) -> Result<()> {
    tx.execute(
        "DELETE FROM room_admissions WHERE admitted_at <= ?1",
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
        .prepare_cached(
            "SELECT ember_id, admitted_at FROM room_admissions
             WHERE room_id = ?1 AND admitted_at > ?2
             ORDER BY admitted_at DESC, ember_id LIMIT ?3",
        )?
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

/// Whether `room_id` admitted both players after `since`.
pub fn together(
    tx: &Transaction<'_>,
    room_id: &str,
    (one, other): (&str, &str),
    since: u64,
) -> Result<bool> {
    let admitted: u32 = tx.query_row(
        "SELECT COUNT(*) FROM room_admissions
         WHERE room_id = ?1 AND ember_id IN (?2, ?3) AND admitted_at > ?4",
        params![room_id, one, other, since],
        |row| row.get(0),
    )?;
    Ok(one != other && admitted == 2)
}
