//! What the crate's own tests of players and their cases share: a database
//! of the current schema, players with or without a Discord account, and a
//! moderator's case.
use ember_protocol::moderation::{Kind, OpenCase, ReasonCode};
use rusqlite::{Transaction, params};

use crate::Db;

/// 2033, well after every Discord account the tests name was made.
pub const NOW: u64 = 2_000_000_000;
/// A Discord account made in 2016.
pub const OLD_DISCORD: &str = "175928847299117063";

/// Runs `work` in a write transaction on a new database in memory.
pub async fn with_db(
    work: impl FnOnce(&Transaction<'_>) -> crate::error::Result<()> + Send + 'static,
) {
    let db = Db::open(std::path::Path::new(":memory:")).unwrap();
    db.write(work).await.unwrap();
}

/// A player the bridge knows, with Discord account `discord` connected.
pub fn player(tx: &Transaction<'_>, ember_id: &str, discord: Option<&str>) {
    tx.execute(
        "INSERT INTO identities (ember_id, public_key, created_at) VALUES (?1, ?1, 0)",
        [ember_id],
    )
    .unwrap();
    if let Some(user_id) = discord {
        link(tx, ember_id, user_id);
    }
}

/// Connects Discord account `user_id` to `ember_id`, as a row alone: no case
/// is carried.
pub fn link(tx: &Transaction<'_>, ember_id: &str, user_id: &str) {
    tx.execute(
        "INSERT INTO discord_accounts (user_id, ember_id, username, connected_at)
         VALUES (?1, ?2, 'player', 0)",
        params![user_id, ember_id],
    )
    .unwrap();
}

/// A case of `kind` on `ember_id`, as a moderator opens one.
pub fn case(kind: Kind, ember_id: &str, duration_secs: Option<u64>) -> OpenCase {
    OpenCase {
        kind,
        ember_id: ember_id.to_owned(),
        reason_code: ReasonCode::Hate,
        reason: format!("{} for a hateful room name", kind.as_str()),
        note: None,
        room_id: None,
        duration_secs,
    }
}
