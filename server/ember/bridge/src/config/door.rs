//! `rooms.door`: what the door of a public room checks (`crate::moderation::admit`).
use ember_protocol::rooms::{ACCOUNT_REQUIRED, DISCORD_REQUIRED, STEAM_REQUIRED};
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
/// the door takes (`accounts`), then the player's cases. Read from the two
/// settings `bridge.json` states (`Settings`); every reader goes through
/// `accounts`.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(from = "Settings", into = "Settings")]
pub struct PublicDoor {
    accounts: Option<Accounts>,
}

impl PublicDoor {
    /// A door that takes `accounts`, or asks for none.
    pub fn taking(accounts: Option<Accounts>) -> Self {
        Self { accounts }
    }

    /// Which accounts open the door; `None` when it asks for none and
    /// everyone who accepted the code of conduct goes in.
    pub fn accounts(self) -> Option<Accounts> {
        self.accounts
    }
}

/// `rooms.door` as `bridge.json` states it. `{}` takes a proved Steam
/// account or a Discord account 7 days old.
#[derive(Clone, Copy, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
struct Settings {
    /// How old, in days, a connected Discord account must be to open the
    /// door. `null` takes no Discord account, for a bridge that does not
    /// connect Discord or asks for Steam alone.
    #[serde(default = "discord_min_age_days")]
    discord_min_age_days: Option<u64>,
    /// Whether the Steam account the game proved (`steam::PROOF_PATH`) opens
    /// the door while the proof has not lapsed. The bridge then lists
    /// `steam.proof`, so the game sends its ticket.
    #[serde(default = "steam")]
    steam: bool,
}

fn discord_min_age_days() -> Option<u64> {
    Some(7)
}

fn steam() -> bool {
    true
}

/// The four rows of STEAM_PROOF.md's table.
impl From<Settings> for PublicDoor {
    fn from(settings: Settings) -> Self {
        let accounts = match (settings.discord_min_age_days, settings.steam) {
            (Some(min_age_days), true) => Some(Accounts::SteamOrDiscord { min_age_days }),
            (Some(min_age_days), false) => Some(Accounts::Discord { min_age_days }),
            (None, true) => Some(Accounts::Steam),
            (None, false) => None,
        };
        Self { accounts }
    }
}

impl From<PublicDoor> for Settings {
    fn from(door: PublicDoor) -> Self {
        let (discord_min_age_days, steam) = match door.accounts {
            Some(Accounts::SteamOrDiscord { min_age_days }) => (Some(min_age_days), true),
            Some(Accounts::Discord { min_age_days }) => (Some(min_age_days), false),
            Some(Accounts::Steam) => (None, true),
            None => (None, false),
        };
        Self {
            discord_min_age_days,
            steam,
        }
    }
}

/// The accounts a door that asks for one takes (docs/design/STEAM_PROOF.md,
/// "The door"); any one of them opens it (`moderation::admit`), and a case
/// then holds the player's accounts as well as the Ember ID
/// (`moderation::cases_follow`).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Accounts {
    /// A proved Steam account, or a Discord account `min_age_days` old.
    SteamOrDiscord { min_age_days: u64 },
    /// A Discord account `min_age_days` old.
    Discord { min_age_days: u64 },
    /// A proved Steam account.
    Steam,
}

/// Why the door turns a player away, and what it tells them.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Refusal {
    /// `details.reason`, one of `ember_protocol::rooms`'s.
    pub reason: &'static str,
    pub message: &'static str,
}

impl Accounts {
    /// The refusal of a player who holds none of these accounts.
    pub fn none_held(self) -> Refusal {
        match self {
            Self::SteamOrDiscord { .. } => Refusal {
                reason: ACCOUNT_REQUIRED,
                message: "Public rooms need your Steam account or a connected Discord account.",
            },
            Self::Discord { .. } => Refusal {
                reason: DISCORD_REQUIRED,
                message: "Public rooms need a connected Discord account.",
            },
            Self::Steam => Refusal {
                reason: STEAM_REQUIRED,
                message: "Public rooms need your Steam account: start the game through Steam.",
            },
        }
    }
}

#[cfg(test)]
mod tests {
    use serde_json::json;

    use super::{Accounts, PublicDoor};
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
        assert_eq!(
            checked.door.unwrap().accounts(),
            Some(Accounts::SteamOrDiscord { min_age_days: 7 })
        );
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
            let read = read.door.unwrap();
            assert_eq!(read.accounts(), accounts, "{door}");
            // Written back, it reads the same.
            let written = serde_json::to_value(read).unwrap();
            assert_eq!(serde_json::from_value::<PublicDoor>(written).unwrap(), read);
        }
        assert!(rooms(json!({ "supervisor_url": url, "door": { "steam": "yes" } })).is_err());
    }
}
