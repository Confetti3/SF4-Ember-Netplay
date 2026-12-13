//! Moderation, the people side (docs/design/MODERATION.md): the players a
//! public room admitted, finding a player by name, and the reports players
//! file on each other. `moderation` holds the cases these lead to.
use serde::{Deserialize, Serialize};

use crate::{cards::is_card_token, moderation::ReasonCode, play::is_hex};

/// The `reports` capabilities feature: the bridge takes `REPORTS_PATH`.
pub const FEATURE: &str = "reports";

/// `POST` with `Report`, from the game: the session player reports another
/// player of a public room both were admitted to. Answered 204, and the same
/// for a second report of that player in that room. `GET`: the open reports,
/// for moderators (`ReportQueue`).
pub const REPORTS_PATH: &str = "/v1/moderation/reports";
/// `POST` with `Dismissal`: a moderator sets aside a player's open reports.
pub const DISMISS_PATH: &str = "/v1/moderation/reports/dismiss";
/// `GET` with `?q=`: players by Ember ID, Discord user ID, Steam ID or the
/// start of a name (`FoundPlayers`), for moderators.
pub const PLAYERS_PATH: &str = "/v1/moderation/players";

/// `/v1/moderation/rooms/{room_id}/players`: who the room admitted
/// (`AdmittedPlayers`), for moderators.
pub fn admitted_path(room_id: &str) -> String {
    format!("/v1/moderation/rooms/{room_id}/players")
}

/// `details.reason` of a report the bridge refuses because the room did not
/// admit both players lately.
pub const NOT_TOGETHER: &str = "not_together";

/// The shortest search a moderator makes by name.
pub const MIN_QUERY_BYTES: usize = 2;
/// The longest.
pub const MAX_QUERY_BYTES: usize = 64;

/// One player's report of another. The reported player is named by the card
/// token the room shows of them: members never learn each other's Ember IDs.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Report {
    pub room_id: String,
    pub card: String,
    pub reason_code: ReasonCode,
}

impl Report {
    pub fn check(&self) -> crate::Result<()> {
        if !is_hex(&self.room_id, 32) {
            return Err(crate::Error::InvalidField("room_id"));
        }
        if !is_card_token(&self.card) {
            return Err(crate::Error::InvalidField("card"));
        }
        Ok(())
    }
}

/// One player as a moderator's list shows them.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Person {
    pub ember_id: String,
    /// The name on their card, when they have one.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub name: Option<String>,
    /// The Discord account connected to the Ember ID now.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub discord: Option<String>,
    /// That account's username when it was connected.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub discord_name: Option<String>,
    /// The Steam account the Ember ID proved last (`steam::is_steam_id`).
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub steam: Option<String>,
    /// Whether a case is in force on them now.
    pub in_force: bool,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct FoundPlayers {
    pub players: Vec<Person>,
}

/// A player a room admitted, and when last (Unix seconds).
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Admitted {
    pub player: Person,
    pub admitted_at: u64,
}

/// `GET admitted_path`: newest first. Being admitted is not being there now.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct AdmittedPlayers {
    pub players: Vec<Admitted>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ReasonCount {
    pub reason_code: ReasonCode,
    pub count: u32,
}

/// The open reports of one player.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Reported {
    pub player: Person,
    /// How many players reported them, and in how many reports.
    pub reporters: u32,
    pub reports: u32,
    /// The newest report's time (Unix seconds) and room.
    pub latest_at: u64,
    pub room_id: String,
    /// The reasons given, the most frequent first.
    pub reasons: Vec<ReasonCount>,
}

/// `GET REPORTS_PATH`: the players with open reports, the most reported
/// first.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ReportQueue {
    pub reported: Vec<Reported>,
}

/// The body of `POST DISMISS_PATH`: whose open reports, and why nothing
/// follows from them.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Dismissal {
    pub ember_id: String,
    pub reason: String,
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_report_names_a_room_and_a_card() {
        let report = |room_id: &str, card: &str| Report {
            room_id: room_id.into(),
            card: card.into(),
            reason_code: ReasonCode::Spam,
        };
        let room = "0123456789abcdef0123456789abcdef";
        assert!(report(room, "c1.abc-_9").check().is_ok());
        assert!(report("room", "c1.abc").check().is_err());
        assert!(report(room, "abc").check().is_err());
        assert!(report(room, "c1.").check().is_err());
    }
}
