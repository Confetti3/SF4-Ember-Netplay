//! `rooms.door`: what the door of a public room checks (`crate::moderation::admit`).
use serde::{Deserialize, Serialize};

pub(super) fn checked() -> Option<PublicDoor> {
    Some(PublicDoor {
        discord_min_age_days: discord_min_age_days(),
    })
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
