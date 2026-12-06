//! Points for private rooms (docs/design/FIGHTER_LEVELS.md, "Private rooms"):
//! each of a game's two players reports the game as their own game saw it, and
//! the bridge counts it only when both reports agree. No host vouches for a
//! private room, so one report alone counts nothing, whoever sends it.
//!
//! A bridge that counts them lists [`PRIVATE_GAMES_FEATURE`]; a build reports
//! only to such a bridge, and an older one answers 404.
use serde::{Deserialize, Serialize};

use crate::{Error, Result, game::Game, levels::MAX_FIGHTERS, play::is_hex};

/// The capability of a bridge that counts private rooms' games.
pub const PRIVATE_GAMES_FEATURE: &str = "points_private_games";
/// `POST` a `PrivateGameReport`, answered with a `PrivateGameAnswer`.
pub const PRIVATE_GAMES_PATH: &str = "/v1/points/private-games";
/// The highest table number a room has (a room has at most 8 tables).
pub const MAX_PRIVATE_TABLE: u8 = 7;
/// The most games before one in its battle (`MaximumGameInBattle`,
/// `src/common/SkillBadge.hxx`).
pub const MAX_PRIVATE_GAME: u32 = 1000;

/// One player's report of a game they played in a private room, 1v1. The
/// game is named by what both players' rooms share: the room's random
/// identity, its epoch, the table, the table's set and the game of that set.
/// Seats are 0 (player 1) and 1 (player 2). It names the reporter's game too:
/// a bridge counts only its own game's (an SFxT game sent to SF4's bridge is
/// refused, not counted as USF4's).
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct PrivateGameReport {
    /// The game the room played; left out for USF4 (`Game::is_default`).
    #[serde(default, skip_serializing_if = "Game::is_default")]
    pub game: Game,
    /// The room's random identity, 32 lowercase hex digits.
    pub room: String,
    pub epoch: u64,
    pub table: u8,
    pub generation: u64,
    /// The games before this one in its battle (0 for the first).
    #[serde(default)]
    pub number: u32,
    /// The seat the reporter played.
    pub seat: u8,
    /// The seat that won.
    pub winner: u8,
    /// Player 1's and player 2's fighters, when the room knew both.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub fighters: Option<[u8; 2]>,
}

impl PrivateGameReport {
    pub fn check(&self) -> Result<()> {
        if !is_hex(&self.room, 32) {
            return Err(Error::InvalidField("room"));
        }
        if self.table > MAX_PRIVATE_TABLE {
            return Err(Error::InvalidField("table"));
        }
        if self.generation == 0 {
            return Err(Error::InvalidField("generation"));
        }
        if self.number > MAX_PRIVATE_GAME {
            return Err(Error::InvalidField("number"));
        }
        if self.seat > 1 {
            return Err(Error::InvalidField("seat"));
        }
        if self.winner > 1 {
            return Err(Error::InvalidField("winner"));
        }
        if self
            .fighters
            .is_some_and(|fighters| fighters.iter().any(|&fighter| fighter >= MAX_FIGHTERS))
        {
            return Err(Error::InvalidField("fighters"));
        }
        Ok(())
    }
}

/// What became of a report.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "outcome", rename_all = "snake_case")]
pub enum PrivateGameAnswer {
    /// The first report of the game: it waits for the other player's.
    Waiting {},
    /// Both reports agreed and the game was counted: it earned points.
    Counted {},
    /// Both reports agreed, but the pair's sitting was past its cap
    /// (`FULL_REPEATS`): the game is closed and earned nothing.
    Capped {},
    /// Both reports came and disagreed, or came from one account: nothing
    /// counts, and the game is closed.
    Disagreed {},
    /// The game was closed already: a report sent again, or a third one.
    Closed {},
}

#[cfg(test)]
mod tests {
    use super::*;

    fn report() -> PrivateGameReport {
        PrivateGameReport {
            game: Game::Sfxt,
            room: "0123456789abcdef0123456789abcdef".into(),
            epoch: 3,
            table: 0,
            generation: 7,
            number: 0,
            seat: 0,
            winner: 1,
            fighters: Some([4, 12]),
        }
    }

    #[test]
    fn a_report_reads_as_it_is_written() {
        let text = serde_json::to_string(&report()).unwrap();
        assert_eq!(
            text,
            r#"{"game":"sfxt","room":"0123456789abcdef0123456789abcdef","epoch":3,"table":0,"generation":7,"number":0,"seat":0,"winner":1,"fighters":[4,12]}"#
        );
        assert_eq!(serde_json::from_str::<PrivateGameReport>(&text).unwrap(), report());
        assert!(report().check().is_ok());
        let unknown = text.replace("\"number\"", "\"extra\":1,\"number\"");
        assert!(serde_json::from_str::<PrivateGameReport>(&unknown).is_err());
        // USF4's reports leave the game out, as every message does.
        let usf4 = PrivateGameReport {
            game: Game::Usf4,
            ..report()
        };
        let text = serde_json::to_string(&usf4).unwrap();
        assert!(text.starts_with(r#"{"room":"#), "{text}");
        assert_eq!(serde_json::from_str::<PrivateGameReport>(&text).unwrap(), usf4);
    }

    #[test]
    fn a_report_outside_its_limits_is_refused() {
        let refused = |change: fn(&mut PrivateGameReport), field: &'static str| {
            let mut bad = report();
            change(&mut bad);
            assert_eq!(bad.check(), Err(Error::InvalidField(field)), "{field}");
        };
        refused(|r| r.room = "0123456789ABCDEF0123456789ABCDEF".into(), "room");
        refused(|r| { r.room.pop(); }, "room");
        refused(|r| r.table = 8, "table");
        refused(|r| r.generation = 0, "generation");
        refused(|r| r.number = MAX_PRIVATE_GAME + 1, "number");
        refused(|r| r.seat = 2, "seat");
        refused(|r| r.winner = 2, "winner");
        refused(|r| r.fighters = Some([0, MAX_FIGHTERS]), "fighters");
    }

    #[test]
    fn answers_name_their_outcome() {
        for (answer, text) in [
            (PrivateGameAnswer::Waiting {}, r#"{"outcome":"waiting"}"#),
            (PrivateGameAnswer::Counted {}, r#"{"outcome":"counted"}"#),
            (PrivateGameAnswer::Capped {}, r#"{"outcome":"capped"}"#),
            (PrivateGameAnswer::Disagreed {}, r#"{"outcome":"disagreed"}"#),
            (PrivateGameAnswer::Closed {}, r#"{"outcome":"closed"}"#),
        ] {
            assert_eq!(serde_json::to_string(&answer).unwrap(), text);
            assert_eq!(serde_json::from_str::<PrivateGameAnswer>(text).unwrap(), answer);
        }
    }
}
