//! Public rooms (docs/design/PUBLIC_ROOMS.md): a listing of the rooms a room
//! supervisor hosts on this machine, creating one, and a signed ticket per
//! join. The supervisor is the source of truth for which rooms are alive; the
//! bridge keeps its last report (`poll`) and serves the listing from it. The
//! report also carries what the room host says about its room (`details`): its
//! name and capacity as the moderator last set them, and the extras a player's
//! listing shows when it asks for `detail=1`.
//!
//! A player creates a room for themselves from Ember. A connection whose
//! configuration has `rooms` creates one for a player linked on it, and sees
//! and closes the rooms it created, with events on its stream
//! (docs/design/INTEGRATION_PATHS.md). Each route resolves its `Caller` once.
//!
//! On when the configuration has `rooms` and the integration secrets hold the
//! supervisor's secret; otherwise the routes answer `not_found` and the
//! `rooms` capability is not offered.
mod create;
mod details;
mod moderated;
mod poll;
mod supervisor;
mod ticket;

use std::{
    convert::Infallible,
    net::{IpAddr, SocketAddr},
    sync::atomic::{AtomicBool, AtomicU64},
};

use axum::{
    extract::{ConnectInfo, FromRequestParts, Path, Query, State},
    http::{HeaderMap, StatusCode, request::Parts},
    response::Response,
};
use ember_protocol::{
    EmberId,
    api::ErrorCode,
    event::{Kind, RoomEventData},
    rooms::{
        BANNED, CLOSED_BY_CONNECTION, CLOSED_BY_MODERATOR, CloseRoom, ConnectionCreateRoom,
        ConnectionRoom, ConnectionRoomList, CreateRoom, DEFAULT_GAME, INVALID_NAME, NAME_REFUSED,
        NOT_LINKED, ROOM_FULL, ROOM_LIMIT, ROOM_LOCKED, RoomList, RoomState, RoomSummary,
        UNSUPPORTED_BUILD, is_game, join_url, roster,
    },
};
use rusqlite::{OptionalExtension, Row, Transaction, params};

use self::{
    create::{Owner, open},
    details::QuickJoin,
    supervisor::Supervisor,
};
pub use self::{
    moderated::{moderated, opened_by},
    poll::{poll, poll_forever},
    ticket::ticket,
};
use crate::{
    AppState,
    auth::{self, Actor, Player},
    config::{Config, PublicDoor},
    error::{ApiFailure, Result},
    events::{NewEvent, emit},
    http::{Body, GENERAL_BODY, json, ok},
    moderation::{self, Door},
    routes::play::require_play,
    util::hex,
};

/// The capability this feature is advertised as.
pub const FEATURE: &str = "rooms";
/// Connections whose configuration allows it may open rooms for players.
pub const CONNECTION_FEATURE: &str = "rooms.connections";
/// Rooms in one listing.
const LIST_LIMIT: i64 = 100;
/// A creation the supervisor never answered is given up on after this.
const PENDING_SECS: u64 = 60;
const MAX_BUILD: usize = 128;

/// Per-process state of the room routes.
pub struct Shared {
    /// One poll at a time, from the supervisor's answer to its commit, so a
    /// slow poll never writes over a newer one; and what a poll keeps for
    /// the next, which only its holder reads or writes.
    poll: tokio::sync::Mutex<poll::Kept>,
    /// The last poll failed; it is logged on the way down and on the way up.
    down: AtomicBool,
    /// Polls started, counted so a create refused for the room limit can
    /// reuse a poll that began after its refusal instead of queueing another.
    polls: AtomicU64,
}

impl Default for Shared {
    fn default() -> Self {
        Self {
            poll: Default::default(),
            down: AtomicBool::new(false),
            polls: AtomicU64::new(0),
        }
    }
}

/// Whether public rooms are on: a supervisor and its secret are configured.
pub fn enabled(state: &AppState) -> bool {
    Supervisor::of(state).is_some()
}

/// Whether players' classes are shown (`rooms.skill_badges`): in tickets, on
/// standings and on the ranking board. Games are rated either way.
pub fn classes_shown(state: &AppState) -> bool {
    state
        .config
        .rooms
        .as_ref()
        .is_some_and(|rooms| rooms.skill_badges)
}

