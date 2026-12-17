//! Public rooms for the native side (docs/design/PUBLIC_ROOMS.md): listing
//! the rooms a bridge hosts, creating one, and asking for the signed ticket
//! that admits this helper's endpoint to a room.
//!
//! These calls use the player session alone, like `assignment_list`; the
//! bridge's room routes take no proof of the command. What the bridge sends
//! back is checked before the game sees it: every summary against its own
//! rules, and every ticket against the approved bridge's published key and
//! against this helper's endpoint and Ember ID.
use std::sync::Arc;

use ember_protocol::{
    Error as ProtocolError,
    api::ErrorCode,
    area::Area,
    game::Game,
    rooms::{
        ACCOUNT_REQUIRED, BANNED, CONDUCT_REQUIRED, CreateRoom, DISCORD_REQUIRED, DISCORD_TOO_NEW,
        DOOR_REFUSED, INVALID_NAME, NAME_REFUSED, ROOM_FULL, ROOM_LIMIT, ROOM_LOCKED,
        ROOM_NOT_FOUND, ROOM_NOT_OPEN, RoomAdmission, RoomList, RoomSummary, SANCTIONED,
        STEAM_REQUIRED, SteamRoomKey, TicketRequest, UNSUPPORTED_BUILD, WARNING_PENDING,
    },
};
use serde::Serialize;
use serde_json::Value;

use super::{
    Code, Failure, Outcome, Shared,
    bridges::Approved,
    client::{self, Body, BridgeCall, Refusals, Verb},
    play::{self, bridge_key},
};

/// Open rooms one listing holds.
const MAX_LISTED: usize = 100;
/// The longest build ID the bridge accepts.
const MAX_BUILD: usize = 128;
/// A create refused for the player's own limit rather than the room
/// server's: an open room of their own, or their network's rooms.
const ROOM_LIMIT_OWN_ROOM: &str = "room_limit_own_room";
const ROOM_LIMIT_NETWORK: &str = "room_limit_network";
/// Refusals of the room routes that the game acts on: the room's own, then
/// the public rooms' door (docs/design/MODERATION.md).
const REASONS: [&str; 19] = [
    ROOM_LIMIT,
    ROOM_LIMIT_OWN_ROOM,
    ROOM_LIMIT_NETWORK,
    UNSUPPORTED_BUILD,
    INVALID_NAME,
    ROOM_NOT_FOUND,
    ROOM_NOT_OPEN,
    ROOM_FULL,
    BANNED,
    DOOR_REFUSED,
    ROOM_LOCKED,
    CONDUCT_REQUIRED,
    DISCORD_REQUIRED,
    DISCORD_TOO_NEW,
    STEAM_REQUIRED,
    ACCOUNT_REQUIRED,
    WARNING_PENDING,
    SANCTIONED,
    NAME_REFUSED,
];

/// A 404 naming none of the room reasons is a bridge that does not offer
/// rooms.
const REFUSALS: Refusals<'static> = Refusals {
    reasons: &REASONS,
    missing: Some(Code::RoomsUnavailable),
};

fn invalid_request() -> Failure {
    Failure::new(Code::InvalidRequest)
}

/// A failed create, worded for the option it asked for. A bridge that predates
/// `own_delay` refuses the body it does not know as an invalid request, which
/// for such a create can be nothing else: the helper checked every other field
/// before sending. A create that asked for each player's own input delay and
/// was refused or answered without it is told to the player as
/// `own_delay_unsupported` and never retried as a room with the shared delay.
fn create_failure(failure: Failure, own_delay: bool) -> Failure {
    match failure {
        Failure::Bridge(refusal) if own_delay && refusal.is(ErrorCode::InvalidRequest) => {
            Failure::new(Code::OwnDelayUnsupported)
        }
        other => other,
    }
}

