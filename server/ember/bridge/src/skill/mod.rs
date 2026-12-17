//! The hidden rating behind a player's public room class
//! (docs/design/SKILL_BADGE.md), and the fighter levels counted beside it
//! (docs/design/FIGHTER_LEVELS.md, `points`).
//!
//! Public room hosts report each game they saw won; the bridge counts it
//! here, once, between the two players' Discord accounts. An Ember ID costs
//! nothing to replace, a Discord account does, so the rating and the levels
//! belong to the account and follow it to whichever Ember ID it is connected
//! to. A game with a fighter who has no Discord account counts for neither.
//! A game with a fighter whose account does not take part (`ranking`) still
//! counts toward the pair's sitting and record and earns points; it moves no
//! rating. Only the class (`SkillBadge`) ever leaves the bridge: inside room
//! tickets, on the player's own standing and on the ranking board. The points
//! read the two classes of a game and nothing else of the rating: a win earns
//! its bonus point only against the same class or a higher one
//! (`levels::class_bonus`).
//!
//! Each game a public room can be for (`ember_protocol::rooms::GAMES`) has
//! its own ratings, sittings and choices (migration 058): a room's games are
//! rated in its game's rating, and a class, a standing and a board are one
//! game's. The rules and the class ranges are the same for every game. The
//! points, the pair records and the award counters carry no game: a bridge
//! counts them for the games it rates, which is one game per bridge today
//! (SFV Ember has a bridge and database of its own, docs/design/SFV_BRIDGE.md).
//! A database that rates two games would need `game` on those tables first,
//! since a fighter id is one game's.
pub mod boards;
pub mod explain;
mod glicko;
pub mod levels;
pub mod private_games;
pub mod ranking;

use ember_protocol::{
    EmberId,
    game::Game as RoomGame,
    skill::{SKILL_BANDS, SkillBadge},
};
use std::{
    collections::{HashMap, HashSet},
    sync::atomic::{AtomicU64, Ordering},
};

use rusqlite::{OptionalExtension, Row, Transaction, params};
use serde::Deserialize;

use crate::{db::select_in, error::Result};
use glicko::Rating;

/// The lowest rating of each class above the first, 125 points apart: D
/// below 1025, D+ from 1025, and so on up to Grand Master from 2025, so the
/// 1500 every player starts at is in B (1400 to 1524). Calibrated on
/// 2026-11-28 against the 1,312 settled ratings (median 1433, spread 254):
/// about 5% D, 9% D+, 14% C, 17% C+, 18% B, 18% B+, 10% A, 5% A+, 3% Master
/// and 1% Grand Master.
const BAND_FLOORS: [f64; SKILL_BANDS as usize - 1] = [
    1025.0, 1150.0, 1275.0, 1400.0, 1525.0, 1650.0, 1775.0, 1900.0, 2025.0,
];
/// How far past a class's edge a rating must go before the class shown
/// follows it, so one good or bad evening rarely changes it.
const BAND_MARGIN: f64 = 25.0;
/// The deviation at or below which a rating stands behind a class: about
/// three games for a new player, and most of a year without a game undoes it.
const SETTLED_DEVIATION: f64 = 200.0;
/// The deviation above which a rating's gap to anyone says little yet, so its
/// games count in full (`gap_weight`): about ten games for a new player.
const UNSURE_DEVIATION: f64 = 110.0;
/// One rating period a day of not playing (`Rating::idle`).
const SECS_PER_PERIOD: u64 = 24 * 60 * 60;

// How much a game counts, so playing anyone stays cheap (SKILL_BADGE.md,
// "Playing for fun"). Between settled players a game counts in full within
// FULL_WEIGHT_GAP rating points (about a class) and tapers to
// MIN_WEIGHT at MIN_WEIGHT_GAP (about three and a half classes): losing a
// lopsided game costs either player little. The one exception is an upset:
// the lower-rated winner's game counts at least UPSET_WEIGHT, so beating a
// much stronger player is still worth a fair climb.
const FULL_WEIGHT_GAP: f64 = 150.0;
const MIN_WEIGHT_GAP: f64 = 450.0;
const MIN_WEIGHT: f64 = 0.1;
const UPSET_WEIGHT: f64 = 0.5;
// An unsure rating takes its games in full, and by Glicko alone one loss to
// a much lower-rated player then costs it hundreds of points. So the loser of
// an upset is spared the same way while unsure, once the gap is clear: what
// is left of it with each rating moved CLEAR_DEVIATIONS of its own deviation
// toward the other (`clear_gap_weight`). Two deviations is about the range a
// rating is 95% sure of, so ratings that are still finding their place are
// never spared a loss that tells something, and nobody is rated higher for
// it.
const CLEAR_DEVIATIONS: f64 = 2.0;
// Long sets between two friends: past FULL_REPEATS games against each other in
// one sitting, a game counts at REPEAT_WEIGHT for the rating and earns no
// level. A sitting ends after SITTING_SECS without a game between them.
const FULL_REPEATS: u32 = 8;
const REPEAT_WEIGHT: f64 = 0.25;
const SITTING_SECS: u64 = 3 * 60 * 60;

