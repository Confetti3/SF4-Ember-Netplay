//! Private rooms' games (docs/design/FIGHTER_LEVELS.md, "Private rooms"): no
//! room host reports them, so each of a game's two players does, and the game
//! counts only when the second report agrees with the first. Agreeing means:
//! the same game (`PrivateGameReport`'s room, epoch, table, generation and
//! number), two Ember IDs on two Discord accounts, opposite seats, the same
//! winning seat and the same fighters. Then the game earns points as a public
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
use rusqlite::{OptionalExtension, Transaction, params};

use super::{FULL_REPEATS, Fighters, count_points, sitting_game};
use crate::error::Result;

/// How long a first report waits for the other player's. Both games send
/// theirs as the game ends; this leaves room for a slow or retried one.
pub const WAITING_SECS: u64 = 15 * 60;
/// How long a closed game's reports are kept.
pub const CLOSED_SECS: u64 = 2 * 24 * 60 * 60;

/// One stored report, as it decides agreement.
struct Stored {
    account: String,
    seat: u8,
    winner: u8,
    fighters: Option<[u8; 2]>,
}

impl Stored {
    /// Whether `other`, from another Ember ID, tells of the same game.
    fn agrees(&self, other: &Self) -> bool {
        self.account != other.account
            && self.seat != other.seat
            && self.winner == other.winner
            && self.fighters == other.fighters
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
    let key = params![
        report.room,
        report.epoch,
        report.table,
        report.generation,
        report.number
    ];
    let closed: bool = tx.query_row(
        "SELECT EXISTS (SELECT 1 FROM private_game_reports
         WHERE room = ?1 AND epoch = ?2 AND table_id = ?3 AND generation = ?4 AND number = ?5 AND closed = 1)",
        key,
        |row| row.get(0),
    )?;
    if closed {
        return Ok(PrivateGameAnswer::Closed {});
    }
    let mine = Stored {
        account: account.to_owned(),
        seat: report.seat,
        winner: report.winner,
        fighters: report.fighters,
    };
    let other = tx
        .query_row(
            "SELECT ember_id, account, seat, winner, fighter_p1, fighter_p2 FROM private_game_reports
             WHERE room = ?1 AND epoch = ?2 AND table_id = ?3 AND generation = ?4 AND number = ?5",
            key,
            |row| {
                let ember_id: String = row.get(0)?;
                let fighters = match (row.get::<_, Option<u8>>(4)?, row.get::<_, Option<u8>>(5)?) {
                    (Some(p1), Some(p2)) => Some([p1, p2]),
                    _ => None,
                };
                Ok((
                    ember_id,
                    Stored {
                        account: row.get(1)?,
                        seat: row.get(2)?,
                        winner: row.get(3)?,
                        fighters,
                    },
                ))
            },
        )
        .optional()?;
    let Some((other_id, other)) = other else {
        store(tx, reporter, report, account, false, now)?;
        return Ok(PrivateGameAnswer::Waiting {});
    };
    // The reporter's own report again, before the other's came.
    if other_id == reporter.as_str() {
        return Ok(PrivateGameAnswer::Waiting {});
    }
    store(tx, reporter, report, account, true, now)?;
    tx.execute(
        "UPDATE private_game_reports SET closed = 1
         WHERE room = ?1 AND epoch = ?2 AND table_id = ?3 AND generation = ?4 AND number = ?5",
        key,
    )?;
    if !mine.agrees(&other) {
        return Ok(PrivateGameAnswer::Disagreed {});
    }
    let (winner, loser) = if mine.seat == mine.winner {
        (&mine.account, &other.account)
    } else {
        (&other.account, &mine.account)
    };
    // Fighters in player order, turned to the winner's and the loser's.
    let fighters = mine.fighters.map(|[p1, p2]| {
        let (won, lost) = if mine.winner == 0 { (p1, p2) } else { (p2, p1) };
        Fighters {
            winner: won,
            loser: lost,
        }
    });
    if sitting_game(tx, game.as_str(), winner, loser, now)? > FULL_REPEATS {
        return Ok(PrivateGameAnswer::Capped {});
    }
    count_points(tx, game.as_str(), winner, loser, fighters, now)?;
    Ok(PrivateGameAnswer::Counted {})
}

/// Whether the report is of `game`, with fighters, if any, of its roster.
pub fn fits(report: &PrivateGameReport, game: RoomGame) -> bool {
    report.game == game
        && report.fighters.is_none_or(|[p1, p2]| {
            Fighters {
                winner: p1,
                loser: p2,
            }
            .within(game)
        })
}

fn store(
    tx: &Transaction<'_>,
    reporter: &EmberId,
    report: &PrivateGameReport,
    account: &str,
    closed: bool,
    now: u64,
) -> Result<()> {
    let [p1, p2] = report.fighters.map_or([None, None], |[p1, p2]| [Some(p1), Some(p2)]);
    tx.execute(
        "INSERT INTO private_game_reports
             (room, epoch, table_id, generation, number, ember_id, account, seat, winner,
              fighter_p1, fighter_p2, reported_at, closed)
         VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13)",
        params![
            report.room,
            report.epoch,
            report.table,
            report.generation,
            report.number,
            reporter.as_str(),
            account,
            report.seat,
            report.winner,
            p1,
            p2,
            now,
            closed
        ],
    )?;
    Ok(())
}