/// A downgraded bridge may reject an optional field, not the delay. Only
/// blame own delay once every optional field sent is known to be supported.
async fn refuse_create(
    shared: &Arc<Shared>,
    bridge_id: &str,
    failure: Failure,
    command: &CreateRoom,
) -> Failure {
    let attached = command.steam_room_key.is_some() || command.area.is_some();
    if !attached {
        return create_failure(failure, command.own_delay);
    }
    let failure = play::reread_if_malformed(shared, bridge_id, failure);
    if !command.own_delay
        || !matches!(&failure, Failure::Bridge(r) if r.is(ErrorCode::InvalidRequest))
    {
        return failure;
    }
    let confirmed = play::require(shared, bridge_id, play::Need::Nothing)
        .await
        .is_ok_and(|offered| {
            (command.steam_room_key.is_none() || offered.steam_room)
                && (command.area.is_none() || offered.room_area)
        });
    create_failure(failure, confirmed)
}

fn invalid_response() -> Failure {
    Failure::new(Code::BridgeInvalidResponse)
}

/// A build ID as a query value: the bridge's rules, with everything outside
/// the unreserved characters percent-encoded.
fn build_query(build: &str) -> Result<String, Failure> {
    if build.is_empty() || build.len() > MAX_BUILD || !build.is_ascii() {
        return Err(invalid_request());
    }
    let mut query = String::with_capacity(build.len());
    for byte in build.bytes() {
        if byte.is_ascii_alphanumeric() || matches!(byte, b'-' | b'.' | b'_' | b'~') {
            query.push(char::from(byte));
        } else {
            query.push_str(&format!("%{byte:02X}"));
        }
    }
    Ok(query)
}

/// `path` for `game`: as it was for SF4 Ember's, so its requests are what
/// they always were, and with `?game=` for another game's. A game the
/// assignment list name their game this way.
pub(super) fn game_path(path: &str, game: Game) -> String {
    if game.is_default() {
        path.to_owned()
    } else {
        format!("{path}?game={}", game.as_str())
    }
}

/// The listing's path and query: the build, `detail=1` for what the room
/// hosts reported, and the game when it is not SF4 Ember's, so an SF4
/// listing asks what it always did. A game that lists other builds also asks
/// whether they have rooms. An older bridge ignores the parameters it does
/// not know.
fn list_path(build: &str, game: Game) -> Result<String, Failure> {
    let build = build_query(build)?;
    if game.is_default() {
        return Ok(format!("/v1/rooms?build_id={build}&detail=1"));
    }
    let mismatch = if game.info().lists_other_builds {
        "&mismatch=1"
    } else {
        ""
    };
    Ok(format!(
        "/v1/rooms?build_id={build}&detail=1&game={}{mismatch}",
        game.as_str()
    ))
}

fn check_room_id(room_id: &str) -> Result<(), Failure> {
    let hex = room_id.len() == 32
        && room_id
            .bytes()
            .all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b));
    if hex { Ok(()) } else { Err(invalid_request()) }
}

fn to_json<T: serde::Serialize>(value: &T) -> Result<Value, Failure> {
    serde_json::to_value(value).map_err(|_| Failure::new(Code::Internal))
}

/// The open rooms of `build` and `game`, each checked, with the details their
/// room hosts reported (`detail=1`; a bridge that does not know it leaves them
/// out). One invalid summary, or one of another game, fails the whole listing.
pub async fn list(shared: &Arc<Shared>, bridge_id: &str, build: &str, game: Game) -> Outcome {
    let path = list_path(build, game)?;
    let call = BridgeCall::new(Verb::Get, &path, &[200]).refusals(REFUSALS);
    let list: RoomList = client::request_as(shared, bridge_id, &call).await?;
    if list.rooms.len() > MAX_LISTED
        || list
            .rooms
            .iter()
            .any(|room| room.check().is_err() || room.game != game)
    {
        return Err(invalid_response());
    }
    Ok(Some(to_json(&list)?))
}

/// The ticket request this helper makes for `build` and `game`, checked. The
/// class and the developer mark are asked for only from a bridge that offers
/// ranking, and the card token only from one that offers levels: an older one
/// refuses any of those fields. The Steam room key goes only to a bridge that
/// lists `STEAM_ROOM_FEATURE`, since an older one refuses that field too; it
/// is still checked against the game before it is left out.
fn ticket_request(
    endpoint_id: &str,
    build: &str,
    game: Game,
    offered: play::Features,
    steam_room_key: Option<&SteamRoomKey>,
) -> Result<TicketRequest, Failure> {
    let mut request = TicketRequest {
        endpoint_id: endpoint_id.to_owned(),
        build_id: build.to_owned(),
        skill_badge: offered.ranking,
        developer_badge: offered.ranking,
        game: (!game.is_default()).then_some(game),
        card: offered.levels,
        steam_room_key: steam_room_key.cloned(),
    };
    request.check().map_err(|_| invalid_request())?;
    if !offered.steam_room {
        request.steam_room_key = None;
    }
    Ok(request)
}