/// Whether the games after the first of a battle played on in place (a
/// rematch that keeps the table's generation) move ratings. Room hosts before
/// 1.6.0 did not say which game of its battle a game was, so these games took
/// their first game's key and were never rated. FIGHTER_LEVELS.md (Open
/// questions) recommends rating them. False
/// rates only each battle's first game, as before; every game still counts
/// toward its sitting and record and earns levels either way.
const RATE_GAMES_AFTER_THE_FIRST: bool = true;

/// One game a room host saw won. The bridge reads each the supervisor passes
/// on by itself, so one it cannot read is skipped alone. Unknown members are
/// ignored, so a newer host's additions never stop a game counting.
#[derive(Deserialize)]
struct Game {
    table: u8,
    generation: u64,
    winner: EmberId,
    loser: EmberId,
    /// The games before this one in its battle. Absent from a battle's first
    /// game and from every game of a host from before 1.6.0.
    #[serde(default)]
    game: u32,
    /// Absent from a host from before 1.6.0: the game then earns no level.
    fighters: Option<Fighters>,
}

impl Game {
    fn moves_ratings(&self) -> bool {
        self.game == 0 || RATE_GAMES_AFTER_THE_FIRST
    }
}

/// The fighters of a game, written `[winner, loser]`. Each must be a fighter
/// of the room's game (`within`): a pair with a fighter outside that roster
/// skips its game like any game the bridge cannot read.
#[derive(Clone, Copy, Deserialize)]
#[serde(from = "[u8; 2]")]
struct Fighters {
    winner: u8,
    loser: u8,
}

impl From<[u8; 2]> for Fighters {
    fn from([winner, loser]: [u8; 2]) -> Self {
        Self { winner, loser }
    }
}

impl Fighters {
    /// Whether both fighters are in the roster of `game` (`rooms::roster`).
    fn within(self, game: RoomGame) -> bool {
        let fighters = game.info().roster;
        self.winner < fighters && self.loser < fighters
    }
}

/// Participants in newly recorded public games, before any account or rating eligibility checks.
pub(crate) type Players = Vec<(crate::online::Game, EmberId)>;

pub(crate) enum RoomGames {
    Recorded(Players),
    RolledBack(crate::error::ApiFailure),
}

/// Counts `room_id`'s reported games that are not counted yet, in the room's
/// game (`rooms.game`), never another's. A host reports its recent games on
/// every poll; each counts the first time only, in this order: the pair's
/// sitting and record, the points (each account's, and each fighter's when
/// the game named them, within the pair's sitting shared with private games),
/// then the ratings (both accounts taking part in the room's game). The
/// points read the two classes in the room's game as they stand before the
/// game moves a rating, and none of the ratings' rules.
fn record_games(
    tx: &Transaction<'_>,
    room_id: &str,
    games: Option<&serde_json::Value>,
    now: u64,
) -> Result<Players> {
    let Some(rated_game) = tx
        .query_row(
            "SELECT game FROM rooms WHERE room_id = ?1",
            [room_id],
            |row| row.get::<_, String>(0),
        )
        .optional()?
        .and_then(|game| RoomGame::parse(&game))
    else {
        return Ok(Vec::new());
    };
    let mut players = Vec::new();
    let games = games
        .and_then(serde_json::Value::as_array)
        .into_iter()
        .flatten()
        .filter_map(|game| Game::deserialize(game).ok())
        .filter(|game| {
            game.fighters
                .is_none_or(|fighters| fighters.within(rated_game))
        });
    for game in games {
        let first = tx.execute(
            "INSERT OR IGNORE INTO rated_games (room_id, table_id, generation, game)
             SELECT room_id, ?2, ?3, ?4 FROM rooms WHERE room_id = ?1",
            params![room_id, game.table, game.generation, game.game],
        )? == 1;
        if !first {
            continue;
        }
        if game.winner != game.loser
            && let Some(product) = crate::online::Game::named(rated_game.as_str())
        {
            players.push((product, game.winner.clone()));
            players.push((product, game.loser.clone()));
        }
        let (Some(winner), Some(loser)) = (account(tx, &game.winner)?, account(tx, &game.loser)?)
        else {
            continue;
        };
        if winner == loser {
            continue;
        }
        let full = played(tx, rated_game.as_str(), &winner, &loser, now)? <= FULL_REPEATS;
        count_points(tx, rated_game, &winner, &loser, game.fighters, now)?;
        if full {
            levels::count_streak(tx, &winner, true)?;
            levels::count_streak(tx, &loser, false)?;
        }
        if game.moves_ratings()
            && takes_part(tx, rated_game.as_str(), &winner)?
            && takes_part(tx, rated_game.as_str(), &loser)?
        {
            let sitting = if full { 1.0 } else { REPEAT_WEIGHT };
            rate(tx, rated_game.as_str(), &winner, &loser, sitting, now)?;
        }
    }
    Ok(players)
}