/// The Discord accounts of Ember's developers (`rooms.developers`).
pub fn developers(state: &AppState) -> Vec<String> {
    state
        .config
        .rooms
        .as_ref()
        .map(|rooms| rooms.developers.clone())
        .unwrap_or_default()
}

/// The game this bridge's players play (`rooms.game`; USF4's without public
/// rooms): the default game of an answer that is one game's
/// (`friends::Classes::of`, a friends sync that names none) and the roster a
/// saved main is checked against (`profiles::save`).
pub fn game(state: &AppState) -> String {
    state
        .config
        .rooms
        .as_ref()
        .map_or_else(|| DEFAULT_GAME.to_owned(), |rooms| rooms.game.clone())
}

/// A main fighter a player saves or syncs, checked against `game`'s roster
/// (`rooms::roster`): the protocol's own check takes any game's fighter
/// index, up to `levels::MAX_FIGHTERS`, so the game's is checked here, where
/// it is stored.
pub fn check_main(game: &str, main: Option<u8>) -> Result<()> {
    if main.is_some_and(|main| main >= roster(game)) {
        return Err(ember_protocol::Error::InvalidField("main").into());
    }
    Ok(())
}

/// What the door of public rooms checks (`rooms.door`, `None` for nothing);
/// not found when rooms are not configured.
pub(crate) fn public_door(state: &AppState) -> Result<Option<PublicDoor>> {
    let rooms = state
        .config
        .rooms
        .as_ref()
        .ok_or_else(ApiFailure::not_found)?;
    Ok(rooms.door)
}

/// The room supervisor; not found on a bridge without rooms, before anything
/// else about a request is checked.
pub(crate) fn supervisor(state: &AppState) -> Result<Supervisor<'_>> {
    Supervisor::of(state).ok_or_else(ApiFailure::not_found)
}

/// The caller's network address as a keyed hash under the bridge's persistent
/// HMAC key, so a stored hash still matches after a restart but cannot be
/// turned back into an address: an IPv4 address, or an IPv6 /64. Behind
/// nginx on loopback, or a proxy in `trusted_proxies`, it is the proxy's
/// `X-Real-IP`; any other caller is known by its own address, so a bridge
/// reachable without its proxy cannot be told another address. Without the
/// header from a proxy (tests, a direct loopback connection) every caller
/// shares the key `local`.
pub struct Address(pub(crate) String);

impl FromRequestParts<AppState> for Address {
    type Rejection = Infallible;

    async fn from_request_parts(
        parts: &mut Parts,
        state: &AppState,
    ) -> std::result::Result<Self, Infallible> {
        let forwarded = caller_ip(
            parts
                .extensions
                .get::<ConnectInfo<SocketAddr>>()
                .map(|info| info.0.ip()),
            parts
                .headers
                .get("x-real-ip")
                .and_then(|value| value.to_str().ok()),
            &state.config.trusted_proxies,
        );
        let bytes = match forwarded {
            Some(IpAddr::V4(v4)) => v4.octets().to_vec(),
            Some(IpAddr::V6(v6)) => match v6.to_ipv4_mapped() {
                Some(v4) => v4.octets().to_vec(),
                None => v6.octets()[..8].to_vec(),
            },
            None => b"local".to_vec(),
        };
        let digest = state.keys.keyed_hash("room-address", &bytes);
        Ok(Self(hex(&digest[..16])))
    }
}

/// The proxy's `X-Real-IP` when the connection comes from loopback or a
/// trusted proxy (or no address is known), else the connection's own.
fn caller_ip(peer: Option<IpAddr>, header: Option<&str>, trusted: &[IpAddr]) -> Option<IpAddr> {
    match peer {
        Some(peer) if !peer.is_loopback() && !trusted.contains(&peer) => Some(peer),
        _ => header.and_then(|value| value.trim().parse().ok()),
    }
}

/// Who is calling a room route: a player from Ember, or a connection allowed
/// to open rooms for its players.
enum Caller {
    Player(Player),
    Connection { connection_id: String, max_open: u8 },
}