/// The room the game asks to open.
pub struct Room<'a> {
    pub name: &'a str,
    pub capacity: u8,
    pub build: &'a str,
    pub own_delay: bool,
    /// Where the creator plays from; none while it is hidden or not set.
    pub area: Option<Area>,
    /// The game the room is for.
    pub game: Game,
    /// The creator's local Steam account continuity key for an SFxT bridge
    /// request; none when there is none.
    pub steam_room_key: Option<&'a SteamRoomKey>,
}

/// The create this helper sends for `room`, checked, to a bridge that offers
/// `offered`: `region` is this helper's home relay, and the area goes only to
/// a bridge that reads it, since an older one refuses the field. The Steam room
/// key likewise goes only to a bridge that lists `STEAM_ROOM_FEATURE`, and is
/// refused for a game other than SFxT before it is left out.
fn create_command(
    room: &Room<'_>,
    region: Option<&str>,
    offered: &play::Features,
) -> Result<CreateRoom, Failure> {
    let mut command = CreateRoom {
        name: room.name.to_owned(),
        capacity: room.capacity,
        build_id: room.build.to_owned(),
        region: region.map(str::to_owned),
        area: room.area.filter(|_| offered.room_area),
        own_delay: room.own_delay,
        game: (!room.game.is_default()).then_some(room.game),
        steam_room_key: room.steam_room_key.cloned(),
    };
    command.check().map_err(|error| match error {
        ProtocolError::InvalidField("name") => Failure::new(Code::InvalidName),
        _ => invalid_request(),
    })?;
    if !offered.steam_room {
        command.steam_room_key = None;
    }
    Ok(command)
}

/// Opens a room and takes its creator's ticket in one step. The room is
/// given this helper's home relay when it has a known one, and the creator's
/// area when the bridge reads it. A room opened but not entered is closed by
/// the supervisor, so a failed ticket needs no cleanup here.
pub async fn create(shared: &Arc<Shared>, bridge_id: &str, room: Room<'_>) -> Outcome {
    let region = (shared.home_region)();
    let game = room.game;
    // Checked before any bridge is looked up, so a bad name is always one.
    create_command(&room, region, &play::Features::default())?;
    // Nothing is opened that this helper could not then take a ticket for.
    ticket_request(
        &shared.endpoint_id,
        room.build,
        room.game,
        play::Features::default(),
        room.steam_room_key,
    )?;
    // What the bridge offers, read once a run; a failed read asks as an
    // older build would, without the area.
    let bridge = client::approved(shared, bridge_id)?;
    let offered = play::features(shared, &bridge, play::Need::Nothing)
        .await
        .unwrap_or_default();
    let command = create_command(&room, region, &offered)?;
    let body = serde_json::to_vec(&command).map_err(|_| Failure::new(Code::Internal))?;
    let call = BridgeCall::new(Verb::Post, "/v1/rooms", &[201])
        .body(Body::Json(&body))
        .refusals(REFUSALS)
        .timeout(client::CREATE_TIMEOUT);
    let created: RoomSummary =
        match client::request_as(shared, bridge_id, &call)
            .await
            .and_then(|room: RoomSummary| {
                let asked = room.name == command.name
                    && room.capacity == command.capacity
                    && room.build_id == command.build_id
                    && room.game == game;
                if room.check().is_err() || !asked {
                    return Err(invalid_response());
                }
                // A room made without what was asked for is not entered.
                if room.own_delay != command.own_delay {
                    return Err(if command.own_delay {
                        Failure::new(Code::OwnDelayUnsupported)
                    } else {
                        invalid_response()
                    });
                }
                Ok(room)
            }) {
            Ok(room) => room,
            Err(failure) => {
                return Err(refuse_create(shared, bridge_id, failure, &command).await);
            }
        };
    // A second session call, so a session that lapses between the two steps
    // renews without asking the bridge for another room.
    admit(
        shared,
        bridge_id,
        &created.room_id,
        room.build,
        room.game,
        room.steam_room_key,
    )
    .await
}

