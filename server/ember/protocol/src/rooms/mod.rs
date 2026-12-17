//! Public rooms: the signed ticket a bridge issues for each join of a listed
//! room, and the objects of the bridge's room routes (see
//! `docs/design/PUBLIC_ROOMS.md`).
//!
//! The ticket is in `ticket`, the routes of a provider connection in
//! `connection`; this module holds what a player's routes carry, and
//! re-exports the other two so every item keeps its path.
//!
//! A ticket is signed with the bridge's own key under its own domain, using
//! the same canonical JSON and Ed25519 rules as bindings and permits. Only a
//! room host verifies it, against the key the bridge gave the supervisor when
//! the room was created.
use std::fmt;

use serde::{Deserialize, Deserializer, Serialize, Serializer};

use crate::{
    Error, Result,
    area::Area,
    encoding::{is_false, is_single_line},
    game::Game,
    matches::games_to_win_valid,
    play::{MAX_INVITATION, check_build, is_hex},
    relay,
    skill::SKILL_BANDS,
};

mod connection;
mod ticket;

pub use connection::{
    CLOSED_BY_CONNECTION, CloseRoom, ConnectionCreateRoom, ConnectionRoom, ConnectionRoomList,
    ENDED, NOT_LINKED, ROOM_PAGE, RoomCreator, RoomState, join_url,
};
pub use ticket::{RoomTicket, SignedRoomTicket};

/// The capability of a bridge that reads a create's `area` and lists it
/// (`CreateRoom::area`). A build sends `area` only to a bridge that lists it,
/// since an older one refuses the field.
pub const AREA_FEATURE: &str = "room_area";

/// The capability of a bridge that reads a room create's or ticket request's
/// `steam_room_key` for an SFxT room (`SteamRoomKey`). A build sends the key
/// only to a bridge that lists it, since an older one refuses the field.
pub const STEAM_ROOM_FEATURE: &str = "rooms.sfxt_steam";

/// Refusal reasons of the room routes.
pub const ROOM_LIMIT: &str = "room_limit";
/// A `room_limit` refusal's `details.cause` when it is the player's limit,
/// not the room server's: the creator already has an open room, or their
/// network has as many as one address may open. Clients that predate it read
/// the plain `room_limit`.
pub const LIMIT_OWN_ROOM: &str = "own_room";
pub const LIMIT_NETWORK: &str = "network";
pub const UNSUPPORTED_BUILD: &str = "unsupported_build";
pub const INVALID_NAME: &str = "invalid_name";
pub const ROOM_NOT_FOUND: &str = "room_not_found";
/// A ticket asked for before the room's creator is inside. Like a room that
/// is not found, since until then the room is not public.
pub const ROOM_NOT_OPEN: &str = "room_not_open";
pub const ROOM_FULL: &str = "room_full";
pub const BANNED: &str = "banned";
/// Public entry is unavailable, not a rejection by a particular room.
pub const DOOR_REFUSED: &str = "door_refused";
/// A ticket asked for while the room's moderator has the room locked.
pub const ROOM_LOCKED: &str = "room_locked";
/// Moderation (`crate::moderation`): a ban or timeout keeps the player out of
/// public rooms, a mute keeps them from creating one, and an unread warning
/// holds them until they acknowledge it. The player's standing names the case.
pub const SANCTIONED: &str = "sanctioned";
pub const WARNING_PENDING: &str = "warning_pending";
/// A public room needs a connected Discord account at least
/// `rooms.door.discord_min_age_days` old; `details.allowed_at` says when a
/// newer one may join.
pub const DISCORD_REQUIRED: &str = "discord_required";
pub const DISCORD_TOO_NEW: &str = "discord_too_new";
/// A public room needs the player's Steam account proved (`steam::PROOF_PATH`)
/// and takes no other account.
pub const STEAM_REQUIRED: &str = "steam_required";
/// A public room needs an account and the player has none it takes: a proved
/// Steam account or a connected Discord account opens it. A Discord account
/// too new for the door is `DISCORD_TOO_NEW`.
pub const ACCOUNT_REQUIRED: &str = "account_required";
/// A room name the word check refused (`moderation::words` on the bridge).
pub const NAME_REFUSED: &str = "name_refused";
/// The player has not accepted the code of conduct as it is now
/// (`moderation::CONDUCT_VERSION`, in `details.version`).
pub const CONDUCT_REQUIRED: &str = "conduct_required";
/// Why a public room closed: a moderator closed it, with a note for
/// moderators (`moderation::close_path`).
pub const CLOSED_BY_MODERATOR: &str = "closed_by_moderator";

