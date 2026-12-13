//! Moderation of public rooms (docs/design/MODERATION.md). A moderator's
//! decision about a player is a case: a warning, a mute, a timeout or a ban,
//! with the reason the player is shown. A player reads their own standing
//! (`STANDING_PATH`) when a room refuses them with `rooms::SANCTIONED` or
//! `rooms::WARNING_PENDING`, and acknowledges a warning to play on.
use serde::{Deserialize, Serialize};

use crate::wire_enum::wire_enum;

/// The `moderation` capabilities feature: the bridge moderates its public
/// rooms and answers `STANDING_PATH`.
pub const FEATURE: &str = "moderation";
pub const STANDING_PATH: &str = "/v1/moderation/standing";

/// `/v1/moderation/cases/{case}/acknowledge`: the player read the warning.
pub fn acknowledge_path(case: u64) -> String {
    format!("/v1/moderation/cases/{case}/acknowledge")
}

/// The code of conduct's current version. A player accepts it before their
/// first public room and again whenever it changes (`rooms::CONDUCT_REQUIRED`).
/// Its text is the client's `conduct.*` strings: a new version is a new
/// client, and a client that knows an older one tells its player to update.
pub const CONDUCT_VERSION: u32 = 1;
/// `POST` with `ConductAccepted`: the player accepted the code of conduct.
pub const CONDUCT_PATH: &str = "/v1/moderation/conduct";

/// The body of `POST CONDUCT_PATH`: the version the player read. A version
/// other than the bridge's `CONDUCT_VERSION` is refused, with that version in
/// `details.version`.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ConductAccepted {
    pub version: u32,
}

/// The longest sanction a moderator may give that is not permanent.
pub const MAX_DURATION_SECS: u64 = 365 * 24 * 3600;
/// The shortest.
pub const MIN_DURATION_SECS: u64 = 60;

wire_enum! {
    serde
    /// What a case does. A warning holds the player at the door of public
    /// rooms until they acknowledge it; a mute lets them play but not talk or
    /// name anything; a timeout and a ban keep them out of public rooms, a
    /// timeout always for a while.
    #[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
    pub enum Kind {
        Warning = "warning",
        Mute = "mute",
        Timeout = "timeout",
        Ban = "ban",
    }
}

wire_enum! {
    serde
    /// Why, in one word moderators pick and the desk counts.
    #[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
    pub enum ReasonCode {
        Hate = "hate",
        Harassment = "harassment",
        Name = "name",
        Spam = "spam",
        Cheating = "cheating",
        Other = "other",
    }
}

wire_enum! {
    serde
    /// What a case holds its player by on a bridge, which the desk's
    /// `/web/session` says as `cases_follow` (absent where cases are off).
    #[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
    pub enum CasesFollow {
        /// The Ember ID and the player's accounts (Steam, Discord): public
        /// rooms ask every player for one.
        Accounts = "accounts",
        /// The Ember ID, and an account only where the player has one with
        /// the bridge: public rooms ask for none, so a new Ember ID steps
        /// around a ban.
        EmberId = "ember_id",
    }
}

impl Kind {
    /// Whether a case of this kind in force keeps its player from chatting
    /// in public rooms: a mute, and a timeout or ban, which the door
    /// enforces only at their next room and which finds them still seated
    /// in this one.
    pub fn silences(self) -> bool {
        match self {
            Kind::Warning => false,
            Kind::Mute | Kind::Timeout | Kind::Ban => true,
        }
    }
}

/// One case as the player it is about sees it. Read by released games, so
/// it refuses no field a newer bridge adds.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct Case {
    pub case: u64,
    pub kind: Kind,
    pub reason: String,
    /// When it ends (Unix seconds); absent when it never does by itself.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub until: Option<u64>,
}

/// `GET STANDING_PATH`: the player's cases in force. Each is absent when
/// there is none. Read by released games, like `Case`.
#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct Standing {
    /// The ban or timeout keeping them out: a ban before a timeout, then the
    /// one that ends last.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub barred: Option<Case>,
    /// The oldest warning not yet acknowledged.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub warning: Option<Case>,
    /// The mute that ends last.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub muted: Option<Case>,
    /// The code of conduct version the player accepted last; absent when they
    /// never did.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub conduct: Option<u32>,
}

/// The longest reason a case carries: the player is shown it.
pub const MAX_REASON_BYTES: usize = 512;

impl Standing {
    /// Whether the player accepted the code of conduct as it is now.
    pub fn conduct_accepted(&self) -> bool {
        self.conduct == Some(CONDUCT_VERSION)
    }

    /// Whether a case in force keeps the player from chatting in public
    /// rooms (`Kind::silences`).
    pub fn silenced(&self) -> bool {
        [&self.barred, &self.warning, &self.muted]
            .into_iter()
            .flatten()
            .any(|case| case.kind.silences())
    }

    /// Checks what a client shows of it: every reason within
    /// `MAX_REASON_BYTES`.
    pub fn check(&self) -> crate::Result<()> {
        let cases = [&self.barred, &self.warning, &self.muted];
        if cases
            .into_iter()
            .flatten()
            .all(|case| case.reason.len() <= MAX_REASON_BYTES)
        {
            Ok(())
        } else {
            Err(crate::Error::InvalidField("reason"))
        }
    }
}

