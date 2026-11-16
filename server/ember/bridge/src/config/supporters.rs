//! `discord.supporters`: the Discord role whose holders get the Ember
//! Supporter mark on their card (`crate::supporters`). Off when absent.
use std::time::Duration;

use ember_protocol::discord::is_user_id;
use serde::{Deserialize, Serialize};

/// Minutes between syncs, by default and at the fewest and most a
/// configuration may ask. The most leaves several tries before the last good
/// set goes stale (`supporters::STALE_SECS`).
pub const DEFAULT_REFRESH_MINUTES: u64 = 15;
pub const MIN_REFRESH_MINUTES: u64 = 5;
pub const MAX_REFRESH_MINUTES: u64 = 240;

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct SupporterRole {
    /// Ember's Discord server, which the app's bot has joined.
    pub guild_id: String,
    /// The role whose holders are marked.
    pub role_id: String,
    /// `false` turns the sync and the mark off and keeps the rest.
    #[serde(default = "on")]
    pub enabled: bool,
    /// How often the role is read again.
    #[serde(default = "default_refresh_minutes")]
    pub refresh_minutes: u64,
}

fn on() -> bool {
    true
}

fn default_refresh_minutes() -> u64 {
    DEFAULT_REFRESH_MINUTES
}

impl SupporterRole {
    pub fn validate(&self) -> Result<(), String> {
        if !is_user_id(&self.guild_id) || !is_user_id(&self.role_id) {
            return Err("discord.supporters needs the numeric guild_id and role_id".into());
        }
        if !(MIN_REFRESH_MINUTES..=MAX_REFRESH_MINUTES).contains(&self.refresh_minutes) {
            return Err(format!(
                "discord.supporters.refresh_minutes must be {MIN_REFRESH_MINUTES} to {MAX_REFRESH_MINUTES}"
            ));
        }
        Ok(())
    }

    pub fn refresh(&self) -> Duration {
        Duration::from_secs(self.refresh_minutes * 60)
    }
}

#[cfg(test)]
mod tests {
    use serde_json::json;

    use super::*;

    fn parse(value: serde_json::Value) -> Result<SupporterRole, String> {
        let role: SupporterRole =
            serde_json::from_value(value).map_err(|error| error.to_string())?;
        role.validate()?;
        Ok(role)
    }

    #[test]
    fn a_role_is_on_every_fifteen_minutes_unless_it_says_otherwise() {
        let role = parse(json!({ "guild_id": "1552161433435897877",
                                 "role_id": "1553295869262958653" }))
        .unwrap();
        assert!(role.enabled);
        assert_eq!(role.refresh(), Duration::from_secs(15 * 60));
        let role = parse(json!({ "guild_id": "1", "role_id": "2", "enabled": false,
                                 "refresh_minutes": 240 }))
        .unwrap();
        assert!(!role.enabled);
        assert_eq!(role.refresh(), Duration::from_secs(4 * 3600));
    }

    #[test]
    fn a_role_names_discord_ids_and_a_sane_interval() {
        for bad in [
            json!({ "guild_id": "", "role_id": "2" }),
            json!({ "guild_id": "1", "role_id": "Ember Supporter" }),
            json!({ "guild_id": "1", "role_id": "02" }),
            json!({ "guild_id": "1", "role_id": "2", "refresh_minutes": 4 }),
            json!({ "guild_id": "1", "role_id": "2", "refresh_minutes": 241 }),
            json!({ "guild_id": "1", "role_id": "2", "token": "x" }),
            json!({ "guild_id": "1" }),
        ] {
            assert!(parse(bad.clone()).is_err(), "{bad}");
        }
    }
}
