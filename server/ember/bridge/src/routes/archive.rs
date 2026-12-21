//! The public replay archive's routes (docs/design/REPLAY_ARCHIVE.md): any
//! game a player sends, `PUT /v1/replays/{crc}`, which `crate::archive`
//! keeps, and `GET /v1/archive`, the stored games for the archive page,
//! which downloads them from the bucket.
use axum::{
    extract::{Path, Query, State},
    http::{HeaderMap, StatusCode},
    response::Response,
};
use ember_protocol::{
    EmberId,
    api::ErrorCode,
    archive::{Game as ListedGame, Page as ListingPage, Query as ListingQuery, Set as ListedSet},
    game::Game,
    replays::{self, Sides},
    rooms::MAX_HOST_NAME as MAX_NAME,
};
use rusqlite::{OptionalExtension, Transaction};
use serde_json::json;
use std::collections::BTreeMap;

use crate::{
    AppState,
    archive::{
        self, Admission, Attribution, Facts,
        listing::{self, Cursor, Filter, LIMITS, Order, Page},
    },
    error::{ApiFailure, Result},
    http::{Body, json as respond},
    routes::{
        ledger::scores,
        play::playing,
        rooms::{self, classes_shown},
    },
};

/// `PUT /v1/replays/{name}?a=&b=&side=&country=`: a player, with their play
/// session, sends a game for the archive: an `.emberreplay` named by its CRC
/// on an SF4 archive, or a sanitized, finished `.sfxtreplay` named by its
/// published digest on an SFxT archive (no Session, private or unknown
/// records). 201 when it is new, 200 when the archive already holds it. Off
/// (404) without an archive. Only a player signed in with Discord shares
/// their games (403 `discord_required` otherwise, which every game takes as
/// final for the file); a tournament set's games go through the set's own
/// route.
pub async fn put(
    State(state): State<AppState>,
    headers: HeaderMap,
    Path(name): Path<String>,
    Query(sides): Query<Sides>,
    body: Body<{ replays::MAX_UPLOAD }>,
) -> Result<Response> {
    if state.config.archive.is_none() {
        return Err(ApiFailure::not_found());
    }
    let product = crate::game::archive_product(&state);
    if product == Game::Sfv {
        return Err(ApiFailure::not_found());
    }
    let player = playing(&state, &headers).await?;
    let file = body.0;
    let replay = Facts::parse(product, &file)
        .filter(|facts| facts.upload_name() == name)
        .ok_or_else(|| invalid_replay(product))?;
    let now = state.now();
    let admitted = state
        .db
        .write(move |tx| {
            signed_in_with_discord(tx, &player.ember_id)?;
            archive::admit(
                tx,
                now,
                &file,
                &replay,
                &player.ember_id,
                Attribution::Online(&sides),
            )
        })
        .await?;
    let status = match admitted {
        Admission::New => StatusCode::CREATED,
        Admission::Held => StatusCode::OK,
        Admission::Refused(refused) => return Err(refused.into()),
    };
    Ok(respond(status, &json!({})))
}

/// Why a replay body is not one the archive takes for `product`.
fn invalid_replay(product: Game) -> ApiFailure {
    ApiFailure::invalid(match product {
        Game::Sfxt => "That is not a whole finished SFxT replay.",
        _ => "That is not a whole replay with this CRC.",
    })
}

/// Refuses a player with no Discord account (`discord_required`).
fn signed_in_with_discord(tx: &Transaction<'_>, player: &EmberId) -> Result<()> {
    let signed_in = tx
        .query_row(
            "SELECT 1 FROM discord_accounts WHERE ember_id = ?1",
            [player.as_str()],
            |_| Ok(()),
        )
        .optional()?
        .is_some();
    if signed_in {
        return Ok(());
    }
    Err(ApiFailure::new(
        ErrorCode::Forbidden,
        "Sign in with Discord to share replays to the archive.",
    )
    .detail("reason", "discord_required"))
}

