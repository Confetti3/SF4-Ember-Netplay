//! Which game a request is about. A bridge serves one game's players
//! (`rooms.game`, `usf4` when absent; SFV Ember's own bridge sets `sfv`), and
//! a request that names no game is about that game, in a query and in a body
//! alike, so an old client of SF4 Ember's bridge is answered as it always
//! was. A game the request names is parsed into a `Game` where it is read,
//! so an unknown one is refused with the bridge's own error. `/v1/assignments`
//! and a friends sync are the exception (`lenient`): a name outside Ember's
//! games is accepted as a presence/activity label, with no list and no roster
//! check. A friends-bridge caller whose Ember last said which game it is for
//! is still `friends::Classes::of`.
use ember_protocol::game::Game;

use crate::{
    AppState,
    error::{ApiFailure, Result},
    online::ActivityGame,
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

    /// This query read leniently (`lenient`): a name outside Ember's games is
    /// a valid request with no Ember game, kept as a presence/activity label.
    pub fn lenient(&self, state: &AppState) -> LenientGame<'_> {
        lenient(state, self.game.as_deref())
    }
}

/// A game a request names where a name outside Ember's games is still valid
/// as a presence/activity label rather than a refusal. `/v1/assignments`
/// answers such a name the empty list, and a friends sync keeps it as the
/// game its player is in.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum LenientGame<'a> {
    /// One of Ember's games: typed, with its list and its roster check.
    Ember(Game),
    /// A name outside Ember's games (SFxT's, a newer game's): a presence
    /// label only, with no list and no roster check.
    Other(&'a str),
}

/// The game a request names where a name outside Ember's games is a valid
/// presence label: `named`'s strict reading keeps the refusal for every other
/// route. An absent name is the bridge's own game, as `named` reads it.
pub fn lenient<'a>(state: &AppState, text: Option<&'a str>) -> LenientGame<'a> {
    match text {
        None => LenientGame::Ember(of_bridge(state)),
        Some(name) => match named(state, Some(name)) {
            Ok(game) => LenientGame::Ember(game),
            Err(_) => LenientGame::Other(name),
        },
    }
}

impl<'a> LenientGame<'a> {
    /// The Ember game this names, if it is one: `/v1/assignments` lists its
    /// matches, and a friends sync checks its main against its roster.
    pub fn ember(self) -> Option<Game> {
        match self {
            Self::Ember(game) => Some(game),
            Self::Other(_) => None,
        }
    }

    /// The game label a presence record keeps: the protocol's name for an
    /// Ember game, the name given for another.
    pub fn label(self) -> &'a str {
        match self {
            Self::Ember(game) => game.as_str(),
            Self::Other(name) => name,
        }
    }

    /// The product online activity counts this name under. A name no product
    /// has (`xyz`) counts nothing; `sfxt` counts as SFxT.
    pub fn activity(self) -> Option<ActivityGame> {
        match self {
            Self::Ember(game) => Some(game.into()),
            Self::Other(name) => ActivityGame::parse(name),
        }
    }

    /// A main is checked against the roster of an Ember game only; a presence
    /// label outside Ember's games has no roster.
    pub fn check_main(self, main: Option<u8>) -> Result<()> {
        match self {
            Self::Ember(game) => crate::game::check_main(game, main),
            Self::Other(_) => Ok(()),
        }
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
