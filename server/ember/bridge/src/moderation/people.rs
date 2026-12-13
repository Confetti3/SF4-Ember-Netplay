//! The players moderators act on, as their lists show them
//! (docs/design/MODERATION.md): one player by Ember ID, and players found by
//! Ember ID, Discord account, Steam account or the start of a name.
use ember_protocol::moderation_people::{MAX_QUERY_BYTES, MIN_QUERY_BYTES, Person};
use rusqlite::{OptionalExtension, Transaction, named_params};

use super::standing;
use crate::{
    error::{ApiFailure, Result},
    steam,
};

/// The most players one search answers.
const MOST_FOUND: u32 = 20;

/// `ember_id` as a moderator's list shows them at `now`.
pub fn person(tx: &Transaction<'_>, ember_id: &str, now: u64) -> Result<Person> {
    let connected: Option<(String, String, Option<String>)> = tx
        .query_row(
            "SELECT d.user_id, d.username, c.name FROM discord_accounts d
             LEFT JOIN player_cards c ON c.discord_user_id = d.user_id
             WHERE d.ember_id = ?1",
            [ember_id],
            |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?)),
        )
        .optional()?;
    let (discord, discord_name, name) = match connected {
        Some((user_id, username, name)) => (Some(user_id), Some(username), name),
        None => (None, None, None),
    };
    let held = standing(tx, ember_id, now)?;
    Ok(Person {
        ember_id: ember_id.to_owned(),
        name,
        discord,
        discord_name,
        steam: steam::account_of(tx, ember_id)?,
        in_force: held.barred.is_some() || held.warning.is_some() || held.muted.is_some(),
    })
}

/// The Ember ID Discord account `user_id` is connected to, if any.
pub fn ember_of(tx: &Transaction<'_>, user_id: &str) -> Result<Option<String>> {
    Ok(tx
        .query_row(
            "SELECT ember_id FROM discord_accounts WHERE user_id = ?1",
            [user_id],
            |row| row.get(0),
        )
        .optional()?)
}

/// The players `query` finds: the one with that Ember ID or Discord user ID,
/// those that proved that Steam account, and those whose card name or Discord
/// username starts with it.
pub fn search(tx: &Transaction<'_>, query: &str, now: u64) -> Result<Vec<Person>> {
    let query = query.trim();
    if !(MIN_QUERY_BYTES..=MAX_QUERY_BYTES).contains(&query.len()) {
        return Err(ApiFailure::invalid(
            "Search by an Ember ID, a Steam or Discord ID, or the first letters of a name.",
        ));
    }
    let starts = format!(
        "{}%",
        query
            .replace('\\', "\\\\")
            .replace('%', "\\%")
            .replace('_', "\\_")
    );
    let found: Vec<String> = tx
        .prepare_cached(
            "SELECT ember_id FROM identities WHERE ember_id = :query
             UNION SELECT ember_id FROM discord_accounts WHERE user_id = :query
             UNION SELECT ember_id FROM steam_accounts WHERE steam_id = :query
             UNION SELECT d.ember_id FROM player_cards c
                 JOIN discord_accounts d ON d.user_id = c.discord_user_id
                 WHERE c.name LIKE :starts ESCAPE '\\'
             UNION SELECT ember_id FROM discord_accounts WHERE username LIKE :starts ESCAPE '\\'
             ORDER BY 1 LIMIT :most",
        )?
        .query_map(
            named_params! { ":query": query, ":starts": starts, ":most": MOST_FOUND },
            |row| row.get(0),
        )?
        .collect::<rusqlite::Result<_>>()?;
    found
        .iter()
        .map(|ember_id| person(tx, ember_id, now))
        .collect()
}
