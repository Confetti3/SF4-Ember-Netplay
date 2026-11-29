//! Moderation's routes for the people side (docs/design/MODERATION.md): a
//! player reports another with their game session; a moderator reads who a
//! room admitted, finds a player and reads the open reports as they read
//! anything else, and sets reports aside as they make any other change
//! (`routes::moderation`).
use axum::{
    extract::{Path, Query, State},
    http::{HeaderMap, StatusCode},
    response::{IntoResponse, Response},
};
use ember_protocol::{
    moderation_people::{AdmittedPlayers, Dismissal, FoundPlayers, Report, ReportQueue},
    play::is_hex,
};
use serde::Deserialize;

use super::moderation::{changer, looker};
use crate::{
    AppState, cards,
    error::{ApiFailure, Result},
    http::{Body, GENERAL_BODY, ok},
    moderation::{admissions, people, reports},
    routes::play::playing,
};

/// Reports one player may file per window.
const REPORTS_PER_WINDOW: usize = 10;
const REPORT_WINDOW_SECS: u64 = 24 * 3600;

/// `POST REPORTS_PATH`: the session player reports the player a card names,
/// in a public room that admitted both lately.
pub async fn report(
    State(state): State<AppState>,
    headers: HeaderMap,
    body: Body<GENERAL_BODY>,
) -> Result<Response> {
    let reporter = playing(&state, &headers)
        .await?
        .ember_id
        .as_str()
        .to_owned();
    if !super::rooms::enabled(&state) {
        return Err(ApiFailure::not_found());
    }
    let report: Report = body.parse()?;
    report.check().map_err(|_| {
        ApiFailure::invalid("A report names a room and the card of a player in it.")
    })?;
    let now = state.now();
    state
        .rate
        .check(
            &format!("report:{reporter}"),
            REPORTS_PER_WINDOW,
            REPORT_WINDOW_SECS,
            now,
        )
        .map_err(ApiFailure::rate_limited)?;
    let account = cards::open(&state.keys, &report.card, now)
        .ok_or_else(|| ApiFailure::invalid("That card is not one this bridge issued lately."))?;
    state
        .db
        .write(move |tx| {
            let reported = people::ember_of(tx, &account)?.ok_or_else(ApiFailure::not_found)?;
            reports::file(
                tx,
                &reporter,
                &reported,
                &report.room_id,
                report.reason_code,
                now,
            )
        })
        .await?;
    Ok(StatusCode::NO_CONTENT.into_response())
}

/// `GET REPORTS_PATH`: the players with open reports.
pub async fn queue(State(state): State<AppState>, headers: HeaderMap) -> Result<Response> {
    looker(&state, &headers).await?;
    let now = state.now();
    let reported = state.db.read(move |tx| reports::queue(tx, now)).await?;
    Ok(ok(&ReportQueue { reported }))
}

/// `POST DISMISS_PATH`: a moderator sets a player's open reports aside.
pub async fn dismiss(
    State(state): State<AppState>,
    headers: HeaderMap,
    body: Body<GENERAL_BODY>,
) -> Result<Response> {
    let by = changer(&state, &headers).await?;
    let dismissal: Dismissal = body.parse()?;
    let now = state.now();
    state
        .db
        .write(move |tx| {
            reports::dismiss(tx, &dismissal.ember_id, &by.discord, &dismissal.reason, now)
        })
        .await?;
    Ok(StatusCode::NO_CONTENT.into_response())
}

/// `GET admitted_path`: the players a room admitted.
pub async fn admitted(
    State(state): State<AppState>,
    headers: HeaderMap,
    Path(room_id): Path<String>,
) -> Result<Response> {
    looker(&state, &headers).await?;
    if !is_hex(&room_id, 32) {
        return Err(ApiFailure::not_found());
    }
    let now = state.now();
    let players = state
        .db
        .read(move |tx| admissions::admitted(tx, &room_id, now))
        .await?;
    Ok(ok(&AdmittedPlayers { players }))
}

#[derive(Deserialize)]
pub struct Search {
    q: String,
}

/// `GET PLAYERS_PATH`: the players a search finds.
pub async fn players(
    State(state): State<AppState>,
    headers: HeaderMap,
    Query(search): Query<Search>,
) -> Result<Response> {
    looker(&state, &headers).await?;
    let now = state.now();
    let players = state
        .db
        .read(move |tx| people::search(tx, &search.q, now))
        .await?;
    Ok(ok(&FoundPlayers { players }))
}
