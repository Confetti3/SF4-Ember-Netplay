// The watch state machine: asking the bridge for the match's room, joining it
// as an observer, asking on for as long as it watches, and leaving.
#include "../netplay/TournamentPlay.hxx"
#include "../netplay/WatchPlay.hxx"
#include "../netplay/TournamentStatus.hxx"

#include <cstdio>
#include <string>
#include <vector>
#include "test_support.hxx"

using namespace sf4e::netplay::tournament;
using Kind = WatchOutput::Kind;

static const std::string RoomA(32, 'a');
static const std::string RoomB(32, 'b');

static WatchReply Room(const std::string& roomId) {
	WatchReply reply;
	reply.role = WatchReply::Role::Room;
	reply.roomId = roomId;
	reply.invitation = "sf4e3:" + roomId;
	return reply;
}

static WatchReply Waiting(const std::string& reason, std::uint64_t retryAfterMs = 10000) {
	WatchReply reply;
	reply.reason = reason;
	reply.retryAfterMs = retryAfterMs;
	return reply;
}

static RoomView Joined(const std::string& roomId) {
	RoomView view;
	view.joined = true;
	view.roomId = roomId;
	return view;
}

static RoomView Opening() {
	RoomView view;
	view.opening = true;
	return view;
}

static std::size_t Count(const std::vector<WatchOutput>& outputs, Kind kind) {
	std::size_t count = 0;
	for (const auto& output : outputs) count += output.kind == kind;
	return count;
}

static std::vector<WatchOutput> Tick(WatchPlay& play, std::uint64_t nowMs, const RoomView& view = {}) {
	return play.Tick(nowMs, view);
}

// It asks at once, and again only after the answer, every ten seconds or when
// the bridge says; a full match waits with its reason and a place ends it.
static void TestAsking() {
	WatchPlay play;
	EXPECT(Tick(play, 0).empty() && play.GetPhase() == WatchPhase::Idle);
	play.Start("brg_1", "emt_1", 100);
	EXPECT(play.GetPhase() == WatchPhase::Asking && play.BridgeId() == "brg_1" && play.MatchId() == "emt_1");
	EXPECT(Count(Tick(play, 100), Kind::Watch) == 1);
	// Nothing more while the answer is out.
	EXPECT(Tick(play, 100 + 60000).empty());
	play.OnReply(Waiting("not_bound"), 200);
	EXPECT(play.GetPhase() == WatchPhase::Waiting && !play.Full());
	EXPECT(Tick(play, 200 + WatchIntervalMs - 1).empty());
	EXPECT(Count(Tick(play, 200 + WatchIntervalMs), Kind::Watch) == 1);
	// A longer wait the bridge asks for is kept, and so is a full match's reason.
	play.OnReply(Waiting("full", 30000), 20000);
	EXPECT(play.GetPhase() == WatchPhase::Waiting && play.Full());
	EXPECT(Tick(play, 49999).empty() && Count(Tick(play, 50000), Kind::Watch) == 1);
	// A room answer clears it and asks again in ten seconds.
	play.OnReply(Room(RoomA), 50100);
	EXPECT(!play.Full());
	EXPECT(Count(Tick(play, 50100 + WatchIntervalMs - 1), Kind::Watch) == 0);
	EXPECT(Count(Tick(play, 50100 + WatchIntervalMs), Kind::Watch) == 1);
	// Never sooner than a second, whatever the bridge says.
	WatchPlay quick;
	quick.Start("brg_1", "emt_1", 0);
	Tick(quick, 0);
	quick.OnReply(Waiting("no_room", 1), 100);
	EXPECT(Tick(quick, 1099).empty() && Count(Tick(quick, 1100), Kind::Watch) == 1);
}