impl Caller {
    async fn of(state: &AppState, headers: &HeaderMap) -> Result<Self> {
        match auth::any(state, headers).await? {
            Actor::Player(player) => Ok(Self::Player(require_play(player)?)),
            Actor::Service(service) => {
                let connection_id = service.provider_connection()?.to_owned();
                let max_open = state
                    .config
                    .connection(&connection_id)
                    .and_then(|(_, connection)| connection.rooms.as_ref())
                    .map(|rooms| rooms.max_open)
                    .ok_or_else(ApiFailure::forbidden)?;
                Ok(Self::Connection {
                    connection_id,
                    max_open,
                })
            }
            Actor::Browser(_) => Err(ApiFailure::forbidden()),
        }
    }

    /// The connection, for the routes only a connection may use.
    fn connection(self) -> Result<String> {
        match self {
            Self::Connection { connection_id, .. } => Ok(connection_id),
            Self::Player(_) => Err(ApiFailure::forbidden()),
        }
    }
}

/// A refusal with its reason, which clients act on.
fn refuse(reason: &'static str) -> ApiFailure {
    let (code, message) = match reason {
        INVALID_NAME => (
            ErrorCode::InvalidRequest,
            "A room name is 1 to 64 characters on one line.",
        ),
        NAME_REFUSED => (
            ErrorCode::InvalidRequest,
            "That room name is not allowed in public rooms.",
        ),
        UNSUPPORTED_BUILD => (
            ErrorCode::IncompatibleBuild,
            "No room host runs this build.",
        ),
        ROOM_LIMIT => (
            ErrorCode::StaleRevision,
            "You or your network already have as many open rooms as are allowed.",
        ),
        ROOM_FULL => (ErrorCode::StaleRevision, "The room is full."),
        ROOM_LOCKED => (ErrorCode::StaleRevision, "The room is locked."),
        BANNED => (ErrorCode::Forbidden, "You were removed from this room."),
        NOT_LINKED => (
            ErrorCode::Forbidden,
            "That player is not linked on this connection.",
        ),
        _ => (ErrorCode::NotFound, "That room is not open."),
    };
    ApiFailure::new(code, message).detail("reason", reason)
}

/// A room as the bridge last knew it.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct Room {
    room_id: String,
    name: String,
    build_id: String,
    capacity: u8,
    members: u8,
    tables_playing: u8,
    created_at: u64,
    /// The room host's relay region, set once the supervisor reports the room
    /// hosted, so a room without one is not hosted yet.
    host_region: Option<String>,
    /// The relay its creator gave, which the listing gives in place of the host's.
    creator_region: Option<String>,
    /// Where its creator plays from, when they said (migration 066): the place
    /// the room list shows.
    creator_area: Option<String>,
    invitation_sealed: Option<Vec<u8>>,
    creator_ember_id: String,
    opened_at: Option<u64>,
    closed_at: Option<u64>,
    connection_id: Option<String>,
    /// What the room host last reported for the listing; NULL until it has,
    /// and for any one the bridge found invalid (`details`).
    host_name: Option<String>,
    fighters: Option<Vec<u8>>,
    locked: Option<bool>,
    set_format: Option<u8>,
    rotation: Option<u8>,
    room_type: Option<u8>,
    /// The room host's last word on whether the creator is a member; NULL
    /// until a host that knows the field has said (`create::reserve`).
    creator_in: Option<bool>,
    /// Each fighter plays at their own input delay. The creator's request when
    /// the room was reserved, then the room host's own report (`details`).
    own_delay: bool,
    /// Only players not on Wi-Fi take a seat, as the room host last reported
    /// (`details`); false until it has said.
    wired_only: bool,
    /// The game the room is for (`rooms::GAMES`), as its creator asked.
    game: String,
    /// Who is in the room as the room host last reported (`details`); each
    /// list NULL until it has said, and for one the bridge found invalid.
    quick_join: QuickJoin,
}

const COLUMNS: &str = "room_id, name, build_id, capacity, members, tables_playing, created_at, region, invitation_sealed,
    creator_ember_id, opened_at, closed_at, connection_id, host_name, fighters, locked, set_format, rotation,
    creator_region, own_delay, room_type, creator_in, wired_only, game, creator_area,
    classes, waiting";

