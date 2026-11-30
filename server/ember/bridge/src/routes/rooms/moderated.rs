//! Public rooms as moderation has them (docs/design/MODERATION.md): the
//! rooms moderators see, and telling each room's host whom a case silences,
//! so a mute holds where the chat is taken and not only at the door.
use std::collections::HashMap;

use ember_protocol::moderation::ModeratedRoom;
use rusqlite::{OptionalExtension, Row, Transaction};

use super::{LIST_LIMIT, supervisor::Supervisor};
use crate::{AppState, error::Result, moderation};

/// `Room::moderated` as a condition on `rooms`.
pub(super) const MODERATED: &str = "connection_id IS NULL AND region IS NOT NULL";

/// What moderators see of a room, read from `rooms` in this order.
const MODERATED_COLUMNS: &str = "room_id, name, host_name, creator_ember_id, members, created_at";

fn moderated_room(row: &Row<'_>) -> rusqlite::Result<ModeratedRoom> {
    Ok(ModeratedRoom {
        room_id: row.get(0)?,
        name: row.get(1)?,
        host_name: row.get(2)?,
        creator: row.get(3)?,
        members: row.get(4)?,
        created_at: row.get(5)?,
    })
}

/// The public rooms open now, as moderators see them, newest first.
pub fn moderated(tx: &Transaction<'_>) -> Result<Vec<ModeratedRoom>> {
    let mut statement = tx.prepare_cached(&format!(
        "SELECT {MODERATED_COLUMNS} FROM rooms
         WHERE closed_at IS NULL AND {MODERATED}
         ORDER BY created_at DESC LIMIT ?1"
    ))?;
    let rooms = statement
        .query_map([LIST_LIMIT], moderated_room)?
        .collect::<rusqlite::Result<Vec<_>>>()?;
    Ok(rooms)
}

/// The public room `ember_id` created that is open now, as moderators see
/// it: a player has one at a time (`create::reserve`).
pub fn opened_by(tx: &Transaction<'_>, ember_id: &str) -> Result<Option<ModeratedRoom>> {
    Ok(tx
        .query_row(
            &format!(
                "SELECT {MODERATED_COLUMNS} FROM rooms
                 WHERE creator_ember_id = ?1 AND closed_at IS NULL AND {MODERATED}
                 ORDER BY created_at DESC LIMIT 1"
            ),
            [ember_id],
            moderated_room,
        )
        .optional()?)
}

/// The silenced accounts each open public room's host was last told, by
/// room id.
pub(super) type Told = HashMap<String, Vec<String>>;

/// Every public room open now with the players it admitted whom a case
/// silences at `now`; nobody where cases do not take effect.
fn silenced(tx: &Transaction<'_>, cases_take_effect: bool, now: u64) -> Result<Told> {
    let mut silenced = if cases_take_effect {
        moderation::admissions::silenced(tx, now)?
    } else {
        Told::new()
    };
    let rooms = tx
        .prepare_cached(&format!(
            "SELECT room_id FROM rooms WHERE closed_at IS NULL AND {MODERATED}"
        ))?
        .query_map([], |row| row.get::<_, String>(0))?
        .collect::<rusqlite::Result<Vec<_>>>()?;
    Ok(rooms
        .into_iter()
        .map(|room_id| {
            let accounts = silenced.remove(&room_id).unwrap_or_default();
            (room_id, accounts)
        })
        .collect())
}

/// Tells the host of each public room open now who is silenced there, where
/// that is not what it was last told: the whole set each time, so a case
/// opened, lifted or run out, and a silenced player's first ticket, are all
/// the same message. A room is told once when it is first seen, nobody
/// silenced or not, so a host never keeps what an earlier bridge told it. A
/// supervisor that does not answer is told at the next poll. `told` is the
/// poll's (`poll::Kept`).
pub(super) async fn tell_hosts(state: &AppState, supervisor: &Supervisor<'_>, told: &mut Told) {
    let cases_take_effect = moderation::cases_take_effect(&state.config);
    let now = state.now();
    let Ok(silenced) = state
        .db
        .read(move |tx| silenced(tx, cases_take_effect, now))
        .await
    else {
        return;
    };
    told.retain(|room_id, _| silenced.contains_key(room_id));
    for (room_id, accounts) in silenced {
        if told.get(&room_id) != Some(&accounts)
            && supervisor.silence(&room_id, &accounts).await.is_ok()
        {
            told.insert(room_id, accounts);
        }
    }
}

/// `tell_hosts` between polls, for a ticket whose player the room's host
/// must have heard of before they arrive.
pub(super) async fn tell_hosts_now(state: &AppState, supervisor: &Supervisor<'_>) {
    let mut kept = state.rooms.poll.lock().await;
    tell_hosts(state, supervisor, &mut kept.told).await;
}