// A room answer is joined once, as an observer would: with its invitation, not
// again while the join is open, and the phase follows the room.
static void TestJoiningTheRoom() {
	WatchPlay play;
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	play.OnReply(Room(RoomA), 10);
	auto outputs = Tick(play, 20);
	EXPECT(Count(outputs, Kind::Join) == 1 && outputs[0].invitation == "sf4e3:" + RoomA);
	EXPECT(play.GetPhase() == WatchPhase::Joining);
	RoomView opening;
	opening.opening = true;
	EXPECT(Count(Tick(play, 30, opening), Kind::Join) == 0 && Count(Tick(play, 9000, opening), Kind::Join) == 0);
	EXPECT(Tick(play, 9500, Joined(RoomA)).empty() && play.GetPhase() == WatchPhase::Watching);
	// It keeps asking while it watches, which keeps the watcher live.
	play.OnReply(Room(RoomA), 9500);
	EXPECT(Count(Tick(play, 9500 + WatchIntervalMs, Joined(RoomA)), Kind::Watch) == 1 && play.GetPhase() == WatchPhase::Watching);
}

// A join that failed, or never came, is tried again WatchJoinRetryMs after it went.
static void TestJoinIsRetried() {
	WatchPlay play;
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	play.OnReply(Room(RoomA), 10);
	EXPECT(Count(Tick(play, 1000), Kind::Join) == 1);
	// It failed: not in a room, nothing opening.
	EXPECT(Count(Tick(play, 1000 + WatchJoinRetryMs - 1), Kind::Join) == 0);
	EXPECT(Count(Tick(play, 1000 + WatchJoinRetryMs), Kind::Join) == 1);
	EXPECT(Count(Tick(play, 1000 + WatchJoinRetryMs + 1), Kind::Join) == 0);
}

// A join of the match's room that the room did not admit (the binding naming
// the watcher had not reached it) is the watch's: it goes again
// WatchNotAdmittedRetryMs after the refusal, and the runtime tells the player
// nothing. Another failure, or a refusal with no join of the watch's under
// way, is the runtime's to tell.
static void TestNotAdmittedJoinIsRetriedSoon() {
	WatchPlay play;
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	EXPECT(!play.OnJoinFailed(WatchJoinFailure::NotAdmitted, 5));
	play.OnReply(Room(RoomA), 10);
	EXPECT(Count(Tick(play, 1000), Kind::Join) == 1);
	Tick(play, 1100, Opening());
	EXPECT(!play.OnJoinFailed(WatchJoinFailure::Other, 1200));
	EXPECT(play.OnJoinFailed(WatchJoinFailure::NotAdmitted, 1200));
	// The refused join's room closes; the next join waits out the short retry, not WatchJoinRetryMs.
	EXPECT(Count(Tick(play, 1300, Opening()), Kind::Join) == 0);
	EXPECT(Count(Tick(play, 1200 + WatchNotAdmittedRetryMs - 1), Kind::Join) == 0);
	EXPECT(!play.OnJoinFailed(WatchJoinFailure::NotAdmitted, 1200 + WatchNotAdmittedRetryMs - 1));
	EXPECT(Count(Tick(play, 1200 + WatchNotAdmittedRetryMs), Kind::Join) == 1 && play.GetPhase() == WatchPhase::Joining);
	play.Stop();
	EXPECT(!play.OnJoinFailed(WatchJoinFailure::NotAdmitted, 1200 + WatchNotAdmittedRetryMs + 1));
}

// A room that keeps turning the watcher away is the player's to hear about
// after WatchQuietRetries quiet joins in a row.
static void TestQuietRetriesAreCapped() {
	WatchPlay play;
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	play.OnReply(Room(RoomA), 10);
	std::uint64_t at = 1000;
	EXPECT(Count(Tick(play, at), Kind::Join) == 1);
	for (int retry = 0; retry < WatchQuietRetries; ++retry) {
		Tick(play, at + 100, Opening());
		EXPECT(play.OnJoinFailed(WatchJoinFailure::NotAdmitted, at + 200));
		at += 200 + WatchNotAdmittedRetryMs;
		EXPECT(Count(Tick(play, at), Kind::Join) == 1);
	}
	Tick(play, at + 100, Opening());
	EXPECT(!play.OnJoinFailed(WatchJoinFailure::NotAdmitted, at + 200));
}