/// One shared points sitting, independent of public rating weights and
/// streaks, in `game` for the class bonus. Returns false if this game is
/// past the cap.
fn count_points(
    tx: &Transaction<'_>,
    game: RoomGame,
    winner: &str,
    loser: &str,
    fighters: Option<Fighters>,
    now: u64,
) -> Result<bool> {
    tx.execute(
        "DELETE FROM points_pairs WHERE played_at < ?1",
        [now.saturating_sub(SITTING_SECS)],
    )?;
    let games: u32 = tx.query_row(
        "INSERT INTO points_pairs (first, second, games, played_at) VALUES (?1, ?2, 1, ?3)
         ON CONFLICT (first, second) DO UPDATE SET games = games + 1, played_at = ?3
         RETURNING games",
        params![winner.min(loser), winner.max(loser), now],
        |row| row.get(0),
    )?;
    if games > FULL_REPEATS {
        return Ok(false);
    }
    let won = levels::Played::Won {
        bonus: levels::class_bonus(tx, game.as_str(), winner, loser)?,
    };
    levels::count_account(tx, winner, won, now)?;
    levels::count_account(tx, loser, levels::Played::Lost, now)?;
    if let Some(fighters) = fighters.filter(|fighters| fighters.within(game)) {
        levels::count(tx, winner, fighters.winner, won, now)?;
        levels::count(tx, loser, fighters.loser, levels::Played::Lost, now)?;
    }
    Ok(true)
}

/// `record_games` in a savepoint of its own inside the poll's transaction for
/// every room (`routes::rooms::poll`): a game that fails (a row the schema
/// refuses, a broken record) rolls back this room's games alone, and the poll
/// goes on listing, closing and banning every room. Nothing of the room's
/// games is kept then, so the next poll, which reports them again, tries them
/// all again. The failure that was rolled back is answered, for the poll to
/// log; an `Err` is the savepoint's own, which fails the poll as before.
pub fn record_room_games(
    tx: &Transaction<'_>,
    room_id: &str,
    games: Option<&serde_json::Value>,
    now: u64,
) -> Result<RoomGames> {
    tx.execute_batch("SAVEPOINT room_games")?;
    match record_games(tx, room_id, games, now) {
        Ok(players) => {
            tx.execute_batch("RELEASE room_games")?;
            Ok(RoomGames::Recorded(players))
        }
        Err(failure) => {
            tx.execute_batch("ROLLBACK TO room_games; RELEASE room_games")?;
            Ok(RoomGames::RolledBack(failure))
        }
    }
}

/// Counts the writes that can move the public rankings board
/// (`ranking::public_classes`): a rating, the band last shown, a ranking
/// choice, a Discord account connected or disconnected. The archive's class
/// refresh reads it to run only when the board can have moved
/// (`archive::classes::Refreshed`). In memory and process-wide: a write the
/// database rolls back, or another bridge in the same process, only costs a
/// refresh more.
static BOARD: AtomicU64 = AtomicU64::new(0);

/// Notes a write that can move the public rankings board (`BOARD`).
pub fn board_moved() {
    BOARD.fetch_add(1, Ordering::SeqCst);
}