fn room_of(row: &Row<'_>) -> rusqlite::Result<Room> {
    Ok(Room {
        room_id: row.get(0)?,
        name: row.get(1)?,
        build_id: row.get(2)?,
        capacity: row.get(3)?,
        members: row.get(4)?,
        tables_playing: row.get(5)?,
        created_at: row.get(6)?,
        host_region: row.get(7)?,
        creator_region: row.get(18)?,
        invitation_sealed: row.get(8)?,
        creator_ember_id: row.get(9)?,
        opened_at: row.get(10)?,
        closed_at: row.get(11)?,
        connection_id: row.get(12)?,
        host_name: row.get(13)?,
        fighters: row.get(14)?,
        locked: row.get(15)?,
        set_format: row.get(16)?,
        rotation: row.get(17)?,
        own_delay: row.get(19)?,
        room_type: row.get(20)?,
        creator_in: row.get(21)?,
        wired_only: row.get(22)?,
        game: row.get(23)?,
        creator_area: row.get(24)?,
        quick_join: QuickJoin::from_columns(row.get(25)?, row.get(26)?),
    })
}

fn load(tx: &Transaction<'_>, room_id: &str) -> Result<Option<Room>> {
    Ok(tx
        .query_row(
            &format!("SELECT {COLUMNS} FROM rooms WHERE room_id = ?1"),
            [room_id],
            room_of,
        )
        .optional()?)
}

impl Room {
    /// Whether the supervisor has reported the room hosted.
    fn hosted(&self) -> bool {
        self.host_region.is_some()
    }

    /// Whether nobody's connection opened the room: a public room, whose door
    /// is moderation's (`moderation::admit`) and which moderators may close.
    fn public(&self) -> bool {
        self.connection_id.is_none()
    }

    /// Whether moderators see the room and may close it: public and hosted.
    /// `moderated::MODERATED` says the same in SQL.
    fn moderated(&self) -> bool {
        self.public() && self.hosted()
    }

    /// The listing form, once the supervisor has reported the room hosted. Its
    /// region is the creator's when they gave one: players play each other
    /// directly, wherever the room host runs.
    fn summary(&self) -> Result<RoomSummary> {
        let host_region = self
            .host_region
            .as_ref()
            .ok_or_else(ApiFailure::unavailable)?;
        let summary = RoomSummary {
            room_id: self.room_id.clone(),
            name: self.name.clone(),
            build_id: self.build_id.clone(),
            members: self.members,
            capacity: self.capacity,
            tables_playing: self.tables_playing,
            region: self.creator_region.as_ref().unwrap_or(host_region).clone(),
            area: self.creator_area.clone(),
            created_at: self.created_at,
            own_delay: self.own_delay,
            host_name: None,
            fighters: None,
            locked: None,
            set_format: None,
            rotation: None,
            room_type: None,
            wired_only: false,
            game: self.game.clone(),
            classes: None,
            waiting: None,
        };
        summary.check().map_err(|_| ApiFailure::unavailable())?;
        Ok(summary)
    }

    /// Drops each list that is longer than the members stored: the fighters,
    /// the classes and the waiting players are judged against the count of the
    /// report that said them, and a later report that says fewer members
    /// without saying them again must not leave them standing, or the
    /// listing's details would no longer hold together (`listing`).
    fn fit_to_members(&mut self) {
        let members = usize::from(self.members);
        if self
            .fighters
            .as_ref()
            .is_some_and(|list| list.len() > members)
        {
            self.fighters = None;
        }
        if self
            .quick_join
            .classes
            .as_ref()
            .is_some_and(|list| list.len() > members)
        {
            self.quick_join.classes = None;
        }
        if self
            .quick_join
            .waiting
            .as_ref()
            .is_some_and(|list| list.len() > members)
        {
            self.quick_join.waiting = None;
        }
    }