// A replaced room: the watcher leaves the old one and joins the new one.
static void TestFollowsAReplacedRoom() {
	WatchPlay play;
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	play.OnReply(Room(RoomA), 10);
	Tick(play, 20);
	Tick(play, 30, Joined(RoomA));
	EXPECT(play.GetPhase() == WatchPhase::Watching);
	Tick(play, WatchIntervalMs + 10, Joined(RoomA));
	play.OnReply(Room(RoomB), WatchIntervalMs + 20);
	auto outputs = Tick(play, WatchIntervalMs + 30, Joined(RoomA));
	EXPECT(Count(outputs, Kind::Leave) == 1 && Count(outputs, Kind::Join) == 0);
	EXPECT(Count(Tick(play, WatchIntervalMs + 40, Joined(RoomA)), Kind::Leave) == 0);
	outputs = Tick(play, WatchIntervalMs + 50);
	EXPECT(Count(outputs, Kind::Join) == 1 && outputs[0].invitation == "sf4e3:" + RoomB);
	Tick(play, WatchIntervalMs + 60, Joined(RoomB));
	EXPECT(play.GetPhase() == WatchPhase::Watching);
}

// Sent away by a rebind it asks again at once; a revocation ends the watch
// and says so, a new room is joined.
static void TestKickedAsksAtOnce() {
	WatchPlay play;
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	play.OnReply(Room(RoomA), 10);
	Tick(play, 20);
	Tick(play, 30, Joined(RoomA));
	// Not for a second: its next ask is nine seconds off.
	EXPECT(Tick(play, 100, Joined(RoomA)).empty());
	play.OnRoomEnded(WatchRoomEnd::Removed, 200);
	EXPECT(play.GetPhase() == WatchPhase::Waiting && play.Notice() == WatchNotice::None);
	// The room it left is not joined again before the bridge says.
	auto outputs = Tick(play, 200);
	EXPECT(Count(outputs, Kind::Watch) == 1 && Count(outputs, Kind::Join) == 0 && Count(outputs, Kind::Leave) == 0);
	play.OnFailure("revoked", 300);
	EXPECT(play.GetPhase() == WatchPhase::Refused && play.Reason() == "revoked");
	EXPECT(play.Notice() == WatchNotice::Removed && play.NoticeSequence() == 1);
	EXPECT(Tick(play, 100000).empty() && !play.Active());
	// Sent away and then readmitted, it joins what the bridge names.
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	play.OnReply(Room(RoomA), 10);
	Tick(play, 20);
	Tick(play, 30, Joined(RoomA));
	play.OnRoomEnded(WatchRoomEnd::Removed, 200);
	Tick(play, 200);
	play.OnReply(Room(RoomA), 250);
	EXPECT(Count(Tick(play, 260), Kind::Join) == 1);
}

// A closed room is said once, and the bridge says what comes next.
static void TestRoomClosed() {
	WatchPlay play;
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	play.OnReply(Room(RoomA), 10);
	Tick(play, 20);
	Tick(play, 30, Joined(RoomA));
	play.OnRoomEnded(WatchRoomEnd::Closed, 500);
	EXPECT(play.Notice() == WatchNotice::RoomClosed && play.NoticeSequence() == 1 && play.Active());
	EXPECT(Count(Tick(play, 500), Kind::Watch) == 1);
	// Nothing under way, nothing to say.
	WatchPlay idle;
	idle.OnRoomEnded(WatchRoomEnd::Closed, 5);
	EXPECT(idle.Notice() == WatchNotice::None && idle.GetPhase() == WatchPhase::Idle);
}