/// `POST`: a moderator opens a case (`OpenCase`), answered `Opened`.
pub const CASES_PATH: &str = "/v1/moderation/cases";
/// `GET`: the public rooms open now, as moderators see them.
pub const ROOMS_PATH: &str = "/v1/moderation/rooms";

/// `/v1/moderation/cases/{case}/lift`: a moderator ends a case early.
pub fn lift_path(case: u64) -> String {
    format!("{CASES_PATH}/{case}/lift")
}

/// `/v1/moderation/rooms/{room_id}/close`: a moderator closes a public room.
pub fn close_path(room_id: &str) -> String {
    format!("{ROOMS_PATH}/{room_id}/close")
}

/// `/v1/moderation/players/{ember_id}`: a player's file, for moderators.
pub fn player_path(ember_id: &str) -> String {
    format!("/v1/moderation/players/{ember_id}")
}

/// A moderator's case against one player.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct OpenCase {
    pub kind: Kind,
    pub ember_id: String,
    pub reason_code: ReasonCode,
    /// What the player is shown.
    pub reason: String,
    /// For moderators only.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub note: Option<String>,
    /// The room it happened in, when it did in one.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub room_id: Option<String>,
    /// How long it lasts: a mute and a timeout need one, a warning has none,
    /// and a ban without one is permanent.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub duration_secs: Option<u64>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Opened {
    pub case: u64,
}

/// Why a moderator lifts a case, or closes a room.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Because {
    pub reason: String,
}

/// A public room open now, as moderators see it.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ModeratedRoom {
    pub room_id: String,
    pub name: String,
    /// The name its host shows, when it has said.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub host_name: Option<String>,
    pub creator: String,
    pub members: u8,
    pub created_at: u64,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ModeratedRooms {
    pub rooms: Vec<ModeratedRoom>,
}

/// One case as moderators see it.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct CaseRecord {
    pub case: u64,
    pub kind: Kind,
    pub reason_code: ReasonCode,
    pub reason: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub note: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub room_id: Option<String>,
    /// The moderator's Discord user ID.
    pub issued_by: String,
    pub issued_at: u64,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub until: Option<u64>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub acknowledged_at: Option<u64>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub lifted: Option<Lifted>,
    /// Whether it holds now: not lifted, not run out, and for a warning not
    /// yet read.
    pub in_force: bool,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Lifted {
    pub by: String,
    pub at: u64,
    pub reason: String,
}

/// `GET player_path`: what moderators know of one player.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct PlayerFile {
    pub ember_id: String,
    /// The Discord account connected to the Ember ID now.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub discord: Option<String>,
    /// The Steam account the Ember ID proved last (`steam::is_steam_id`).
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub steam: Option<String>,
    pub standing: Standing,
    /// Every case on any of the player's identifiers, newest first.
    pub cases: Vec<CaseRecord>,
    /// The public room the player created that is open now, which a
    /// moderator may close: a case does not reach into a room.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub room: Option<ModeratedRoom>,
}

/// The refusal reason (`details.reason`) of `POST lift_path`, answered 409,
/// for a case lifted already: `details.by` (the moderator's Discord user ID)
/// and `details.at` say who lifted it and when. The first lift's reason
/// stands.
pub const ALREADY_LIFTED: &str = "already_lifted";

/// `GET`, for moderators: what moderators did, newest first (`ModerationLog`),
/// `LOG_PAGE` entries at a time. `?before=<entry>` reads on from an entry.
pub const LOG_PATH: &str = "/v1/moderation/log";
/// The most entries one page of the log holds.
pub const LOG_PAGE: usize = 50;

/// One thing a moderator did, from the bridge's audit log.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct LogEntry {
    /// Its place in the log, which `before` names.
    pub entry: u64,
    pub at: u64,
    /// The moderator's Discord user ID.
    pub by: String,
    /// Why, as the moderator wrote it: for a case opened, what its player is
    /// shown; for a room closed, its note.
    pub reason: String,
    pub what: Logged,
}

/// What a log entry did, and to whom.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "act", rename_all = "snake_case", deny_unknown_fields)]
pub enum Logged {
    /// A case opened on player `ember_id`, for `duration_secs` (absent for
    /// a warning and a permanent ban).
    Opened {
        case: u64,
        kind: Kind,
        ember_id: String,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        duration_secs: Option<u64>,
    },
    /// A case on player `ember_id` lifted.
    Lifted {
        case: u64,
        kind: Kind,
        ember_id: String,
    },
    /// The open reports of player `ember_id` set aside.
    SetAsideReports { ember_id: String },
    /// A public room closed. Its name and creator are absent once the bridge
    /// no longer keeps the room.
    ClosedRoom {
        room_id: String,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        name: Option<String>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        creator: Option<String>,
    },
}

/// `GET LOG_PATH`: one page of the log.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ModerationLog {
    pub entries: Vec<LogEntry>,
    /// The `before` that reads the next page; absent on the last.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub next: Option<u64>,
}
