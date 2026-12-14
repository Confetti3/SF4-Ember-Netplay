//! Which game a request is about. A bridge serves one game's players
//! (`rooms.game`, `usf4` when absent; SFV Ember's own bridge sets `sfv`), and
//! a request that names no game is about that game, in a query and in a body
//! alike, so an old client of SF4 Ember's bridge is answered as it always
//! was. A game the request names is parsed into a `Game` where it is read,
//! so an unknown one never gets this far. The one exception is a friends
//! sync, whose game is open text (`named`), and a friends-bridge caller
//! whose Ember last said which game it is for (`friends::Classes::of`).
use ember_protocol::game::Game;

use crate::{
    AppState,
    error::{ApiFailure, Result},
};

/// The game this bridge's players play (`rooms.game`; USF4's without public
/// rooms): the game of a request that names none, and the roster a saved
/// main is checked against (`check_main`).
pub fn of_bridge(state: &AppState) -> Game {
    state
        .config
        .rooms
        .as_ref()
        .map_or_else(Game::default, |rooms| rooms.game)
}

/// The game whose replay files the bridge's archive takes: its explicit
/// `archive.product`, else its own game (`of_bridge`).
pub fn archive_product(state: &AppState) -> Game {
    state
        .config
        .archive
        .as_ref()
        .and_then(|archive| archive.product)
        .unwrap_or_else(|| of_bridge(state))
}

/// The game a request is about: the one it names, else the bridge's own
/// (`of_bridge`).
pub fn requested(state: &AppState, named: Option<Game>) -> Game {
    named.unwrap_or_else(|| of_bridge(state))
}

/// `requested` for a game named as open text, which must be a known game:
/// another is refused as every route has refused one ("game is not a known
/// game.", which services read).
pub fn named(state: &AppState, text: Option<&str>) -> Result<Game> {
    match text {
        None => Ok(of_bridge(state)),
        Some(text) => Game::of(text).map_err(|_| ApiFailure::invalid("game is not a known game.")),
    }
}

/// A route's `?game=`. It is read as text and resolved with `named`, so a
/// game outside the table is refused with the bridge's own error ("game is
/// not a known game.") rather than the query extractor's.
#[derive(serde::Deserialize)]
pub struct GameQuery {
    /// The game meant; the bridge's own when absent.
    #[serde(default)]
    game: Option<String>,
}

impl GameQuery {
    /// The game this query means (`named`).
    pub fn game(&self, state: &AppState) -> Result<Game> {
        named(state, self.game.as_deref())
    }
}

/// A main fighter a player saves or syncs, checked against `game`'s roster:
/// the protocol's own check takes any game's fighter index, up to
/// `levels::MAX_FIGHTERS`, so the game's is checked here, where it is stored.
pub fn check_main(game: Game, main: Option<u8>) -> Result<()> {
    if main.is_some_and(|main| main >= game.info().roster) {
        return Err(ember_protocol::Error::InvalidField("main").into());
    }
    Ok(())
}
