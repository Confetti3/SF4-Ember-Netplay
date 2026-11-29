//! `rooms.door`: what the door of a public room checks (`crate::moderation::admit`).
use serde::{Deserialize, Deserializer, Serialize};

/// Reads `rooms.door`, which a `bridge.json` with public rooms must state:
/// `null` lets every player in, an object turns the checks on. Neither is
/// assumed: a missing key would be read as `null` by a plain `Option`, or as
/// the checks by a default, and either way a tool that rewrites the `rooms`
/// block would silently decide who gets into public rooms. A missing key is
/// "missing field `door`", so the bridge does not start on such a file.
pub(super) fn stated<'de, D: Deserializer<'de>>(
    deserializer: D,
) -> Result<Option<PublicDoor>, D::Error> {
    Option::deserialize(deserializer)
}

/// The checks at the door of public rooms: the code of conduct, an account
/// the door takes (`accounts`), then the player's cases. `{}` takes a proved
/// Steam account or a Discord account 7 days old.
#[derive(Clone, Copy, Debug, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct PublicDoor {
    /// How old, in days, a connected Discord account must be to open the
    /// door. `null` takes no Discord account, for a bridge that does not
    /// connect Discord or asks for Steam alone.
    #[serde(default = "discord_min_age_days")]
    pub discord_min_age_days: Option<u64>,
    /// Whether the Steam account the game proved (`steam::PROOF_PATH`) opens
    /// the door while the proof has not lapsed. The bridge then lists
    /// `steam.proof`, so the game sends its ticket.
    #[serde(default = "steam")]
    pub steam: bool,
}

fn discord_min_age_days() -> Option<u64> {
    Some(7)
}

fn steam() -> bool {
    true
}

impl PublicDoor {
    /// Which accounts open the door; `None` when it asks for none and
    /// everyone who accepted the code of conduct goes in.
    pub fn accounts(self) -> Option<Accounts> {
        match (self.discord_min_age_days, self.steam) {
            (Some(min_age_days), true) => Some(Accounts::SteamOrDiscord { min_age_days }),
            (Some(min_age_days), false) => Some(Accounts::Discord { min_age_days }),
            (None, true) => Some(Accounts::Steam),
            (None, false) => None,
        }
    }
}

/// The accounts a door that asks for one takes (docs/design/STEAM_PROOF.md,
/// "The door"); any one of them opens it. Each says its own refusal when the
/// player holds none (`moderation::admit`), and a case then holds the
/// player's accounts as well as the Ember ID (`moderation::cases_follow`).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Accounts {
    /// A proved Steam account, or a Discord account `min_age_days` old.
    SteamOrDiscord { min_age_days: u64 },
    /// A Discord account `min_age_days` old.
    Discord { min_age_days: u64 },
    /// A proved Steam account.
    Steam,
}

impl Accounts {
    /// Whether a proved Steam account opens the door.
    pub fn steam(self) -> bool {
        matches!(self, Self::SteamOrDiscord { .. } | Self::Steam)
    }

    /// How old a Discord account that opens the door must be, in days, when
    /// one does.
    pub fn discord_min_age_days(self) -> Option<u64> {
        match self {
            Self::SteamOrDiscord { min_age_days } | Self::Discord { min_age_days } => {
                Some(min_age_days)
            }
            Self::Steam => None,
        }
    }
}

#[cfg(test)]
mod tests {
    use serde_json::json;

    use super::Accounts;
    use crate::config::Rooms;

    fn rooms(value: serde_json::Value) -> Result<Rooms, serde_json::Error> {
        serde_json::from_value(value)
    }

    #[test]
    fn a_rooms_block_must_say_what_the_door_checks() {
        let url = "http://127.0.0.1:47840";
        let missing = rooms(json!({ "supervisor_url": url })).unwrap_err();
        assert!(
            missing.to_string().contains("missing field `door`"),
            "{missing}"
        );
        let open = rooms(json!({ "supervisor_url": url, "door": null })).unwrap();
        assert!(open.door.is_none());
        let checked = rooms(json!({ "supervisor_url": url, "door": {} })).unwrap();
        let door = checked.door.unwrap();
        assert_eq!((door.discord_min_age_days, door.steam), (Some(7), true));
    }

    /// The four doors of STEAM_PROOF.md's table.
    #[test]
    fn the_two_settings_name_the_accounts_the_door_takes() {
        let url = "http://127.0.0.1:47840";
        for (door, accounts) in [
            (
                json!({}),
                Some(Accounts::SteamOrDiscord { min_age_days: 7 }),
            ),
            (
                json!({ "discord_min_age_days": 3, "steam": false }),
                Some(Accounts::Discord { min_age_days: 3 }),
            ),
            (
                json!({ "discord_min_age_days": null }),
                Some(Accounts::Steam),
            ),
            (
                json!({ "discord_min_age_days": null, "steam": false }),
                None,
            ),
        ] {
            let read = rooms(json!({ "supervisor_url": url, "door": door })).unwrap();
            assert_eq!(read.door.unwrap().accounts(), accounts, "{door}");
        }
        assert!(Accounts::Steam.steam());
        assert!(!Accounts::Discord { min_age_days: 7 }.steam());
        assert_eq!(Accounts::Steam.discord_min_age_days(), None);
        assert!(rooms(json!({ "supervisor_url": url, "door": { "steam": "yes" } })).is_err());
    }
}