// Stopping tells the bridge, then leaves the room; one that never asked says
// nothing, and a late answer after a stop changes nothing.
static void TestStop() {
	WatchPlay play;
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	play.OnReply(Room(RoomA), 10);
	Tick(play, 20);
	Tick(play, 30, Joined(RoomA));
	play.Stop();
	auto outputs = Tick(play, 40, Joined(RoomA));
	EXPECT(outputs.size() == 2 && outputs[0].kind == Kind::Unwatch && outputs[1].kind == Kind::Leave);
	EXPECT(play.GetPhase() == WatchPhase::Idle && Tick(play, 100000).empty());
	play.OnReply(Room(RoomB), 100);
	play.OnFailure("revoked", 100);
	EXPECT(play.GetPhase() == WatchPhase::Idle && Tick(play, 200000).empty());
	// Before the first ask there is nothing to tell the bridge, and no room to leave.
	WatchPlay early;
	early.Start("brg_1", "emt_1", 0);
	early.Stop();
	EXPECT(Tick(early, 10).empty());
	// Waiting for a room: it tells the bridge but has no room to leave.
	WatchPlay waiting;
	waiting.Start("brg_1", "emt_1", 0);
	Tick(waiting, 0);
	waiting.OnReply(Waiting("no_room"), 10);
	waiting.Stop();
	outputs = Tick(waiting, 20);
	EXPECT(outputs.size() == 1 && outputs[0].kind == Kind::Unwatch);
	// Stopping twice says it once.
	waiting.Stop();
	EXPECT(Tick(waiting, 30).empty());
}

// Refused for good, a watcher stops; for a moment, it asks again.
static void TestFailures() {
	for (const char* code : {"not_allowed", "revoked", "fighter", "incompatible_build", "watch_unsupported", "not_found",
		"unsupported_rules", "forbidden", "bridge_not_approved"}) {
		WatchPlay play;
		play.Start("brg_1", "emt_1", 0);
		Tick(play, 0);
		play.OnFailure(code, 10);
		EXPECT(play.GetPhase() == WatchPhase::Refused && play.Reason() == code && !play.Active());
		// Never in the room, so there is nothing to leave and nothing to tell the bridge.
		EXPECT(Tick(play, 20).empty() && play.Notice() == WatchNotice::None);
	}
	for (const char* code : {"helper_unavailable", "rate_limited", "bridge_invalid_response", "unavailable", "bridge_unreachable"}) {
		WatchPlay play;
		play.Start("brg_1", "emt_1", 0);
		Tick(play, 0);
		play.OnFailure(code, 100);
		EXPECT(play.Active() && Tick(play, 100 + WatchRetryMs - 1).empty());
		EXPECT(Count(Tick(play, 100 + WatchRetryMs), Kind::Watch) == 1);
	}
	// Refused in the room leaves it at once.
	WatchPlay play;
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	play.OnReply(Room(RoomA), 10);
	Tick(play, 20);
	Tick(play, 30, Joined(RoomA));
	play.OnFailure("not_allowed", 40);
	EXPECT(play.Notice() == WatchNotice::Removed);
	const auto outputs = Tick(play, 50, Joined(RoomA));
	EXPECT(outputs.size() == 1 && outputs[0].kind == Kind::Leave);
	// The helper gone ends the watch the same way, without a notice.
	WatchPlay lost;
	lost.Start("brg_1", "emt_1", 0);
	lost.Abandon("helper_lost");
	EXPECT(lost.GetPhase() == WatchPhase::Refused && lost.Reason() == "helper_lost" && lost.Notice() == WatchNotice::None);
	WatchPlay idle;
	idle.Abandon("helper_lost");
	EXPECT(idle.GetPhase() == WatchPhase::Idle);
}