/// How many writes that can move the board there have been (`BOARD`).
pub fn board_version() -> u64 {
    BOARD.load(Ordering::SeqCst)
}

/// Moves both ratings in `game` for a game `winner` won against `loser`, at
/// `sitting` times what their ratings make it count.
fn rate(
    tx: &Transaction<'_>,
    game: &str,
    winner: &str,
    loser: &str,
    sitting: f64,
    now: u64,
) -> Result<()> {
    let (won, lost) = (
        load(tx, game, winner, now)?.0,
        load(tx, game, loser, now)?.0,
    );
    let (winner_weight, loser_weight) = weights(won, lost);
    store(
        tx,
        game,
        winner,
        won.after(lost, 1.0, winner_weight * sitting),
        now,
    )?;
    store(
        tx,
        game,
        loser,
        lost.after(won, 0.0, loser_weight * sitting),
        now,
    )
}

/// How much a game counts for its winner and for its loser, by their ratings:
/// the gap's weight for both, except that an upset counts at least
/// `UPSET_WEIGHT` for the winner, and no more for its loser than the clear
/// part of the gap allows, however unsure either rating is.
fn weights(winner: Rating, loser: Rating) -> (f64, f64) {
    let gap = gap_weight(winner, loser);
    let upset = winner.rating < loser.rating;
    (
        if upset { gap.max(UPSET_WEIGHT) } else { gap },
        gap.min(clear_gap_weight(winner, loser)),
    )
}

/// How much a game between `one` and `other` counts for their rating gap.
/// A rating that is still unsure takes every game in full: its gap says
/// little, and it needs the games to settle.
fn gap_weight(one: Rating, other: Rating) -> f64 {
    if one.deviation > UNSURE_DEVIATION || other.deviation > UNSURE_DEVIATION {
        return 1.0;
    }
    lopsided_weight((one.rating - other.rating).abs())
}

/// How much a game counts across a gap of `gap` rating points: in full up to
/// `FULL_WEIGHT_GAP`, then less, down to `MIN_WEIGHT` from `MIN_WEIGHT_GAP`.
fn lopsided_weight(gap: f64) -> f64 {
    let past = ((gap - FULL_WEIGHT_GAP) / (MIN_WEIGHT_GAP - FULL_WEIGHT_GAP)).clamp(0.0, 1.0);
    1.0 - past * (1.0 - MIN_WEIGHT)
}

/// How much a lost game counts for `loser` by the part of its lead over
/// `winner` that is clear of both deviations: the loser's rating lowered and
/// the winner's raised by `CLEAR_DEVIATIONS` of its own. Between settled
/// ratings that is never less than the gap's own weight; for an unsure one
/// it is what keeps a loss to a far lower-rated player light.
fn clear_gap_weight(winner: Rating, loser: Rating) -> f64 {
    let lowest = loser.rating - CLEAR_DEVIATIONS * loser.deviation;
    let highest = winner.rating + CLEAR_DEVIATIONS * winner.deviation;
    lopsided_weight(lowest - highest)
}

/// Counts a game `winner` won against `loser` in the pair's record and in
/// their current sitting in `game`, and answers how many games that sitting
/// has had with this one. Sittings that have ended, in any game, are
/// forgotten; records are kept.
fn played(tx: &Transaction<'_>, game: &str, winner: &str, loser: &str, now: u64) -> Result<u32> {
    let first_won = winner < loser;
    let (first, second) = if first_won {
        (winner, loser)
    } else {
        (loser, winner)
    };
    tx.execute(
        "INSERT INTO pair_records (first, second, first_wins, second_wins, played_at)
         VALUES (?1, ?2, ?3, ?4, ?5)
         ON CONFLICT (first, second) DO UPDATE SET first_wins = first_wins + ?3,
             second_wins = second_wins + ?4, played_at = ?5",
        params![
            first,
            second,
            u32::from(first_won),
            u32::from(!first_won),
            now
        ],
    )?;
    let ended = now.saturating_sub(SITTING_SECS);
    // Each game prunes its own sittings: a game played in one leaves the
    // others' rows as they are until that game is played again.
    tx.execute(
        "DELETE FROM rated_pairs WHERE game = ?1 AND played_at < ?2",
        params![game, ended],
    )?;
    Ok(tx.query_row(
        "INSERT INTO rated_pairs (game, first, second, games, played_at) VALUES (?1, ?2, ?3, 1, ?4)
         ON CONFLICT (game, first, second) DO UPDATE SET games = games + 1, played_at = ?4
         RETURNING games",
        params![game, first, second, now],
        |row| row.get(0),
    )?)
}

