//! The games Ember's bridges and room hosts know: one enum names them and
//! `Game::info` says what each has: its roster, its Steam app, the edition its
//! sets are played in and the optional rules it takes. A message that names a
//! game is parsed into a
//! `Game`, so a game Ember does not know fails at the wire and no consumer
//! has a fallback for one. The keys are also in `server/ember-rooms/src/
//! config.rs` (`GAMES`, a separate crate whose test keeps them equal).
use serde::{Deserialize, Serialize};

use crate::{Error, Result, wire_enum::wire_enum};

wire_enum! {
    serde
    /// A game Ember serves: the game of a public room, a ranking, a card, an
    /// organised match, lobby or tournament, and of a Steam ticket.
    #[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash, Serialize, Deserialize)]
    pub enum Game {
        /// Ultra Street Fighter IV, SF4 Ember's: every message from before
        /// games existed, and the game of one that names none. It is written
        /// only when another game is meant (`Game::is_default`), so a message
        /// about an SF4 room is what it was before games existed.
        #[default]
        Usf4 = "usf4",
        /// Street Fighter V, SFV Ember's.
        Sfv = "sfv",
        /// Street Fighter X Tekken, SFxT Ember's.
        Sfxt = "sfxt",
    }
}

/// What Ember knows of one game.
#[derive(Debug, PartialEq, Eq)]
pub struct GameInfo {
    /// How many fighters its roster has: a fighter index of the game (a
    /// counted game's `[winner, loser]`, a saved or synced main) is below it.
    /// Every roster is within `levels::MAX_FIGHTERS`.
    pub roster: u8,
    /// The Steam app its players own, which a Steam ticket proved for one of
    /// them is for (`steam::Proof`). A proof opens only its own game's rooms
    /// and a bridge's door asks for it only when its configuration says so;
    /// SFxT is delisted and many of its players have no Steam copy, so its
    /// bridge asks for no Steam account.
    pub steam_app: u32,
    /// The edition a set of this game must be played in, where the game has
    /// editions: USF4's sets are Ultra only. SFV and SFxT have one edition,
    /// so their sets are asked none: their `edition_policy` may be left out,
    /// and is not read when given.
    pub edition_policy: Option<&'static str>,
    /// Whether the game is played in tag teams: a private room report may
    /// name both sides' partners (`PrivateGameReport::partners`), and each
    /// partner must differ from its side's lead.
    pub tag_partners: bool,
    /// Whether a room request may carry the local Steam room key for public
    /// room account continuity (`STEAM_ROOM_FEATURE`).
    pub steam_room_key: bool,
    /// Whether a room listing asks the bridge to report when the game has
    /// open rooms only on another build (`RoomList::other_builds`).
    pub lists_other_builds: bool,
}

const USF4: GameInfo = GameInfo {
    roster: 44,
    steam_app: 45760,
    edition_policy: Some("ultra_only"),
    tag_partners: false,
    steam_room_key: false,
    lists_other_builds: false,
};
const SFV: GameInfo = GameInfo {
    roster: 45,
    steam_app: 310_950,
    edition_policy: None,
    tag_partners: false,
    steam_room_key: false,
    lists_other_builds: false,
};
/// The PC Complete Fix 1.2 roster: 38 base fighters, 12 DLC and the 5 console
/// guests. Only the count is here: a fighter's index is the game's own, which
/// SFxT Ember's game adapter defines and every client names fighters by.
const SFXT: GameInfo = GameInfo {
    roster: 55,
    steam_app: 209_120,
    edition_policy: None,
    tag_partners: true,
    steam_room_key: true,
    lists_other_builds: true,
};

impl Game {
    /// What Ember knows of this game.
    pub fn info(self) -> &'static GameInfo {
        match self {
            Self::Usf4 => &USF4,
            Self::Sfv => &SFV,
            Self::Sfxt => &SFXT,
        }
    }

    /// The game a text names, or `game`'s `InvalidField`.
    pub fn of(game: &str) -> Result<Self> {
        Self::parse(game).ok_or(Error::InvalidField("game"))
    }

    /// The game whose players own Steam app `app`, if any.
    pub fn of_steam_app(app: u32) -> Option<Self> {
        Self::ALL
            .into_iter()
            .find(|game| game.info().steam_app == app)
    }

    /// Whether this is the game of a message that names none, which leaves
    /// the field out (`serde(skip_serializing_if)`).
    pub fn is_default(&self) -> bool {
        *self == Self::default()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_games_are_sf4_by_default_then_sfv_and_sfxt() {
        assert_eq!(Game::NAMES, ["usf4", "sfv", "sfxt"]);
        assert_eq!(Game::default(), Game::Usf4);
        assert_eq!(Game::Usf4.info().roster, 44);
        assert_eq!(Game::Sfv.info().roster, 45);
        assert_eq!(Game::Sfxt.info().roster, 55);
        for game in Game::ALL {
            assert!(game.info().roster <= crate::levels::MAX_FIGHTERS);
            assert_eq!(Game::of(game.as_str()), Ok(game));
            assert_eq!(game.is_default(), game == Game::Usf4);
        }
        for other in ["", "USF4", "sf4", "sfv ", "sfxt ", "SFXT", "sf6"] {
            assert_eq!(Game::of(other), Err(Error::InvalidField("game")), "{other}");
            assert!(serde_json::from_value::<Game>(serde_json::json!(other)).is_err());
        }
    }

    #[test]
    fn each_game_has_its_own_steam_app() {
        assert_eq!(
            Game::ALL.map(|game| game.info().steam_app),
            [45760, 310_950, 209_120]
        );
        assert_eq!(Game::of_steam_app(45760), Some(Game::Usf4));
        assert_eq!(Game::of_steam_app(310_950), Some(Game::Sfv));
        assert_eq!(Game::of_steam_app(209_120), Some(Game::Sfxt));
        assert_eq!(Game::of_steam_app(440), None);
    }

    #[test]
    fn only_usf4_has_an_edition() {
        assert_eq!(Game::Usf4.info().edition_policy, Some("ultra_only"));
        assert_eq!(Game::Sfv.info().edition_policy, None);
        assert_eq!(Game::Sfxt.info().edition_policy, None);
    }

    #[test]
    fn only_sfxt_has_tag_partners_a_room_key_and_other_builds() {
        for game in [Game::Usf4, Game::Sfv] {
            let info = game.info();
            assert!(!info.tag_partners, "{game:?}");
            assert!(!info.steam_room_key, "{game:?}");
            assert!(!info.lists_other_builds, "{game:?}");
        }
        let sfxt = Game::Sfxt.info();
        assert!(sfxt.tag_partners);
        assert!(sfxt.steam_room_key);
        assert!(sfxt.lists_other_builds);
    }
}