// A match that is over is left once its last battle closes, or after the hold.
static void TestFinished() {
	for (const bool closes : {true, false}) {
		WatchPlay play;
		play.Start("brg_1", "emt_1", 0);
		Tick(play, 0);
		play.OnReply(Room(RoomA), 10);
		Tick(play, 20);
		Tick(play, 30, Joined(RoomA));
		play.OnFailure("finished", 40);
		EXPECT(play.GetPhase() == WatchPhase::Finished && play.Notice() == WatchNotice::Finished && !play.Active());
		auto fighting = Joined(RoomA);
		fighting.fighting = true;
		EXPECT(Tick(play, 50, fighting).empty());
		EXPECT(Tick(play, 50 + FinalBattleHoldMs - 1, fighting).empty());
		if (closes) {
			EXPECT(Count(Tick(play, 1000, Joined(RoomA)), Kind::Leave) == 1);
		} else {
			EXPECT(Count(Tick(play, 50 + FinalBattleHoldMs, fighting), Kind::Leave) == 1);
		}
		EXPECT(Tick(play, 200000, fighting).empty());
	}
	// Stopping a finished watch leaves at once, and does not tell a bridge that is done.
	WatchPlay play;
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	play.OnReply(Room(RoomA), 10);
	Tick(play, 20);
	Tick(play, 30, Joined(RoomA));
	play.OnFailure("stale_revision", 40);
	EXPECT(play.Reason() == "stale_revision" && play.GetPhase() == WatchPhase::Finished);
	play.Stop();
	const auto outputs = Tick(play, 50, Joined(RoomA));
	EXPECT(outputs.size() == 1 && outputs[0].kind == Kind::Leave && play.GetPhase() == WatchPhase::Idle);
	// A match over before the watcher was ever in the room has no notice.
	WatchPlay early;
	early.Start("brg_1", "emt_1", 0);
	Tick(early, 0);
	early.OnFailure("finished", 10);
	EXPECT(early.GetPhase() == WatchPhase::Finished && early.Notice() == WatchNotice::None && Tick(early, 20).empty());
}

// A new watch forgets the last one's room, notice and phase.
static void TestRestart() {
	WatchPlay play;
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	play.OnReply(Room(RoomA), 10);
	Tick(play, 20);
	Tick(play, 30, Joined(RoomA));
	play.OnRoomEnded(WatchRoomEnd::Closed, 40);
	play.Stop();
	Tick(play, 50, Joined(RoomA));
	play.Start("brg_2", "emt_2", 1000);
	EXPECT(play.GetPhase() == WatchPhase::Asking && play.BridgeId() == "brg_2" && play.MatchId() == "emt_2" && play.Notice() == WatchNotice::None);
	const auto outputs = Tick(play, 1000);
	EXPECT(outputs.size() == 1 && outputs[0].kind == Kind::Watch);
}

// A room the player opened or joined by hand is not the match's. Whatever the
// bridge answers, and however the watch ends, it is not left, joined over or
// taken for the match's room; the watch ends and says why.
static const std::string HandRoom(32, 'c');

