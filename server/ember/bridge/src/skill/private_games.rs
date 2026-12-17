//! Private rooms' games (docs/design/FIGHTER_LEVELS.md, "Private rooms"): no
//! room host reports them, so each of a game's two players does, and the game
//! counts only when the second report agrees with the first. Agreeing means:
//! the same game (`PrivateGameReport`'s room, epoch, table, generation and
//! number), two Ember IDs on two Discord accounts, opposite seats, the same
//! winning seat and the same leads. Partners count only when both reports
//! include them and agree. Then the game earns points as a public
//! one does (`count_points`: the account's and the fighters', the class
//! bonus), within the pair's sitting, which public games share
//! (`FULL_REPEATS`; past it the game is answered `Capped` and earns nothing). Nothing else: no rating, no pair record, no award
//! counter. One report alone counts nothing, and two that disagree close the
//! game uncounted.
//!
//! A first report waits `WAITING_SECS` for the second; a closed game's rows
//! stay `CLOSED_SECS`, so a report sent again, late or a third time cannot
//! open the game again.
use ember_protocol::{
    EmberId,
    game::Game as RoomGame,
    levels::{PrivateGameAnswer, PrivateGameReport},
};
use rusqlite::{OptionalExtension, ToSql, Transaction, params};

use super::{FULL_REPEATS, Picks, count_points, sitting_game};
use crate::error::Result;

/// How long a first report waits for the other player's. Both games send
/// theirs as the game ends; this leaves room for a slow or retried one.
pub const WAITING_SECS: u64 = 15 * 60;
/// How long a closed game's reports are kept.
pub const CLOSED_SECS: u64 = 2 * 24 * 60 * 60;

/// The game a report is of: the five columns that key its rows in
/// `private_game_reports` (with the reporter's Ember ID).
struct GameKey<'a>(&'a PrivateGameReport);

impl GameKey<'_> {
    /// The rows of this game, with `params` as ?1 to ?5.
    const WHERE: &'static str =
        "room = ?1 AND epoch = ?2 AND table_id = ?3 AND generation = ?4 AND number = ?5";

    fn params(&self) -> [&dyn ToSql; 5] {
        let report = self.0;
        [
            &report.room,
            &report.epoch,
            &report.table,
            &report.generation,
            &report.number,
        ]
    }
}

impl Picks {
    fn of(report: &PrivateGameReport) -> Self {
        Self {
            fighters: report.fighters,
            partners: report.partners,
        }
    }

    fn winner_first(mut self, winner: u8) -> Self {
        if winner == 1 {
            for pair in [&mut self.fighters, &mut self.partners]
                .into_iter()
                .flatten()
            {
                pair.swap(0, 1);
            }
        }
        self
    }
}

/// One player's report, as it decides agreement.
struct Stored {
    ember_id: String,
    account: String,
    seat: u8,
    winner: u8,
    picks: Picks,
}

impl Stored {
    /// The picks confirmed by both players, independent of report order.
    fn agreed_picks(&self, other: &Self) -> Option<Picks> {
        if self.account == other.account
            || self.seat == other.seat
            || self.winner != other.winner
            || self.picks.fighters != other.picks.fighters
        {
            return None;
        }
        let partners = match (self.picks.partners, other.picks.partners) {
            (Some(a), Some(b)) if a != b => return None,
            (Some(a), Some(_)) => Some(a),
            _ => None, // A helper that did not negotiate partner reporting.
        };
        Some(Picks {
            fighters: self.picks.fighters,
            partners,
        })
    }
}

/// Where a game stands, read from its rows.
enum Reports {
    /// No player has reported it.
    Unreported,
    /// One player's report waits for the other's.
    Open(Stored),
    /// Both reported: counted, capped or disagreed. Its rows only keep it
    /// from opening again.
    Closed,
}

impl Reports {
    /// A game has at most one open row: the second report is stored closed
    /// and closes the first in the same transaction (`settle`), so a closed
    /// row, if any, decides.
    fn load(tx: &Transaction<'_>, key: &GameKey<'_>) -> Result<Self> {
        let row = tx
            .query_row(
                &format!(
                    "SELECT closed, ember_id, account, seat, winner, fighter_p1, fighter_p2, partner_p1, partner_p2
                     FROM private_game_reports WHERE {} ORDER BY closed DESC LIMIT 1",
                    GameKey::WHERE
                ),
                &key.params()[..],
                |row| {
                    let closed: bool = row.get(0)?;
                    let pair = |at: usize| -> rusqlite::Result<Option<[u8; 2]>> {
                        let first: Option<u8> = row.get(at)?;
                        Ok(first.zip(row.get(at + 1)?).map(|(p1, p2)| [p1, p2]))
                    };
                    Ok((
                        closed,
                        Stored {
                            ember_id: row.get(1)?,
                            account: row.get(2)?,
                            seat: row.get(3)?,
                            winner: row.get(4)?,
                            picks: Picks { fighters: pair(5)?, partners: pair(7)? },
                        },
                    ))
                },
            )
            .optional()?;
        Ok(match row {
            None => Self::Unreported,
            Some((true, _)) => Self::Closed,
            Some((false, first)) => Self::Open(first),
        })
    }
}