/// How long a ticket is good for.
pub const TICKET_SECS: u64 = 60;
/// How far ahead of the verifier's clock a ticket may have been issued.
pub const TICKET_SKEW_SECS: u64 = 30;
pub const MAX_NAME: usize = 64;
pub const MIN_CAPACITY: u8 = 2;
pub const MAX_CAPACITY: u8 = 16;
/// The longest moderator name a listing carries, in bytes.
pub const MAX_HOST_NAME: usize = 32;
/// A fighter slot with no known character.
pub const NO_FIGHTER: u8 = 255;
/// Character IDs below this are fighters; `NO_FIGHTER` is the only other value.
pub const FIGHTER_LIMIT: u8 = 64;
/// The set format of a table that plays on without a set length. Any other
/// format is first to N (`matches::games_to_win_valid`).
pub const UNLIMITED_SET: u8 = 0;
/// Winner stays, loser stays, both rotate.
pub const MAX_ROTATION: u8 = 2;
/// A room's type, as the room model numbers it (`room::RoomType`): Classic
/// tables with queues, Arcade cabinets, or King of the hill.
pub const CLASSIC_ROOM: u8 = 0;
pub const ARCADE_ROOM: u8 = 1;
pub const KING_ROOM: u8 = 2;
pub const MAX_ROOM_TYPE: u8 = KING_ROOM;
/// Accounts a server-owned room may ban in its lifetime. Bans are never
/// evicted: the room authority closes the room instead of exceeding this.
/// The same number is in `server/roomhost` (the C++ room model),
/// `server/ember-rooms/src/protocol.rs` (`MAX_ROOM_BANS`, a separate crate) and
/// the helper (`sf4-net` `public_room`, which uses this constant); keep
/// them equal.
pub const MAX_ROOM_BANS: usize = 512;
/// The most accounts a room's host is told are silenced
/// (`Standing::silenced`). The same number is in `server/ember-rooms/src/
/// protocol.rs` (`MAX_SILENCED`, a separate crate, whose test reads this
/// line) and `server/roomhost/RoomHost.hxx` (`MaximumSilencedAccounts`).
pub const MAX_SILENCED: usize = 128;
/// The most players a room lists as waiting (`RoomSummary::waiting`).
pub const MAX_WAITING: usize = 8;
const MAX_REGION: usize = 8;

/// A room name: 1 to 64 bytes of single-line text with no control characters
/// and no leading or trailing whitespace.
pub fn check_room_name(name: &str) -> Result<()> {
    if is_single_line(name, MAX_NAME) {
        Ok(())
    } else {
        Err(Error::InvalidField("name"))
    }
}

/// A moderator's name, as any player name: `is_player_name`.
pub fn check_host_name(name: &str) -> Result<()> {
    if is_player_name(name) {
        Ok(())
    } else {
        Err(Error::InvalidField("host_name"))
    }
}

/// A short code as listings carry them: 1 to 8 of a to z and 0 to 9. A
/// relay's code and an area's both are; a reader takes one it does not know.
pub fn is_listed_code(code: &str) -> bool {
    !code.is_empty()
        && code.len() <= MAX_REGION
        && code
            .bytes()
            .all(|b| b.is_ascii_lowercase() || b.is_ascii_digit())
}

/// A country as players show it: an ISO 3166 alpha-2 code in capitals.
pub fn is_country(code: &str) -> bool {
    code.len() == 2 && code.bytes().all(|byte| byte.is_ascii_uppercase())
}

/// A player's name as rooms and the ranking board show it: 1 to 32 bytes of
/// single-line text with no control characters and no leading or trailing
/// whitespace.
pub fn is_player_name(name: &str) -> bool {
    is_single_line(name, MAX_HOST_NAME)
}

/// Whether `format` is one a table can play: unlimited or first to 1 to 10.
pub fn set_format_valid(format: u8) -> bool {
    format == UNLIMITED_SET || games_to_win_valid(format)
}

fn check_capacity(capacity: u8) -> Result<()> {
    if (MIN_CAPACITY..=MAX_CAPACITY).contains(&capacity) {
        Ok(())
    } else {
        Err(Error::InvalidField("capacity"))
    }
}