static void TestNeverActsOnAForeignRoom() {
	// The sequence that tore a hand-made room down: a watch waits (no room yet),
	// the player hosts a room of their own, and the bridge then names the match's.
	WatchPlay play;
	play.Start("brg_1", "emt_1", 0);
	Tick(play, 0);
	play.OnReply(Waiting("no_room"), 10);
	EXPECT(play.GetPhase() == WatchPhase::Waiting);
	EXPECT(Tick(play, 20, Opening()).empty());
	// The room opens with guests in it. Nothing is said to the runtime but the bridge, once.
	auto outputs = Tick(play, 30, Joined(HandRoom));
	EXPECT(Count(outputs, Kind::Leave) == 0 && Count(outputs, Kind::Join) == 0 && Count(outputs, Kind::Unwatch) == 1);
	EXPECT(play.GetPhase() == WatchPhase::Refused && play.Reason() == "other_room" && !play.Active());
	// A late answer does not bring it back, and the room is never left.
	play.OnReply(Room(RoomA), 40);
	for (std::uint64_t now = 50; now < 200000; now += 5000) {
		outputs = Tick(play, now, Joined(HandRoom));
		EXPECT(Count(outputs, Kind::Leave) == 0 && Count(outputs, Kind::Join) == 0 && Count(outputs, Kind::Watch) == 0);
	}
	// The same when the answer names the room before the hand-made one is seen.
	WatchPlay answered;
	answered.Start("brg_1", "emt_1", 0);
	Tick(answered, 0);
	answered.OnReply(Room(RoomA), 10);
	outputs = Tick(answered, 15, Joined(HandRoom));
	EXPECT(Count(outputs, Kind::Leave) == 0 && Count(outputs, Kind::Join) == 0 && answered.GetPhase() == WatchPhase::Refused);
	EXPECT(Tick(answered, 20, Joined(HandRoom)).empty());
	// Stopping a watch that is waiting, or has a room named but not joined, leaves nothing of the player's.
	for (const bool named : {false, true}) {
		WatchPlay stopped;
		stopped.Start("brg_1", "emt_1", 0);
		Tick(stopped, 0);
		stopped.OnReply(named ? Room(RoomA) : Waiting("not_bound"), 10);
		stopped.Stop();
		outputs = Tick(stopped, 20, Joined(HandRoom));
		EXPECT(Count(outputs, Kind::Leave) == 0 && Count(outputs, Kind::Join) == 0);
		EXPECT(Tick(stopped, 30, Joined(HandRoom)).empty());
	}
	// A watch that ended by itself (revoked while it waited to retry a join) leaves nothing either.
	WatchPlay revoked;
	revoked.Start("brg_1", "emt_1", 0);
	Tick(revoked, 0);
	revoked.OnReply(Room(RoomA), 10);
	EXPECT(Count(Tick(revoked, 20), Kind::Join) == 1);
	revoked.OnFailure("revoked", 30);
	EXPECT(Count(Tick(revoked, 40, Joined(HandRoom)), Kind::Leave) == 0);
	// What it did join it still leaves: stopped in the match's room, stopped while its join is
	// under way, and the match's old room once the bridge names another.
	WatchPlay own;
	own.Start("brg_1", "emt_1", 0);
	Tick(own, 0);
	own.OnReply(Room(RoomA), 10);
	Tick(own, 20);
	Tick(own, 30, Joined(RoomA));
	own.Stop();
	EXPECT(Count(Tick(own, 40, Joined(RoomA)), Kind::Leave) == 1);
	WatchPlay joining;
	joining.Start("brg_1", "emt_1", 0);
	Tick(joining, 0);
	joining.OnReply(Room(RoomA), 10);
	Tick(joining, 20);
	joining.Stop();
	EXPECT(Count(Tick(joining, 30, Opening()), Kind::Leave) == 1);
	// A join long abandoned (the handshake closed, the retry not yet due) is not one under way.
	WatchPlay stale;
	stale.Start("brg_1", "emt_1", 0);
	Tick(stale, 0);
	stale.OnReply(Room(RoomA), 10);
	Tick(stale, 20);
	stale.Stop();
	EXPECT(Count(Tick(stale, 20 + WatchJoinOwnMs, Opening()), Kind::Leave) == 0);
	// A join that failed leaves nothing under way: the room that opens next (an accepted
	// Discord invitation, drained the frame after the watch stopped) is not the watch's.
	WatchPlay failed;
	failed.Start("brg_1", "emt_1", 0);
	Tick(failed, 0);
	failed.OnReply(Room(RoomA), 10);
	EXPECT(Count(Tick(failed, 20), Kind::Join) == 1);
	EXPECT(Tick(failed, 1000).empty());
	failed.Stop();
	EXPECT(Count(Tick(failed, 2000, Opening()), Kind::Leave) == 0);
	EXPECT(Count(Tick(failed, 3000, Joined(HandRoom)), Kind::Leave) == 0);
}

