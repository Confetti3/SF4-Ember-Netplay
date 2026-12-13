//! A player's Discord account, connected to their Ember ID through Discord's
//! own sign-in on the bridge. Optional: a bridge offers it when it lists the
//! `discord` feature, and a player connects it only if they choose to.
//! Platforms that find players by their Discord account (BluMint's player
//! lookup) then get the Ember ID, and Discord features can mention the player.
pub use crate::sign_in::{Account, Connection, SIGN_IN_SECS, SignInStarted};

/// The `discord` capabilities feature: the bridge offers Discord sign-in.
pub const FEATURE: &str = "discord";
/// The `discord.accounts` capabilities feature: a player can read and
/// disconnect their connected account (`ACCOUNT_PATH`), whether or not
/// sign-in is offered now.
pub const ACCOUNTS_FEATURE: &str = "discord.accounts";
pub const START_PATH: &str = "/v1/discord/start";
pub const CALLBACK_PATH: &str = "/v1/discord/callback";
pub const ACCOUNT_PATH: &str = "/v1/discord";

/// A Discord user ID: 1 to 20 decimal digits, no leading zero.
pub fn is_user_id(text: &str) -> bool {
    !text.is_empty()
        && text.len() <= 20
        && !text.starts_with('0')
        && text.bytes().all(|byte| byte.is_ascii_digit())
}

/// Discord's epoch, the first second of 2015, in Unix milliseconds.
const DISCORD_EPOCH_MS: u64 = 1_420_070_400_000;

/// When the Discord account `user_id` was made (Unix seconds): a snowflake's
/// top 42 bits are milliseconds since Discord's epoch.
pub fn created_at(user_id: &str) -> Option<u64> {
    if !is_user_id(user_id) {
        return None;
    }
    let snowflake: u64 = user_id.parse().ok()?;
    Some(((snowflake >> 22) + DISCORD_EPOCH_MS) / 1000)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn user_ids_are_snowflakes() {
        assert!(is_user_id("274220342558756145"));
        for text in [
            "",
            "0123",
            "27422034255875614a",
            "123456789012345678901",
            "discorduser@example.com",
        ] {
            assert!(!is_user_id(text), "{text}");
        }
    }

    #[test]
    fn an_account_is_as_old_as_its_snowflake_says() {
        // Discord's own documented example: 2016-04-30 11:18:25.796 UTC.
        assert_eq!(created_at("175928847299117063"), Some(1_462_015_105));
        assert_eq!(created_at("Ember"), None);
    }
}
