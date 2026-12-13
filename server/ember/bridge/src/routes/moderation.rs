//! Moderation's routes (docs/design/MODERATION.md). A player reads their own
//! standing, accepts the code of conduct and acknowledges a warning with
//! their game session. A moderator reads (rooms, player files, the log) with
//! the game or any web desk session, and changes from a desk session that
//! proved them (`Desk::may_moderate`): opened from the game, or signed in with
//! Discord on /mod. A desk signed in with a site account alone moderates
//! nothing, so a stolen site account cannot.
//!
//! A moderator is an Ember ID whose connected Discord account holds a
//! moderator role now (`moderation::roles`). Moderators open no case on
//! another moderator and lift none held by their own identifiers, and each
//! makes at most `CHANGES_PER_WINDOW` changes a window; every change is
//! audited with its reason (`moderation::log`).
use axum::{
    extract::{Path, Query, State, rejection::QueryRejection},
    http::{HeaderMap, StatusCode},
    response::{IntoResponse, Response},
};
use ember_protocol::{
    api::ErrorCode,
    moderation::{Because, CASES_PATH, ConductAccepted, ModeratedRooms, OpenCase, Opened},
};
use serde::Deserialize;

use crate::{
    AppState, auth,
    error::{ApiFailure, Result},
    http::{Body, GENERAL_BODY, bearer, idempotency_key, ok},
    moderation::{self, Moderator, roles},
    routes::{idempotency::ServiceCall, organizer::reader, play::playing, reason, rooms},
};

/// `details.reason` of a case refused because its player moderates.
const ON_MODERATOR: &str = "on_moderator";

/// Changes one moderator may make per window.
const CHANGES_PER_WINDOW: usize = 30;
const CHANGE_WINDOW_SECS: u64 = 10 * 60;

/// `GET STANDING_PATH`: the session player's cases in force and the code of
/// conduct they accepted.
pub async fn standing(State(state): State<AppState>, headers: HeaderMap) -> Result<Response> {
    let ember_id = playing(&state, &headers)
        .await?
        .ember_id
        .as_str()
        .to_owned();
    let now = state.now();
    let standing = state
        .db
        .read(move |tx| moderation::standing(tx, &ember_id, now))
        .await?;
    Ok(ok(&standing))
}

/// `POST CONDUCT_PATH`: the session player accepted the code of conduct.
pub async fn accept_conduct(
    State(state): State<AppState>,
    headers: HeaderMap,
    body: Body<GENERAL_BODY>,
) -> Result<Response> {
    let ember_id = playing(&state, &headers)
        .await?
        .ember_id
        .as_str()
        .to_owned();
    let accepted: ConductAccepted = body.parse()?;
    let now = state.now();
    state
        .db
        .write(move |tx| moderation::accept_conduct(tx, &ember_id, accepted.version, now))
        .await?;
    Ok(StatusCode::NO_CONTENT.into_response())
}

/// `POST acknowledge_path`: the session player read their warning.
pub async fn acknowledge(
    State(state): State<AppState>,
    headers: HeaderMap,
    Path(case): Path<u64>,
) -> Result<Response> {
    let ember_id = playing(&state, &headers)
        .await?
        .ember_id
        .as_str()
        .to_owned();
    let now = state.now();
    state
        .db
        .write(move |tx| moderation::acknowledge(tx, &ember_id, case, now))
        .await?;
    Ok(StatusCode::NO_CONTENT.into_response())
}

/// `POST CASES_PATH` with an `Idempotency-Key`: a moderator opens a case,
/// answered with its number. A repeat under the moderator's key, as a second
/// click sends, answers the case the first opened.
pub async fn open_case(
    State(state): State<AppState>,
    headers: HeaderMap,
    body: Body<GENERAL_BODY>,
) -> Result<Response> {
    let by = changer(&state, &headers).await?.discord;
    if !moderation::cases_take_effect(&state.config) {
        return Err(ApiFailure::invalid(
            "This bridge's public rooms let every player in, so a case would not take effect.",
        ));
    }
    let key = idempotency_key(&headers)?;
    let case: OpenCase = body.parse()?;
    if moderating(&state, case.ember_id.clone()).await?.is_some() {
        return Err(ApiFailure::new(
            ErrorCode::Forbidden,
            "Moderators do not open cases on moderators.",
        )
        .detail("reason", ON_MODERATOR));
    }
    let actor = format!("moderator:{by}");
    ServiceCall::new(CASES_PATH)
        .run(&state, actor, key, case, move |tx, ctx, _, case| {
            let opened = Opened {
                case: moderation::open(tx, &case, &by, ctx.now)?,
            };
            let body = serde_json::to_value(opened).map_err(|_| ApiFailure::unavailable())?;
            Ok((StatusCode::CREATED, body))
        })
        .await
}