/// Ember's developers, by Discord account, and whether the build asking
/// shows their mark: one that does not is shown their class.
pub struct Developers<'a> {
    pub accounts: &'a [String],
    pub shown: bool,
}

impl Developers<'_> {
    fn mark(&self, account: &str) -> bool {
        self.shown && self.accounts.iter().any(|developer| developer == account)
    }
}

/// The badge to show for the player as `ember_id` now in `game`: none
/// without a Discord account that takes part there, the developer mark for a
/// developer, and otherwise their class in that game (`badge_of`).
pub fn show(
    tx: &Transaction<'_>,
    game: &str,
    ember_id: &EmberId,
    developers: &Developers<'_>,
    now: u64,
) -> Result<Option<SkillBadge>> {
    let Some(account) = account(tx, ember_id)? else {
        return Ok(None);
    };
    if !takes_part(tx, game, &account)? {
        return Ok(None);
    }
    if developers.mark(&account) {
        return Ok(Some(SkillBadge::DEVELOPER));
    }
    badge_of(tx, game, &account, now).map(Some)
}

/// The class last shown in `game` for Discord account `account`, one account
/// at a time: the test oracle `Standings::last_shown` is checked against.
/// None when it does not take part there, the developer mark for a
/// developer, and otherwise the band last shown, settled while its aged
/// rating is.
#[cfg(test)]
pub fn last_shown(
    tx: &Transaction<'_>,
    game: &str,
    account: &str,
    developers: &[String],
    now: u64,
) -> Result<Option<SkillBadge>> {
    if !takes_part(tx, game, account)? {
        return Ok(None);
    }
    let developer = Developers {
        accounts: developers,
        shown: true,
    };
    if developer.mark(account) {
        return Ok(Some(SkillBadge::DEVELOPER));
    }
    let (rating, band) = load(tx, game, account, now)?;
    Ok(Some(class_shown(&rating, band)))
}

/// What the ranking tables hold of a set of Discord accounts in one game,
/// read at once (two reads however many there are): which of them do not
/// take part there, and the rating and band last shown of each that has one.
/// Read only: nothing is remembered as shown.
pub struct Standings {
    opted_out: HashSet<String>,
    ratings: HashMap<String, (Rating, u8)>,
}

impl Standings {
    /// `accounts`' standings in `game`. Taking part is `takes_part`'s rule:
    /// the choice in `game`, else the choice in USF4's, else taking part.
    pub fn read(tx: &Transaction<'_>, game: &str, accounts: &[&str], now: u64) -> Result<Self> {
        let opted_out = select_in(
            tx,
            "SELECT ids.value FROM ({ids}) ids
             WHERE NOT COALESCE(
                 (SELECT ranked FROM ranking_choices WHERE game = ?1 AND discord_user_id = ids.value),
                 (SELECT ranked FROM ranking_choices WHERE game = ?2 AND discord_user_id = ids.value),
                 1)",
            &[&game, &RoomGame::default().as_str()],
            accounts,
            |row| row.get::<_, String>(0),
        )?
        .into_iter()
        .collect();
        let ratings = select_in(
            tx,
            "SELECT discord_user_id, rating, deviation, volatility, band, played_at
             FROM skill_ratings WHERE game = ?1 AND discord_user_id IN ({ids})",
            &[&game],
            accounts,
            |row| Ok((row.get::<_, String>(0)?, rating_at(row, 1, now)?)),
        )?
        .into_iter()
        .collect();
        Ok(Self { opted_out, ratings })
    }

    /// Whether `account` takes part in ranking in the game read (`takes_part`).
    pub fn takes_part(&self, account: &str) -> bool {
        !self.opted_out.contains(account)
    }

    /// The class `account`'s rating last showed, 1 to the top; 0 without one
    /// (`levels::class`).
    pub fn band(&self, account: &str) -> u8 {
        self.ratings.get(account).map_or(0, |(_, band)| *band)
    }

