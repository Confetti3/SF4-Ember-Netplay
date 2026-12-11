#pragma once
// The runtime's half of private rooms' points (docs/design/FIGHTER_LEVELS.md, "Private rooms"): no room host vouches
// for a private room, so each of a game's two players reports it to the bridge, which counts it when both reports
// agree. This decides which games are reported and keeps them until each is sent, so the rules are tested without a
// helper (private_games_test.cxx); the runtime sends them (sf4e__NetplayRuntime__Levels.cxx).
//
// - A game is reported when this PC played it, in a private room that is no Practice room, and the room confirmed its
//   result as a win (a draw, a cancel and an abort earn nothing; a spectator reports nothing). A public room's host
//   reports its games itself. A game of a table of pairs is not reported (room::GameCounted): a report names one
//   winning seat of two, so every reported game is 1v1.
// - It names the game by what both players' rooms share (the room's random identity, epoch, table, set and the game's
//   number in the set), this PC's seat, the winning seat and both fighters when the room knew them, and the product's
//   game (ProductIdentity's roomGame), so a bridge of another game refuses it instead of counting it as its own.
// - It goes where netplay::GameServiceFor sends Ask::PrivateGame: the product's own service alone, never another
//   product's the player also trusts. A product on the Selected rule (SF4 Ember, SFV Ember) reports none.
// - One report is in flight at a time. A report the bridge could not be reached for is tried again RetryMs later, up to
//   Attempts in all; any other answer ends it. Reports wait for a service to send them to, and one older than
//   KeptMs is dropped: the bridge stops waiting for the other player's after 15 minutes.
#include "MatchResultOutbox.hxx"
#include "../session/TableSeats.hxx"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <deque>
#include <optional>
#include <string>

namespace sf4e { namespace netplay { namespace levels {

struct PrivateGame {
	// The product's game: "usf4", "sfv" or "sfxt".
	std::string game;
	RandomRoomId room{};
	std::uint64_t epoch = 0;
	std::uint8_t table = 0;
	std::uint64_t generation = 0;
	unsigned number = 0;
	unsigned seat = 0;
	unsigned winner = 0;
	// Player 1's and player 2's fighters, or -1 each when the room did not know both.
	int fighters[2] = {-1, -1};

	// The report as the helper's private_game op carries it.
	nlohmann::json ToJson() const {
		static constexpr char Hex[] = "0123456789abcdef";
		std::string id;
		for (const auto byte : room) { id += Hex[byte >> 4]; id += Hex[byte & 15]; }
		nlohmann::json json = {{"game", game}, {"room", id}, {"epoch", epoch}, {"table", table}, {"generation", generation},
			{"number", number}, {"seat", seat}, {"winner", winner}};
		if (fighters[0] >= 0 && fighters[1] >= 0) json["fighters"] = {fighters[0], fighters[1]};
		return json;
	}
};

// The report of `capture`, this PC's own confirmed result of a game of `game`, in the room `snapshot` shows; none when it
// is not one to report (see above).
inline std::optional<PrivateGame> PrivateGameOf(const MatchResultCapture& capture, const room::Snapshot& snapshot,
	const std::string& game) {
	const bool won = capture.result == room::MatchResult::P1Win || capture.result == room::MatchResult::P2Win;
	const room::Table* table = nullptr;
	for (const auto& candidate : snapshot.tables)
		if (candidate.id == capture.table) table = &candidate;
	if (snapshot.serverOwned || snapshot.practice || !won || capture.slot > 1 || !HasRandomRoomId(capture.roomId) ||
		!capture.generation || (table && !room::GameCounted(*table)))
		return std::nullopt;
	PrivateGame report;
	report.game = game;
	report.room = capture.roomId;
	report.epoch = capture.roomEpoch;
	report.table = capture.table;
	report.generation = capture.generation;
	report.number = capture.game;
	report.seat = capture.slot;
	report.winner = capture.result == room::MatchResult::P1Win ? 0u : 1u;
	const auto fighterOf = [&](room::MemberId id) {
		for (const auto& member : snapshot.members)
			if (member.id == id) return member.fighter;
		return -1;
	};
	if (table) {
		const int p1 = fighterOf(table->p1), p2 = fighterOf(table->p2);
		if (p1 >= 0 && p2 >= 0) { report.fighters[0] = p1; report.fighters[1] = p2; }
	}
	return report;
}

class PrivateReports {
public:
	static constexpr int Attempts = 3;
	static constexpr std::uint64_t RetryMs = 20000, KeptMs = 10 * 60 * 1000;
	// The most reports kept unsent: far more games than end in KeptMs.
	static constexpr std::size_t Kept = 32;

	// A game to report, from `nowMs`.
	void Add(PrivateGame game, std::uint64_t nowMs) {
		waiting_.push_back({std::move(game), nowMs, nowMs, 0});
		if (waiting_.size() > Kept) waiting_.pop_front();
	}

	bool Empty() const { return waiting_.empty(); }

	// The report to send now, if one is due and none is in flight: it is in flight under the returned flight until
	// Finish. Reports past KeptMs are dropped first.
	std::optional<std::pair<std::uint64_t, PrivateGame>> TakeDue(std::uint64_t nowMs) {
		while (!waiting_.empty() && nowMs - waiting_.front().addedMs > KeptMs) waiting_.pop_front();
		if (flight_ || waiting_.empty() || waiting_.front().dueMs > nowMs) return std::nullopt;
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
	std::deque<Waiting> waiting_;
	std::uint64_t flight_ = 0, flights_ = 0;
};

} } }
