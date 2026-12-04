#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "TournamentPlay.hxx"

// Watching one bridge-run tournament match (match watch, spec 14.6), as a pure
// state machine the runtime ticks beside TournamentPlay. It asks the bridge
// for the match's room, joins that room as an observer, keeps asking while it
// watches (that keeps the watcher live on the bridge, and picks up a replaced
// room or a revocation), and leaves when told to or when the match is over.
// It only ever watches: it never hosts, publishes, binds, prepares or reports,
// so its outputs are the four below and nothing else. Which room to join or
// leave is MatchRoomFollower's, so it acts only on the room it joined for the
// match: a room the player is in for another reason ends the watch and is
// never left, joined over or hidden by it. The runtime turns each Output into
// the real call and feeds every answer back.
namespace sf4e { namespace netplay { namespace tournament {

// How often a watcher asks the bridge.
constexpr std::uint64_t WatchIntervalMs = 10000;
// How soon a failed ask is tried again.
constexpr std::uint64_t WatchRetryMs = 5000;
// How long after a join of the match's room another may go (one that failed,
// or never came), and how long one still opening counts as the watch's.
constexpr std::uint64_t WatchJoinRetryMs = 10000;
constexpr std::uint64_t WatchJoinOwnMs = 10000;
// How soon a join the room did not admit goes again: the binding that names
// the watcher had not reached the room yet (OnJoinFailed).
constexpr std::uint64_t WatchNotAdmittedRetryMs = 2000;
// How many such quiet joins in a row before the refusal is the player's to
// see: one the room keeps refusing is not a binding on its way.
constexpr int WatchQuietRetries = 3;

// The bridge drops a watcher it has not heard from in this long (its rewatch
// LIVE_SECS), and the helper gives up on one bridge request after this long.
constexpr std::uint64_t BridgeWatcherLiveMs = 60000;
constexpr std::uint64_t HelperRequestMs = 15000;
// How long the runtime waits for an ask's answer (the ask's BridgeFlights
// give-up) before the ask counts as failed and goes again WatchRetryMs later.
// An answer lost on its way to the game would otherwise end the asking. The
// bridge last heard the ask before the lost one, at most WatchIntervalMs
// earlier; the new ask must reach it inside its live window. An answer slower
// than this (a helper renewing its session) is dropped, and the ask sent
// again does the same work.
constexpr std::uint64_t WatchAskGiveUpMs = 25000;
static_assert(WatchIntervalMs + WatchAskGiveUpMs + WatchRetryMs + HelperRequestMs < BridgeWatcherLiveMs,
	"a lost answer must not cost the watcher its place on the bridge");

// The answer to an ask: the match's room to join, or a wait with the
// bridge's reason (no_room, not_bound or full).
struct WatchReply {
	enum class Role { Waiting, Room } role = Role::Waiting;
	std::string roomId, invitation;
	std::string reason;
	std::uint64_t retryAfterMs = 0;
};

// What the watcher asks of the runtime.
struct WatchOutput {
	enum class Kind {
		Watch, Unwatch,  // helper requests: match_watch, match_unwatch
		Join, Leave,     // room commands: join as an observer, leave
	} kind = Kind::Watch;
	std::string invitation;  // Join
};

enum class WatchPhase { Idle, Asking, Waiting, Joining, Watching, Finished, Refused };

// Asking, waiting, joining or in the room: a watch under way. Idle, finished
// and refused ones hold nothing.
inline bool WatchUnderWay(WatchPhase phase) {
	return phase == WatchPhase::Asking || phase == WatchPhase::Waiting || phase == WatchPhase::Joining ||
		phase == WatchPhase::Watching;
}

// How a join of the match's room failed, as the runtime read the helper's report.
enum class WatchJoinFailure : std::uint8_t {
	NotAdmitted,  // the room's helper turned the connection away (session::JoinNotAdmitted)
	Other,        // any other failure, told to the player as for any join
};

// Why a watcher stopped being in a room it had joined, said to the player once.
enum class WatchNotice : std::uint8_t { None, Finished, Removed, RoomClosed };

// The runtime's report of how a joined room ended for the watcher.
enum class WatchRoomEnd : std::uint8_t {
	Removed,     // the room sent this game away: a rebind no longer names it
	Closed,      // the room closed
};

class WatchPlay {
public:
	void Start(std::string bridgeId, std::string matchId, std::uint64_t nowMs);
	// Stops watching: tells the bridge, then leaves the room. Safe in any phase.
	void Stop();
	// Gives the watch up for a reason outside it (the helper is gone): Refused
	// with `reason`. Nothing when it is not under way.
	void Abandon(const std::string& reason);
	std::vector<WatchOutput> Tick(std::uint64_t nowMs, const RoomView& room);

	// The answer to a Watch.
	void OnReply(const WatchReply& reply, std::uint64_t nowMs);
	// A Watch failed. `code` is the bridge's details.reason when it gave one,
	// else its code or the helper's.
	void OnFailure(const std::string& code, std::uint64_t nowMs);
	// The room this game had joined ended for it. It asks the bridge at once
	// what to do next.
	void OnRoomEnded(WatchRoomEnd end, std::uint64_t nowMs);
	// A join failed. True when it was this watch's join of the match's room and
	// the room did not admit it: the watch joins again WatchNotAdmittedRetryMs
	// from now, and the player is told nothing, up to WatchQuietRetries in a
	// row. False leaves the failure the runtime's to tell.
	bool OnJoinFailed(WatchJoinFailure failure, std::uint64_t nowMs);

	WatchPhase GetPhase() const { return phase_; }
	bool Active() const { return WatchUnderWay(phase_); }
	const std::string& BridgeId() const { return bridgeId_; }
	const std::string& MatchId() const { return matchId_; }
	// Why the watch was refused or finished: a stable code, empty otherwise.
	const std::string& Reason() const { return reason_; }
	// The bridge has no place for this watcher yet: its organizer's watcher
	// limit is reached.
	bool Full() const { return full_; }
	// The last room-ending notice and a count that moves with each one, so a
	// reader can tell a new one.
	WatchNotice Notice() const { return notice_; }
	std::uint64_t NoticeSequence() const { return noticeSequence_; }

private:
	void End(WatchPhase phase, const std::string& reason, WatchNotice notice);
	void Follow(std::uint64_t nowMs, const RoomView& room, std::vector<WatchOutput>& out);
	void Say(WatchNotice notice);

	WatchPhase phase_ = WatchPhase::Idle;
	std::string bridgeId_, matchId_, reason_;
	std::vector<WatchOutput> pending_;
	bool pollInFlight_ = false, polled_ = false, full_ = false;
	// The watcher has been in the match's room at some point.
	bool wasWatching_ = false;
	// Quiet joins again since the watcher was last in the match's room.
	int quietRetries_ = 0;
	std::uint64_t nextPollMs_ = 0;
	// The room the bridge names for the match, joining it, and leaving it once
	// the watch ends (after the last battle of a finished match).
	MatchRoomFollower room_{OpenTimings{WatchJoinRetryMs, WatchJoinOwnMs}};
	WatchNotice notice_ = WatchNotice::None;
	std::uint64_t noticeSequence_ = 0;
};

} } }
