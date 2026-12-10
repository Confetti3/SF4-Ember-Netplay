#pragma once
// The room model's value types and their JSON form (RoomModel.hxx has all of
// the room model).

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <set>
#include <utility>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "../common/SeatPayload.hxx"
#include "../common/QuickChat.hxx"

#include "../common/InputDelay.hxx"
#include "../common/NetworkLink.hxx"
#include "../common/NetworkNat.hxx"
#include "../common/RoomLimits.hxx"
#include "../common/MatchResult.hxx"
#include "../common/RoomRules.hxx"
#include "../common/SteamId.hxx"
#include "../common/Country.hxx"
#include "../common/Area.hxx"
#include "Admission.hxx"
#include "TournamentBinding.hxx"

// The room model is deliberately independent from the game and transport
// headers.  It is the value boundary between the session owner and the UI.
// RoomAuthority is game-thread owned; callers exchange copies of Snapshot and
// Action and never retain references into the authority.
namespace sf4e { namespace room {

using MemberId = std::uint64_t;
using ActionId = std::uint64_t;

// 2: tables end first-to-N sets and rotate their queue.
// 3: a room can be bound to a tournament match; its table 0 then seats only
// the bound fighters and waits for the bridge's permit before each game.
// 4: a room has eight tables (TableCount).
constexpr std::uint32_t ProtocolVersion = 4;
constexpr std::size_t MaximumMembers = MaxMembers;
constexpr std::size_t MaximumRoomNameBytes = 64;
constexpr std::size_t MaximumChatMessages = 100;
constexpr std::size_t MaximumChatBytes = 256;
// A server-owned room bans at most this many accounts in its lifetime. Bans are
// never evicted: the kick that would exceed the cap closes the room. The helper,
// the supervisor and the bridge use the same number.
constexpr std::size_t MaximumKickedAccounts = 512;
// A member who waits alone to play, as a public room's listing names them for Quick join
// (docs/design/QUICK_JOIN.md): their class band (0 for none) and the area they showed when
// they joined (None when they hid it). The room host writes it and the client reads it.
struct WaitingPlayer {
	std::uint8_t band = 0;
	Area area = Area::None;
	bool operator==(const WaitingPlayer& other) const { return band == other.band && area == other.area; }
};
// The most waiting players a listing names (MAX_WAITING in server/ember/protocol/src/rooms/mod.rs).
constexpr std::size_t MaximumWaiting = 8;
// How long two ready fighters wait for a locked-in spectator who is still
// leaving the previous game. The catalogs quote it as {0} seconds in
// room.waiting_spectators, room.lock_spectating.detail and
// room.unlock_spectating.detail; the UI passes SpectatorStartHoldMs / 1000.
// A held table's snapshot carries what is left of it (Table::holdRemainingMs).
constexpr std::uint64_t SpectatorStartHoldMs = 10000;
// A waiting fighter's inactivity limit. room.ready_timeout.you and
// room.ready_timeout.other quote its remaining seconds; the last 30 s are shown.
constexpr std::uint64_t ReadyTimeoutMs = 90000;
// How long a finished game's receipt waits for its members to acknowledge it
// (Snapshot::terminalPending, Snapshot::localTerminalPending). One whose
// teardown stalls, or whose helper restarted under a new incarnation, would
// otherwise hold the table and its own place in the room until it left.
constexpr std::uint64_t TerminalReceiptTimeoutMs = 15000;
// How long "is typing" stands after a member last said so.
constexpr std::uint64_t TypingMs = 5000;
// The most stages a member's missingStages names; a longer list keeps its
// lowest ids (MissingStagesFrom).
constexpr std::size_t MaximumMissingStages = 64;
// The most stages a room's bannedStages names; a longer list keeps its lowest
// ids (BannedStagesFrom).
constexpr std::size_t MaximumBannedStages = 64;

enum class MemberStatus : std::uint8_t {
	Idle = 0,
	Queued,
	Seated,
	Ready,
	Playing,
	Watching,
	WatchingNext,
};

enum class TablePhase : std::uint8_t {
	Idle = 0,
	Waiting,
	Ready,
	Playing,
	Paused,
	Closed,
};

enum class ActionKind : std::uint8_t {
	Join = 0,
	Leave,
	Queue,
	Unqueue,
	Watch,
	Unwatch,
	Ready,
	Unready,
	SetRules,
	SetCapacity,
	Lock,
	Kick,
	Close,
	Chat,
	Rename,
	TransferHost,
	RecordResult,
	MatchFinished,
	CancelResult,
	AbortMatch,
	AcknowledgeTerminal,
	// A spectator's lock-in, on (Action::locked) or off. Appended so older
	// authorities reject it as an unknown kind.
	LockSpectating,
	// A bound table's fighter has the bridge's permit for the reserved game
	// (Action::matchGeneration), named by Action::text.
	PermitReady,
	// A member's own word that they are in the game's Training mode, on
	// (Action::inTraining) or off. It changes what the others are shown and
	// nothing else. Appended so older authorities reject it as an unknown
	// kind.
	SetTraining,
	// A member started (Action::typing) or stopped typing in chat. Shown to
	// the others for TypingMs and nothing else.
	Typing,
	// The host names a table (Action::text; empty clears the name). It
	// changes nothing else at the table, so it is taken during a game too.
	// Appended so older authorities reject it as an unknown kind.
	NameTable,
	// An Arcade room's fighter after a set: play the same opponent again, or
	// part and play whoever waits longest.
	Rematch,
	NewOpponent,
	// The host of a new public room makes it an Arcade room
	// (Action::roomType) with the rules of all its tables, while alone in it.
	SetRoomType,
	// The host of a Classic room changes how many tables it has
	// (Action::tableCount, 1 to TableCount); a table taken away must be
	// empty. Appended so older authorities reject it as an unknown kind.
	SetTableCount,
	// The host turns the room's Wired players only rule on (Action::wiredOnly)
	// or off. Appended so older authorities reject it as an unknown kind.
	SetWiredOnly,
	// A fighter's answer to the post-match prompt over the WIN
	// (Action::postMatch, for the game Action::matchGeneration and
	// Action::game), told to the room as it is made so the opponent's prompt
	// shows it at once. It binds nobody: the Ready, the leaving and the seat
	// are the room's own. Only the same build shares a room (the guest's
	// sidecarHash must equal the host's), so every peer knows the kind.
	PostMatchAnswer,
	// The host of a private room hides it from the friends of its members
	// (Action::friendsHidden) or shows it to them again. Appended so older
	// authorities reject it as an unknown kind.
	SetFriendsHidden,
	// The host sets the room's Max ping (Action::maxPingMs, 0 for off).
	// Appended so older authorities reject it as an unknown kind.
	SetMaxPing,
	// The host turns the room's Tiny fighters allowed rule on (Action::tinyFighters)
	// or off. A look-only rule that gates no seat. Appended after 1.7.0's kinds, so none of SF4's moves.
	SetTinyFighters,
	// The host of a private room turns the room's Skip winner scenes rule on
	// (the default) or off (Action::skipScenes). Appended after 1.7.0's kinds, so none of SF4's moves.
	SetSkipScenes,
	// The host of a private room replaces the room's Banned stages rule
	// (Action::bannedStages; empty bans none). Appended after 1.7.0's kinds, so none of SF4's moves.
	SetBannedStages,
	// The host of a private Classic room sets who plays its games (Action::teams,
	// Snapshot::teams): Singles or Pairs. Appended so older authorities reject it.
	SetTeams,
};
// The last kind, the wire's upper bound: a kind appended after it moves this too.
constexpr ActionKind LastActionKind = ActionKind::SetTeams;

// A presence word: a member's own state, said by the runtime and compared with
// what the room's snapshot shows of the member, so a word that was lost or
// refused is said again. It binds nobody, and the client shows no error for
// its refusal. The next one is one line here.
constexpr bool IsPresence(ActionKind kind) {
	return kind == ActionKind::SetTraining || kind == ActionKind::Typing || kind == ActionKind::PostMatchAnswer;
}

// What a member says to the room: a chat line, a quick line among them, and
// that they are typing one. A server-owned room takes neither from an account
// the bridge has silenced (RejectReason::Silenced).
constexpr bool IsSpeech(ActionKind kind) { return kind == ActionKind::Chat || kind == ActionKind::Typing; }

// What a fighter has answered the post-match prompt of one game.
enum class PostMatchWord : std::uint8_t { None = 0, Rematch, FighterSelect, Back };
constexpr PostMatchWord LastPostMatchWord = PostMatchWord::Back;

// A fighter's answer as the shell wants it said (PostMatchAnswer): the word
// for the game it answers, named by the table, the match's generation and its
// place in the battle. Not active without a generation. The runtime keeps the
// latest and says it until the room shows it (PostMatchShown).
struct PostMatchSaid {
	PostMatchWord word = PostMatchWord::None;
	std::uint8_t table = 0;
	std::uint64_t generation = 0;
	std::uint32_t game = 0;
	bool Active() const { return generation != 0; }
	bool operator==(const PostMatchSaid& o) const { return word == o.word && table == o.table && generation == o.generation && game == o.game; }
	bool operator!=(const PostMatchSaid& o) const { return !(*this == o); }
};

enum class RejectReason : std::uint8_t {
	None = 0,
	Closed,
	RoomFull,
	AdmissionLocked,
	NameTaken,
	UnknownMember,
	UnknownTable,
	NotHost,
	NotSeated,
	AlreadySeated,
	AlreadyQueued,
	NotQueued,
	NotWatching,
	InvalidSeat,
	InvalidRules,
	InvalidCapacity,
	NotReady,
	StaleRoom,
	StaleTable,
	WrongPhase,
	WrongGeneration,
	Unauthorized,
	DuplicateResult,
	InvalidChat,
	MemberKicked,
	TerminalLedgerFull,
	// A member on Wi-Fi asked for a seat in a room for wired players
	// (Snapshot::wiredOnly).
	WiredOnly,
	// A member's measured ping to someone the seat could pair them with is
	// over the room's Max ping (Snapshot::maxPingMs, PingOverLimit).
	PingOverLimit,
	// A moderator's case keeps the member's account from speaking in public
	// rooms (IsSpeech). The bridge says which accounts; the room host's
	// server refuses them (SessionServer::SetSilencedAccounts).
	Silenced,
	// A Ready that would field one fighter twice on a side of a table of pairs
	// (GameCatalog::validPair against the partner's Ready pick).
	PairNotAllowed,
	// A table of pairs has no spectators in this version (docs/design/PAIR_TABLES.md).
	NotWatchable,
};
// The last reason, the wire's upper bound: a reason appended after it moves this too.
constexpr RejectReason LastRejectReason = RejectReason::NotWatchable;

// What a member brings to the room when it joins.
struct MemberProfile {
	int mainFighter = -1;
	NetworkLink link = NetworkLink::Unknown;
	NatClass nat = NatClass::Unknown;
	// Server-owned rooms only, from the room's ticket (Admission.hxx): the
	// Ember ID a kick and a duplicate join are keyed on, which is never part of
	// a snapshot, and the player's class and card token, which are.
	Admission admission;
	// The player's Steam profile, only when they chose to show it to the room;
	// none otherwise.
	SteamId steamId;
	// The country the player shows, or none when it is Hidden or unknown.
	CountryCode country;
	// The area the player shows (ShownArea), or None when it is Hidden or unknown.
	Area area = Area::None;
	// The joiner asks to watch a bound tournament match: a room that does not
	// name its endpoint as a watcher refuses it. A courtesy of a cooperating
	// game, never part of a snapshot.
	bool observer = false;
	// The stages the joiner's copy cannot load (GameState::MissingStages).
	// Empty is every stage: what SF4 and every full install send. The
	// session owner reads it from the join request through MissingStagesFrom,
	// its one check of the list, and RoomAuthority::Join keeps it as given.
	std::vector<std::int64_t> missingStages;
};

// A list of stage ids as a member's missingStages keeps it: valid stages of
// the game's catalog (GameCatalog::validStage), ascending, without repeats,
// at most MaximumMissingStages; anything else is dropped. A list that makes
// no sense reads as "none missing", which fails closed at the game's own
// launch check. A game whose copies cannot lack stages
// (GameCatalog::stagesCanBeMissing off, as SF4) reads every list as none, so
// its rooms never hold one. Read where a list arrives: the join request and
// a member's JSON (snapshots and checkpoints). Defined with the room types'
// JSON (RoomModelJson.cxx).
std::vector<std::int64_t> MissingStagesFrom(std::vector<std::int64_t> stages);
// The same from a JSON value: a non-array is none, and an entry that is not
// an integer is dropped.
std::vector<std::int64_t> MissingStagesFrom(const nlohmann::json& value);
// A list of stage ids as a room's bannedStages keeps it: valid stages of the
// game's catalog, ascending, without repeats, at most MaximumBannedStages;
// anything else is dropped, so a list that makes no sense bans nothing. Read
// where a list arrives: SetBannedStages and a snapshot's or checkpoint's JSON.
// Unlike MissingStagesFrom it does not depend on stagesCanBeMissing: a game
// that does not offer the rule (Capabilities::bannedStages) never reads it.
std::vector<std::int64_t> BannedStagesFrom(std::vector<std::int64_t> stages);
std::vector<std::int64_t> BannedStagesFrom(const nlohmann::json& value);

// The stage a table's game starts on, as the session owner holds it from
// P1's PreBattleSetStage. Unsent: P1 sent none for this game. Such a game
// starts as one always has, every watcher with it, and each copy's entry
// judges the stage (an SF4 copy refuses it, SessionProtocol's
// FindMatchProblem). A sent stage is judged by RoomAuthority::BeginMatch.
struct MatchStage {
	static MatchStage Unsent() { return MatchStage(false, 0); }
	static MatchStage Sent(std::int64_t id) { return MatchStage(true, id); }
	bool sent;
	std::int64_t id;
private:
	MatchStage(bool sentStage, std::int64_t stageId) : sent(sentStage), id(stageId) {}
};

struct ConnectionRef {
	std::string host;
	std::string user;
	bool operator==(const ConnectionRef& rhs) const {
		return host == rhs.host && user == rhs.user;
	}
	bool operator<(const ConnectionRef& rhs) const {
		return host < rhs.host || (host == rhs.host && user < rhs.user);
	}
};

// A member's pick as the pre-battle message shares it (Member::fighter and the
// fields after it). In this order, so {fighter} or {fighter, edition} reads.
struct Chara {
	int fighter = -1, edition = -1, costume = -1, color = -1, ultra = -1;
	// The game's bytes beside the pick, as the seat's check passed them (GameCatalog::seatPayloadBytes; none in SF4 and
	// SFV).
	selection::SeatPayload payload;
};

// The longest idle time a snapshot reports (a week); longer reads the same.
constexpr std::uint32_t MaximumIdleSeconds = 7u * 24 * 60 * 60;

struct Member {
	MemberId id = 0;
	std::string name;
	ConnectionRef connection;
	bool host = false;
	MemberStatus status = MemberStatus::Idle;
	std::int8_t table = -1;
	std::int8_t seat = -1;
	std::uint64_t joinOrder = 0;
	// Authenticated endpoint incarnation captured in native match receipts.
	// Older snapshots omit it and restore the protocol default of one.
	std::uint64_t incarnation = 1;
    // Last validated fighter shared through the existing pre-battle message,
    // with its edition, costume, colour and Ultra (each -1 until shared; a
    // snapshot from an older room host has the fighter and edition alone).
    int fighter = -1;
    int edition = -1;
    int costume = -1, color = -1, ultra = -1;
    // The game's bytes beside that pick (Chara::payload: SFxT's colours and gems), so every member's board can show
    // what the seat carries. None until shared, and always none in SF4 and SFV.
    selection::SeatPayload seatPayload;
    // Profile identity, independent from the fighter chosen for this table.
    int mainFighter = -1;
    NetworkLink link = NetworkLink::Unknown;
    // How this member's network treats a direct connection, as its own helper
    // reported it when it joined. Unknown while that check was still running.
    NatClass nat = NatClass::Unknown;
    // The Steam profile this member showed the room when it joined, or none.
    SteamId steamId;
    // The country this member showed when it joined, or none.
    CountryCode country;
    // The area this member showed when it joined, or None. A public room lists it
    // for a member who waits alone to play (roomhost::DetailsOf).
    Area area = Area::None;
    // The class a public room's ticket vouched for (MemberProfile::admission), or none.
    SkillBadge badge;
    // The stages this member's copy cannot load, from its profile when it
    // joined (MemberProfile::missingStages). Written only when not empty, so
    // a room of copies that miss nothing, SF4's every room, keeps its form.
    std::vector<std::int64_t> missingStages;
    // The card token in that ticket (FIGHTER_LEVELS.md), which members ask the
    // bridge for this player's card with; none in a private room and for a
    // member whose ticket had none.
    CardToken card;
    // The selected delay belongs to this fighter until Ready captures it.
    // Values are deliberately bounded by Action deserialization
    // (0..InputDelayWireCeiling); the authority records at most MaximumInputDelay.
    std::uint8_t selectedDelay = 2;
    std::uint8_t frozenDelay = 2;
    bool delayLocked = false;
    // A spectator who locked in: the next start at its table waits a bounded
    // time for it to finish retiring the previous game. Cleared when it stops
    // watching that table.
    bool spectatorLocked = false;
    // The member said they are in the game's Training mode (SetTraining). It
    // ends by their word, or when a game of theirs starts. Optional on the
    // wire and written only when set, so a state without it reads as before.
    bool training = false;
    // The member's answer to the post-match prompt of one game of one match
    // (PostMatchAnswer): shown while that game's prompt is open, and read as
    // none for any other game. Optional on the wire and written only when set.
    // Presence, like typing: it moves no room revision (ApplyPostMatchAnswer).
    PostMatchWord postMatch = PostMatchWord::None;
    std::uint64_t postMatchGeneration = 0;
    std::uint32_t postMatchGame = 0;
    // Seconds since the member last did anything in the room (joined, sent a
    // room action, showed a fighter), as of the moment the snapshot was sent;
    // a member in a game counts as active. Stamped per recipient when sent,
    // so the room's own state and checkpoints keep zero, and zero is not
    // serialized.
    std::uint32_t idleSeconds = 0;
    // Milliseconds the member's "is typing" still stands, stamped per
    // recipient like idleSeconds; zero when they are not typing.
    std::uint32_t typingMs = 0;
    // The sets this member has won and lost in the room since joining, kept
    // by the authority as each set ends (CompleteSet). Written only when not
    // zero, so a state without them reads as before.
    std::uint16_t setsWon = 0;
    std::uint16_t setsLost = 0;
};

// Whether the room already shows `said` as `member`'s answer. None is shown by
// no answer at all (the authority keeps none with no game).
inline bool PostMatchShown(const Member& member, const PostMatchSaid& said) {
	if (said.word == PostMatchWord::None) return member.postMatch == PostMatchWord::None;
	return member.postMatch == said.word && member.postMatchGeneration == said.generation && member.postMatchGame == said.game;
}

// How this PC can tell the room its answer now: not at all while the game is off or room
// control is down (Off); while it is still applying the room's commits (CatchingUp), its own
// snapshot may not show a word the room already took, and every word said again is another
// commit for a room that is already ahead of it; once it has applied them all (Current).
enum class PostMatchLink : std::uint8_t { Off, CatchingUp, Current };

// What this PC last told the room: the word, when, and under which authority term.
struct PostMatchSay {
	PostMatchSaid said;
	std::uint64_t atMs = 0;
	std::uint64_t term = 0;
};

// Whether the runtime says `wanted` to the room now (SayPostMatch), as `member` is shown in
// the room's own snapshot (null with no room): never while the link is Off or the room already
// shows it; at once for a word not said yet, or said under another authority term (a new
// leader may have dropped the proposal that carried it); then again until the room shows it,
// each second while this PC is Current and every PostMatchCatchUpResendMs while it is
// CatchingUp. A member can stay behind for at most MaximumParkedCommits (48) commits before
// its room fails, about 8 s in the busiest room (SessionRecovery.hxx), so a lost word is said
// again at most twice in that time instead of 8, which is no amplification of the backlog.
// Not once the shell stops wanting one (not Active).
constexpr std::uint64_t PostMatchResendMs = 1000;
constexpr std::uint64_t PostMatchCatchUpResendMs = 5000;
inline bool PostMatchDue(const PostMatchSaid& wanted, const PostMatchSay& last, std::uint64_t nowMs,
	std::uint64_t term, PostMatchLink link, const Member* member) {
	if (!wanted.Active() || link == PostMatchLink::Off || !member || PostMatchShown(*member, wanted)) return false;
	if (wanted != last.said || term != last.term) return true;
	return nowMs - last.atMs >= (link == PostMatchLink::Current ? PostMatchResendMs : PostMatchCatchUpResendMs);
}

// Whether the runtime says a Typing word now (SayTyping), as `member` is shown in the room's own
// snapshot (null with no room): a start at once and each TypingResendMs, a stop only while the
// snapshot still shows them typing (a line they sent already ended it, ApplyChat).
constexpr std::uint64_t TypingResendMs = 3000;
inline bool TypingDue(bool typing, std::uint64_t lastSaidAtMs, std::uint64_t nowMs, const Member* member) {
	if (typing) return !lastSaidAtMs || nowMs - lastSaidAtMs >= TypingResendMs;
	return lastSaidAtMs && member && member->typingMs;
}

// The set a table finished last: who sat where for its deciding game, and the
// final score by seat. The score itself resets for the next set.
struct SetRecord {
	std::uint64_t generation = 0;
	MemberId p1 = 0;
	MemberId p2 = 0;
	std::uint32_t score[2] = { 0, 0 };
	std::uint8_t winnerSeat = 0;
	MemberId Winner() const { return winnerSeat == 0 ? p1 : p2; }
	MemberId Loser() const { return winnerSeat == 0 ? p2 : p1; }
};

// A table of pairs' seats 2 and 3 (Rules::teams Pairs): each side's partner,
// beside the side's lead in p1 (side 0) and p2 (side 1). Index s is side s,
// table seat 2 + s. Each holds what a lead's seat holds; read through
// TableSeats.hxx, which numbers all four. Empty at every singles table.
struct PartnerSeats {
	std::array<MemberId, 2> member = {};
	std::array<bool, 2> ready = {};
	std::array<std::uint8_t, 2> inputDelay = {{2, 2}};
	std::array<bool, 2> lowerLag = {};
	bool operator==(const PartnerSeats& o) const {
		return member == o.member && ready == o.ready && inputDelay == o.inputDelay && lowerLag == o.lowerLag;
	}
};

struct Table {
	std::uint8_t id = 0;
	Rules rules;
	// The host's name for it; empty is none, and only the number shows.
	std::string name;
	TablePhase phase = TablePhase::Idle;
	std::uint64_t revision = 0;
	std::uint64_t matchGeneration = 0;
	// The room's Teams (Snapshot::teams), which every table of it plays: a
	// table of pairs has four seats (TableSeats.hxx). Written only for Pairs.
	Teams teams = Teams::Singles;
	// The two sides' leads (P1 and P2); at a table of pairs also `partners`.
	MemberId p1 = 0;
	MemberId p2 = 0;
	PartnerSeats partners;
	std::vector<MemberId> queue;
	std::vector<MemberId> spectators;
	std::vector<MemberId> watchingNext;
	// Queued members who left the queue during the live game. They watch it only
	// because the queue listed them as spectators, so their place ends with it
	// unless they choose to watch. Always a subset of spectators.
	std::vector<MemberId> endingWatchers;
	bool ready[2] = { false, false };
	// Immutable per-fighter values captured at the Ready quorum boundary.
	std::uint8_t inputDelay[2] = { 2, 2 };
	// Each fighter's Lower input lag at Ready; off until they ready with it.
	bool lowerLag[2] = { false, false };
	std::uint32_t score[2] = { 0, 0 };
	// First-to-N tables: the last finished set, and how many sets in a row
	// streakHolder has won here. The streak ends when its holder loses a set
	// or stops fighting at this table.
	SetRecord lastSet;
	MemberId streakHolder = 0;
	// Rules::winnerKeepsFighter in an Arcade or King room: the last set's
	// winner keeps the fighter and edition they won with (kept*, -1 unknown)
	// while they stay at this table; 0 once they lose a set here or leave
	// it. Written only when set.
	MemberId keeper = 0;
	int keptFighter = -1;
	int keptEdition = -1;
	std::uint32_t streak = 0;
	bool resultPending = false;
	// An Arcade room's pair after a set that nobody waited alone for, with
	// others at the cabinets (Snapshot::type): each fighter's Rematch so
	// far. Nobody readies until both chose it; New opponent from either
	// parts the pair.
	bool deciding = false;
	bool rematch[2] = { false, false };
	// Each fighter's New opponent, asked for while nobody else was free: they
	// wait to be swapped with the next fighter whose set ends or who asks too.
	bool wantsNew[2] = { false, false };
	// An Arcade room's table with one fighter waiting alone: when they began
	// to wait. The lowest has waited longest.
	std::uint64_t waitingSince = 0;
	// Both fighters are ready and the start is waiting, for at most
	// SpectatorStartHoldMs, on a locked-in spectator still retiring the
	// previous game.
	bool spectatorHold = false;
	// While spectatorHold, the milliseconds left before the start goes ahead
	// anyway, as of the moment the snapshot was sent (at least 1). Stamped per
	// recipient like Member::idleSeconds, so the room's own state and its
	// checkpoints keep zero, and zero is not serialized; a client counts on
	// from when it received the snapshot.
	std::uint32_t holdRemainingMs = 0;
	// Stamped only in SnapshotFor, like holdRemainingMs. Zero means no clock.
	std::uint32_t readyRemainingMs = 0;
	// A bound table's ready fighters wait, for at most PermitHoldMs, for the
	// bridge's permit for this reserved generation. Each seat's permit ID is
	// filled when that fighter's helper has it; the game starts when both name
	// the same permit. Zero when no game is waiting for one.
	std::uint64_t permitGeneration = 0;
	std::array<std::string, 2> permits;
	// Each seat's permit's start window in milliseconds, as the bridge signed
	// it. The bridge issues a permit only after the room reserved its
	// generation, so the game must start within the shorter window from the
	// reservation; zero where a seat has no permit.
	std::array<std::uint64_t, 2> permitWindows = {};
};

struct ChatMessage {
	std::uint64_t sequence = 0;
	MemberId sender = 0;
	std::string text;
	// The quick line this message is (its text is the line's English words), or
	// None for typed text. Written only when set.
	QuickLine quick = QuickLine::None;
};

// What a room is created as: the choices made on Create, or the closed room's
// for its replacement (CharterOf). RoomAuthority starts the room's Snapshot
// with them. type, practice and delayPolicy are the room's for its life;
// tableCount (out of range: the type's DefaultTableCount) and wiredOnly are
// where it starts, which its host can change (SetTableCount, SetWiredOnly);
// friendsHidden is where a private room starts (SetFriendsHidden), and so are
// a private room's game rules tinyFighters, skipScenes and bannedStages
// (SetTinyFighters, SetSkipScenes, SetBannedStages), which only a game that
// offers them sets (Capabilities); maxPingMs is where any room's starts
// (SetMaxPing); teams is where a room that offers pairs starts (SetTeams,
// PairsOffered), any other room plays singles.
struct Charter {
	RoomType type = RoomType::Classic;
	bool practice = false;
	DelayPolicy delayPolicy = DelayPolicy::Shared;
	std::uint8_t tableCount = static_cast<std::uint8_t>(ClassicTableCount);
	bool wiredOnly = false;
	bool friendsHidden = false;
	bool tinyFighters = false;
	bool skipScenes = true;
	std::vector<std::int64_t> bannedStages;
	std::uint16_t maxPingMs = 0;
	Teams teams = Teams::Singles;
};

struct Snapshot {
	std::uint32_t protocolVersion = ProtocolVersion;
	std::uint64_t roomEpoch = 0;
	std::uint64_t revision = 0;
	std::string name;
	std::uint8_t capacity = static_cast<std::uint8_t>(MaximumMembers);
	bool locked = false;
	bool closed = false;
	// No player's game runs this room's authority: the room host process does. It
	// is serialized only when true, so a private room's wire form is unchanged.
	bool serverOwned = false;
	// Every game in the room is a Practice match: both fighters' health and
	// gauges fill again, nobody is knocked out, and a game lasts the longest
	// round time. Chosen by the player who created a private room and fixed
	// for its life; never a public or tournament room. Serialized only when true.
	bool practice = false;
	// Whose input delay a game is played at (DelayPolicy). Chosen when the room
	// is created and fixed for its life, public or private. Serialized only
	// when Own, so a Shared room's wire form is unchanged.
	DelayPolicy delayPolicy = DelayPolicy::Shared;
	// Wired players only: a member whose PC is on Wi-Fi does not take a seat,
	// a queue's turn or a cabinet (LinkMaySit); Unknown links always do. They
	// still join, watch and chat. Chosen when the room is created and changed
	// by its host (SetWiredOnly); a fighter seated before it came on keeps the
	// seat. Serialized only when true.
	bool wiredOnly = false;
	// Tiny fighters allowed: each player may pick the tiny size of their fighter
	// (selection::Pick::size), drawn small on screen only. A rule its host sets
	// (SetTinyFighters), in a private room only; it gates no seat, and turning it
	// off touches no pick already readied. Serialized only when true.
	bool tinyFighters = false;
	// Skip winner scenes: after a match's deciding KO each copy asks for the
	// game's winner scenes to be skipped on its own, so the rematch prompt
	// comes in seconds instead of after the whole presentation; a player's
	// button press still skips them too. On by default, in every room, public
	// ones included; the host of a private room can turn it off
	// (SetSkipScenes). A game that does not offer it (Capabilities::skipScenes)
	// never reads it. Serialized only when off, so a room's state without the
	// key reads as on.
	bool skipScenes = true;
	// Banned stages: stages P1's choice of stage may not be. P1's Ready sends a
	// banned stage as the game's Training stage and rolls Random only over the
	// others (GameState::TrainingStage). A rule its host sets (SetBannedStages),
	// in a private room only; empty (nothing banned) by default, and a public
	// room's always is. Ascending, no repeats (BannedStagesFrom). A game that
	// does not offer it (Capabilities::bannedStages) never reads it. Serialized
	// only when not empty.
	std::vector<std::int64_t> bannedStages;
	// Max ping, in milliseconds (MaxPingChoices), 0 for off: a member whose
	// measured ping to someone a seat could pair them with is over it does not
	// take that seat, a queue place or a cabinet (PingOverLimit); a ping that
	// was not measured never counts. They still join, watch and chat. Chosen
	// when the room is created and changed by its host (SetMaxPing); nobody
	// seated or queued before it came on loses their place. Serialized only when on.
	std::uint16_t maxPingMs = 0;
	// A private room its members' friends are not shown: they see "In a private
	// room" and are handed no invitation. Chosen when the room is created and
	// changed by its host (SetFriendsHidden), never in a room its server owns or
	// a match room. Serialized only when true.
	bool friendsHidden = false;
	// Privacy is Friends: what is shown of the room to friends (its offer, a join secret) is theirs to see. Hidden shows nothing.
	bool OpenToFriends() const { return !friendsHidden; }
	// The room's type (RoomType), fixed for its life. In an Arcade or King of
	// the hill room a member sits at any free cabinet and plays the player who
	// has waited longest, at whichever table is free: a table is a pair, not a
	// place. Its rules are the room's, set when it is created. What each type
	// allows is RulesOf's (RoomQueries.hxx). Serialized as "arcade", only when
	// not Classic, with the cabinet fields below.
	RoomType type = RoomType::Classic;
	// How many tables a room plays at, the first ones (TablesInPlay): chosen
	// when it is created and changed by the room's host (SetTableCount).
	// An Arcade or King of the hill room's pairs play there, and whoever finds
	// no seat at them waits in line.
	// Serialized only when not its type's DefaultTableCount, so a room at the
	// default has the wire form it had before.
	std::uint8_t tableCount = static_cast<std::uint8_t>(ClassicTableCount);
	// Who plays the room's games (Teams, SetTeams): one player a side, or two at
	// every table, which halves how many tables it may have (TableLimit).
	// Serialized only when Pairs, so every other room keeps its form.
	Teams teams = Teams::Singles;
	// Who sits at each cabinet (0: free), the sets each has won in a row in
	// King of the hill, and its top slot: the cabinet with the longest current
	// streak, -1 for none, which keeps it until someone beats that streak or
	// beats them.
	std::array<MemberId, CabinetCount> cabinets = {};
	std::array<std::uint16_t, CabinetCount> streaks = {};
	// An Arcade room's line, front first: cabinet holders at no table because
	// every table in play is a pair. Empty while any table has room.
	std::vector<MemberId> line;
	std::int8_t topSlot = -1;
	MemberId host = 0;
	MemberId localMember = 0;
	std::vector<Member> members;
	std::array<Table, TableCount> tables;
	// Derived from the durable terminal receipt ledger for this wire recipient.
	// A table remains pending until every frozen native recipient has explicitly
	// acknowledged outcome persistence and teardown; localTerminalPending gates
	// this member's Queue/Watch/Ready mutations across tables.
	std::array<bool, TableCount> terminalPending = {};
	bool localTerminalPending = false;
	// Exact unacknowledged generation for this wire recipient and table. Zero
	// means no local obligation and prevents an older table receipt from being
	// used as confirmation for a newer terminal event.
	std::array<std::uint64_t, TableCount> localTerminalGenerations = {};
	// For this wire recipient, each table's matchGeneration while it is in the
	// native roster frozen when that game began, else 0: who watches the game,
	// which a queued member's status does not say. A host that knows it always
	// sends it (localMatchGenerationsSent); without it the host did not say,
	// which is not the same as in no game.
	bool localMatchGenerationsSent = false;
	std::array<std::uint64_t, TableCount> localMatchGenerations = {};
	std::vector<ChatMessage> chat;
	// The tournament match this room plays at table 0, when it is bound to one.
	TournamentBinding tournament;
};

// A member's round trip as the sender's helper measured it (MEMBER_LATENCY.md),
// in whole milliseconds, 1 to MaximumPingFigureMs.
struct PingFigure {
	MemberId member = 0;
	std::uint16_t ms = 0;
	bool operator==(const PingFigure& o) const { return member == o.member && ms == o.ms; }
};
constexpr std::uint16_t MaximumPingFigureMs = 999;

struct Action {
	ActionKind kind = ActionKind::Queue;
	std::uint32_t protocolVersion = ProtocolVersion;
	std::uint64_t roomEpoch = 0;
	std::uint64_t revision = 0;
	std::uint64_t tableRevision = 0;
	ActionId actionId = 0;
	std::uint8_t table = 0;
	std::int8_t seat = -1;
	MemberId target = 0;
	Rules rules;
	std::uint8_t capacity = 0;
	bool locked = false;
	// SetTraining: the member is in Training. On the wire it travels as "locked", so peers
	// that predate this field still read it.
	bool inTraining = false;
	// Typing: the member is typing in chat. Travels as "locked" too.
	bool typing = false;
	// PostMatchAnswer: the fighter's answer. Written only when set.
	PostMatchWord postMatch = PostMatchWord::None;
	MatchResult result = MatchResult::Abort;
	std::uint64_t matchGeneration = 0;
	std::uint8_t inputDelay = 2;
	// Ready: the fighter has Lower input lag on. Written only when set.
	bool lowerLag = false;
	std::string text;
	// Chat: the quick line sent, whose English words must be the text. Written only when set.
	QuickLine quick = QuickLine::None;
	// PermitReady: the permit's start window in milliseconds (its start_by
	// less its issued_at, both on the bridge's clock).
	std::uint64_t startWindowMs = 0;
	// Set on the generation-scoped Unwatch a spectator's runtime sends when its
	// own stream or setup failed: leave this game only. The watch stays, the
	// lock-in does not. A player's own Stop watching never sets it.
	bool keepWatching = false;
	// RecordResult: games of this match played before the reported one in
	// the same battle (at most MaximumGameInBattle), and whether a rematch in
	// place followed it (the match stays open). Written only when set.
	std::uint32_t game = 0;
	bool continued = false;
	// SetRoomType: the type. Written only when set.
	RoomType roomType = RoomType::Classic;
	// SetTableCount: the count. Written only when set.
	std::uint8_t tableCount = 0;
	// SetWiredOnly: the rule on. Written only when set.
	bool wiredOnly = false;
	// SetTinyFighters: the rule on. Written only when set.
	bool tinyFighters = false;
	// SetSkipScenes: the rule on (the default). Written only when off.
	bool skipScenes = true;
	// SetBannedStages: the whole new set. Written only when not empty.
	std::vector<std::int64_t> bannedStages;
	// SetFriendsHidden: the setting on. Written only when set.
	bool friendsHidden = false;
	// SetMaxPing: the limit, 0 for off. Written only when set.
	std::uint16_t maxPingMs = 0;
	// SetTeams: the room's Teams. Written only when Pairs.
	Teams teams = Teams::Singles;
	// Queue: the sender's measured ping to the room's members, measured ones
	// only, at most one per member; the room weighs those the seat could pair
	// them with (PingOpponents). Written only when there is one.
	std::vector<PingFigure> pings;
};

struct Event {
	enum class Kind : std::uint8_t {
	SnapshotChanged = 0,
	MatchReady,
	MatchStarted,
	MatchEnded,
	MemberRemoved,
	RoomClosed,
	ResultDisputed,
	ChatMessage,
	// AdvanceTime took `member` out of a seat at `table` for not readying
	// within ReadyTimeoutMs. Every member gets it, for the room chat.
	ReadyTimeout,
	// BeginMatch refused the stage P1 sent at `table`: not one of the game's,
	// or one a fighter's copy cannot load (RoomQueries' StagePlayableAt).
	// P1's Ready was taken back and no game began; `member` is P1. It ends
	// P1's pending Ready, so a room client never drops it. The table's
	// members get it, for their notices.
	StageNotShared,
	// A watcher at `table` whose copy lacks the stage of the game that began
	// (`matchGeneration`) sits it out: BeginMatch left `member` out of the
	// game's roster, and it keeps its place for the next. The table's
	// members get it, for the watcher's notice.
	WatcherLacksStage,
	};
	Kind kind = Kind::SnapshotChanged;
	std::uint8_t table = 0;
	std::uint64_t matchGeneration = 0;
	MemberId member = 0;
	MatchResult result = MatchResult::Abort;
	bool terminalReplay = false;
};

struct Result {
	bool accepted = false;
	RejectReason reason = RejectReason::None;
	// A retry can be accepted from the durable terminal receipt after the
	// mutable table has already rotated to Waiting. The marker lets the session
	// layer replay native teardown without rescoring the generation.
	bool terminalReplay = false;
	Snapshot snapshot;
	std::vector<Event> events;
};

void to_json(nlohmann::json& json, const Rules& value);
void from_json(const nlohmann::json& json, Rules& value);
void to_json(nlohmann::json& json, const ConnectionRef& value);
void from_json(const nlohmann::json& json, ConnectionRef& value);
void to_json(nlohmann::json& json, const Member& value);
void from_json(const nlohmann::json& json, Member& value);
void to_json(nlohmann::json& json, const Table& value);
void from_json(const nlohmann::json& json, Table& value);
void to_json(nlohmann::json& json, const ChatMessage& value);
void from_json(const nlohmann::json& json, ChatMessage& value);
void to_json(nlohmann::json& json, const Snapshot& value);
void from_json(const nlohmann::json& json, Snapshot& value);
void to_json(nlohmann::json& json, const Action& value);
void from_json(const nlohmann::json& json, Action& value);
void to_json(nlohmann::json& json, const Event& value);
void from_json(const nlohmann::json& json, Event& value);
void to_json(nlohmann::json& json, const Result& value);
void from_json(const nlohmann::json& json, Result& value);

} }
