//! Which game a request is about. A bridge serves one game's players
//! (`rooms.game`, `usf4` when absent; SFV Ember's own bridge sets `sfv`), and
//! a request that names no game is about that game, so an old client of SF4
//! Ember's bridge is answered as it always was. The one exception is a
//! friends-bridge caller whose Ember last said which game it is for
//! (`friends::Classes::of`).
use ember_protocol::game::{DEFAULT_GAME, info, roster};

use crate::{
    AppState,
    error::{ApiFailure, Result},
};

/// The game this bridge's players play (`rooms.game`; USF4's without public
/// rooms): the game of a request that names none, and the roster a saved
/// main is checked against (`check_main`).
pub fn of_bridge(state: &AppState) -> String {
    state
        .config
        .rooms
        .as_ref()
        .map_or_else(|| DEFAULT_GAME.to_owned(), |rooms| rooms.game.clone())
}

/// The game a request is about: the one it names, which must be a known
/// game, else the bridge's own (`of_bridge`).
pub fn requested(state: &AppState, named: Option<&str>) -> Result<String> {
    match named {
        None => Ok(of_bridge(state)),
        Some(game) if info(game).is_some() => Ok(game.to_owned()),
        Some(_) => Err(ApiFailure::invalid("game is not a known game.")),
    }
}

/// A route's `?game=`, read with `requested`.
#[derive(serde::Deserialize)]
pub struct GameQuery {
    /// The game meant; the bridge's own when absent.
    #[serde(default)]
    pub(crate) game: Option<String>,
}

/// A main fighter a player saves or syncs, checked against `game`'s roster
/// (`game::roster`): the protocol's own check takes any game's fighter index,
/// up to `levels::MAX_FIGHTERS`, so the game's is checked here, where it is
/// stored.
pub fn check_main(game: &str, main: Option<u8>) -> Result<()> {
    if main.is_some_and(|main| main >= roster(game)) {
        return Err(ember_protocol::Error::InvalidField("main").into());
    }
    Ok(())
}
