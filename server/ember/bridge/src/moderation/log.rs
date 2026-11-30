//! The moderation log: what moderators did, read back from the audit rows
//! their changes write (`crate::audit`). A case's rows name it as their
//! target (`target`), and the log reads its kind, player and length from the
//! case; a room close names the room, and the log reads its name and creator
//! while the bridge keeps the room; reports set aside name their player. The
//! reason is always the audit row's.
//!
//! Rows written before case actions named their case (an opened case named
//! its player, a lift the bare number) are not listed: they cannot be joined
//! to the case they record.
use ember_protocol::moderation::{Kind, LOG_PAGE, LogEntry, Logged, ModerationLog};
use rusqlite::{Row, Transaction, params};

use crate::{db, error::Result};

/// The audit action of a case lifted.
pub const LIFT: &str = "moderation.lift";
/// The audit action of a public room a moderator closed.
pub const CLOSE_ROOM: &str = "moderation.close_room";
/// The audit action of a player's open reports set aside.
pub const SET_ASIDE_REPORTS: &str = "moderation.dismiss_reports";
/// What starts a case action's target, before the case's number.
const CASE: &str = "case:";

/// The audit action of a case of `kind` opened.
pub fn opened(kind: Kind) -> String {
    format!("moderation.{}", kind.as_str())
}

/// The audit target of every action on case `case`.
pub fn target(case: u64) -> String {
    format!("{CASE}{case}")
}

/// What an audit row of the log did.
enum Action {
    Opened,
    Lifted,
    ClosedRoom,
    SetAsideReports,
}

impl Action {
    /// The action stored as `text`: a case's kind opened (`opened`), `LIFT`,
    /// `CLOSE_ROOM` or `SET_ASIDE_REPORTS`.
    fn parse(text: &str) -> Option<Self> {
        match text {
            LIFT => Some(Self::Lifted),
            CLOSE_ROOM => Some(Self::ClosedRoom),
            SET_ASIDE_REPORTS => Some(Self::SetAsideReports),
            _ => text
                .strip_prefix("moderation.")
                .and_then(Kind::parse)
                .map(|_| Self::Opened),
        }
    }
}

/// One page of the log, newest first: the entries before entry `before`, or
/// the newest when there is none.
pub fn page(tx: &Transaction<'_>, before: Option<i64>) -> Result<ModerationLog> {
    let mut statement = tx.prepare_cached(
        "SELECT a.id, a.at, a.actor_id, a.action, a.reason, a.target,
             s.id, s.kind, s.ember_id, s.expires_at - s.issued_at, r.name, r.creator_ember_id
         FROM audit_entries a
         LEFT JOIN sanctions s ON a.target LIKE 'case:%'
             AND s.id = CAST(substr(a.target, 6) AS INTEGER)
         LEFT JOIN rooms r ON a.action = ?3 AND r.room_id = a.target
         WHERE a.actor_class = 'moderator' AND a.action LIKE 'moderation.%'
             AND (?1 IS NULL OR a.id < ?1)
             AND (s.id IS NOT NULL OR a.action IN (?3, ?4))
         ORDER BY a.id DESC LIMIT ?2",
    )?;
    let entries = statement
        .query_map(
            params![before, LOG_PAGE + 1, CLOSE_ROOM, SET_ASIDE_REPORTS],
            entry,
        )?
        .collect::<rusqlite::Result<Vec<_>>>()?;
    Ok(paged(entries))
}

/// `entries` read one past a page: the page, and where the next starts.
fn paged(mut entries: Vec<LogEntry>) -> ModerationLog {
    let more = entries.len() > LOG_PAGE;
    entries.truncate(LOG_PAGE);
    let next = entries.last().filter(|_| more).map(|last| last.entry);
    ModerationLog { entries, next }
}

fn entry(row: &Row<'_>) -> rusqlite::Result<LogEntry> {
    let what = match db::known(row, 3, Action::parse)? {
        Action::ClosedRoom => Logged::ClosedRoom {
            room_id: row.get(5)?,
            name: row.get(10)?,
            creator: row.get(11)?,
        },
        Action::SetAsideReports => Logged::SetAsideReports {
            ember_id: row.get(5)?,
        },
        Action::Opened => Logged::Opened {
            case: row.get(6)?,
            kind: db::known(row, 7, Kind::parse)?,
            ember_id: row.get(8)?,
            duration_secs: row.get(9)?,
        },
        Action::Lifted => Logged::Lifted {
            case: row.get(6)?,
            kind: db::known(row, 7, Kind::parse)?,
            ember_id: row.get(8)?,
        },
    };
    Ok(LogEntry {
        entry: row.get(0)?,
        at: row.get(1)?,
        by: row.get(2)?,
        reason: row.get(4)?,
        what,
    })
}