/// One open room in a listing.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct RoomSummary {
    pub room_id: String,
    pub name: String,
    pub build_id: String,
    pub members: u8,
    pub capacity: u8,
    pub tables_playing: u8,
    /// The room's relay code, such as `use1`: its creator's home relay when
    /// they gave one (`CreateRoom::region`), else its host's. A routing fact,
    /// which builds from before areas also show as the room's place.
    pub region: String,
    /// Where the room's creator plays from (`area::Area`'s code), when they
    /// said (`CreateRoom::area`): what the room list shows as its place. Absent
    /// for a creator who hid it or a build from before areas. A reader takes
    /// a code it does not know as none, so a later area does not fail a list.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub area: Option<String>,
    pub created_at: u64,
    /// Each fighter plays at the input delay they chose, instead of both at the
    /// higher of the two. Fixed when the room is created. Present only when
    /// true: a room with the shared delay says nothing, so a reader that
    /// predates the field never sees it.
    #[serde(default, skip_serializing_if = "is_false")]
    pub own_delay: bool,
    /// What follows is the room host's own report and is only in a listing
    /// that asked for it (`detail=1`); a bridge that does not know it, or a
    /// room host that has not said, leaves each one out.
    ///
    /// The moderator's name.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub host_name: Option<String>,
    /// The members' main characters, the moderator first and then in join
    /// order; `NO_FIGHTER` where there is none.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub fighters: Option<Vec<u8>>,
    /// The moderator has the room locked: nobody new gets in.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub locked: Option<bool>,
    /// The first table's set format (`set_format_valid`).
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub set_format: Option<u8>,
    /// The first table's rotation: 0 to `MAX_ROTATION`.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub rotation: Option<u8>,
    /// The room's type: 0 to `MAX_ROOM_TYPE`. A room host that predates it
    /// says nothing, and its rooms are Classic.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub room_type: Option<u8>,
    /// Only players whose PC is not on Wi-Fi take a seat; the room's other
    /// players still join, watch and chat. Present only when true: a room
    /// host that predates it, or a room without the rule, says nothing.
    #[serde(default, skip_serializing_if = "is_false")]
    pub wired_only: bool,
    /// The room is one of pairs: two players a side at each table, nobody
    /// watching, and no game counted for a rating or points. Its host can
    /// switch it while the room is open. Present only when true: a room host
    /// that predates it, or a room of singles, says nothing.
    #[serde(default, skip_serializing_if = "is_false")]
    pub pairs: bool,
    /// The room's game, fixed when it is created. Present only when it is not
    /// SF4's, so an SF4 room is listed as it was before.
    #[serde(default, skip_serializing_if = "Game::is_default")]
    pub game: Game,
    /// The members' classes, ascending: one band per member, 1 to
    /// `SKILL_BANDS`, or 0 for a member with none. Never in member order, so
    /// a room of several members does not say whose class is whose; a room of
    /// one does, and `host_name` names that member when they moderate. Only
    /// in a player's detailed listing, and only for a room host that says it.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub classes: Option<Vec<u8>>,
    /// The players a newcomer would meet at once: at most `MAX_WAITING`, and
    /// one in a room that seats by cabinet. Each carries the area they showed,
    /// so a room of one pairs that member's class with their area. Only in a
    /// player's detailed listing, and only for a room host that says it.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub waiting: Option<Vec<WaitingPlayer>>,
}

/// A player in a room who would play a newcomer at once.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct WaitingPlayer {
    /// 1 to `SKILL_BANDS`, or 0 for a player with none shown.
    pub class: u8,
    /// Where the player plays from (`area::Area`'s code), when they showed
    /// one. A reader takes a code it does not know as none.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub area: Option<String>,
}

impl WaitingPlayer {
    fn is_valid(&self) -> bool {
        self.class <= SKILL_BANDS && self.area.as_deref().is_none_or(is_listed_code)
    }
}

