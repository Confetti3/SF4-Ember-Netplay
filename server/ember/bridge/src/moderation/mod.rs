//! Moderation of public rooms (docs/design/MODERATION.md): the cases
//! moderators open, read by the doors of public rooms (`routes::rooms`) and
//! by the player's own standing (`routes::moderation`).
//!
//! A case lands on every identifier its player had when it was opened: the
//! Ember ID, the Discord account connected to it and the Steam account it
//! proved (`steam`). A player's standing is every case in force on any
//! identifier they have now, so a new Ember ID with a sanctioned Discord or
//! Steam account carries the case on, and an account connected or proved
//! while a case is in force takes it on (`carry`).
use ember_protocol::{
    api::ErrorCode,
    discord,
    game::Game,
    moderation::{
        ALREADY_LIFTED, CONDUCT_VERSION, Case, CaseRecord, CasesFollow, Kind, Lifted,
        MAX_DURATION_SECS, MIN_DURATION_SECS, ModeratedRoom, OpenCase, PlayerFile, ReasonCode,
        Standing,
    },
    play::is_hex,
    rooms::{CONDUCT_REQUIRED, DISCORD_TOO_NEW, SANCTIONED, WARNING_PENDING},
};
use rusqlite::{OptionalExtension, Transaction, params};

use crate::{
    audit::audit,
    config::{Accounts, Config, PublicDoor},
    db,
    error::{ApiFailure, Result},
    routes::reason,
    steam,
};

/// The identifiers that are the player's whose Ember ID the SQL expression
/// `$who` gives, as `sanction_subjects` rows (kind, value): the Ember ID, the
/// Discord account connected to it and the Steam account it proved last,
/// lapsed or not. A new kind of identifier is one more line here.
macro_rules! subjects_of {
    ($who:literal) => {
        concat!(
            "SELECT 'ember', ",
            $who,
            " UNION ALL SELECT 'discord', user_id FROM discord_accounts WHERE ember_id = ",
            $who,
            " UNION ALL SELECT 'steam', steam_id FROM steam_accounts WHERE ember_id = ",
            $who
        )
    };
}

/// Whether a sanction holds at the time the SQL expression `$now` gives, as
/// a condition on `sanctions`.
macro_rules! in_force {
    ($now:literal) => {
        concat!(
            "lifted_at IS NULL AND (expires_at IS NULL OR expires_at > ",
            $now,
            ") AND (kind <> 'warning' OR acknowledged_at IS NULL)"
        )
    };
}

pub mod admissions;
pub mod log;
pub mod people;
pub mod reports;
pub mod roles;
pub mod words;

/// The Discord account connected to `ember_id`, if any.
pub fn discord_of(tx: &Transaction<'_>, ember_id: &str) -> Result<Option<String>> {
    Ok(tx
        .query_row(
            "SELECT user_id FROM discord_accounts WHERE ember_id = ?1",
            [ember_id],
            |row| row.get(0),
        )
        .optional()?)
}

/// `mine`: the identifiers that are player `?1`'s (`subjects_of`). A case
/// lands on all of them (`open`) and every look-up of one player's cases
/// joins through them.
const MINE: &str = concat!("WITH mine (kind, value) AS (", subjects_of!("?1"), ")");

/// The sanctions held by `mine`, for a query that starts with `MINE`.
const HELD: &str = "SELECT j.sanction_id FROM sanction_subjects j
    JOIN mine m ON m.kind = j.kind AND m.value = j.value";

/// Whether a sanction holds at `?2`, as a condition on `sanctions`.
const IN_FORCE: &str = in_force!("?2");

/// An earlier user of this room key may hold an active case through any
/// of their own subjects. Test the hold without attaching a new subject.
pub fn barred_by_room_key(
    tx: &Transaction<'_>,
    digest: &str,
    now: u64,
    entrant: &str,
) -> Result<bool> {
    let mut query = tx.prepare_cached(&format!(
        "SELECT EXISTS (
             SELECT 1 FROM steam_room_keys k
             WHERE k.key_digest = ?1 AND k.ember_id <> ?3 AND EXISTS (
                 SELECT 1 FROM sanction_subjects j
                 WHERE (j.kind, j.value) IN ({subjects})
                 AND j.sanction_id IN (
                     SELECT id FROM sanctions WHERE kind IN ('ban', 'timeout') AND {IN_FORCE})))",
        subjects = subjects_of!("k.ember_id"),
    ))?;
    Ok(query.query_row(params![digest, now, entrant], |row| row.get(0))?)
}

