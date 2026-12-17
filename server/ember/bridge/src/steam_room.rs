//! SFxT's local Steam room key: an opaque key a non-owner SFxT client sends
//! with its public room create and ticket requests. It is not an account
//! proof. Only its keyed digest is kept, and a fresh Ember ID using a key
//! whose earlier Ember ID holds an active ban on this bridge is refused at
//! the door. That hold is one way: no sanction is copied or carried.
use ember_protocol::{
    game::Game,
    rooms::{DOOR_REFUSED, SteamRoomKey},
};
use rusqlite::{Transaction, params};

use crate::{
    AppState,
    config::PublicDoor,
    error::Result,
    moderation::{self, Door, Entry},
    routes::rooms::{public_door, refuse},
    util::hex,
};

/// Whether this bridge advertises, and takes, a public room key: its public
/// rooms are on, its configured game takes one (`GameInfo::steam_room_key`),
/// and the door takes a Steam account. Another game, a door without Steam, or
/// no door at all does not.
pub fn offered(state: &AppState) -> bool {
    crate::game::of_bridge(state).info().steam_room_key && crate::steam::offered(state)
}

/// The account check for a single public admission. A local key satisfies
/// only that check, never conduct or cases. A connection room skips this.
pub struct Access {
    checks: Option<PublicDoor>,
    digest: Option<String>,
}

impl Access {
    pub fn for_request(
        state: &AppState,
        game: Option<Game>,
        key: Option<SteamRoomKey>,
    ) -> Result<Self> {
        let checks = public_door(state)?;
        let Some(key) = key else {
            return Ok(Self {
                checks,
                digest: None,
            });
        };
        if !game.is_some_and(|game| game.info().steam_room_key) || !offered(state) {
            return Err(ember_protocol::Error::InvalidField("steam_room_key").into());
        }
        let digest = hex(&state
            .keys
            .keyed_hash("steam-room-key", key.as_str().as_bytes()));
        Ok(Self {
            checks: Some(PublicDoor::taking(None)),
            digest: Some(digest),
        })
    }

    pub fn admit(
        self,
        tx: &Transaction<'_>,
        ember_id: &str,
        door: Door,
        game: Game,
        now: u64,
    ) -> Result<(Entry, Option<String>)> {
        let entry = moderation::admit(tx, ember_id, door, game, self.checks, now)?;
        if let Some(digest) = &self.digest
            && moderation::barred_by_room_key(tx, digest, now, ember_id)?
        {
            return Err(refuse(DOOR_REFUSED));
        }
        Ok((entry, self.digest))
    }
}

/// Records `digest` as `ember_id`'s latest key digest, after its public entry
/// has succeeded in this transaction.
pub fn remember(tx: &Transaction<'_>, ember_id: &str, digest: &str) -> Result<()> {
    tx.execute(
        "INSERT INTO steam_room_keys (ember_id, key_digest) VALUES (?1, ?2)
         ON CONFLICT (ember_id) DO UPDATE SET key_digest = excluded.key_digest",
        params![ember_id, digest],
    )?;
    Ok(())
}
