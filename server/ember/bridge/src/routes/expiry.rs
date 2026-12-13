//! Matches nobody plays expire (docs/guides/INTEGRATIONS.md, "Matches nobody
//! plays"). A match stores its current deadline (`expires_at`) and how long a
//! quiet match lives (`expiry_secs`). Creating the match, issuing a permit and
//! settling a game (`extend`, called inside those transactions) each set the
//! deadline to now plus that lifetime, but never past the latest a match whose
//! platform caps its lifetime may live (`ends_by`). The snapshot, the
//! assignment list and the sweep all read `expires_at` as it is.
use ember_protocol::{event::Kind, matches::MatchState};
use rusqlite::{Transaction, params};
use serde_json::json;

use crate::{
    audit::audit,
    config::Policy,
    ctx::Ctx,
    error::Result,
    routes::ledger::{Match, bump, load_listed, match_event, participants, release},
};

/// Matches expired in one pass; the rest wait for the next.
const EXPIRE_BATCH: i64 = 50;
/// The open matches past their deadline, read off migration 073's index of
/// open matches alone (the sweep runs every 10 s holding the database). Its
/// state list is the index's own: a different one makes SQLite refuse the
/// statement, which `the_sweep_reads_only_open_matches` catches.
const STALE: &str = "SELECT m.id FROM matches m INDEXED BY matches_expiring
     WHERE m.expires_at IS NOT NULL AND m.expires_at <= ?1
       AND m.state NOT IN ('completed', 'cancelled', 'failed', 'expired', 'needs_review')
       AND ((NOT EXISTS (SELECT 1 FROM attempts a WHERE a.match_id = m.id AND a.state IN ('permitted', 'review'))
             AND NOT EXISTS (SELECT 1 FROM match_rooms r WHERE r.match_id = m.id AND r.lease_expires_at > ?1))
         OR m.ends_by <= ?1)
     ORDER BY m.expires_at, m.id LIMIT ?2";
/// An expired match stays in its players' assignments this long, so the game
/// can show it as expired instead of it vanishing.
pub const EXPIRED_LISTED_SECS: u64 = 24 * 60 * 60;

/// How long a new match lives while quiet. A match nobody plays expires. A
/// lobby or bracket set ends with its lobby or tournament instead (a bracket
/// waits on its sets), so it has no expiry. Never longer than the platform's
/// cap (`Policy::max_lifetime_secs`).
pub fn lifetime(ctx: &Ctx, is_set: bool, policy: Policy) -> Option<u64> {
    let secs = ctx.config.match_expiry_secs();
    (!is_set).then(|| policy.max_lifetime_secs.map_or(secs, |cap| secs.min(cap)))
}

/// Game activity: moves the match's deadline to a whole lifetime from now, so
/// a set the players are working through is never cut off. Called inside the
/// transaction that issues a permit or settles a game (a result, an abort, a
/// voided game or a correction). Never moves a deadline earlier, nor past the
/// match's `ends_by`.
pub fn extend(tx: &Transaction<'_>, now: u64, match_id: &str) -> Result<()> {
    tx.execute(
        "UPDATE matches SET expires_at = MAX(expires_at, MIN(?1 + expiry_secs, COALESCE(ends_by, ?1 + expiry_secs)))
         WHERE id = ?2 AND expiry_secs IS NOT NULL",
        params![now, match_id],
    )?;
    Ok(())
}

/// Expires the matches nobody played. A match expires once its deadline has
/// passed and nothing is happening in it: no game open (permitted, or held
/// for review) and no live provisioning lease. One waiting for an organizer's
/// review (`needs_review`) never does. It ends as `expired`, not `cancelled`,
/// so a platform does not read it as a request to play it again, and its
/// players are free as after a cancellation.
///
/// A match with a capped lifetime expires at its `ends_by` whatever is
/// happening in it, its open game called off: its platform counts its players
/// free from then, and a game or a claim renewing its lease would otherwise
/// hold them past it.
pub fn expire_stale(tx: &Transaction<'_>, ctx: &Ctx) -> Result<()> {
    let ids = tx
        .prepare(STALE)?
        .query_map(params![ctx.now, EXPIRE_BATCH], |row| {
            row.get::<_, String>(0)
        })?
        .collect::<rusqlite::Result<Vec<_>>>()?;
    for id in ids {
        let Some(found) = load_listed(tx, &id)? else {
            continue;
        };
        expire_and_release(tx, ctx, &found)?;
    }
    Ok(())
}

fn expire_and_release(tx: &Transaction<'_>, ctx: &Ctx, found: &Match) -> Result<()> {
    // Only a match at its cap has one; reports that come later are kept as
    // evidence only, as after a cancellation.
    tx.execute(
        "UPDATE attempts SET state = 'aborted' WHERE match_id = ?1 AND state IN ('permitted', 'review')",
        [&found.id],
    )?;
    let revision = bump(tx, found, MatchState::Expired, ctx.now)?;
    let expires_at: u64 = tx.query_row(
        "SELECT expires_at FROM matches WHERE id = ?1",
        [&found.id],
        |row| row.get(0),
    )?;
    match_event(
        tx,
        ctx,
        found,
        Kind::MatchExpired,
        json!({
            "match_id": found.id,
            "match_revision": revision.to_string(),
            "state": MatchState::Expired,
            "reason": "not_played",
            "expires_at": expires_at,
        }),
    )?;
    audit(
        tx,
        ctx.now,
        ("bridge", "maintenance".into()),
        "match.expire",
        &found.id,
        "ok",
        Some("not_played"),
    )?;
    release(
        tx,
        ctx,
        found,
        &participants(tx, &found.id, found.generation)?,
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::Db;

    /// The sweep reads the open matches' index alone, never every match that
    /// ever expired.
    #[tokio::test]
    async fn the_sweep_reads_only_open_matches() {
        let db = Db::open(std::path::Path::new(":memory:")).unwrap();
        let plan = db
            .read(|tx| Ok(crate::db::query_plan(tx, STALE)?))
            .await
            .unwrap();
        assert!(
            plan[0].starts_with("SEARCH m USING INDEX matches_expiring (expires_at"),
            "{plan:?}"
        );
        assert!(
            !plan.iter().any(|step| step.starts_with("SCAN")),
            "{plan:?}"
        );
    }
}
