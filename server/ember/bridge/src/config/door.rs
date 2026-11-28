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

/// The checks at the door of public rooms: the code of conduct, the Discord
/// account, then the player's cases.
#[derive(Clone, Copy, Debug, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct PublicDoor {
    /// How old, in days, the Discord account a player connected must be to
    /// create or join a public room; such a room then always needs a
    /// connected Discord account. `null` opens public rooms without one, for
    /// a bridge that does not connect Discord.
    #[serde(default = "discord_min_age_days")]
    pub discord_min_age_days: Option<u64>,
}

fn discord_min_age_days() -> Option<u64> {
    Some(7)
}

#[cfg(test)]
mod tests {
    use serde_json::json;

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
        assert_eq!(checked.door.unwrap().discord_min_age_days, Some(7));
    }
}
