//! A player's Steam account, proved with the game's own Steam ticket
//! (docs/design/STEAM_PROOF.md). The game sends the ticket its Steam client
//! gave it (`routes::steam`); the bridge checks Steam's signature on it
//! (`ticket`) and keeps the account it names, the app and the two times, never
//! the ticket. Each Ember ID holds the account of its latest proof; one Steam
//! account may be several Ember IDs'. A proof in force opens the door of
//! public rooms where the door takes a Steam account
//! (`config::door::Accounts`), and the account, lapsed or not, is one of the
//! identifiers a case lands on (`moderation`).
use ember_protocol::{
    game::Game,
    steam::{Proof, SteamAccount, TICKET_REFUSED},
};
use rusqlite::{OptionalExtension, Transaction, params};

use crate::{
    AppState,
    config::Accounts,
    error::{ApiFailure, Result},
    moderation,
};

mod key;
mod ticket;

pub use key::SteamKey;

/// Whether the bridge takes proofs: its public rooms are on and their door
/// takes a Steam account. Elsewhere a proof would open nothing, so the game
/// is not asked for one (`steam::FEATURE`).
pub fn offered(state: &AppState) -> bool {
    crate::routes::rooms::enabled(state)
        && state
            .config
            .rooms
            .as_ref()
            .and_then(|rooms| rooms.door)
            .and_then(|door| door.accounts())
            .is_some_and(|accounts| {
                matches!(accounts, Accounts::Steam | Accounts::SteamOrDiscord { .. })
            })
}

/// Checks `proof` against `key` at `now` and keeps the account it proves as
/// `ember_id`'s, in place of any earlier one. Every case in force on the
/// player's identifiers is carried onto them before the earlier account goes
/// (a case that held the Ember ID only through it stays on the Ember ID) and
/// again once the new one is kept (a case on either then holds both:
/// `moderation::carry`). A ticket that is not taken is refused with
/// `TICKET_REFUSED` alone: the caller is not told which check it failed. The
/// ticket names its own app, which is kept: it opens only that game's rooms.
pub fn prove(
    tx: &Transaction<'_>,
    key: SteamKey,
    ember_id: &str,
    proof: &Proof,
    now: u64,
) -> Result<SteamAccount> {
    let refused = || {
        ApiFailure::invalid("That is not a Steam ticket for this game the bridge takes.")
            .detail("reason", TICKET_REFUSED)
    };
    let ticket = proof.bytes().map_err(|_| refused())?;
    let ownership = ticket::accept(&ticket, key, now).map_err(|_| refused())?;
    let steam_id = ownership.steam_id.to_string();
    moderation::carry(tx, ember_id, now)?;
    // One row for each Ember ID, so a proof for another game's app replaces
    // the first. A bridge's door serves its own game in deployment
    // (`rooms.game`), so its players prove that game's app and the
    // replacement is the same game's newer proof.
    tx.execute(
        "INSERT INTO steam_accounts (ember_id, steam_id, app, proven_at, expires_at)
         VALUES (?1, ?2, ?3, ?4, ?5)
         ON CONFLICT (ember_id) DO UPDATE SET steam_id = excluded.steam_id, app = excluded.app,
             proven_at = excluded.proven_at, expires_at = excluded.expires_at",
        params![ember_id, steam_id, ownership.app, now, ownership.expires_at],
    )?;
    moderation::carry(tx, ember_id, now)?;
    Ok(SteamAccount {
        steam_id,
        expires_at: ownership.expires_at,
    })
}

/// The Steam account `ember_id` proved last, whether or not the proof lapsed.
pub fn account_of(tx: &Transaction<'_>, ember_id: &str) -> Result<Option<String>> {
    Ok(tx
        .query_row(
            "SELECT steam_id FROM steam_accounts WHERE ember_id = ?1",
            [ember_id],
            |row| row.get(0),
        )
        .optional()?)
}

/// Whether `ember_id` holds a proof that has not lapsed at `now` and is for
/// `game`'s Steam app: a proof for one game opens no other game's rooms.
pub fn proved(tx: &Transaction<'_>, ember_id: &str, game: Game, now: u64) -> Result<bool> {
    Ok(tx.query_row(
        "SELECT EXISTS (SELECT 1 FROM steam_accounts
                        WHERE ember_id = ?1 AND app = ?2 AND expires_at > ?3)",
        params![ember_id, game.info().steam_app, now],
        |row| row.get(0),
    )?)
}

#[cfg(test)]
mod tests;