/// The cases in force on `ember_id` and its accounts at `now`.
pub fn standing(tx: &Transaction<'_>, ember_id: &str, now: u64) -> Result<Standing> {
    let mut statement = tx.prepare_cached(&format!(
        "{MINE} SELECT id, kind, reason, expires_at FROM sanctions
         WHERE id IN ({HELD}) AND {IN_FORCE}
         ORDER BY id"
    ))?;
    let cases = statement.query_map(params![ember_id, now], |row| {
        Ok(Case {
            case: row.get(0)?,
            kind: db::known(row, 1, Kind::parse)?,
            reason: row.get(2)?,
            until: row.get(3)?,
        })
    })?;
    let mut standing = Standing {
        conduct: tx
            .query_row(
                "SELECT version FROM conduct_acceptances WHERE ember_id = ?1",
                [ember_id],
                |row| row.get(0),
            )
            .optional()?,
        ..Standing::default()
    };
    for case in cases {
        let case = case?;
        match case.kind {
            Kind::Warning => {
                standing.warning.get_or_insert(case);
            }
            Kind::Mute => keep_longer(&mut standing.muted, case),
            Kind::Timeout | Kind::Ban => keep_barring(&mut standing.barred, case),
        }
    }
    Ok(standing)
}

/// The player `ember_id` accepted code of conduct `version`, which must be
/// the current one.
pub fn accept_conduct(tx: &Transaction<'_>, ember_id: &str, version: u32, now: u64) -> Result<()> {
    if version != CONDUCT_VERSION {
        return Err(
            ApiFailure::invalid("That is not the current code of conduct.")
                .detail("version", CONDUCT_VERSION),
        );
    }
    tx.execute(
        "INSERT INTO conduct_acceptances (ember_id, version, accepted_at) VALUES (?1, ?2, ?3)
         ON CONFLICT (ember_id) DO UPDATE SET version = excluded.version,
             accepted_at = excluded.accepted_at",
        params![ember_id, version, now],
    )?;
    Ok(())
}

/// Which door of public rooms a player is at.
#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Door {
    Join,
    /// Naming a room: a muted player may join one, not name one.
    Create,
}

/// How a player the door let through is heard in the room.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Entry {
    Heard,
    /// A case lets them in and silences them there (`Standing::silenced`):
    /// the room's host is told before they arrive.
    Silenced,
}

/// Whether a moderator's case takes effect: the door of public rooms checks
/// players (`rooms.door`). Without that a case would be recorded and do
/// nothing, so none is opened.
pub fn cases_take_effect(config: &Config) -> bool {
    config
        .rooms
        .as_ref()
        .is_some_and(|rooms| rooms.door.is_some())
}

/// What a case holds its player by on this bridge, where cases take effect:
/// every account where the door asks for one, else the Ember ID and whatever
/// the player chose to connect.
pub fn cases_follow(config: &Config) -> Option<CasesFollow> {
    let door = config.rooms.as_ref()?.door?;
    Some(match door.accounts() {
        Some(_) => CasesFollow::Accounts,
        None => CasesFollow::EmberId,
    })
}

/// Lets `ember_id` through `door` of a public room of `game`, or refuses
/// them with the reason their client explains: the code of conduct first,
/// then, where `checks` asks for an account, one it takes (`account`, a Steam
/// proof only for `game`'s own app), then their cases.
/// Without `checks` everyone goes in, and is heard: cases do nothing there.
pub fn admit(
    tx: &Transaction<'_>,
    ember_id: &str,
    door: Door,
    game: Game,
    checks: Option<PublicDoor>,
    now: u64,
) -> Result<Entry> {
    let Some(checks) = checks else {
        return Ok(Entry::Heard);
    };
    let standing = standing(tx, ember_id, now)?;
    if !standing.conduct_accepted() {
        return Err(refusal(
            CONDUCT_REQUIRED,
            "Accept the code of conduct to play in public rooms.",
        )
        .detail("version", CONDUCT_VERSION));
    }
    if let Some(accounts) = checks.accounts() {
        account(tx, ember_id, game, accounts, now)?;
    }
    let entry = if standing.silenced() {
        Entry::Silenced
    } else {
        Entry::Heard
    };
    let held = standing
        .barred
        .or(standing.warning)
        .or(standing.muted.filter(|_| door == Door::Create));
    match held {
        None => Ok(entry),
        Some(case) => {
            let reason = if case.kind == Kind::Warning {
                WARNING_PENDING
            } else {
                SANCTIONED
            };
            let mut failure = refusal(reason, "A moderator's case keeps you out of public rooms.")
                .detail("case", case.case)
                .detail("kind", case.kind.as_str())
                .detail("message", case.reason);
            if let Some(until) = case.until {
                failure = failure.detail("until", until);
            }
            Err(failure)
        }
    }
}