    /// The listing form a player asks for with `detail=1`: the summary and
    /// whatever the room host reported. A report that does not hold together
    /// is left out whole, and the room is listed as it would be without one.
    /// `quick_join` is the part of who is in the room that this listing shows;
    /// `fit_to_members` held it, and the fighters, to the members stored.
    fn listing(&self, quick_join: QuickJoin) -> Result<RoomSummary> {
        let mut summary = self.summary()?;
        let detailed = RoomSummary {
            host_name: self.host_name.clone(),
            fighters: self.fighters.clone(),
            locked: self.locked,
            set_format: self.set_format,
            rotation: self.rotation,
            room_type: self.room_type,
            wired_only: self.wired_only,
            classes: quick_join.classes,
            waiting: quick_join.waiting,
            ..summary.clone()
        };
        if detailed.details_valid() {
            summary = detailed;
        }
        Ok(summary)
    }

    /// The form the connection that created it sees.
    fn view(&self, config: &Config) -> Result<ConnectionRoom> {
        let state = match (self.closed_at, self.opened_at) {
            (Some(_), _) => RoomState::Closed,
            (None, Some(_)) => RoomState::Open,
            (None, None) => RoomState::Waiting,
        };
        Ok(ConnectionRoom {
            room: self.summary()?,
            state,
            creator_ember_id: EmberId::parse(&self.creator_ember_id)
                .map_err(|_| ApiFailure::unavailable())?,
            join_url: join_url(&config.bridge_id, &self.room_id),
        })
    }
}

/// Records a room event for the connection that created `room`; a room a
/// player created from Ember has none.
fn announce(
    tx: &Transaction<'_>,
    config: &Config,
    now: u64,
    kind: Kind,
    room: &Room,
    reason: Option<&str>,
) -> Result<()> {
    let Some(connection_id) = &room.connection_id else {
        return Ok(());
    };
    let tenant_id: String = tx.query_row(
        "SELECT tenant_id FROM provider_connections WHERE id = ?1",
        [connection_id],
        |row| row.get(0),
    )?;
    let data = serde_json::to_value(RoomEventData {
        room: room.view(config)?,
        reason: reason.map(str::to_owned),
    })
    .map_err(|_| ApiFailure::unavailable())?;
    emit(
        tx,
        config,
        now,
        NewEvent {
            kind,
            tenant_id: &tenant_id,
            connection_id: Some(connection_id),
            subject: format!("rooms/{}", room.room_id),
            match_id: None,
            ember_id: None,
            lobby_id: None,
            tournament_id: None,
            data,
        },
    )?;
    Ok(())
}

/// A build filter or request build: what the protocol accepts as a build ID.
fn build_ok(build_id: &str) -> bool {
    !build_id.is_empty() && build_id.len() <= MAX_BUILD && build_id.is_ascii()
}

/// A listing's game: `DEFAULT_GAME` when the query names none, so a caller
/// that predates games lists what it always did. The ranking routes read
/// their `game` the same way.
pub(crate) fn listed_game(game: Option<&str>) -> Result<String> {
    match game {
        None => Ok(DEFAULT_GAME.to_owned()),
        Some(game) if is_game(game) => Ok(game.to_owned()),
        Some(_) => Err(ApiFailure::invalid("game is not a known game.")),
    }
}

/// A route's `?game=`, read with `listed_game`: the ranking routes' and a
/// player's assignments.
#[derive(serde::Deserialize)]
pub struct GameQuery {
    /// The game meant; `DEFAULT_GAME` when absent.
    #[serde(default)]
    pub(crate) game: Option<String>,
}

#[derive(serde::Deserialize)]
pub struct ListQuery {
    #[serde(default)]
    build_id: Option<String>,
    /// 1 adds what the room hosts reported, and when the listing was made.
    #[serde(default)]
    detail: Option<u8>,
    /// The game whose rooms a player's listing shows (`rooms::GAMES`);
    /// `DEFAULT_GAME` when absent. A connection's listing does not read it.
    #[serde(default)]
    game: Option<String>,
}