impl RoomSummary {
    /// The room host's optional report, field by field.
    fn check_details(&self) -> Result<()> {
        if let Some(name) = &self.host_name {
            check_host_name(name)?;
        }
        if let Some(fighters) = &self.fighters
            && (fighters.len() > usize::from(self.members)
                || fighters
                    .iter()
                    .any(|fighter| *fighter >= FIGHTER_LIMIT && *fighter != NO_FIGHTER))
        {
            return Err(Error::InvalidField("fighters"));
        }
        if self
            .set_format
            .is_some_and(|format| !set_format_valid(format))
        {
            return Err(Error::InvalidField("set_format"));
        }
        if self
            .rotation
            .is_some_and(|rotation| rotation > MAX_ROTATION)
        {
            return Err(Error::InvalidField("rotation"));
        }
        if self.room_type.is_some_and(|kind| kind > MAX_ROOM_TYPE) {
            return Err(Error::InvalidField("room_type"));
        }
        if let Some(classes) = &self.classes
            && (classes.len() > usize::from(self.members)
                || classes.iter().any(|class| *class > SKILL_BANDS))
        {
            return Err(Error::InvalidField("classes"));
        }
        if let Some(waiting) = &self.waiting
            && (waiting.len() > MAX_WAITING.min(usize::from(self.members))
                || !waiting.iter().all(WaitingPlayer::is_valid))
        {
            return Err(Error::InvalidField("waiting"));
        }
        Ok(())
    }

    /// Whether the optional fields the room host reported are well formed.
    /// A bridge that finds them not drops all of them from the listing.
    pub fn details_valid(&self) -> bool {
        self.check_details().is_ok()
    }

    pub fn check(&self) -> Result<()> {
        if !is_hex(&self.room_id, 32) {
            return Err(Error::InvalidField("room_id"));
        }
        check_room_name(&self.name)?;
        check_build(&self.build_id)?;
        check_capacity(self.capacity)?;
        if self.members > self.capacity {
            return Err(Error::InvalidField("members"));
        }
        if !is_listed_code(&self.region) {
            return Err(Error::InvalidField("region"));
        }
        if self
            .area
            .as_deref()
            .is_some_and(|area| !is_listed_code(area))
        {
            return Err(Error::InvalidField("area"));
        }
        self.check_details()
    }
}

/// `GET /v1/rooms`: at most 100 open rooms, joinable ones with the most free
/// seats first.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct RoomList {
    pub rooms: Vec<RoomSummary>,
    /// When the bridge made this listing (unix seconds), so a client can age
    /// each room by `listed_at - created_at`. Only with `detail=1`.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub listed_at: Option<u64>,
    /// No compatible room, but the game has open rooms on another build.
    /// Only when requested. This grants no admission to those rooms.
    #[serde(default, skip_serializing_if = "is_false")]
    pub other_builds: bool,
}

/// A local player's Steam account continuity signal for SFxT public rooms
/// (`STEAM_ROOM_FEATURE`): not an account proof and not a Steam ID. Exactly
/// 64 lowercase hex digits, not all zero. Its `Debug` is redacted.
#[derive(Clone, PartialEq, Eq, Hash)]
pub struct SteamRoomKey(String);

impl SteamRoomKey {
    /// `text` as a valid key: 64 lowercase hex digits, not all zero.
    pub fn parse(text: &str) -> Result<Self> {
        if is_hex(text, 64) && text.bytes().any(|byte| byte != b'0') {
            Ok(Self(text.to_owned()))
        } else {
            Err(Error::InvalidField("steam_room_key"))
        }
    }

    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl fmt::Debug for SteamRoomKey {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter
            .debug_tuple("SteamRoomKey")
            .field(&"<redacted>")
            .finish()
    }
}

impl Serialize for SteamRoomKey {
    fn serialize<S: Serializer>(&self, serializer: S) -> std::result::Result<S::Ok, S::Error> {
        serializer.serialize_str(&self.0)
    }
}

impl<'de> Deserialize<'de> for SteamRoomKey {
    fn deserialize<D: Deserializer<'de>>(deserializer: D) -> std::result::Result<Self, D::Error> {
        let text = String::deserialize(deserializer)?;
        Self::parse(&text).map_err(serde::de::Error::custom)
    }
}

/// Whether a Steam room key may go on a request for `game`: only an explicit
/// game that takes one (SFxT), never another game or one that leaves the game
/// to the bridge.
fn check_steam_room_key(key: Option<&SteamRoomKey>, game: Option<Game>) -> Result<()> {
    if key.is_some() && !game.is_some_and(|game| game.info().steam_room_key) {
        return Err(Error::InvalidField("steam_room_key"));
    }
    Ok(())
}