/// Lets in `ember_id` to a room of `game` when they hold an account
/// `accounts` takes, else refuses them as `accounts` says
/// (`Accounts::none_held`).
fn account(
    tx: &Transaction<'_>,
    ember_id: &str,
    game: Game,
    accounts: Accounts,
    now: u64,
) -> Result<()> {
    let held = match accounts {
        Accounts::Steam => steam::proved(tx, ember_id, game, now)?,
        Accounts::Discord { min_age_days } => discord_aged(tx, ember_id, min_age_days, now)?,
        Accounts::SteamOrDiscord { min_age_days } => {
            steam::proved(tx, ember_id, game, now)?
                || discord_aged(tx, ember_id, min_age_days, now)?
        }
    };
    if held {
        Ok(())
    } else {
        let refused = accounts.none_held();
        Err(refusal(refused.reason, refused.message))
    }
}

/// Whether `ember_id` has a Discord account connected. One younger than
/// `min_age_days` is refused here with `DISCORD_TOO_NEW` and the time it
/// turns old enough.
fn discord_aged(tx: &Transaction<'_>, ember_id: &str, min_age_days: u64, now: u64) -> Result<bool> {
    let Some(discord) = discord_of(tx, ember_id)? else {
        return Ok(false);
    };
    let allowed_at = discord::created_at(&discord)
        .unwrap_or(u64::MAX)
        .saturating_add(min_age_days * 24 * 3600);
    if now < allowed_at {
        return Err(refusal(
            DISCORD_TOO_NEW,
            "Your Discord account is too new for public rooms.",
        )
        .detail("allowed_at", allowed_at));
    }
    Ok(true)
}

fn refusal(reason: &'static str, message: &'static str) -> ApiFailure {
    ApiFailure::new(ErrorCode::Forbidden, message).detail("reason", reason)
}

/// Keeps whichever of `kept` and `case` ends last; a permanent one never ends.
fn keep_longer(kept: &mut Option<Case>, case: Case) {
    let ends = |case: &Case| case.until.unwrap_or(u64::MAX);
    if kept.as_ref().is_none_or(|kept| ends(&case) > ends(kept)) {
        *kept = Some(case);
    }
}

/// A ban outranks a timeout; between equals, the one that ends last.
fn keep_barring(kept: &mut Option<Case>, case: Case) {
    match kept {
        Some(held) if held.kind == Kind::Ban && case.kind == Kind::Timeout => {}
        Some(held) if held.kind == Kind::Timeout && case.kind == Kind::Ban => *kept = Some(case),
        _ => keep_longer(kept, case),
    }
}

/// A case's own rules, before anything is read.
fn check(case: &OpenCase) -> Result<()> {
    reason::check(&case.reason)?;
    if let Some(note) = &case.note {
        reason::check(note)?;
    }
    // A mute and a timeout end on their own, a warning when it is read, and
    // a ban either way.
    match (case.kind, case.duration_secs) {
        (Kind::Mute | Kind::Timeout, None) => {
            return Err(ApiFailure::invalid("This kind of case needs a duration."));
        }
        (Kind::Warning, Some(_)) => {
            return Err(ApiFailure::invalid("A warning has no duration."));
        }
        _ => {}
    }
    if case
        .duration_secs
        .is_some_and(|secs| !(MIN_DURATION_SECS..=MAX_DURATION_SECS).contains(&secs))
    {
        return Err(ApiFailure::invalid(
            "A duration is one minute to one year; leave it out for a permanent ban.",
        ));
    }
    if case
        .room_id
        .as_deref()
        .is_some_and(|room_id| !is_hex(room_id, ROOM_ID_HEX))
    {
        return Err(ApiFailure::invalid("A room ID is 32 hex characters."));
    }
    Ok(())
}

