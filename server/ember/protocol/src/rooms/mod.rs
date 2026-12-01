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
use serde::{Deserialize, Serialize};

use crate::{
    Error, Result,
    area::Area,
    encoding::{is_false, is_single_line},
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

/// The games public rooms are kept apart by: `usf4` is SF4 Ember's, `sfv`
/// SFV Ember's. A room, a create and a ticket request each name one; a room
/// is listed, joined and rated only within its game. The same keys are in
/// `server/ember-rooms/src/config.rs` (`GAMES`, a separate crate); keep them
/// equal.
pub const GAMES: [&str; 2] = [DEFAULT_GAME, SFV_GAME];
/// The game of every message that names none: SF4 Ember's. It is written
/// only when another game is meant, so every message about an SF4 room is
/// what it was before games existed.
pub const DEFAULT_GAME: &str = "usf4";
pub const SFV_GAME: &str = "sfv";

/// Whether `game` is one of `GAMES`.
pub fn is_game(game: &str) -> bool {
    GAMES.contains(&game)
}

/// How many fighters `game`'s roster has: a fighter index of that game (a
/// counted game's `[winner, loser]`, a saved or synced main) is below it, and
/// every roster is within `levels::MAX_FIGHTERS`. A game outside `GAMES` reads
/// as USF4's.
pub fn roster(game: &str) -> u8 {
    if game == SFV_GAME {
        SFV_FIGHTERS
    } else {
        USF4_FIGHTERS
    }
}

/// USF4's roster (`roster`): 0 to 43.
pub const USF4_FIGHTERS: u8 = 44;
/// SFV's roster (`roster`): its select screen's 45, 0 to 44.
pub const SFV_FIGHTERS: u8 = 45;

/// Ultra Street Fighter IV on Steam (`steam_app`).
pub const USF4_STEAM_APP: u32 = 45760;
/// Street Fighter V on Steam (`steam_app`).
pub const SFV_STEAM_APP: u32 = 310950;

/// The Steam app `game`'s players own: the app a Steam ticket proved for that
/// game's player is for (`steam::Proof`). A game outside `GAMES` reads as
/// USF4's, as `roster` does.
pub fn steam_app(game: &str) -> u32 {
    if game == SFV_GAME {
        SFV_STEAM_APP
    } else {
        USF4_STEAM_APP
    }
}

/// `DEFAULT_GAME`, for a field that is absent.
pub fn default_game() -> String {
    DEFAULT_GAME.to_owned()
}

/// Whether a `game` field is the default, and so left out.
pub fn is_default_game(game: &str) -> bool {
    game == DEFAULT_GAME
}

fn check_game(game: &str) -> Result<()> {
    if is_game(game) {
        Ok(())
    } else {
        Err(Error::InvalidField("game"))
    }
}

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
    /// The room's game (`GAMES`), fixed when it is created. Present only when
    /// it is not `DEFAULT_GAME`, so an SF4 room is listed as it was before.
    #[serde(default = "default_game", skip_serializing_if = "is_default_game")]
    pub game: String,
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
        check_game(&self.game)?;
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
    /// The game the room is for (`GAMES`). Sent only when it is not
    /// `DEFAULT_GAME`; a bridge that does not know the field refuses such a
    /// request as invalid, so no room is made for the wrong game.
    #[serde(default = "default_game", skip_serializing_if = "is_default_game")]
    pub game: String,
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
        check_game(&self.game)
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
    /// The joiner's game (`GAMES`); a room of another game refuses the ticket
    /// as `unsupported_build`. Sent only when it is not `DEFAULT_GAME`.
    #[serde(default = "default_game", skip_serializing_if = "is_default_game")]
    pub game: String,
    /// The joiner's build shows other players' cards and wants a card token
    /// in the ticket (`RoomTicket::card`, `docs/design/FIGHTER_LEVELS.md`). A
    /// build sends it only to a bridge that lists `points`, since an older
    /// one refuses the field.
    #[serde(default, skip_serializing_if = "is_false")]
    pub card: bool,
}