/// `POST /v1/rooms`.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct CreateRoom {
    pub name: String,
    pub capacity: u8,
    pub build_id: String,
    /// The creator's home relay (`relay::REGIONS`), which the listing gives
    /// in place of the room host's: matches are played player to player.
    /// Left out when the creator's relay is not known.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub region: Option<String>,
    /// Where the creator plays from, their own claim, which the listing shows
    /// as the room's place (`RoomSummary::area`). Left out when they hid it or
    /// it is not set, and sent only to a bridge that lists `AREA_FEATURE`.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub area: Option<Area>,
    /// Asks for a room whose fighters each play at their own input delay (see
    /// `RoomSummary::own_delay`). Sent only when true; a bridge that does not
    /// know the field refuses the request, which is never retried without it.
    #[serde(default, skip_serializing_if = "is_false")]
    pub own_delay: bool,
    /// The game the room is for. Left out, it is the bridge's own game, so a
    /// client of SF4 Ember's bridge says nothing for SF4's. A bridge that does
    /// not know the field refuses a request that names one as invalid, so no
    /// room is made for the wrong game.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub game: Option<Game>,
    /// The creator's local Steam account continuity key for an SFxT room
    /// (`SteamRoomKey`), sent only to a bridge that lists
    /// `STEAM_ROOM_FEATURE`. Accepted only with an explicit game that takes
    /// one (`GameInfo::steam_room_key`); absent when the game has none or the
    /// bridge is older.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub steam_room_key: Option<SteamRoomKey>,
}

impl CreateRoom {
    pub fn check(&self) -> Result<()> {
        check_room_name(&self.name)?;
        check_capacity(self.capacity)?;
        check_build(&self.build_id)?;
        if self
            .region
            .as_deref()
            .is_some_and(|code| !relay::is_region(code))
        {
            return Err(Error::InvalidField("region"));
        }
        check_steam_room_key(self.steam_room_key.as_ref(), self.game)
    }
}

/// `POST /v1/rooms/{room_id}/tickets`.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct TicketRequest {
    pub endpoint_id: String,
    pub build_id: String,
    /// The joiner's build shows skill badges and wants its own in the ticket.
    /// A build that does not ask gets a ticket it can read.
    #[serde(default, skip_serializing_if = "is_false")]
    pub skill_badge: bool,
    /// The joiner's build shows Ember's developer mark in place of a class
    /// (`SkillBadge::developer`). A build sends it only to a bridge that
    /// offers ranking, since an older one refuses the field.
    #[serde(default, skip_serializing_if = "is_false")]
    pub developer_badge: bool,
    /// The joiner's game; a room of another game refuses the ticket as
    /// `unsupported_build`. Left out, it is the bridge's own game.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub game: Option<Game>,
    /// The joiner's build shows other players' cards and wants a card token
    /// in the ticket (`RoomTicket::card`, `docs/design/FIGHTER_LEVELS.md`). A
    /// build sends it only to a bridge that lists `points`, since an older
    /// one refuses the field.
    #[serde(default, skip_serializing_if = "is_false")]
    pub card: bool,
    /// The joiner's local Steam account continuity key for an SFxT room
    /// (`SteamRoomKey`), sent only to a bridge that lists
    /// `STEAM_ROOM_FEATURE`. Accepted only with `game` explicitly `Sfxt`;
    /// absent when the game has none or the bridge is older.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub steam_room_key: Option<SteamRoomKey>,
}

impl TicketRequest {
    pub fn check(&self) -> Result<()> {
        if !is_hex(&self.endpoint_id, 64) {
            return Err(Error::InvalidField("endpoint_id"));
        }
        check_build(&self.build_id)?;
        check_steam_room_key(self.steam_room_key.as_ref(), self.game)
    }
}

/// What creating or joining a room returns.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct RoomAdmission {
    pub room: RoomSummary,
    /// The room host's current `sf4e3` invitation.
    pub invitation: String,
    pub ticket: SignedRoomTicket,
}

impl RoomAdmission {
    /// The pieces' own rules, and that the ticket is for the room listed.
    pub fn check(&self) -> Result<()> {
        self.room.check()?;
        self.ticket.ticket.check()?;
        if self.invitation.is_empty()
            || self.invitation.len() > MAX_INVITATION
            || !self.invitation.is_ascii()
        {
            return Err(Error::InvalidField("invitation"));
        }
        if self.ticket.ticket.room_id != self.room.room_id {
            return Err(Error::Mismatch("room_id"));
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests;
