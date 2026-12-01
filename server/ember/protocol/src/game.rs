//! The games Ember's bridges and room hosts know: one table says, for each,
//! its key, the size of its roster and the Steam app its players own. Every
//! per-game fact is read from it (`info`), so a game is added in one place.
//! The keys are also in `server/ember-rooms/src/config.rs` (`GAMES`, a
//! separate crate; keep them equal) and `matches::Game` (a test keeps them
//! equal).
use crate::{Error, Result};

/// What Ember knows of one game.
#[derive(Debug, PartialEq, Eq)]
pub struct GameInfo {
    /// The key a message names the game by.
    pub key: &'static str,
    /// How many fighters its roster has: a fighter index of the game (a
    /// counted game's `[winner, loser]`, a saved or synced main) is below it.
    /// Every roster is within `levels::MAX_FIGHTERS`.
    pub roster: u8,
    /// The Steam app its players own, which a Steam ticket proved for one of
    /// them is for (`steam::Proof`).
    pub steam_app: u32,
}

/// Ultra Street Fighter IV, SF4 Ember's: fighters 0 to 43.
pub const USF4: GameInfo = GameInfo {
    key: "usf4",
    roster: 44,
    steam_app: 45760,
};
/// Street Fighter V, SFV Ember's: its select screen's 45, 0 to 44.
pub const SFV: GameInfo = GameInfo {
    key: "sfv",
    roster: 45,
    steam_app: 310_950,
};

/// The games public rooms are kept apart by. A room, a create and a ticket
/// request each name one; a room is listed, joined and rated only within its
/// game.
pub const TABLE: [&GameInfo; 2] = [&USF4, &SFV];
/// The keys of `TABLE`, in its order.
pub const GAMES: [&str; 2] = [USF4.key, SFV.key];
/// The game of every message that names none: SF4 Ember's. It is written
/// only when another game is meant, so every message about an SF4 room is
/// what it was before games existed.
pub const DEFAULT_GAME: &str = USF4.key;
pub const SFV_GAME: &str = SFV.key;

/// The game `key` names, if it is one.
pub fn info(key: &str) -> Option<&'static GameInfo> {
    TABLE.into_iter().find(|game| game.key == key)
}

/// The game whose players own Steam app `app`, if any.
pub fn of_steam_app(app: u32) -> Option<&'static GameInfo> {
    TABLE.into_iter().find(|game| game.steam_app == app)
}

/// Whether `game` is one of `GAMES`.
pub fn is_game(game: &str) -> bool {
    info(game).is_some()
}

/// How many fighters `game`'s roster has. A game outside `GAMES` has none: a
/// caller checks `is_game` (or `check_game`) first.
pub fn roster(game: &str) -> u8 {
    info(game).map_or(0, |game| game.roster)
}

/// `DEFAULT_GAME`, for a field that is absent.
pub fn default_game() -> String {
    DEFAULT_GAME.to_owned()
}

/// Whether a `game` field is the default, and so left out.
pub fn is_default_game(game: &str) -> bool {
    game == DEFAULT_GAME
}

/// `game` is a key of `GAMES`.
pub fn check_game(game: &str) -> Result<()> {
    if is_game(game) {
        Ok(())
    } else {
        Err(Error::InvalidField("game"))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_games_are_sf4_by_default_and_sfv() {
        assert_eq!(GAMES, ["usf4", "sfv"]);
        assert_eq!(roster("usf4"), 44);
        assert_eq!(roster("sfv"), 45);
        assert!(
            TABLE
                .iter()
                .all(|game| game.roster <= crate::levels::MAX_FIGHTERS)
        );
        assert_eq!(DEFAULT_GAME, "usf4");
        for game in GAMES {
            assert!(is_game(game), "{game}");
        }
        for other in ["", "USF4", "sf4", "sfv ", "sf6"] {
            assert!(!is_game(other), "{other}");
            assert_eq!(roster(other), 0, "{other}");
        }
        assert_eq!(default_game(), DEFAULT_GAME);
    }

    #[test]
    fn each_game_has_its_own_steam_app() {
        assert_eq!((USF4.steam_app, SFV.steam_app), (45760, 310_950));
        assert_eq!(of_steam_app(45760), Some(&USF4));
        assert_eq!(of_steam_app(310_950), Some(&SFV));
        assert_eq!(of_steam_app(440), None);
    }
}
