//! The ranking routes (docs/design/SKILL_BADGE.md, "Rankings"): a player's
//! own standing, their choice to take part, their rating details and the
//! board, for players and (the board alone) for the website. Only where public rooms are on, since
//! only their games are rated.
//!
//! Each route is one game's (`?game=`, a key of `ember_protocol::rooms::GAMES`;
//! SF4's when absent, so a request that predates games is answered as it
//! was): SFV Ember asks for its own, and the website for each in turn.
use std::{collections::HashMap, sync::Arc};

use axum::{
    extract::{Query, State},
    http::HeaderMap,
    response::Response,
};
use ember_protocol::skill::{Board, BoardEntry, MAX_BOARD, RankingChoice, RatingDetails};

use crate::{
    AppState,
    auth::Player,
    error::{ApiFailure, Result},
    game::{GameQuery, requested},
    http::{Body, GENERAL_BODY, ok},
    routes::{
        play::playing,
        rooms::{self, classes_shown, developers},
    },
    skill::{account, explain, ranking},
};

/// Ranking requests one player may make per window, all routes together.
const REQUESTS_PER_WINDOW: usize = 60;
const WINDOW_SECS: u64 = 10 * 60;

/// `GET /v1/ranking/me?game=`. A write: a class shown is remembered as
/// shown, as a ticket's is.
pub async fn standing(
    State(state): State<AppState>,
    Query(query): Query<GameQuery>,
    headers: HeaderMap,
) -> Result<Response> {
    let (player, now) = admit(&state, &headers).await?;
    let game = requested(&state, query.game);
    let (shown, developers) = (classes_shown(&state), developers(&state));
    let standing = state
        .db
        .write(move |tx| {
            ranking::standing(tx, game.as_str(), &player.ember_id, shown, &developers, now)
        })
        .await?;
    Ok(ok(&standing))
}

/// `PUT /v1/ranking/me?game=`, answered with the standing after it.
pub async fn choose(
    State(state): State<AppState>,
    Query(query): Query<GameQuery>,
    headers: HeaderMap,
    body: Body<GENERAL_BODY>,
) -> Result<Response> {
    let (player, now) = admit(&state, &headers).await?;
    let game = requested(&state, query.game);
    let chosen: RankingChoice = body.parse()?;
    chosen.check()?;
    let (shown, developers) = (classes_shown(&state), developers(&state));
    let standing = state
        .db
        .write(move |tx| {
            ranking::choose(
                tx,
                game.as_str(),
                &player.ember_id,
                chosen,
                shown,
                &developers,
                now,
            )
        })
        .await?;
    Ok(ok(&standing))
}

/// `GET /v1/ranking/rating?game=`: the player's own rating details in a game,
/// as the website shows them.
pub async fn rating(
    State(state): State<AppState>,
    Query(query): Query<GameQuery>,
    headers: HeaderMap,
) -> Result<Response> {
    let (player, now) = admit(&state, &headers).await?;
    let game = requested(&state, query.game);
    let shown = classes_shown(&state);
    let rating = state
        .db
        .read(move |tx| {
            // While classes are hidden a rating is not shown either.
            if !shown {
                return Ok(None);
            }
            let Some(account) = account(tx, &player.ember_id)? else {
                return Ok(None);
            };
            explain::own_rating(tx, game.as_str(), &account, now)
        })
        .await?;
    Ok(ok(&RatingDetails {
        rating,
        rules: explain::RULES,
    }))
}

/// `GET /v1/ranking/board?game=`: empty while classes are hidden.
pub async fn board(
    State(state): State<AppState>,
    Query(query): Query<GameQuery>,
    headers: HeaderMap,
) -> Result<Response> {
    let (player, now) = admit(&state, &headers).await?;
    let game = requested(&state, query.game);
    if !classes_shown(&state) {
        return Ok(ok(&Board {
            players: Vec::new(),
        }));
    }
    let developers = developers(&state);
    let board = state
        .db
        .read(move |tx| {
            ranking::board(
                tx,
                game.as_str(),
                Some(&player.ember_id),
                &developers,
                now,
                MAX_BOARD,
            )
        })
        .await?;
    Ok(ok(&board))
}

/// How long a public board is answered again before it is read again.
const PUBLIC_BOARD_SECS: u64 = 15;
/// The most players the public board lists. Ember's own board stops at
/// `MAX_BOARD`, which games already installed hold it to; the page has no
/// such limit, and stopping there left the lowest classes off it.
const MAX_PUBLIC_BOARD: usize = 5000;

/// The board on the embernetplay.link rankings page. `shown` is false while
/// classes are hidden, so the page can tell that from a board nobody is on yet.
#[derive(serde::Serialize)]
struct PublicBoard {
    listed_at: u64,
    shown: bool,
    players: Vec<BoardEntry>,
}

/// The last public board of each game. Anyone can ask for one, directly or
/// through the website, so the bridge reads each at most every 15 s, one
/// read at a time.
#[derive(Default)]
pub struct PublicCache(tokio::sync::Mutex<HashMap<String, Arc<PublicBoard>>>);

/// `GET /v1/ranking/board/public?game=`: a game's board as players see it in
/// Ember, for a web page, with no credential. It carries what the board shows
/// any Ember ID, the names, flags and classes players chose to be listed
/// with, and no entry is the caller's own.
pub async fn public_board(
    State(state): State<AppState>,
    Query(query): Query<GameQuery>,
) -> Result<Response> {
    if !rooms::enabled(&state) {
        return Err(ApiFailure::not_found());
    }
    let game = requested(&state, query.game);
    let now = state.now();
    let shown = classes_shown(&state);
    let mut cached = state.ranking_board.0.lock().await;
    if let Some(board) = cached.get(game.as_str()).filter(|board| {
        board.shown == shown && now.saturating_sub(board.listed_at) < PUBLIC_BOARD_SECS
    }) {
        return Ok(ok(&**board));
    }
    let players = if shown {
        let developers = developers(&state);
        let read = game;
        state
            .db
            .read(move |tx| {
                ranking::board(tx, read.as_str(), None, &developers, now, MAX_PUBLIC_BOARD)
            })
            .await?
            .players
    } else {
        Vec::new()
    };
    let board = Arc::new(PublicBoard {
        listed_at: now,
        shown,
        players,
    });
    cached.insert(game.as_str().to_owned(), Arc::clone(&board));
    Ok(ok(&*board))
}

/// The calling player, within their request budget, and the time.
async fn admit(state: &AppState, headers: &HeaderMap) -> Result<(Player, u64)> {
    if !rooms::enabled(state) {
        return Err(ApiFailure::not_found());
    }
    let player = playing(state, headers).await?;
    let now = state.now();
    state
        .rate
        .check(
            &format!("ranking:{}", player.ember_id.as_str()),
            REQUESTS_PER_WINDOW,
            WINDOW_SECS,
            now,
        )
        .map_err(ApiFailure::rate_limited)?;
    Ok((player, now))
}
