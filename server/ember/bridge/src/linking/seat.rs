//! Seats taken by claim (`config::Seating::ByClaim`). A platform that found a
//! player on another bridge names their Ember ID, and its match seats that
//! Ember ID before anything here links it. The seat's participant is the
//! connection's account whose subject is the Ember ID itself (`subject`).
//!
//! The player's first signed claim on the match is their consent: it links
//! the Ember ID on the connection as that account, `approved_via` `claim`,
//! with the subject as the evidence in `claim_id` (`confirm`). Until then the
//! platform holds nothing it did not send, and the player reads as absent.
//! Only a connection that seats by claim reads or links these accounts.
use ember_protocol::{EmberId, event::Kind};
use rusqlite::{OptionalExtension, Transaction, params};
use serde_json::json;

use super::account;
use crate::{
    config::Seating,
    ctx::Ctx,
    error::Result,
    events::{NewEvent, emit},
    util::new_id,
};

/// `links.approved_via` of a link a claim made.
const APPROVED_VIA: &str = "claim";

/// The subject of the account a seat taken by claim is held as.
fn subject(ember_id: &EmberId) -> String {
    format!("ember:{}", ember_id.as_str())
}

/// Whether `connection_id` seats by claim.
fn by_claim(ctx: &Ctx, connection_id: &str) -> bool {
    ctx.config
        .connection(connection_id)
        .is_some_and(|(_, connection)| connection.seating == Seating::ByClaim)
}

/// The seat account of `ember_id` on `connection_id` held as
/// `participant_id`, if no link holds it: a provider may name its accounts
/// anything, `ember:` too, and link one to another Ember ID.
fn free_account(
    tx: &Transaction<'_>,
    connection_id: &str,
    participant_id: &str,
    ember_id: &EmberId,
) -> Result<Option<String>> {
    Ok(tx
        .query_row(
            "SELECT a.id FROM external_accounts a
             WHERE a.connection_id = ?1 AND a.subject = ?2 AND a.participant_id = ?3
               AND NOT EXISTS (SELECT 1 FROM links l WHERE l.account_id = a.id AND l.revoked_at IS NULL)",
            params![connection_id, subject(ember_id), participant_id],
            |row| row.get(0),
        )
        .optional()?)
}

/// The participant `ember_id` is seated as on `connection_id`, which seats by
/// claim, while nothing links it there; None when a link holds that account.
pub fn participant(
    tx: &Transaction<'_>,
    connection_id: &str,
    ember_id: &EmberId,
    now: u64,
) -> Result<Option<String>> {
    let (_, participant_id) = account(tx, connection_id, &subject(ember_id), "", now)?;
    Ok(free_account(tx, connection_id, &participant_id, ember_id)?.map(|_| participant_id))
}

/// Whether `participant_id` is a seat a claim will link to `ember_id` on
/// `connection_id` (`ledger::insert_match`).
pub fn pending(
    tx: &Transaction<'_>,
    ctx: &Ctx,
    connection_id: &str,
    participant_id: &str,
    ember_id: &EmberId,
) -> Result<bool> {
    Ok(by_claim(ctx, connection_id)
        && free_account(tx, connection_id, participant_id, ember_id)?.is_some())
}

/// Links the fighter `ember_id`, seated as `participant_id` on the match's
/// connection, when it seats by claim, the seat is still free and nothing
/// links the Ember ID there yet. Any other seat is left as it is.
pub fn confirm(
    tx: &Transaction<'_>,
    ctx: &Ctx,
    tenant_id: &str,
    connection_id: &str,
    participant_id: &str,
    ember_id: &EmberId,
) -> Result<()> {
    if !by_claim(ctx, connection_id) {
        return Ok(());
    }
    let Some(account_id) = free_account(tx, connection_id, participant_id, ember_id)? else {
        return Ok(());
    };
    let linked: bool = tx.query_row(
        "SELECT EXISTS (SELECT 1 FROM links WHERE ember_id = ?1 AND connection_id = ?2 AND revoked_at IS NULL)",
        params![ember_id.as_str(), connection_id],
        |row| row.get(0),
    )?;
    if linked {
        return Ok(());
    }
    let link_id = new_id("lnk");
    let subject = subject(ember_id);
    tx.execute(
        "INSERT INTO links (id, account_id, connection_id, ember_id, approved_via, claim_id, consented_at, approved_at)
         VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?7)",
        params![link_id, account_id, connection_id, ember_id.as_str(), APPROVED_VIA, subject, ctx.now],
    )?;
    emit(
        tx,
        &ctx.config,
        ctx.now,
        NewEvent {
            kind: Kind::LinkCompleted,
            tenant_id,
            connection_id: Some(connection_id),
            subject: format!("links/{link_id}"),
            match_id: None,
            ember_id: Some(ember_id),
            lobby_id: None,
            tournament_id: None,
            data: json!({
                "link_id": link_id,
                "ember_id": ember_id,
                "connection_id": connection_id,
                "participant_id": participant_id,
                "approved_via": APPROVED_VIA,
            }),
        },
    )?;
    Ok(())
}
