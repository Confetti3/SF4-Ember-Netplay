#pragma once
// The runtime's half of private rooms' points (docs/design/FIGHTER_LEVELS.md, "Private rooms"): no room host vouches
// for a private room, so each of a game's two players reports it to the bridge, which counts it when both reports
// agree. This decides which games are reported and keeps them until each is sent, so the rules are tested without a
// helper (private_games_test.cxx); the runtime sends them (sf4e__NetplayRuntime__Levels.cxx).
//
// - A game is reported when this PC played it in a private room outside Practice. A terminal win needs a matching
//   receipt; a game continued in place has no receipt. Both require matching reports at the bridge. A public room's host
//   reports its games itself. A table seats one player a side, so every reported game is 1v1.
// - It names the game by what both players' rooms share (the room's random identity, epoch, table, set and game),
//   this PC's seat, the winning seat and both fighters when the room knew them.
// - One report is in flight at a time. A report the bridge could not be reached for is tried again RetryMs later, up to
//   Attempts in all; any other answer ends it. Reports never follow a change of identity or service. One older than
//   KeptMs is dropped: the bridge stops waiting for the other player's after 15 minutes.
#include "MatchResultOutbox.hxx"
#include "../common/HexText.hxx"
#include "../session/RoomTypes.hxx"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <deque>
#include <optional>
#include <string>

namespace sf4e { namespace netplay { namespace levels {

struct PrivateGame {
	RandomRoomId room{};
	std::uint64_t epoch = 0;
	std::uint8_t table = 0;
	std::uint64_t generation = 0;
	unsigned game = 0;
	unsigned seat = 0;
	unsigned winner = 0;
	// Player 1's and player 2's fighters, or -1 each when the room did not know both.
	int fighters[2] = {-1, -1};

	// The report as the helper's private_game op carries it.
	nlohmann::json ToJson() const {
		nlohmann::json json = {{"room", HexLower(room)}, {"epoch", epoch}, {"table", table}, {"generation", generation}, {"number", game},
			{"seat", seat}, {"winner", winner}};
		if (fighters[0] >= 0 && fighters[1] >= 0) json["fighters"] = {fighters[0], fighters[1]};
		return json;
	}
};

// The report of `capture`, this PC's own confirmed result, in the room `snapshot` shows; none when it is not one to
// report (see above).
inline std::optional<PrivateGame> PrivateGameOf(const MatchResultCapture& capture, const room::Snapshot& snapshot) {
	const bool won = capture.result == room::MatchResult::P1Win || capture.result == room::MatchResult::P2Win;
	if (snapshot.serverOwned || snapshot.practice || !won || capture.slot > 1 || !HasRandomRoomId(capture.roomId) ||
		!capture.generation || capture.table >= snapshot.tables.size() || snapshot.roomEpoch != capture.roomEpoch)
		return std::nullopt;
	PrivateGame game;
	game.room = capture.roomId;
	game.epoch = capture.roomEpoch;
	game.table = capture.table;
	game.generation = capture.generation;
	game.game = capture.game;
	game.seat = capture.slot;
	game.winner = capture.result == room::MatchResult::P1Win ? 0u : 1u;
	const auto& table = snapshot.tables[capture.table];
	if (table.matchGeneration != capture.generation ||
		!snapshot.localMember || snapshot.localMember != (capture.slot == 0 ? table.p1 : table.p2)) return std::nullopt;
	const auto fighterOf = [&](room::MemberId id) {
		for (const auto& member : snapshot.members)
			if (member.id == id) return member.fighter;
		return -1;
	};
	const int p1 = fighterOf(table.p1), p2 = fighterOf(table.p2);
	if (p1 >= 0 && p2 >= 0) { game.fighters[0] = p1; game.fighters[1] = p2; }
	return game;
}

class PrivateReports {
public:
	static constexpr int Attempts = 3;
	static constexpr std::uint64_t RetryMs = 20000, KeptMs = 10 * 60 * 1000;
	// The most reports kept unsent: far more games than end in KeptMs.
	static constexpr std::size_t Kept = 32;

	void Scope(const std::string& bridge, const std::string& emberId) {
		if (bridge == bridge_ && emberId == emberId_) return;
		bridge_ = bridge;
		emberId_ = emberId;
		pending_.reset();
		waiting_.clear();
		flight_ = 0; // Keep flights_ monotonic: a late answer cannot finish a new player's flight.
	}

	// Freeze the seats before the room can rotate them. A rematch in place
	// continues the same generation, with no terminal receipt for this game.
	void Capture(const MatchResultCapture& capture, const room::Snapshot& snapshot, const std::string& emberId,
		std::uint64_t nowMs) {
		pending_.reset();
		if (bridge_.empty() || emberId_.empty() || emberId != emberId_) return;
		pending_ = PrivateGameOf(capture, snapshot);
		if (capture.continued) Confirm(capture, nowMs);
	}

	void Confirm(const MatchResultCapture& capture, std::uint64_t nowMs) {
		if (!pending_ || pending_->room != capture.roomId || pending_->epoch != capture.roomEpoch ||
			pending_->table != capture.table || pending_->generation != capture.generation || pending_->game != capture.game) return;
		// Preserve the in-flight front until Finish has consumed its answer.
		if (waiting_.size() == Kept) waiting_.erase(waiting_.begin() + (flight_ ? 1 : 0));
		waiting_.push_back({std::move(*pending_), nowMs, nowMs, 0});
		pending_.reset();
	}

	bool Empty() const { return waiting_.empty(); }

	// The report to send now, if one is due and none is in flight: it is in flight under the returned flight until
	// Finish. Reports past KeptMs are dropped first.
	std::optional<std::pair<std::uint64_t, PrivateGame>> TakeDue(std::uint64_t nowMs) {
		if (flight_) return std::nullopt;
		while (!waiting_.empty() && nowMs - waiting_.front().addedMs > KeptMs) waiting_.pop_front();
		if (waiting_.empty() || waiting_.front().dueMs > nowMs) return std::nullopt;
		flight_ = ++flights_;
		++waiting_.front().attempts;
		return std::make_pair(flight_, waiting_.front().game);
	}

	// The answer to `flight`: `unreachable` when the bridge could not be reached, which is tried again while attempts
	// are left; any other answer ends the report.
	void Finish(std::uint64_t flight, bool unreachable, std::uint64_t nowMs) {
		if (!flight || flight != flight_ || waiting_.empty()) return;
		flight_ = 0;
		auto& front = waiting_.front();
		if (unreachable && front.attempts < Attempts) { front.dueMs = nowMs + RetryMs; return; }
		waiting_.pop_front();
	}

private:
	struct Waiting {
		PrivateGame game;
		std::uint64_t addedMs = 0, dueMs = 0;
		int attempts = 0;
	};
	std::string bridge_, emberId_;
	std::optional<PrivateGame> pending_;
	std::deque<Waiting> waiting_;
	std::uint64_t flight_ = 0, flights_ = 0;
};

} } }
