#pragma once
// Follow the room: a spectator's choice to move by itself to the room's next
// game whenever the table it watches stops playing. It lasts while the member
// stays in the room with no seat or queue place, and it is this client's
// alone: each move is the room's ordinary Watch, which already ends watching
// elsewhere (RoomAuthority::StopWatching), so the room host and the protocol
// know nothing of it, and a move the room refuses leaves the follower watching
// where it was. Following never locks in, so it never holds a start.
#include "RoomQueries.hxx"
#include <array>
#include <cstdint>
#include <limits>

namespace sf4e { namespace room {

// After a game the follower watched, how long its table keeps it while the
// same pair stays seated: an Arcade winner's next set starts at the same table.
constexpr std::uint64_t FollowRematchGraceMs = 3000;
// How long a table keeps a follower that came for its next game, while both
// seats are filled. A follower that arrives mid-game waits for the next one in
// watchingNext; without this it would move on as that game ended, and could go
// from table to table without ever being shown a game.
constexpr std::uint64_t FollowNextGameMs = 20000;
// How long a move waits for the room to show it before following decides again.
constexpr std::uint64_t FollowMoveTimeoutMs = 5000;
// How long a stream PC stays for a seated pair, or a set's score, with no game
// under way: the room's limit for a waiting fighter, far longer than the gap
// between two games of a set.
constexpr std::uint64_t StreamIdleMs = ReadyTimeoutMs;

// Whose following it is: a spectator's own (RoomFollow::Holds), or a stream
// PC's (NextStreamedTable), which starts from table 1 and shows a set to its
// end.
enum class FollowPolicy : std::uint8_t { Spectator, StreamHost };

// The table `member` watches by choice, or -1.
inline int WatchedTable(const Snapshot& room, MemberId member) {
	for (std::size_t i = 0; i < TablesInPlay(room); ++i)
		if (WatchesByChoice(room.tables[i], member)) return static_cast<int>(i);
	return -1;
}

// Whether table `index` takes a follower watching `watched` now: it is
// another table, has room for one more spectator, and neither its last game
// nor this PC's is still closing (the Watch the room would refuse).
inline bool TakesFollower(const Snapshot& room, int index, int watched) {
	const Table& table = room.tables[index];
	return index != watched && !room.localTerminalPending && !room.terminalPending[index] &&
		table.spectators.size() + table.watchingNext.size() < MaxSpectators;
}

// The room's next game for a follower watching `watched`: the lowest-numbered
// other table in play whose game is Playing and that takes it, or -1. Every
// client chooses the same one.
inline int NextFollowedGame(const Snapshot& room, int watched) {
	for (int i = 0; i < static_cast<int>(TablesInPlay(room)); ++i)
		if (TakesFollower(room, i, watched) && room.tables[i].phase == TablePhase::Playing) return i;
	return -1;
}

// The table a stream PC shows next while watching `watched` (-1 none), or
// `watched` to stay. `idle[i]`: table i has had no game under way for
// StreamIdleMs with the same pair seated. In order:
// - the table watched while its pair is seated and a game is on, its result
//   is on its way, or (not idle) its set is open (SetOpen);
// - table 1 while a game is on there or a pair sits there, not idle;
// - the table watched, the same way;
// - the room's next game, or table 1 to wait at.
inline int NextStreamedTable(const Snapshot& room, int watched, const std::array<bool, TableCount>& idle) {
	const auto seated = [&](int i) { return room.tables[i].p1 && room.tables[i].p2; };
	const auto inUse = [&](int i) {
		const Table& table = room.tables[i];
		return table.phase != TablePhase::Closed && (GameUnderWay(table) || (seated(i) && !idle[i]));
	};
	if (watched >= 0 && seated(watched)) {
		const Table& table = room.tables[watched];
		if (GameUnderWay(table) || table.resultPending || (!idle[watched] && SetOpen(room, table)))
			return watched;
	}
	if (inUse(0) && (watched == 0 || TakesFollower(room, 0, watched))) return 0;
	if (watched >= 0 && inUse(watched)) return watched;
	const int game = NextFollowedGame(room, watched);
	return game >= 0 ? game : TakesFollower(room, 0, watched) ? 0 : watched;
}

// The table a stream PC locked to table `lock` shows next while watching
// `watched`, or `watched` to stay. The locked table while anyone sits there or
// a game is on there; with nobody there, the table watched while its pair
// stays (not idle) or a game is on, else the lowest other table whose pair
// sits before its game (never one mid-game), else the locked table. A pair
// sitting down at the locked table takes it back at once, before their game.
inline int NextLockedTable(const Snapshot& room, int watched, int lock, const std::array<bool, TableCount>& idle) {
	const auto seated = [&](int i) { return room.tables[i].p1 && room.tables[i].p2; };
	const auto busy = [&](int i) { return GameUnderWay(room.tables[i]) || room.tables[i].resultPending; };
	const Table& locked = room.tables[lock];
	const int home = lock == watched || TakesFollower(room, lock, watched) ? lock : watched;
	if (seated(lock) || busy(lock) || (watched == lock && (locked.p1 || locked.p2))) return home;
	if (watched >= 0 && watched != lock && seated(watched) && (busy(watched) || !idle[watched])) return watched;
	for (int i = 0; i < static_cast<int>(TablesInPlay(room)); ++i) {
		const Table& table = room.tables[i];
		const bool beforeGame = table.phase == TablePhase::Waiting || table.phase == TablePhase::Ready;
		if (i != lock && seated(i) && !idle[i] && beforeGame && TakesFollower(room, i, watched)) return i;
	}
	return home;
}

// What the member's watching asks of the room now: a Watch of `table` (a
// move), an Unwatch of it (Stop watching, until the room shows it), or nothing
// (table -1).
struct FollowStep {
	ActionKind kind = ActionKind::Watch;
	int table = -1;
	explicit operator bool() const { return table >= 0; }
};
// What this PC can send now: whether the room takes an action, and whether a
// watched game still shows here. A move waits for both; an Unwatch only for
// the room, since it goes mid-game.
struct FollowGate {
	bool roomTakesActions = false;
	bool showingWatchedGame = false;
};

// One member's watching intent, from the Watch and Unwatch it sends, its own
// or following's (Watched, StoppedWatching), reconciled with each room
// snapshot as it comes:
// - Free: what the room shows is what the member chose; nothing is sent.
// - Follow: following the room, moving by itself to the next game.
// - Nothing: the member stopped watching. Until the room shows it watching
//   nothing, an Unwatch goes for whatever table the room shows it at, again
//   after FollowMoveTimeoutMs, since a move still on its way may land after
//   the member's own Unwatch, and an Unwatch may be refused or not go at all.
//   Only a later Watch of the member's own, a place, or leaving the room ends it.
class RoomFollow {
public:
	bool On() const { return want_ == Want::Follow; }
	// Following starts for the room's local member.
	void Start(const Snapshot& room, FollowPolicy policy = FollowPolicy::Spectator) { *this = RoomFollow(); Own(room); want_ = Want::Follow; policy_ = policy; }
	// Following stops; watching stays where it is. Stop watching is not undone.
	void Stop() { if (want_ == Want::Follow) *this = RoomFollow(); }
	// A Watch of `table` went to the room at `nowMs`. Following's, or the
	// member's while following: the move awaited, until the room shows it or
	// FollowMoveTimeoutMs passes. The member's own otherwise: its last word.
	void Watched(int table, std::uint64_t nowMs) {
		if (want_ == Want::Follow) move_ = {table, nowMs};
		else *this = RoomFollow();
	}
	// An Unwatch of `table` went to the room at `nowMs`, or was tried: the
	// member stopped watching, and following ends at once. Pressed again, or
	// sent again here, it only restarts the wait for the room to show it.
	void StoppedWatching(const Snapshot& room, int table, std::uint64_t nowMs) {
		*this = RoomFollow(); Own(room); want_ = Want::Nothing; unwatch_ = {table, nowMs};
	}
	// The table followed now: the one a move is on its way to, else the one
	// watched; -1 when not following.
	int Followed(const Snapshot& room) const {
		return !On() ? -1 : move_.table >= 0 ? move_.table : WatchedTable(room, member_);
	}