/// Takes `report` from `reporter`, whose Discord account is `account`, on a
/// bridge whose game is `game`, at `now`. The report must be of `game`, with
/// `game`'s fighters (checked by the caller with `fits`).
pub fn report(
    tx: &Transaction<'_>,
    game: RoomGame,
    reporter: &EmberId,
    account: &str,
    report: &PrivateGameReport,
    now: u64,
) -> Result<PrivateGameAnswer> {
    tx.execute(
        "DELETE FROM private_game_reports
         WHERE (closed = 0 AND reported_at < ?1) OR (closed = 1 AND reported_at < ?2)",
        params![
            now.saturating_sub(WAITING_SECS),
            now.saturating_sub(CLOSED_SECS)
        ],
    )?;
    let key = GameKey(report);
    let mine = Stored {
        ember_id: reporter.as_str().to_owned(),
        account: account.to_owned(),
        seat: report.seat,
        winner: report.winner,
        picks: Picks::of(report),
    };
    match Reports::load(tx, &key)? {
        Reports::Closed => Ok(PrivateGameAnswer::Closed {}),
        Reports::Unreported => {
            store(tx, &key, &mine, false, now)?;
            Ok(PrivateGameAnswer::Waiting {})
        }
        // The reporter's own report again, before the other's came.
        Reports::Open(first) if first.ember_id == mine.ember_id => {
            Ok(PrivateGameAnswer::Waiting {})
        }
        Reports::Open(first) => settle(tx, game, &key, &mine, &first, now),
    }
}

/// The second report, `mine`, against the waiting `first`: the game closes,
/// and counts if they agree and the pair's sitting has room.
fn settle(
    tx: &Transaction<'_>,
    game: RoomGame,
    key: &GameKey<'_>,
    mine: &Stored,
    first: &Stored,
    now: u64,
) -> Result<PrivateGameAnswer> {
    store(tx, key, mine, true, now)?;
    tx.execute(
        &format!(
            "UPDATE private_game_reports SET closed = 1 WHERE {}",
            GameKey::WHERE
        ),
        &key.params()[..],
    )?;
    let Some(picks) = mine.agreed_picks(first) else {
        return Ok(PrivateGameAnswer::Disagreed {});
    };
    let (winner, loser) = if mine.seat == mine.winner {
        (&mine.account, &first.account)
    } else {
        (&first.account, &mine.account)
    };
    if sitting_game(tx, game.as_str(), winner, loser, now)? > FULL_REPEATS {
        return Ok(PrivateGameAnswer::Capped {});
    }
    count_points(
        tx,
        game.as_str(),
        winner,
        loser,
        picks.winner_first(mine.winner),
        now,
    )?;
    Ok(PrivateGameAnswer::Counted {})
}

/// Whether the report is of `game`, with fighters, if any, of its roster.
pub fn fits(report: &PrivateGameReport, game: RoomGame) -> bool {
    report.game == game && Picks::of(report).within(game)
}

fn store(
    tx: &Transaction<'_>,
    key: &GameKey<'_>,
    stored: &Stored,
    closed: bool,
    now: u64,
) -> Result<()> {
    let report = key.0;
    tx.execute(
        "INSERT INTO private_game_reports
             (room, epoch, table_id, generation, number, ember_id, account, seat, winner,
              fighter_p1, fighter_p2, partner_p1, partner_p2, reported_at, closed)
         VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15)",
        params![
            report.room,
            report.epoch,
            report.table,
            report.generation,
            report.number,
            stored.ember_id,
            stored.account,
            stored.seat,
            stored.winner,
            stored.picks.fighters.map(|p| p[0]),
            stored.picks.fighters.map(|p| p[1]),
            stored.picks.partners.map(|p| p[0]),
            stored.picks.partners.map(|p| p[1]),
            now,
            closed
        ],
    )?;
    Ok(())
}