// A room opened or joined by hand beside a match would be left alone by the
// match, which then waits for its own room for good. So Host and Join, which a
// Discord invitation is, are refused for a fighter from the first claim and for a
// watcher, and for nothing else: not after the match, not for other commands.
static void TestHandOpenedRoomsAreRefused() {
	using sf4e::netplay::CommandKind;
	const auto refused = [](CommandKind kind, const TournamentPlay& play, const WatchPlay& watch) {
		return RefusesHandOpenedRoom(kind, play.GetPhase(), watch.GetPhase());
	};
	const CommandKind opening[] = {CommandKind::HostRoom, CommandKind::JoinInvite};
	const CommandKind others[] = {CommandKind::LeaveRoom, CommandKind::Ready, CommandKind::Rematch, CommandKind::StartOffline,
		CommandKind::SavePreferences, CommandKind::RoomAction, CommandKind::ReplaceRoom};
	TournamentPlay idlePlay;
	WatchPlay idleWatch;
	for (const auto kind : opening) EXPECT(!refused(kind, idlePlay, idleWatch));
	// A fighter who is still claiming has no room yet, which can last minutes
	// while the opponent claims: the case that stalled the match.
	TournamentPlay fighter;
	fighter.Start("brg_1", "emt_1", 0);
	EXPECT(fighter.GetPhase() == Phase::Claiming);
	for (const auto kind : opening) EXPECT(refused(kind, fighter, idleWatch));
	for (const auto kind : others) EXPECT(!refused(kind, fighter, idleWatch));
	// Every phase of a played match that holds its room, and none that does not.
	for (const auto phase : {Phase::Claiming, Phase::Opening, Phase::InRoom})
		for (const auto kind : opening) EXPECT(RefusesHandOpenedRoom(kind, phase, WatchPhase::Idle));
	for (const auto phase : {Phase::Idle, Phase::Finished, Phase::Failed})
		for (const auto kind : opening) EXPECT(!RefusesHandOpenedRoom(kind, phase, WatchPhase::Idle));
	// Stopping the match gives the player the menu back.
	fighter.Stop();
	for (const auto kind : opening) EXPECT(!refused(kind, fighter, idleWatch));
	// A watcher is held from the first ask, until it stops.
	WatchPlay watcher;
	watcher.Start("brg_1", "emt_1", 0);
	Tick(watcher, 0);
	for (const auto kind : opening) EXPECT(refused(kind, idlePlay, watcher));
	for (const auto kind : others) EXPECT(!refused(kind, idlePlay, watcher));
	for (const auto phase : {WatchPhase::Asking, WatchPhase::Waiting, WatchPhase::Joining, WatchPhase::Watching})
		for (const auto kind : opening) EXPECT(RefusesHandOpenedRoom(kind, Phase::Idle, phase));
	for (const auto phase : {WatchPhase::Idle, WatchPhase::Finished, WatchPhase::Refused})
		for (const auto kind : opening) EXPECT(!RefusesHandOpenedRoom(kind, Phase::Idle, phase));
	watcher.Stop();
	for (const auto kind : opening) EXPECT(!refused(kind, idlePlay, watcher));
}

int main() {
	TestAsking();
	TestJoiningTheRoom();
	TestJoinIsRetried();
	TestNotAdmittedJoinIsRetriedSoon();
	TestQuietRetriesAreCapped();
	TestFollowsAReplacedRoom();
	TestKickedAsksAtOnce();
	TestRoomClosed();
	TestStop();
	TestFailures();
	TestFinished();
	TestRestart();
	TestNeverActsOnAForeignRoom();
	TestHandOpenedRoomsAreRefused();
	if (TEST_FAILURES()) std::printf("%d failure(s)\n", TEST_FAILURES());
	else std::printf("watch play tests passed\n");
	return TEST_EXIT_CODE();
}