    /// The class `account` shows its friends and on its card, as last shown
    /// (docs/design/FRIENDS.md): none when it does not take part, the
    /// developer mark for one of `developers`, and otherwise the band last
    /// shown, settled while its aged rating is.
    pub fn last_shown(&self, account: &str, developers: &[String]) -> Option<SkillBadge> {
        if !self.takes_part(account) {
            return None;
        }
        let developer = Developers {
            accounts: developers,
            shown: true,
        };
        if developer.mark(account) {
            return Some(SkillBadge::DEVELOPER);
        }
        let (rating, band) = self
            .ratings
            .get(account)
            .copied()
            .unwrap_or((Rating::NEW, 0));
        Some(class_shown(&rating, band))
    }
}

/// The class to show for a `rating` with `band` shown last: the band once the
/// rating stands behind it.
fn class_shown(rating: &Rating, band: u8) -> SkillBadge {
    let settled = band != 0 && rating.deviation <= SETTLED_DEVIATION;
    SkillBadge::class(band, settled)
}

/// The class to show for `account` in `game` now, band 0 while it is still
/// placing. It is remembered as the class last shown, which is what the
/// margin is measured from, so the class ranges can change before anyone has
/// seen one.
fn badge_of(tx: &Transaction<'_>, game: &str, account: &str, now: u64) -> Result<SkillBadge> {
    let (rating, shown) = load(tx, game, account, now)?;
    let settled = rating.deviation <= SETTLED_DEVIATION;
    let band = if settled {
        shown_band(shown, rating.rating)
    } else {
        shown
    };
    if band != shown {
        tx.execute(
            "UPDATE skill_ratings SET band = ?3 WHERE game = ?1 AND discord_user_id = ?2",
            params![game, account, band],
        )?;
        board_moved();
        levels::note_class(tx, account, band)?;
    }
    Ok(SkillBadge::class(band, band != 0 && settled))
}

/// The Discord account connected to `ember_id`.
pub fn account(tx: &Transaction<'_>, ember_id: &EmberId) -> Result<Option<String>> {
    Ok(tx
        .prepare_cached("SELECT user_id FROM discord_accounts WHERE ember_id = ?1")?
        .query_row([ember_id.as_str()], |row| row.get(0))
        .optional()?)
}

/// Whether Discord account `account` takes part in ranking in `game`: by its
/// choice in that game, or, with none there, by its choice in USF4's
/// (`ranking::Choice::load`), so a player who stopped taking part in USF4 is
/// not rated in another game until they choose there; with neither, it does.
fn takes_part(tx: &Transaction<'_>, game: &str, account: &str) -> Result<bool> {
    Ok(tx.query_row(
        "SELECT COALESCE(
             (SELECT ranked FROM ranking_choices WHERE game = ?1 AND discord_user_id = ?3),
             (SELECT ranked FROM ranking_choices WHERE game = ?2 AND discord_user_id = ?3),
             1)",
        params![game, RoomGame::default().as_str(), account],
        |row| row.get(0),
    )?)
}

/// `account`'s rating in `game`, grown less sure by the time since its last
/// game, and the band last shown for it (0 for none yet).
fn load(tx: &Transaction<'_>, game: &str, account: &str, now: u64) -> Result<(Rating, u8)> {
    let stored = tx
        .query_row(
            "SELECT rating, deviation, volatility, band, played_at
             FROM skill_ratings WHERE game = ?1 AND discord_user_id = ?2",
            params![game, account],
            |row| rating_at(row, 0, now),
        )
        .optional()?;
    Ok(stored.unwrap_or((Rating::NEW, 0)))
}

/// The rating, band and last game in columns `at` to `at + 4` of a
/// `skill_ratings` row: the rating aged to `now`, and the band last shown.
fn rating_at(row: &Row<'_>, at: usize, now: u64) -> rusqlite::Result<(Rating, u8)> {
    let rating = Rating {
        rating: row.get(at)?,
        deviation: row.get(at + 1)?,
        volatility: row.get(at + 2)?,
    };
    let played_at: u64 = row.get(at + 4)?;
    Ok((aged(rating, played_at, now), row.get(at + 3)?))
}

/// `rating` from a game at `played_at`, grown less sure by the days since.
fn aged(rating: Rating, played_at: u64, now: u64) -> Rating {
    rating.idle(now.saturating_sub(played_at) as f64 / SECS_PER_PERIOD as f64)
}