impl TicketRequest {
    pub fn check(&self) -> Result<()> {
        if !is_hex(&self.endpoint_id, 64) {
            return Err(Error::InvalidField("endpoint_id"));
        }
        check_build(&self.build_id)?;
        check_game(&self.game)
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
mod tests {
    use zeroize::Zeroizing;

    use crate::{json, matches::MAX_GAMES_TO_WIN};

    use crate::{EmberId, SigningIdentity, play::VERSION};

    use super::*;

    pub(super) const BRIDGE: &str = "brg_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a11";
    pub(super) const ROOM: &str = "0123456789abcdef0123456789abcdef";

    pub(super) fn key(byte: u8) -> SigningIdentity {
        SigningIdentity::from_seed(&Zeroizing::new([byte; 32])).unwrap()
    }

    pub(super) fn ticket(ember_id: &EmberId) -> RoomTicket {
        RoomTicket {
            version: VERSION,
            bridge_id: BRIDGE.into(),
            room_id: ROOM.into(),
            ember_id: ember_id.clone(),
            endpoint_id: "a".repeat(64),
            issued_at: 1000,
            expires_at: 1000 + TICKET_SECS,
            badge: None,
            card: None,
        }
    }

    fn summary() -> RoomSummary {
        RoomSummary {
            room_id: ROOM.into(),
            name: "Friendly matches".into(),
            build_id: "build".into(),
            members: 3,
            capacity: 8,
            tables_playing: 1,
            region: "use1".into(),
            area: None,
            created_at: 900,
            own_delay: false,
            host_name: None,
            fighters: None,
            locked: None,
            set_format: None,
            rotation: None,
            room_type: None,
            wired_only: false,
            game: DEFAULT_GAME.into(),
            classes: None,
            waiting: None,
        }
    }

    fn detailed() -> RoomSummary {
        RoomSummary {
            host_name: Some("Player 1".into()),
            fighters: Some(vec![3, NO_FIGHTER, 0]),
            locked: Some(false),
            set_format: Some(3),
            rotation: Some(1),
            room_type: Some(ARCADE_ROOM),
            ..summary()
        }
    }

    #[test]
    fn room_names_are_single_line_text_of_at_most_64_bytes() {
        assert!(check_room_name("Friendly matches").is_ok());
        assert!(check_room_name("a").is_ok());
        assert!(check_room_name("two  spaces inside").is_ok());
        assert!(check_room_name(&"a".repeat(64)).is_ok());
        // 16 four-byte characters are 64 bytes.
        assert!(check_room_name(&"\u{1F525}".repeat(16)).is_ok());
        assert!(check_room_name(&"\u{1F525}".repeat(17)).is_err());
        assert!(check_room_name("").is_err());
        assert!(check_room_name(&"a".repeat(65)).is_err());
        assert!(check_room_name("two\nlines").is_err());
        assert!(check_room_name("a\r").is_err());
        assert!(check_room_name("tab\there").is_err());
        assert!(check_room_name("nul\0").is_err());
        assert!(check_room_name(" leading").is_err());
        assert!(check_room_name("trailing ").is_err());
        assert!(check_room_name("   ").is_err());
        assert!(check_room_name("\u{3000}ideographic").is_err());
    }

    #[test]
    fn requests_and_summaries_are_bounded() {
        let create = CreateRoom {
            name: "Room".into(),
            capacity: 8,
            build_id: "build".into(),
            region: None,
            area: None,
            own_delay: false,
            game: DEFAULT_GAME.into(),
        };
        assert!(create.check().is_ok());
        for capacity in [0, 1, 17, 255] {
            let bad = CreateRoom {
                capacity,
                ..create.clone()
            };
            assert_eq!(bad.check(), Err(Error::InvalidField("capacity")));
        }
        for capacity in [2, 16] {
            let ok = CreateRoom {
                capacity,
                ..create.clone()
            };
            assert!(ok.check().is_ok());
        }
        let bad = CreateRoom {
            name: "".into(),
            ..create.clone()
        };
        assert_eq!(bad.check(), Err(Error::InvalidField("name")));
        let bad = CreateRoom {
            build_id: "".into(),
            ..create.clone()
        };
        assert_eq!(bad.check(), Err(Error::InvalidField("build_id")));
        // A creator's region is one of the known codes or left out.
        for region in relay::REGIONS {
            let ok = CreateRoom {
                region: Some(region.into()),
                ..create.clone()
            };
            assert!(ok.check().is_ok(), "{region}");
        }
        for region in ["", "other", "USE1", "test", "us-east"] {
            let bad = CreateRoom {
                region: Some(region.into()),
                ..create.clone()
            };
            assert_eq!(bad.check(), Err(Error::InvalidField("region")), "{region}");
        }

        let request = TicketRequest {
            endpoint_id: "c".repeat(64),
            build_id: "build".into(),
            skill_badge: false,
            developer_badge: false,
            game: DEFAULT_GAME.into(),
            card: false,
        };
        assert!(request.check().is_ok());
        let bad = TicketRequest {
            endpoint_id: "c".repeat(63),
            ..request.clone()
        };
        assert!(bad.check().is_err());
        let bad = TicketRequest {
            build_id: "b\u{e9}".into(),
            ..request
        };
        assert!(bad.check().is_err());

        assert!(summary().check().is_ok());
        let full = RoomSummary {
            members: 8,
            ..summary()
        };
        assert!(full.check().is_ok());
        let over = RoomSummary {
            members: 9,
            ..summary()
        };
        assert_eq!(over.check(), Err(Error::InvalidField("members")));
        for region in ["", "USE1", "us-east", "use1use1x", "us e"] {
            let bad = RoomSummary {
                region: region.into(),
                ..summary()
            };
            assert_eq!(bad.check(), Err(Error::InvalidField("region")), "{region}");
            let bad = RoomSummary {
                area: Some(region.into()),
                ..summary()
            };
            assert_eq!(bad.check(), Err(Error::InvalidField("area")), "{region}");
        }
        // An area this build does not know yet is still a listed room.
        for area in ["naw", "oce", "xyz9"] {
            let ok = RoomSummary {
                area: Some(area.into()),
                ..summary()
            };
            assert!(ok.check().is_ok(), "{area}");
        }
        let bad = RoomSummary {
            room_id: "0".repeat(31),
            ..summary()
        };
        assert!(bad.check().is_err());
        let bad = RoomSummary {
            capacity: 1,
            members: 0,
            ..summary()
        };
        assert!(bad.check().is_err());
    }

    #[test]
    fn the_old_summary_shape_still_parses_and_serializes_unchanged() {
        let old = r#"{"room_id":"0123456789abcdef0123456789abcdef","name":"Friendly matches","build_id":"build","members":3,"capacity":8,"tables_playing":1,"region":"use1","created_at":900}"#;
        let parsed: RoomSummary = serde_json::from_str(old).unwrap();
        assert_eq!(parsed, summary());
        parsed.check().unwrap();
        assert_eq!(serde_json::to_string(&parsed).unwrap(), old);
        let old_list = format!(r#"{{"rooms":[{old}]}}"#);
        let list: RoomList = serde_json::from_str(&old_list).unwrap();
        assert_eq!((list.rooms.len(), list.listed_at), (1, None));
        assert_eq!(serde_json::to_string(&list).unwrap(), old_list);
    }

    #[test]
    fn the_detailed_shape_round_trips() {
        let room = detailed();
        room.check().unwrap();
        assert!(room.details_valid());
        let text = serde_json::to_string(&room).unwrap();
        assert!(text.contains(r#""fighters":[3,255,0]"#), "{text}");
        assert!(text.contains(r#""locked":false"#), "{text}");
        assert_eq!(serde_json::from_str::<RoomSummary>(&text).unwrap(), room);
        let list = RoomList {
            rooms: vec![room],
            listed_at: Some(1234),
        };
        let text = serde_json::to_string(&list).unwrap();
        assert!(text.ends_with(r#""listed_at":1234}"#), "{text}");
        assert_eq!(serde_json::from_str::<RoomList>(&text).unwrap(), list);
        // An answer read by clients ignores a field it does not know.
        let extra = text.replacen('{', r#"{"total":1,"#, 1);
        assert_eq!(serde_json::from_str::<RoomList>(&extra).unwrap(), list);
    }

    #[test]
    fn each_invalid_detail_fails_the_summary() {
        let bad = [
            (
                "host_name",
                RoomSummary {
                    host_name: Some("".into()),
                    ..detailed()
                },
            ),
            (
                "host_name",
                RoomSummary {
                    host_name: Some(" Player 1".into()),
                    ..detailed()
                },
            ),
            (
                "host_name",
                RoomSummary {
                    host_name: Some(
                        "Ka
te"
                        .into(),
                    ),
                    ..detailed()
                },
            ),
            (
                "host_name",
                RoomSummary {
                    host_name: Some("k".repeat(33)),
                    ..detailed()
                },
            ),
            (
                "fighters",
                RoomSummary {
                    fighters: Some(vec![64]),
                    ..detailed()
                },
            ),
            (
                "fighters",
                RoomSummary {
                    fighters: Some(vec![254]),
                    ..detailed()
                },
            ),
            (
                "fighters",
                RoomSummary {
                    fighters: Some(vec![1; 4]),
                    ..detailed()
                },
            ),
            (
                "set_format",
                RoomSummary {
                    set_format: Some(11),
                    ..detailed()
                },
            ),
            (
                "set_format",
                RoomSummary {
                    set_format: Some(255),
                    ..detailed()
                },
            ),
            (
                "rotation",
                RoomSummary {
                    rotation: Some(3),
                    ..detailed()
                },
            ),
            (
                "room_type",
                RoomSummary {
                    room_type: Some(MAX_ROOM_TYPE + 1),
                    ..detailed()
                },
            ),
        ];
        for (field, room) in bad {
            assert_eq!(room.check(), Err(Error::InvalidField(field)), "{room:?}");
            assert!(!room.details_valid(), "{room:?}");
        }
        for format in 0..=MAX_GAMES_TO_WIN {
            let room = RoomSummary {
                set_format: Some(format),
                ..detailed()
            };
            assert!(room.check().is_ok(), "{format}");
        }
        let edge = RoomSummary {
            host_name: Some("k".repeat(32)),
            fighters: Some(vec![63, 0, 255]),
            rotation: Some(2),
            room_type: Some(MAX_ROOM_TYPE),
            ..detailed()
        };
        assert!(edge.check().is_ok());
        let empty = RoomSummary {
            fighters: Some(Vec::new()),
            ..detailed()
        };
        assert!(empty.check().is_ok());
    }

    #[test]
    fn wired_only_is_sent_only_when_true_and_absent_means_false() {
        let open = summary();
        assert!(!serde_json::to_string(&open).unwrap().contains("wired_only"));
        let wired = RoomSummary {
            wired_only: true,
            ..detailed()
        };
        assert!(wired.check().is_ok());
        let text = serde_json::to_string(&wired).unwrap();
        assert!(text.contains("\"wired_only\":true"));
        let back: RoomSummary = serde_json::from_str(&text).unwrap();
        assert_eq!(back, wired);
        let without: RoomSummary =
            serde_json::from_str(&serde_json::to_string(&open).unwrap()).unwrap();
        assert!(!without.wired_only);
    }

    #[test]
    fn an_admission_names_one_room() {
        let bridge = key(9);
        let signed = ticket(key(1).ember_id()).sign(&bridge, "k1").unwrap();
        let admission = RoomAdmission {
            room: summary(),
            invitation: "sf4e3:abc".into(),
            ticket: signed,
        };
        assert!(admission.check().is_ok());
        let mut other = admission.clone();
        other.room.room_id = "f".repeat(32);
        assert_eq!(other.check(), Err(Error::Mismatch("room_id")));
        let mut empty = admission;
        empty.invitation.clear();
        assert!(empty.check().is_err());
    }

    /// The serialization of a request and a ticket as they were before the
    /// card token: the literals below are what the base commit wrote.
    #[test]
    fn a_request_and_a_ticket_without_a_card_are_what_they_were() {
        let endpoint = "c".repeat(64);
        let request = TicketRequest {
            endpoint_id: endpoint.clone(),
            build_id: "build".into(),
            skill_badge: false,
            developer_badge: false,
            game: DEFAULT_GAME.into(),
            card: false,
        };
        assert_eq!(
            serde_json::to_string(&request).unwrap(),
            format!(r#"{{"endpoint_id":"{endpoint}","build_id":"build"}}"#)
        );
        let asked = TicketRequest {
            skill_badge: true,
            developer_badge: true,
            ..request.clone()
        };
        let asked_text = format!(
            r#"{{"endpoint_id":"{endpoint}","build_id":"build","skill_badge":true,"developer_badge":true}}"#
        );
        assert_eq!(serde_json::to_string(&asked).unwrap(), asked_text);
        // The card is the last member, and only when asked for.
        let with_card = TicketRequest {
            card: true,
            ..asked
        };
        assert_eq!(
            serde_json::to_string(&with_card).unwrap(),
            asked_text.replace("}", r#","card":true}"#)
        );
        let read: TicketRequest = json::parse_as(asked_text.as_bytes(), 1024).unwrap();
        assert!(!read.card);

        let id = key(1).ember_id().clone();
        let ticket_text = format!(
            r#"{{"version":1,"bridge_id":"{BRIDGE}","room_id":"{ROOM}","ember_id":"{id}","endpoint_id":"{}","issued_at":1000,"expires_at":1060}}"#,
            "a".repeat(64)
        );
        assert_eq!(serde_json::to_string(&ticket(&id)).unwrap(), ticket_text);
        let read: RoomTicket = json::parse_as(ticket_text.as_bytes(), 1024).unwrap();
        assert_eq!(read, ticket(&id));
        // The card follows the badge, and a ticket that carries one reads back.
        let carded = RoomTicket {
            badge: Some(crate::skill::SkillBadge::class(4, true)),
            card: Some("c1.abc_-123".into()),
            ..ticket(&id)
        };
        let carded_text = ticket_text.replace(
            "}",
            r#","badge":{"band":4,"settled":true},"card":"c1.abc_-123"}"#,
        );
        assert_eq!(serde_json::to_string(&carded).unwrap(), carded_text);
        assert_eq!(
            json::parse_as::<RoomTicket>(carded_text.as_bytes(), 1024).unwrap(),
            carded
        );
        assert!(carded.check().is_ok());
    }

    #[test]
    fn unknown_json_fields_are_rejected() {
        let good = br#"{"name":"Room","capacity":8,"build_id":"build"}"#;
        let parsed: CreateRoom = json::parse_as(good, 1024).unwrap();
        assert_eq!((parsed.capacity, parsed.region.as_deref()), (8, None));
        // A request without a region is sent as it always was.
        assert_eq!(serde_json::to_vec(&parsed).unwrap(), good);
        let regional = br#"{"name":"Room","capacity":8,"build_id":"build","region":"euc1"}"#;
        let parsed: CreateRoom = json::parse_as(regional, 1024).unwrap();
        assert_eq!(parsed.region.as_deref(), Some("euc1"));
        assert_eq!(serde_json::to_vec(&parsed).unwrap(), regional);
        let extra = br#"{"name":"Room","capacity":8,"build_id":"build","owner":"x"}"#;
        assert!(json::parse_as::<CreateRoom>(extra, 1024).is_err());
        let extra = format!(
            r#"{{"endpoint_id":"{}","build_id":"build","moderator":true}}"#,
            "a".repeat(64)
        );
        assert!(json::parse_as::<TicketRequest>(extra.as_bytes(), 1024).is_err());
        // A listing is an answer: an unknown field is ignored, not refused.
        let extra = br#"{"rooms":[],"total":0}"#;
        assert!(
            json::parse_as::<RoomList>(extra, 1024)
                .unwrap()
                .rooms
                .is_empty()
        );
        // A ticket no longer carries a moderator flag.
        let id = key(1).ember_id().clone();
        let mut value = json::to_value(&ticket(&id)).unwrap();
        let text = String::from_utf8(value.canonical()).unwrap();
        let widened = text.replacen('{', r#"{"moderator":true,"#, 1);
        assert!(json::parse_as::<RoomTicket>(widened.as_bytes(), 4096).is_err());
        value = json::parse(text.as_bytes(), 4096).unwrap();
        assert_eq!(json::from_value::<RoomTicket>(&value).unwrap(), ticket(&id));
    }

    /// An SFV Ember build ID: its sidecar names the game, the Steam build,
    /// the version and a hash.
    const SFV_BUILD: &str = "sfv-ember/13173604/0.2/8dafe602f7615d90";

    #[test]
    fn the_games_are_sf4_by_default_and_sfv() {
        assert_eq!(GAMES, ["usf4", "sfv"]);
        assert_eq!(roster("usf4"), 44);
        assert_eq!(roster("sfv"), 45);
        assert!(GAMES.iter().all(|game| roster(game) <= crate::levels::MAX_FIGHTERS));
        assert_eq!(DEFAULT_GAME, "usf4");
        for game in GAMES {
            assert!(is_game(game), "{game}");
        }
        for other in ["", "USF4", "sf4", "sfv ", "sf6"] {
            assert!(!is_game(other), "{other}");
        }
        assert_eq!(default_game(), DEFAULT_GAME);
    }

    #[test]
    fn an_sf4_room_says_nothing_of_its_game_on_the_wire() {
        let create: CreateRoom =
            json::parse_as(br#"{"name":"Room","capacity":8,"build_id":"build"}"#, 1024).unwrap();
        assert_eq!(create.game, DEFAULT_GAME);
        // An explicit default is read and not written back.
        let explicit: CreateRoom = json::parse_as(
            br#"{"name":"Room","capacity":8,"build_id":"build","game":"usf4"}"#,
            1024,
        )
        .unwrap();
        assert_eq!(explicit, create);
        assert_eq!(
            serde_json::to_vec(&explicit).unwrap(),
            br#"{"name":"Room","capacity":8,"build_id":"build"}"#
        );
        let request = format!(
            r#"{{"endpoint_id":"{}","build_id":"build"}}"#,
            "a".repeat(64)
        );
        let parsed: TicketRequest = json::parse_as(request.as_bytes(), 1024).unwrap();
        assert_eq!(parsed.game, DEFAULT_GAME);
        assert_eq!(serde_json::to_string(&parsed).unwrap(), request);
        let text = serde_json::to_string(&summary()).unwrap();
        assert!(!text.contains("game"), "{text}");
        assert!(!serde_json::to_string(&detailed()).unwrap().contains("game"));
    }

    #[test]
    fn an_sfv_room_names_its_game_and_round_trips() {
        let create = CreateRoom {
            name: "Room".into(),
            capacity: 8,
            build_id: SFV_BUILD.into(),
            region: None,
            area: None,
            own_delay: false,
            game: SFV_GAME.into(),
        };
        create.check().unwrap();
        let text = serde_json::to_string(&create).unwrap();
        assert_eq!(
            text,
            r#"{"name":"Room","capacity":8,"build_id":"sfv-ember/13173604/0.2/8dafe602f7615d90","game":"sfv"}"#
        );
        assert_eq!(
            json::parse_as::<CreateRoom>(text.as_bytes(), 1024).unwrap(),
            create
        );
        let request = TicketRequest {
            endpoint_id: "c".repeat(64),
            build_id: SFV_BUILD.into(),
            skill_badge: false,
            developer_badge: false,
            game: SFV_GAME.into(),
            card: false,
        };
        request.check().unwrap();
        let text = serde_json::to_string(&request).unwrap();
        assert!(text.ends_with(r#","game":"sfv"}"#), "{text}");
        assert_eq!(
            json::parse_as::<TicketRequest>(text.as_bytes(), 1024).unwrap(),
            request
        );
        let room = RoomSummary {
            build_id: SFV_BUILD.into(),
            game: SFV_GAME.into(),
            ..detailed()
        };
        room.check().unwrap();
        let text = serde_json::to_string(&room).unwrap();
        assert!(text.ends_with(r#","game":"sfv"}"#), "{text}");
        assert_eq!(serde_json::from_str::<RoomSummary>(&text).unwrap(), room);
    }

    #[test]
    fn an_unknown_game_is_refused() {
        for game in ["", "sf6", "USF4", "sfv/1"] {
            let create = CreateRoom {
                name: "Room".into(),
                capacity: 8,
                build_id: "build".into(),
                region: None,
                area: None,
                own_delay: false,
                game: game.into(),
            };
            assert_eq!(create.check(), Err(Error::InvalidField("game")), "{game}");
            let request = TicketRequest {
                endpoint_id: "c".repeat(64),
                build_id: "build".into(),
                skill_badge: false,
                developer_badge: false,
                game: game.into(),
                card: false,
            };
            assert_eq!(request.check(), Err(Error::InvalidField("game")), "{game}");
            let room = RoomSummary {
                game: game.into(),
                ..summary()
            };
            assert_eq!(room.check(), Err(Error::InvalidField("game")), "{game}");
        }
        // Only a string is a game.
        for bad in [r#""game":1"#, r#""game":null"#, r#""game":["sfv"]"#] {
            let text = format!(r#"{{"name":"Room","capacity":8,"build_id":"build",{bad}}}"#);
            assert!(
                json::parse_as::<CreateRoom>(text.as_bytes(), 1024).is_err(),
                "{bad}"
            );
        }
    }
}