/// The ticket and invitation for an open room.
pub async fn ticket(
    shared: &Arc<Shared>,
    bridge_id: &str,
    room_id: &str,
    build: &str,
    game: Game,
    steam_room_key: Option<&SteamRoomKey>,
) -> Outcome {
    check_room_id(room_id)?;
    build_query(build)?;
    admit(shared, bridge_id, room_id, build, game, steam_room_key).await
}

/// Asks for the ticket and checks the admission before it is answered.
async fn admit(
    shared: &Arc<Shared>,
    bridge_id: &str,
    room_id: &str,
    build: &str,
    game: Game,
    steam_room_key: Option<&SteamRoomKey>,
) -> Outcome {
    ticket_request(
        &shared.endpoint_id,
        build,
        game,
        play::Features::default(),
        steam_room_key,
    )?;
    let path = format!("/v1/rooms/{room_id}/tickets");
    let path = &path;
    client::with_session(shared, bridge_id, |bridge, token| async move {
        // What the bridge offers, read once a run; a failed read asks as
        // an older build would, which every bridge answers.
        let offered = play::features(shared, &bridge, play::Need::Nothing)
            .await
            .unwrap_or_default();
        let reports = offered.reports;
        let request = ticket_request(&shared.endpoint_id, build, game, offered, steam_room_key)?;
        // A refusal as malformed may be a bridge put back to one without the
        // feature: what it offered is forgotten and read again for the next ticket.
        let sent_key = request.steam_room_key.is_some();
        let body = serde_json::to_vec(&request).map_err(|_| Failure::new(Code::Internal))?;
        let call = BridgeCall::new(Verb::Post, path, &[201])
            .body(Body::Json(&body))
            .refusals(REFUSALS);
        let admission: RoomAdmission = client::fetch_as(shared, &bridge, Some(&token), &call)
            .await
            .map_err(|failure| {
                if sent_key {
                    play::reread_if_malformed(shared, bridge_id, failure)
                } else {
                    failure
                }
            })?;
        verify(shared, &bridge, &admission, room_id, build, game).await?;
        Ok(Some(to_json(&Admitted {
            admission: &admission,
            reports,
        })?))
    })
    .await
}

/// What a create or ticket answers the game: the admission, and `reports`
/// when the room's bridge takes players' reports
/// (`moderation_people::FEATURE`), the rooms the game offers Report in. Sent
/// only when true, like the admission's own optional members.
#[derive(Serialize)]
struct Admitted<'a> {
    #[serde(flatten)]
    admission: &'a RoomAdmission,
    #[serde(skip_serializing_if = "std::ops::Not::not")]
    reports: bool,
}

/// The admission is well formed, its ticket is signed by the approved
/// bridge's key, and it admits this endpoint, as this identity, to the room
/// asked for, of the build and game asked for.
async fn verify(
    shared: &Arc<Shared>,
    bridge: &Approved,
    admission: &RoomAdmission,
    room_id: &str,
    build: &str,
    game: Game,
) -> Result<(), Failure> {
    admission.check().map_err(|_| invalid_response())?;
    let signed = &admission.ticket;
    let key = bridge_key(shared, bridge, &signed.kid).await?;
    let ticket = signed
        .verify(&key, &signed.kid)
        .map_err(|_| Failure::new(Code::UntrustedSignature))?;
    let me = client::current_id(shared)?;
    let room = &admission.room;
    if ticket.bridge_id != bridge.bridge_id
        || ticket.endpoint_id != shared.endpoint_id
        || ticket.ember_id != me
        || ticket.room_id != room.room_id
        || room.room_id != room_id
        || room.build_id != build
        || room.game != game
    {
        return Err(Failure::new(Code::BindingMismatch));
    }
    Ok(())
}

#[cfg(test)]
mod tests;
