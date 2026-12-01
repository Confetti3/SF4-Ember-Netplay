//! `POST steam::PROOF_PATH`: the session player's Steam account, proved with
//! the game's Steam ticket (docs/design/STEAM_PROOF.md, `crate::steam`).
use axum::{
    extract::{Query, State},
    http::HeaderMap,
    response::Response,
};
use ember_protocol::steam::Proof;

use crate::{
    AppState,
    error::{ApiFailure, Result},
    http::{Body, GENERAL_BODY, ok},
    routes::{
        play::playing,
        rooms::{GameQuery, listed_game},
    },
    steam,
};

/// Proofs one player may send per window. The game sends one each run; a
/// refused ticket counts too.
const PROOFS_PER_WINDOW: usize = 10;
const PROOF_WINDOW_SECS: u64 = 3600;

/// Answers with the account kept (`steam::SteamAccount`). `?game=` names the
/// game whose Steam app the ticket must be for, SF4's when absent. Not found
/// where no door takes a Steam account (`steam::offered`).
pub async fn prove(
    State(state): State<AppState>,
    Query(query): Query<GameQuery>,
    headers: HeaderMap,
    body: Body<GENERAL_BODY>,
) -> Result<Response> {
    let ember_id = playing(&state, &headers)
        .await?
        .ember_id
        .as_str()
        .to_owned();
    if !steam::offered(&state) {
        return Err(ApiFailure::not_found());
    }
    let game = listed_game(query.game.as_deref())?;
    let proof: Proof = body.parse()?;
    let now = state.now();
    state
        .rate
        .check(
            &format!("steam:{ember_id}"),
            PROOFS_PER_WINDOW,
            PROOF_WINDOW_SECS,
            now,
        )
        .map_err(ApiFailure::rate_limited)?;
    let key = state.steam_key;
    let account = state
        .db
        .write(move |tx| steam::prove(tx, key, &game, &ember_id, &proof, now))
        .await?;
    Ok(ok(&account))
}