	// What to send now. The intent ends, back to Free, once the member sits
	// down, queues or leaves the room, or in a tournament's room, which seats
	// and places everyone itself. `lock`: the table a stream PC is locked to
	// (NextLockedTable), -1 for none or one the room does not play.
	FollowStep Next(const Snapshot& room, std::uint64_t nowMs, FollowGate gate, int lock = -1) {
		if (want_ == Want::Free) return {};
		if (room.roomEpoch != epoch_ || room.localMember != member_ || room.closed || room.tournament.Active() ||
			!FindMember(room, member_) || PlaceOf(room, member_).kind != Place::Kind::None) { *this = RoomFollow(); return {}; }
		if (lock >= static_cast<int>(TablesInPlay(room)) || (lock >= 0 && room.tables[lock].phase == TablePhase::Closed)) lock = -1;
		return want_ == Want::Nothing ? Unwatching(room, nowMs, gate) : Following(room, nowMs, gate, lock);
	}

private:
	enum class Want : std::uint8_t { Free, Follow, Nothing };
	struct Sent { int table = -1; std::uint64_t sentMs = 0; };

	void Own(const Snapshot& room) { epoch_ = room.roomEpoch; member_ = room.localMember; }
	// Stop watching, until the room shows the member watching nothing.
	FollowStep Unwatching(const Snapshot& room, std::uint64_t nowMs, FollowGate gate) {
		const int watched = WatchedTable(room, member_);
		if (watched < 0) { *this = RoomFollow(); return {}; }
		if (watched == unwatch_.table && Since(unwatch_.sentMs, nowMs) < FollowMoveTimeoutMs) return {};
		return gate.roomTakesActions ? FollowStep{ActionKind::Unwatch, watched} : FollowStep{};
	}
	// Following ends once the member stops watching or locks in: a lock-in
	// that lands after following started (the press went out on an older
	// snapshot) ends it, so following never holds a start.
	FollowStep Following(const Snapshot& room, std::uint64_t nowMs, FollowGate gate, int lock) {
		// Before any wait for a move on its way, which would leave Release
		// lock-in hidden behind following until the move showed.
		if (FindMember(room, member_)->spectatorLocked) { *this = RoomFollow(); return {}; }
		const int watched = WatchedTable(room, member_);
		// A refused or lost move is not marked: what the room refuses for shows in
		// the snapshot (a full table, a game over, a game still closing), and the
		// choice below reads it again.
		if (move_.table >= 0) {
			if (watched != move_.table && Since(move_.sentMs, nowMs) < FollowMoveTimeoutMs) return {};
			move_ = {};
		}
		if (policy_ == FollowPolicy::StreamHost) {
			const auto idle = IdleTables(room, nowMs);
			const int next = lock >= 0 ? NextLockedTable(room, watched, lock, idle) : NextStreamedTable(room, watched, idle);
			// The way back to the locked table does not wait for the game shown
			// to end: it is there before the pair's game.
			if (next == watched || !gate.roomTakesActions || (watched >= 0 && gate.showingWatchedGame && next != lock)) return {};
			return {ActionKind::Watch, next};
		}
		if (watched < 0) { *this = RoomFollow(); return {}; }
		if (Holds(watched, room.tables[watched], nowMs) || !gate.roomTakesActions || gate.showingWatchedGame) return {};
		return {ActionKind::Watch, NextFollowedGame(room, watched)};
	}
	// Whether the watched table keeps the follower: a game is under way or
	// about to start there, or the next one is still likely soon.
	bool Holds(int index, const Table& table, std::uint64_t nowMs) {
		if (stay_.table != index) stay_ = {index};
		if (table.phase == TablePhase::Ready || table.phase == TablePhase::Playing) {
			stay_.quiet = false;
			// A game it is shown, rather than one it waits out in watchingNext.
			if (table.phase == TablePhase::Playing &&
				std::find(table.spectators.begin(), table.spectators.end(), member_) != table.spectators.end()) {
				stay_.watchedGame = true; stay_.pair[0] = table.p1; stay_.pair[1] = table.p2;
			}
			return true;
		}
		if (!stay_.quiet) { stay_.quiet = true; stay_.quietSinceMs = nowMs; }
		const auto quietMs = Since(stay_.quietSinceMs, nowMs);
		if (stay_.watchedGame) return table.p1 == stay_.pair[0] && table.p2 == stay_.pair[1] && quietMs < FollowRematchGraceMs;
		return table.p1 && table.p2 && quietMs < FollowNextGameMs;
	}