/// Writes `account`'s rating in `game` after a game at `now`, leaving the
/// band shown.
fn store(tx: &Transaction<'_>, game: &str, account: &str, rating: Rating, now: u64) -> Result<()> {
    tx.execute(
        "INSERT INTO skill_ratings
             (game, discord_user_id, rating, deviation, volatility, band, played_at)
         VALUES (?1, ?2, ?3, ?4, ?5, 0, ?6)
         ON CONFLICT (game, discord_user_id) DO UPDATE SET rating = ?3, deviation = ?4,
             volatility = ?5, played_at = ?6",
        params![
            game,
            account,
            rating.rating,
            rating.deviation,
            rating.volatility,
            now
        ],
    )?;
    board_moved();
    Ok(())
}

/// The band to show for a settled `rating` when `shown` was shown last: its
/// own band the first time, then another only once the rating is past the
/// edge by the margin.
fn shown_band(shown: u8, rating: f64) -> u8 {
    match shown {
        0 => band_of(rating),
        band if band_of(rating - BAND_MARGIN) > band => band_of(rating - BAND_MARGIN),
        band if band_of(rating + BAND_MARGIN) < band => band_of(rating + BAND_MARGIN),
        band => band,
    }
}

/// The band `rating` falls in, 1 to `SKILL_BANDS`.
fn band_of(rating: f64) -> u8 {
    let floors_reached = BAND_FLOORS.iter().filter(|floor| rating >= **floor).count();
    1 + floors_reached as u8
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_start_is_in_b_and_the_ends_are_open() {
        assert_eq!(band_of(1500.0), 5);
        assert_eq!(band_of(1400.0), 5);
        assert_eq!(band_of(1399.9), 4);
        assert_eq!(band_of(1525.0), 6);
        assert_eq!(band_of(1024.9), 1);
        assert_eq!(band_of(0.0), 1);
        assert_eq!(band_of(2024.9), 9);
        assert_eq!(band_of(2025.0), SKILL_BANDS);
        assert_eq!(band_of(9999.0), SKILL_BANDS);
    }

    #[test]
    fn a_new_player_shows_a_class_in_about_three_games_against_settled_peers() {
        let peer = Rating {
            rating: 1500.0,
            deviation: 60.0,
            volatility: 0.06,
        };
        let mut new = Rating::NEW;
        let mut games = 0;
        while new.deviation > SETTLED_DEVIATION {
            new = new.after(peer, f64::from(games % 2), 1.0);
            games += 1;
        }
        assert!((2..=4).contains(&games), "{games}");
        // Its games count in full for about ten more games.
        while new.deviation > UNSURE_DEVIATION {
            new = new.after(peer, f64::from(games % 2), 1.0);
            games += 1;
        }
        assert!((8..=14).contains(&games), "{games}");
        // An even record against B players lands next to B.
        assert!((4..=5).contains(&shown_band(0, new.rating)), "{new:?}");
    }

    fn close(a: f64, b: f64) -> bool {
        (a - b).abs() < 1e-9
    }

    fn settled(rating: f64) -> Rating {
        Rating {
            rating,
            deviation: 80.0,
            volatility: 0.06,
        }
    }

    #[test]
    fn a_lopsided_game_hardly_counts_whoever_wins() {
        assert!(close(gap_weight(settled(1500.0), settled(1650.0)), 1.0));
        assert!(close(gap_weight(settled(1500.0), settled(1800.0)), 0.55));
        assert!(close(
            gap_weight(settled(2100.0), settled(1650.0)),
            MIN_WEIGHT
        ));
        assert!(close(
            gap_weight(settled(2100.0), settled(1000.0)),
            MIN_WEIGHT
        ));
        // A Grand Master who loses to a D player gives up a few points, not a class.
        let (master, newer) = (settled(2100.0), settled(1150.0));
        let lost = master.rating - master.after(newer, 0.0, gap_weight(master, newer)).rating;
        let full = master.rating - master.after(newer, 0.0, 1.0).rating;
        assert!(lost < 10.0 && lost < full * 0.15, "{lost} of {full}");
        // A player still placing takes every game in full.
        assert_eq!(gap_weight(Rating::NEW, settled(2100.0)), 1.0);
    }

    #[test]
    fn an_upset_still_counts_for_the_winner() {
        let (master, newer) = (settled(2100.0), settled(1150.0));
        // The lower player beats the Grand Master: a fair climb for them, a
        // light loss for the master.
        let (winner, loser) = weights(newer, master);
        assert!(
            close(winner, UPSET_WEIGHT) && close(loser, MIN_WEIGHT),
            "{winner} {loser}"
        );
        let (climb, cost) = (
            newer.after(master, 1.0, UPSET_WEIGHT).rating - newer.rating,
            master.rating - master.after(newer, 0.0, MIN_WEIGHT).rating,
        );
        // About what beating a peer is worth, while the master gives up little.
        let peer_win = newer.after(settled(1150.0), 1.0, 1.0).rating - newer.rating;
        assert!(
            climb > peer_win * 0.9 && cost < 10.0,
            "{climb} {peer_win} {cost}"
        );
        // The expected result hardly counts for either.
        let (winner, loser) = weights(master, newer);
        assert!(
            close(winner, MIN_WEIGHT) && close(loser, MIN_WEIGHT),
            "{winner} {loser}"
        );
        // Between near peers an upset is an ordinary game.
        let (winner, loser) = weights(settled(1500.0), settled(1600.0));
        assert!(close(winner, 1.0) && close(loser, 1.0), "{winner} {loser}");
    }

    #[test]
    fn an_unsure_ratings_loss_to_a_far_lower_player_is_light() {
        let unsure = |rating: f64, deviation: f64| Rating {
            rating,
            deviation,
            volatility: 0.06,
        };
        let newer = settled(1150.0);
        // A Grand Master back after some months, or in their first games:
        // the rating is unsure and by Glicko alone one loss to a D player
        // costs a class or two. (deviation, the loss alone, at most now)
        for (deviation, alone, most) in [
            (111.0, 60.0, 8.0),
            (150.0, 120.0, 15.0),
            (200.0, 215.0, 65.0),
        ] {
            let master = unsure(2100.0, deviation);
            let by_glicko = master.rating - master.after(newer, 0.0, 1.0).rating;
            assert!(by_glicko > alone, "{deviation}: {by_glicko}");
            let (winner, loser) = weights(newer, master);
            // The D player's win counts in full.
            assert_eq!(winner, 1.0, "{deviation}");
            let cost = master.rating - master.after(newer, 0.0, loser).rating;
            assert!(cost > 0.0 && cost < most, "{deviation}: {cost}");
        }
        // The clear part of the lead is what counts: 2100 less two deviations
        // of 200 against 1150 plus two of 80 is 390 points clear.
        let (_, loser) = weights(newer, unsure(2100.0, 200.0));
        assert!(close(loser, lopsided_weight(390.0)), "{loser}");
        assert!(close(weights(newer, unsure(2100.0, 150.0)).1, MIN_WEIGHT));

        // A rating still finding its place is spared nothing: a new player's
        // loss to anyone, a loss to another unsure rating, and a loss that
        // two deviations could explain all count in full.
        for (winner, loser) in [
            (settled(1000.0), Rating::NEW),
            (unsure(1400.0, 250.0), unsure(1800.0, 250.0)),
            (Rating::NEW, settled(2100.0)),
            (settled(1500.0), unsure(1900.0, 200.0)),
            (settled(1150.0), unsure(2100.0, 350.0)),
        ] {
            assert_eq!(weights(winner, loser), (1.0, 1.0), "{winner:?} {loser:?}");
        }
        // Between settled ratings nothing changes: the gap's own weight.
        for gap in [0.0, 100.0, 150.0, 200.0, 300.0, 450.0, 950.0] {
            let (winner, loser) = (settled(1150.0), settled(1150.0 + gap));
            assert_eq!(weights(winner, loser).1, gap_weight(winner, loser), "{gap}");
            assert_eq!(weights(loser, winner).1, gap_weight(winner, loser), "{gap}");
        }
    }

    #[test]
    fn the_first_class_is_the_ratings_own() {
        assert_eq!(shown_band(0, 1526.0), 6);
        assert_eq!(shown_band(0, 1524.0), 5);
    }

    #[test]
    fn the_class_moves_only_past_the_margin() {
        // B shown; B+ starts at 1525.
        assert_eq!(shown_band(5, 1535.0), 5);
        assert_eq!(shown_band(5, 1550.0), 6);
        // B+ shown, back below 1525.
        assert_eq!(shown_band(6, 1515.0), 6);
        assert_eq!(shown_band(6, 1499.0), 5);
        // A big move lands where the margin allows, not one class at a time.
        assert_eq!(shown_band(5, 1900.0), 8);
    }
}
