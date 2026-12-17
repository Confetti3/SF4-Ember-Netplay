//! `POST /v1/rooms/{room_id}/tickets`: a signed ticket for the caller's
//! helper endpoint, and the room's current invitation. Players only.
use axum::{
    extract::{Path, State},
    http::{HeaderMap, StatusCode},
    response::Response,
};
use ember_protocol::{
    play,
    rooms::{
        BANNED, ROOM_FULL, ROOM_LOCKED, ROOM_NOT_FOUND, ROOM_NOT_OPEN, RoomAdmission, RoomTicket,
        TICKET_SECS, TicketRequest, UNSUPPORTED_BUILD,
    },
};
use rusqlite::params;

use super::{Address, classes_shown, developers, load, moderated, refuse, supervisor};
use crate::{
    AppState, cards,
    error::{ApiFailure, Result},
    game::requested,
    http::{Body, GENERAL_BODY, json},
    moderation::{self, Door, Entry},
    routes::play::playing,
    skill, steam_room,
};

/// Ticket requests one address may make per window.
const TICKETS_PER_WINDOW: usize = 30;
const TICKET_WINDOW_SECS: u64 = 10 * 60;

/// A room that has never had a member admits only its creator.
pub async fn ticket(
    State(state): State<AppState>,
    Address(address): Address,
    headers: HeaderMap,
    Path(room_id): Path<String>,
    body: Body<GENERAL_BODY>,
) -> Result<Response> {
    let supervisor = supervisor(&state)?;
    let player = playing(&state, &headers).await?;
    let request: TicketRequest = body.parse()?;
    request.check()?;
    let now = state.now();
    state
        .rate
        .check(
            &format!("rooms-ticket:{address}"),
            TICKETS_PER_WINDOW,
            TICKET_WINDOW_SECS,
            now,
        )
        .map_err(ApiFailure::rate_limited)?;
    let ember_id = player.ember_id.clone();
    let looked_up = room_id.clone();
    let TicketRequest {
        endpoint_id,
        build_id,
        skill_badge,
        developer_badge,
        game,
        card: wants_card,
        steam_room_key,
    } = request;
    let access = steam_room::Access::for_request(&state, game, steam_room_key)?;
    let game = requested(&state, game);
    let show_badge = skill_badge && classes_shown(&state);
    let developers = developers(&state);
    // A write: showing a class remembers it (`skill::show`).
    let (room, sealed, badge, card_account, entry) = state
        .db
        .write(move |tx| {
            let room = load(tx, &looked_up)?
                .filter(|room| room.closed_at.is_none() && room.invitation_sealed.is_some())
                .ok_or_else(|| refuse(ROOM_NOT_FOUND))?;
            // Until the supervisor has reported a member the room is not
            // public, and only its creator may go in first. Once it has had
            // one, that does not come back when the room empties.
            if room.opened_at.is_none() && room.creator_ember_id != ember_id.as_str() {
                return Err(refuse(ROOM_NOT_OPEN));
            }
            // A room is joined only from its own build of its own game.
            if room.build_id != build_id || room.game != game.as_str() {
                return Err(refuse(UNSUPPORTED_BUILD));
            }
            // A public room's door; a connection's rooms are its own.
            let (entry, key_digest) = if room.public() {
                access.admit(tx, ember_id.as_str(), Door::Join, game, now)?
            } else {
                (Entry::Heard, None)
            };
            let banned: bool = tx.query_row(
                "SELECT EXISTS (SELECT 1 FROM room_bans WHERE room_id = ?1 AND ember_id = ?2)",
                params![looked_up, ember_id.as_str()],
                |row| row.get(0),
            )?;
            if banned {
                return Err(refuse(BANNED));
            }
            // The moderator locked the room: it would turn the join away at
            // the door, so say so here.
            if room.locked == Some(true) {
                return Err(refuse(ROOM_LOCKED));
            }
            if room.members >= room.capacity {
                return Err(refuse(ROOM_FULL));
            }
            // Moderators see who a public room let in, and a report names two it did.
            if room.public() {
                moderation::admissions::record(tx, &looked_up, ember_id.as_str(), now)?;
            }
            let sealed = room.invitation_sealed.clone().unwrap_or_default();
            // The class is the room's game's, rated from that game's rooms
            // alone.
            let badge = if show_badge {
                let developers = skill::Developers {
                    accounts: &developers,
                    shown: developer_badge,
                };
                skill::show(tx, game.as_str(), &ember_id, &developers, now)?
            } else {
                None
            };
            let card_account = if wants_card {
                skill::account(tx, &ember_id)?
            } else {
                None
            };
            if let Some(digest) = key_digest.as_deref() {
                steam_room::remember(tx, ember_id.as_str(), digest)?;
            }
            Ok((room, sealed, badge, card_account, entry))
        })
        .await?;
    // The room's host hears of a silenced player before the ticket that
    // brings them: the admission just recorded puts them in its set.
    if entry == Entry::Silenced {
        moderated::tell_hosts_now(&state, &supervisor).await;
    }
    let invitation = state
        .keys
        .open(&sealed)
        .and_then(|plain| String::from_utf8(plain.to_vec()).ok())
        .ok_or_else(ApiFailure::unavailable)?;
    let signed = state
        .keys
        .sign_ticket(&RoomTicket {
            version: play::VERSION,
            bridge_id: state.config.bridge_id.clone(),
            room_id,
            ember_id: player.ember_id.clone(),
            endpoint_id,
            issued_at: now,
            expires_at: now + TICKET_SECS,
            badge,
            // A build asks only a bridge that lists `points`, so a ticket
            // that carries a card reaches only a helper that reads one.
            card: card_account.and_then(|account| cards::issue(&state.keys, &account, now)),
        })
        .map_err(|_| ApiFailure::unavailable())?;
    let admission = RoomAdmission {
        room: room.summary()?,
        invitation,
        ticket: signed,
    };
    admission.check().map_err(|_| ApiFailure::unavailable())?;
    state.playing(&player.ember_id, game);
    Ok(json(StatusCode::CREATED, &admission))
}