/// A room ID's length in hex characters (`rooms::create`).
const ROOM_ID_HEX: usize = 32;

/// The room a case names must be one the bridge has, open or closed, or one
/// it no longer keeps whose players or reports moderation still holds: the
/// desk opens cases from those long after the room is gone.
fn room_known(tx: &Transaction<'_>, room_id: &str) -> Result<()> {
    let kept: bool = tx.query_row(
        "SELECT EXISTS (SELECT 1 FROM rooms WHERE room_id = ?1)",
        [room_id],
        |row| row.get(0),
    )?;
    if kept || admissions::names(tx, room_id)? || reports::names(tx, room_id)? {
        Ok(())
    } else {
        Err(ApiFailure::invalid("That room is not one this bridge has."))
    }
}

/// Opens `case` on every identifier of its player (`MINE`) for moderator `by`
/// (their Discord user ID) and answers its number. The Ember ID, and the room
/// when it names one, must be ones the bridge knows.
pub fn open(tx: &Transaction<'_>, case: &OpenCase, by: &str, now: u64) -> Result<u64> {
    check(case)?;
    known(tx, &case.ember_id)?;
    if let Some(room_id) = &case.room_id {
        room_known(tx, room_id)?;
    }
    tx.execute(
        "INSERT INTO sanctions (kind, ember_id, reason_code, reason, note, room_id, issued_by, issued_at,
             expires_at)
         VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9)",
        params![
            case.kind.as_str(),
            case.ember_id,
            case.reason_code.as_str(),
            case.reason,
            case.note,
            case.room_id,
            by,
            now,
            case.duration_secs.map(|secs| now + secs),
        ],
    )?;
    let number = tx.last_insert_rowid();
    tx.execute(
        &format!(
            "{MINE} INSERT INTO sanction_subjects (sanction_id, kind, value)
             SELECT ?2, kind, value FROM mine"
        ),
        params![case.ember_id, number],
    )?;
    let number = number as u64;
    audit(
        tx,
        now,
        ("moderator", by.to_owned()),
        &log::opened(case.kind),
        &log::target(number),
        "ok",
        Some(&case.reason),
    )?;
    Ok(number)
}

/// `ember_id` connected a Discord account or proved a Steam account: every
/// case in force on any of its identifiers now lands on all of them, as one
/// opened today would, so a case opened before the account came follows it to
/// another Ember ID, and a case already on the account holds the Ember ID.
/// Cases that ended stay where they were.
pub fn carry(tx: &Transaction<'_>, ember_id: &str, now: u64) -> Result<()> {
    tx.execute(
        &format!(
            "{MINE} INSERT OR IGNORE INTO sanction_subjects (sanction_id, kind, value)
             SELECT held.id, mine.kind, mine.value
             FROM (SELECT id FROM sanctions WHERE id IN ({HELD}) AND {IN_FORCE}) held, mine"
        ),
        params![ember_id, now],
    )?;
    Ok(())
}

/// `details.reason` of a moderator refused a case of their own.
pub const OWN_CASE: &str = "own_case";

/// Not found for an Ember ID the bridge does not know.
fn known(tx: &Transaction<'_>, ember_id: &str) -> Result<()> {
    let known: bool = tx.query_row(
        "SELECT EXISTS (SELECT 1 FROM identities WHERE ember_id = ?1)",
        [ember_id],
        |row| row.get(0),
    )?;
    if known {
        Ok(())
    } else {
        Err(ApiFailure::not_found())
    }
}