/// `GET /v1/archive`: the stored games the filter keeps, newest first or by
/// class, with no credential, as the archive page shows them: each game's
/// file in the bucket, each side's class and the rounds each side won when
/// its replay says (`archive::rounds`), and each tournament set's score
/// and pack once the bucket holds it. `next`, when there is more to look
/// through, is the `cursor` that goes on. Also the events and countries of
/// the archive's games, for the page's filters, and how many games the
/// archive holds (`total`) and the filter keeps (`matching`, null when that
/// would take reading too many games), all of them, not only this page's.
/// One archive belongs to one product: a page holding a game of another
/// product fails before it is sent, and its rows stay in the archive.
/// Classes are the public rankings board's, as the archive's games carry
/// them (`archive::classes`): none while the bridge hides classes, and the
/// class order is then the newest. `name` keeps only the games a side's exact
/// name is on, which a player's profile lists their sets by; it combines with
/// every other filter.
pub async fn list(
    State(state): State<AppState>,
    Query(query): Query<ListingQuery>,
) -> Result<Response> {
    let Some(archive) = state.config.archive.clone() else {
        return Err(ApiFailure::not_found());
    };
    let shown = rooms::enabled(&state) && classes_shown(&state);
    let order = match query.sort.as_deref() {
        Some("class") if shown => Order::Class,
        _ => Order::Newest,
    };
    let cursor = match query.cursor.as_deref() {
        None => Cursor::first(order),
        Some(text) => Cursor::parse(order, text)
            .ok_or_else(|| ApiFailure::invalid("That is not a cursor of this listing."))?,
    };
    if query
        .name
        .as_deref()
        .is_some_and(|name| name.is_empty() || name.len() > MAX_NAME)
    {
        return Err(ApiFailure::invalid("A name is 1 to 32 bytes."));
    }
    let filter = Filter {
        event: query.event,
        fighter: query.fighter,
        country: query.country,
        round: query.round,
        q: query.q,
        name: query.name,
        class: query.class,
    };
    let product = crate::game::archive_product(&state);
    let base = archive.public_base;
    let listed = state
        .db
        .read(move |tx| {
            listing::require_product(tx, product)?;
            let Page { games, next } = listing::page(tx, &filter, shown, order, &cursor, LIMITS)?;
            let (total, matching) = listing::counts(tx, &filter, shown, LIMITS)?;
            let mut sets = BTreeMap::new();
            for id in games.iter().filter_map(|game| game.set.as_ref()) {
                if !sets.contains_key(id) {
                    sets.insert(id.clone(), set_listed(tx, &base, id)?);
                }
            }
            let games = games
                .into_iter()
                .map(|game| ListedGame {
                    url: format!(
                        "{base}/games/{}.{}",
                        game.digest,
                        crate::archive::extension(product)
                    ),
                    classes: game.classes.map(|band| band.filter(|_| shown)),
                    digest: game.digest,
                    crc: game.crc,
                    saved_at: game.saved_at,
                    size: game.size,
                    fighters: game.fighters,
                    partners: game.partners,
                    names: game.names,
                    countries: game.countries,
                    set: game.set,
                    event: game.event,
                    round: game.round,
                    phase: game.phase,
                    rounds: game.rounds,
                })
                .collect();
            let (events, countries) = listing::choices(tx)?;
            Ok(ListingPage {
                product,
                games,
                sets,
                events,
                countries,
                total: Some(total),
                matching,
                sort: if order == Order::Class {
                    "class"
                } else {
                    "newest"
                }
                .to_owned(),
                more: next.is_some(),
                next: next.map(|next| next.text(order)),
            })
        })
        .await?;
    Ok(respond(StatusCode::OK, &listed))
}

/// What the listing says of set `id`: its score, and its pack's address
/// once the bucket holds one.
fn set_listed(tx: &Transaction<'_>, base: &str, id: &str) -> Result<ListedSet> {
    let [one, two] = scores(tx, id).map(|(wins, _)| wins).unwrap_or([0, 0]);
    let packed: bool = tx
        .query_row(
            "SELECT uploaded_version > 0 FROM archive_sets WHERE match_id = ?1",
            [id],
            |row| row.get(0),
        )
        .optional()?
        .unwrap_or(false);
    Ok(ListedSet {
        score: [u32::from(one), u32::from(two)],
        pack: packed.then(|| format!("{base}/sets/{id}.emberpack")),
    })
}