/// `GET /v1/rooms?build_id=&detail=&game=`: for a player, open rooms of one
/// game with at least one member, unlocked ones first and those with the most
/// free seats first (with `detail=1` also what the room hosts reported and
/// `listed_at`); for a connection, the rooms it created that are not closed,
/// newest first.
pub async fn list(
    State(state): State<AppState>,
    headers: HeaderMap,
    Query(query): Query<ListQuery>,
) -> Result<Response> {
    supervisor(&state)?;
    let caller = Caller::of(&state, &headers).await?;
    if query
        .build_id
        .as_deref()
        .is_some_and(|build| !build_ok(build))
    {
        return Err(ApiFailure::invalid("build_id is not a build ID."));
    }
    let config = state.config.clone();
    let detailed = query.detail == Some(1);
    let listing = if detailed {
        Listing::Players {
            classes_shown: classes_shown(&state),
        }
    } else {
        Listing::Plain
    };
    let now = state.now();
    let body = state
        .db
        .read(move |tx| match caller {
            Caller::Player(_) => Ok(serde_json::to_value(RoomList {
                rooms: player_rooms(
                    tx,
                    query.build_id.as_deref(),
                    &listed_game(query.game.as_deref())?,
                    &listing,
                )?,
                listed_at: detailed.then_some(now),
            })),
            Caller::Connection { connection_id, .. } => {
                let mut statement = tx.prepare(&format!(
                    "SELECT {COLUMNS} FROM rooms
                     WHERE connection_id = ?1 AND closed_at IS NULL AND invitation_sealed IS NOT NULL
                       AND (?2 IS NULL OR build_id = ?2)
                     ORDER BY created_at DESC, room_id LIMIT ?3"
                ))?;
                let rows =
                    statement.query_map(params![connection_id, query.build_id, LIST_LIMIT], room_of)?;
                let mut rooms = Vec::new();
                for room in rows {
                    rooms.push(room?.view(&config)?);
                }
                Ok(serde_json::to_value(ConnectionRoomList { rooms }))
            }
        })
        .await?
        .map_err(|_| ApiFailure::unavailable())?;
    Ok(ok(&body))
}

/// How much of each room a listing shows.
enum Listing {
    /// The counts.
    Plain,
    /// Also what the room host reported, but not who is in the room: the web
    /// page's listing, which needs no account.
    Reported,
    /// Also who is in the room, as the room's row holds it, for a player's
    /// detailed listing.
    Players {
        /// Whether classes are shown (`classes_shown`).
        classes_shown: bool,
    },
}

impl Listing {
    fn room(&self, room: &Room) -> Result<RoomSummary> {
        match self {
            Self::Plain => room.summary(),
            Self::Reported => room.listing(QuickJoin::default()),
            Self::Players { classes_shown } => room.listing(room.quick_join.shown(*classes_shown)),
        }
    }
}

/// The rooms a player's listing shows: open rooms of `game`, with at least
/// one member, unlocked ones first and those with the most free seats first.
fn player_rooms(
    tx: &Transaction<'_>,
    build_id: Option<&str>,
    game: &str,
    listing: &Listing,
) -> Result<Vec<RoomSummary>> {
    let mut statement = tx.prepare(&format!(
        "SELECT {COLUMNS} FROM rooms
         WHERE closed_at IS NULL AND invitation_sealed IS NOT NULL AND members >= 1
           AND (?1 IS NULL OR build_id = ?1) AND game = ?3
         ORDER BY COALESCE(locked, 0), capacity - members DESC, created_at, room_id LIMIT ?2"
    ))?;
    let rows = statement.query_map(params![build_id, LIST_LIMIT, game], room_of)?;
    let mut rooms = Vec::new();
    for room in rows {
        rooms.push(listing.room(&room?)?);
    }
    Ok(rooms)
}

/// The room list on the embernetplay.link rooms page.
#[derive(serde::Serialize)]
struct PublicRoomList {
    /// For the page's room links (`ember://room/open?bridge=&room=`).
    bridge_id: String,
    listed_at: u64,
    rooms: Vec<RoomSummary>,
}

#[derive(serde::Deserialize)]
pub struct PublicQuery {
    /// The game whose rooms the page lists; `DEFAULT_GAME` when absent.
    #[serde(default)]
    game: Option<String>,
}