/// What moderators know of `ember_id`, with the public room they have open
/// now (`room`).
pub fn file(
    tx: &Transaction<'_>,
    ember_id: &str,
    room: Option<ModeratedRoom>,
    now: u64,
) -> Result<PlayerFile> {
    known(tx, ember_id)?;
    let mut statement = tx.prepare_cached(&format!(
        "{MINE} SELECT id, kind, reason_code, reason, note, room_id, issued_by, issued_at,
             expires_at, acknowledged_at, lifted_by, lifted_at, lift_reason, {IN_FORCE}
         FROM sanctions WHERE id IN ({HELD})
         ORDER BY id DESC"
    ))?;
    let cases = statement
        .query_map(params![ember_id, now], |row| {
            let lifted = match (row.get(10)?, row.get(11)?, row.get(12)?) {
                (Some(by), Some(at), Some(reason)) => Some(Lifted { by, at, reason }),
                _ => None,
            };
            Ok(CaseRecord {
                case: row.get(0)?,
                kind: db::known(row, 1, Kind::parse)?,
                reason_code: db::known(row, 2, ReasonCode::parse)?,
                reason: row.get(3)?,
                note: row.get(4)?,
                room_id: row.get(5)?,
                issued_by: row.get(6)?,
                issued_at: row.get(7)?,
                until: row.get(8)?,
                acknowledged_at: row.get(9)?,
                lifted,
                in_force: row.get(13)?,
            })
        })?
        .collect::<rusqlite::Result<Vec<_>>>()?;
    Ok(PlayerFile {
        ember_id: ember_id.to_owned(),
        discord: discord_of(tx, ember_id)?,
        steam: steam::account_of(tx, ember_id)?,
        standing: standing(tx, ember_id, now)?,
        cases,
        room,
    })
}

/// A moderator acting now: their Ember ID, and the Discord account whose
/// role makes them one, which every case and audit row names.
pub struct Moderator {
    pub ember_id: String,
    pub discord: String,
}

/// Whether case `case` is held by any identifier of `ember_id`.
fn holds(tx: &Transaction<'_>, ember_id: &str, case: u64) -> Result<bool> {
    Ok(tx.query_row(
        &format!("{MINE} SELECT ?2 IN ({HELD})"),
        params![ember_id, case],
        |row| row.get(0),
    )?)
}

/// Ends case `case` early. No moderator lifts a case held by their own
/// identifiers (their Ember ID, Discord account or Steam account, `MINE`),
/// and a case lifted already says who lifted it and when
/// (`ALREADY_LIFTED`): the first lift and its reason stand.
pub fn lift(tx: &Transaction<'_>, case: u64, by: &Moderator, why: &str, now: u64) -> Result<()> {
    reason::check(why)?;
    let Some((lifted_by, lifted_at)) = tx
        .query_row(
            "SELECT lifted_by, lifted_at FROM sanctions WHERE id = ?1",
            [case],
            |row| {
                Ok((
                    row.get::<_, Option<String>>(0)?,
                    row.get::<_, Option<u64>>(1)?,
                ))
            },
        )
        .optional()?
    else {
        return Err(ApiFailure::not_found());
    };
    if holds(tx, &by.ember_id, case)? {
        return Err(ApiFailure::new(
            ErrorCode::Forbidden,
            "Moderators do not lift their own cases.",
        )
        .detail("reason", OWN_CASE));
    }
    if let Some(at) = lifted_at {
        let lifted_by = lifted_by.ok_or_else(ApiFailure::unavailable)?;
        return Err(
            ApiFailure::new(ErrorCode::StaleRevision, "This case was lifted already.")
                .detail("reason", ALREADY_LIFTED)
                .detail("by", lifted_by)
                .detail("at", at),
        );
    }
    tx.execute(
        "UPDATE sanctions SET lifted_by = ?2, lifted_at = ?3, lift_reason = ?4 WHERE id = ?1",
        params![case, by.discord, now, why],
    )?;
    audit(
        tx,
        now,
        ("moderator", by.discord.clone()),
        log::LIFT,
        &log::target(case),
        "ok",
        Some(why),
    )
}

/// The player `ember_id` read warning `case`, one of theirs not lifted.
/// Acknowledging it again answers again; any other case is not found.
pub fn acknowledge(tx: &Transaction<'_>, ember_id: &str, case: u64, now: u64) -> Result<()> {
    let changed = tx.execute(
        &format!(
            "{MINE} UPDATE sanctions SET acknowledged_at = COALESCE(acknowledged_at, ?3)
             WHERE id = ?2 AND kind = 'warning' AND lifted_at IS NULL AND id IN ({HELD})"
        ),
        params![ember_id, case, now],
    )?;
    if changed == 0 {
        Err(ApiFailure::not_found())
    } else {
        Ok(())
    }
}

#[cfg(test)]
mod people_tests;
#[cfg(test)]
mod tests;