	// For a stream PC: which tables have had no game under way for
	// StreamIdleMs with the same pair seated. A game, or a pair that changes,
	// starts the clock again.
	std::array<bool, TableCount> IdleTables(const Snapshot& room, std::uint64_t nowMs) {
		std::array<bool, TableCount> idle{};
		for (std::size_t i = 0; i < TableCount; ++i) {
			const Table& table = room.tables[i];
			Quiet& quiet = quiet_[i];
			const bool busy = GameUnderWay(table) || table.resultPending;
			if (busy || !quiet.on || quiet.pair[0] != table.p1 || quiet.pair[1] != table.p2) quiet = {{table.p1, table.p2}, !busy, nowMs};
			idle[i] = !busy && Since(quiet.sinceMs, nowMs) >= StreamIdleMs;
		}
		return idle;
	}

	// Milliseconds from `since` to `nowMs`. A clock that went back (the shell's
	// restarts with Ember's renderer) counts as long past, so no wait outlives it.
	static std::uint64_t Since(std::uint64_t since, std::uint64_t nowMs) {
		return nowMs >= since ? nowMs - since : (std::numeric_limits<std::uint64_t>::max)();
	}

	// The table watched: whether the follower has been shown a game there and
	// that game's pair, and since when no game has been under way there.
	struct Stay {
		int table = -1;
		bool watchedGame = false;
		MemberId pair[2] = {};
		bool quiet = false;
		std::uint64_t quietSinceMs = 0;
	};
	// A stream PC's table: the pair seated, and since when no game has been
	// under way there with it (on).
	struct Quiet {
		MemberId pair[2] = {};
		bool on = false;
		std::uint64_t sinceMs = 0;
	};
	Want want_ = Want::Free;
	FollowPolicy policy_ = FollowPolicy::Spectator;
	// Whose intent it is: the room and member it was formed in.
	std::uint64_t epoch_ = 0;
	MemberId member_ = 0;
	// Following: the move on its way, and the table watched.
	Sent move_;
	Stay stay_;
	std::array<Quiet, TableCount> quiet_;
	// Stop watching: the last Unwatch sent or tried.
	Sent unwatch_;
};

} }