/// `POST lift_path`: a moderator ends a case early.
pub async fn lift_case(
    State(state): State<AppState>,
    headers: HeaderMap,
    Path(case): Path<u64>,
    body: Body<GENERAL_BODY>,
) -> Result<Response> {
    let by = changer(&state, &headers).await?;
    let because: Because = body.parse()?;
    let now = state.now();
    state
        .db
        .write(move |tx| moderation::lift(tx, case, &by, &because.reason, now))
        .await?;
    Ok(StatusCode::NO_CONTENT.into_response())
}

/// `GET ROOMS_PATH`: the public rooms open now.
pub async fn list_rooms(State(state): State<AppState>, headers: HeaderMap) -> Result<Response> {
    looker(&state, &headers).await?;
    let rooms = state.db.read(rooms::moderated).await?;
    Ok(ok(&ModeratedRooms { rooms }))
}

/// `POST close_path`: a moderator closes a public room.
pub async fn close_room(
    State(state): State<AppState>,
    headers: HeaderMap,
    Path(room_id): Path<String>,
    body: Body<GENERAL_BODY>,
) -> Result<Response> {
    let supervisor = rooms::supervisor(&state)?;
    let by = changer(&state, &headers).await?.discord;
    let because: Because = body.parse()?;
    reason::check(&because.reason)?;
    let closer = rooms::Closer::Moderator {
        by,
        reason: because.reason,
    };
    rooms::shut(&state, &supervisor, room_id, closer).await?;
    Ok(StatusCode::NO_CONTENT.into_response())
}

/// `?before=` of `GET LOG_PATH`.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct LogQuery {
    before: Option<u64>,
}

/// `GET LOG_PATH`: what moderators did, newest first (`moderation::log`).
pub async fn log(
    State(state): State<AppState>,
    headers: HeaderMap,
    query: std::result::Result<Query<LogQuery>, QueryRejection>,
) -> Result<Response> {
    looker(&state, &headers).await?;
    let before = query
        .ok()
        .and_then(|Query(query)| query.before.map(i64::try_from).transpose().ok())
        .ok_or_else(|| ApiFailure::invalid("before is an entry of the log."))?;
    let page = state
        .db
        .read(move |tx| moderation::log::page(tx, before))
        .await?;
    Ok(ok(&page))
}

/// `GET player_path`: a player's file.
pub async fn player(
    State(state): State<AppState>,
    headers: HeaderMap,
    Path(ember_id): Path<String>,
) -> Result<Response> {
    looker(&state, &headers).await?;
    let now = state.now();
    let file = state
        .db
        .read(move |tx| {
            let room = rooms::opened_by(tx, &ember_id)?;
            moderation::file(tx, &ember_id, room, now)
        })
        .await?;
    Ok(ok(&file))
}

/// The Discord account of a moderator reading, with the game or the desk.
pub(super) async fn looker(state: &AppState, headers: &HeaderMap) -> Result<String> {
    let ember_id = reader(state, headers).await?;
    moderator(state, ember_id).await
}

/// A moderator changing something, from a web desk session that proved them
/// (`Desk::may_moderate`), within their changes for the window.
pub(super) async fn changer(state: &AppState, headers: &HeaderMap) -> Result<Moderator> {
    if bearer(headers).is_some() {
        return Err(ApiFailure::forbidden());
    }
    let desk = auth::desk(state, headers)
        .await?
        .ok_or_else(ApiFailure::unauthenticated)?;
    if !desk.csrf_ok(headers) || !desk.may_moderate() {
        return Err(ApiFailure::forbidden());
    }
    let discord = moderator(state, desk.ember_id.clone()).await?;
    state
        .rate
        .check(
            &format!("moderation:{discord}"),
            CHANGES_PER_WINDOW,
            CHANGE_WINDOW_SECS,
            state.now(),
        )
        .map_err(ApiFailure::rate_limited)?;
    Ok(Moderator {
        ember_id: desk.ember_id,
        discord,
    })
}

/// The Discord account of `ember_id` when it moderates now.
pub(crate) async fn moderating(state: &AppState, ember_id: String) -> Result<Option<String>> {
    let Some(discord) = state
        .db
        .read(move |tx| moderation::discord_of(tx, &ember_id))
        .await?
    else {
        return Ok(None);
    };
    Ok(roles::moderates(state, &discord).await?.then_some(discord))
}

/// The Discord account of `ember_id` when it moderates now; forbidden
/// otherwise.
async fn moderator(state: &AppState, ember_id: String) -> Result<String> {
    moderating(state, ember_id)
        .await?
        .ok_or_else(ApiFailure::forbidden)
}