/// `GET /v1/rooms/public?game=`: the rooms of one game a player's detailed
/// listing shows, for a web page, with no credential. Nothing in it is more
/// than any Ember ID can list, and a room link still needs a player's ticket
/// to get in.
pub async fn public_list(
    State(state): State<AppState>,
    Query(query): Query<PublicQuery>,
) -> Result<Response> {
    supervisor(&state)?;
    let game = listed_game(query.game.as_deref())?;
    let bridge_id = state.config.bridge_id.clone();
    let listed_at = state.now();
    let rooms = state
        .db
        .read(move |tx| player_rooms(tx, None, &game, &Listing::Reported))
        .await?;
    Ok(ok(&PublicRoomList {
        bridge_id,
        listed_at,
        rooms,
    }))
}

/// `POST /v1/rooms`: opens a room on the supervisor. A player's room is
/// their own, answered in its listing form; the creator then asks for a
/// ticket like any joiner (the contract's `CreateRoom` has no endpoint to
/// sign a ticket for). A connection's is for the linked player it names,
/// answered as the connection sees it.
pub async fn create(
    State(state): State<AppState>,
    Address(address): Address,
    headers: HeaderMap,
    body: Body<GENERAL_BODY>,
) -> Result<Response> {
    let supervisor = supervisor(&state)?;
    match Caller::of(&state, &headers).await? {
        Caller::Player(player) => {
            let command: CreateRoom = body.parse()?;
            let (ember_id, game, checks, now) = (
                player.ember_id.as_str().to_owned(),
                command.game.clone(),
                public_door(&state)?,
                state.now(),
            );
            state
                .db
                .read(move |tx| moderation::admit(tx, &ember_id, Door::Create, &game, checks, now))
                .await?;
            let room = open(
                &state,
                &supervisor,
                command,
                player.ember_id,
                Owner::Address(address),
            )
            .await?;
            Ok(json(StatusCode::CREATED, &room.summary()?))
        }
        Caller::Connection {
            connection_id,
            max_open,
        } => {
            let command: ConnectionCreateRoom = body.parse()?;
            command.check().map_err(create::refusal)?;
            let creator = command.creator.ember_id.clone();
            let owner = Owner::Connection {
                connection_id,
                participant_id: command.creator.participant_id.clone(),
                max_open,
            };
            let room = open(&state, &supervisor, command.room(), creator, owner).await?;
            Ok(json(StatusCode::CREATED, &room.view(&state.config)?))
        }
    }
}

/// `GET /v1/rooms/{room_id}`: one of the calling connection's rooms, closed
/// ones included while the bridge keeps them.
pub async fn get(
    State(state): State<AppState>,
    headers: HeaderMap,
    Path(room_id): Path<String>,
) -> Result<Response> {
    supervisor(&state)?;
    let connection_id = Caller::of(&state, &headers).await?.connection()?;
    let config = state.config.clone();
    let view = state
        .db
        .read(move |tx| owned(tx, &room_id, &connection_id)?.view(&config))
        .await?;
    Ok(ok(&view))
}

/// A hosted room the connection created, or `room_not_found`.
fn owned(tx: &Transaction<'_>, room_id: &str, connection_id: &str) -> Result<Room> {
    load(tx, room_id)?
        .filter(|room| room.connection_id.as_deref() == Some(connection_id) && room.hosted())
        .ok_or_else(|| refuse(ember_protocol::rooms::ROOM_NOT_FOUND))
}

/// `POST /v1/rooms/{room_id}/close`: the connection that opened the room
/// closes it (`shut`).
pub async fn close(
    State(state): State<AppState>,
    headers: HeaderMap,
    Path(room_id): Path<String>,
    body: Body<GENERAL_BODY>,
) -> Result<Response> {
    let supervisor = supervisor(&state)?;
    let connection_id = Caller::of(&state, &headers).await?.connection()?;
    let command: CloseRoom = body.parse()?;
    command.check()?;
    let closer = Closer::Connection(connection_id);
    let room = shut(&state, &supervisor, room_id, closer).await?;
    Ok(ok(&room.view(&state.config)?))
}

/// Who closes a room, which says the rooms they may close.
#[derive(Clone)]
pub(crate) enum Closer {
    /// The connection that opened it.
    Connection(String),
    /// A moderator (their Discord user ID), any public room, with the reason
    /// kept as the room's `closed_note` and in the audit log, from which the
    /// moderation log shows it (`moderation::log`). Migration 069 says the
    /// note is shown to whoever asks; no route reads the column itself.
    Moderator { by: String, reason: String },
}

impl Closer {
    fn room(&self, tx: &Transaction<'_>, room_id: &str) -> Result<Room> {
        match self {
            Self::Connection(connection_id) => owned(tx, room_id, connection_id),
            Self::Moderator { .. } => load(tx, room_id)?
                .filter(|room| room.moderated())
                .ok_or_else(|| refuse(ember_protocol::rooms::ROOM_NOT_FOUND)),
        }
    }

    fn reason(&self) -> &'static str {
        match self {
            Self::Connection(_) => CLOSED_BY_CONNECTION,
            Self::Moderator { .. } => CLOSED_BY_MODERATOR,
        }
    }

    fn note(&self) -> Option<&str> {
        match self {
            Self::Connection(_) => None,
            Self::Moderator { reason, .. } => Some(reason),
        }
    }

    /// Audits a moderator's close of `room_id`, in the close's transaction.
    fn audit(&self, tx: &Transaction<'_>, room_id: &str, now: u64) -> Result<()> {
        match self {
            Self::Connection(_) => Ok(()),
            Self::Moderator { by, reason } => crate::audit::audit(
                tx,
                now,
                ("moderator", by.clone()),
                crate::moderation::log::CLOSE_ROOM,
                room_id,
                "ok",
                Some(reason),
            ),
        }
    }
}

/// `supervisor` closes the room, then it is recorded closed by `closer`;
/// answers the room as recorded. Closing a closed room answers it again.
pub(crate) async fn shut(
    state: &AppState,
    supervisor: &Supervisor<'_>,
    room_id: String,
    closer: Closer,
) -> Result<Room> {
    let (looked_up, reading) = (room_id.clone(), closer.clone());
    let room = state
        .db
        .read(move |tx| reading.room(tx, &looked_up))
        .await?;
    // No poll judges the room between its host going and its record closing,
    // so the close is the closer's, with its reason.
    let _one_at_a_time = state.rooms.poll.lock().await;
    if room.closed_at.is_none() {
        // The room is recorded closed only once the supervisor has told its
        // host to close, so a room recorded closed is on its way out.
        supervisor
            .delete(&room_id)
            .await
            .map_err(|_| ApiFailure::unavailable())?;
    }
    let config = state.config.clone();
    let now = state.now();
    state
        .db
        .write(move |tx| {
            let mut room = closer.room(tx, &room_id)?;
            if room.closed_at.is_none() {
                tx.execute(
                    "UPDATE rooms SET closed_at = ?2, members = 0, tables_playing = 0, closed_reason = ?3,
                         closed_note = ?4, creator_address = NULL
                     WHERE room_id = ?1",
                    params![room_id, now, closer.reason(), closer.note()],
                )?;
                closer.audit(tx, &room_id, now)?;
                (room.closed_at, room.members, room.tables_playing) = (Some(now), 0, 0);
                announce(tx, &config, now, Kind::RoomClosed, &room, Some(closer.reason()))?;
            }
            Ok(room)
        })
        .await
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_a_proxy_names_the_caller() {
        let ip = |text: &str| text.parse::<IpAddr>().unwrap();
        let proxy = [ip("192.168.0.1")];
        // Through nginx on loopback or a trusted proxy: the header.
        assert_eq!(
            caller_ip(Some(ip("127.0.0.1")), Some("203.0.113.9"), &[]),
            Some(ip("203.0.113.9"))
        );
        assert_eq!(
            caller_ip(Some(ip("192.168.0.1")), Some("203.0.113.9"), &proxy),
            Some(ip("203.0.113.9"))
        );
        // Anyone else is known by their own address, whatever they claim.
        assert_eq!(
            caller_ip(Some(ip("198.51.100.7")), Some("203.0.113.9"), &proxy),
            Some(ip("198.51.100.7"))
        );
        assert_eq!(
            caller_ip(Some(ip("198.51.100.7")), None, &[]),
            Some(ip("198.51.100.7"))
        );
        assert_eq!(caller_ip(None, None, &[]), None);
    }
}
