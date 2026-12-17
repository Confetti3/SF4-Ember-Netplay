// Private rooms' points, the runtime's half (netplay/PrivateGames.hxx): which confirmed games are reported and how,
// and the reports kept until each is answered.
#include "../netplay/PrivateGames.hxx"

#include <cstdio>
#include "test_support.hxx"

using namespace sf4e;
using namespace sf4e::netplay::levels;
using sf4e::netplay::MatchResultCapture;

namespace {

MatchResultCapture Capture(room::MatchResult result, unsigned slot) {
	MatchResultCapture capture;
	for (std::size_t at = 0; at < capture.roomId.size(); ++at) capture.roomId[at] = static_cast<std::uint8_t>(0x10 + at);
	capture.roomEpoch = 3;
	capture.table = 1;
	capture.generation = 7;
	capture.game = 2;
	capture.slot = slot;
	capture.result = result;
	return capture;
}

// A private room whose table 1 seats members 4 (player 1, fighter 12) and 5 (player 2, fighter 30).
room::Snapshot Room() {
	room::Snapshot snapshot;
	room::Table& table = snapshot.tables[1];
	table.id = 1;
	table.p1 = 4;
	table.p2 = 5;
	room::Member p1, p2;
	p1.id = 4; p1.fighter = 12;
	p2.id = 5; p2.fighter = 30;
	snapshot.members = {p1, p2};
	return snapshot;
}

void AWonGameOfAPrivateRoomIsReportedAsBothPlayersShareIt() {
	const auto game = PrivateGameOf(Capture(room::MatchResult::P2Win, 0), Room(), "sfxt");
	CHECK(game.has_value());
	CHECK(game->ToJson() == nlohmann::json({{"game", "sfxt"}, {"room", "101112131415161718191a1b1c1d1e1f"}, {"epoch", 3},
		{"table", 1}, {"generation", 7}, {"number", 2}, {"seat", 0}, {"winner", 1}, {"fighters", {12, 30}}}));
	// The other player's is the same game from the other seat.
	const auto theirs = PrivateGameOf(Capture(room::MatchResult::P2Win, 1), Room(), "sfxt");
	CHECK(theirs && theirs->ToJson()["seat"] == 1 && theirs->ToJson()["winner"] == 1);
	// A fighter the room does not know leaves both out.
	auto unknown = Room();
	unknown.members[1].fighter = -1;
	CHECK(!PrivateGameOf(Capture(room::MatchResult::P1Win, 1), unknown, "sfxt")->ToJson().contains("fighters"));
}

void OnlyAPrivateRoomsWinPlayedHereIsReported() {
	CHECK(!PrivateGameOf(Capture(room::MatchResult::Draw, 0), Room(), "sfxt"));
	CHECK(!PrivateGameOf(Capture(room::MatchResult::Abort, 0), Room(), "sfxt"));
	CHECK(!PrivateGameOf(Capture(room::MatchResult::Cancel, 0), Room(), "sfxt"));
	CHECK(!PrivateGameOf(Capture(room::MatchResult::P1Win, 2), Room(), "sfxt")); // a spectator's
	auto hosted = Room();
	hosted.serverOwned = true; // a public room's host reports its games
	CHECK(!PrivateGameOf(Capture(room::MatchResult::P1Win, 0), hosted, "sfxt"));
	auto practice = Room();
	practice.practice = true;
	CHECK(!PrivateGameOf(Capture(room::MatchResult::P1Win, 0), practice, "sfxt"));
	auto pairs = Room();
	pairs.tables[1].teams = room::Teams::Pairs; // a table of pairs' game is four players', not its leads' 1v1
	CHECK(!PrivateGameOf(Capture(room::MatchResult::P1Win, 0), pairs, "sfxt"));
	auto noRoom = Capture(room::MatchResult::P1Win, 0);
	noRoom.roomId = {};
	CHECK(!PrivateGameOf(noRoom, Room(), "sfxt"));
}

PrivateGame Game(std::uint64_t generation) {
	auto game = *PrivateGameOf(Capture(room::MatchResult::P1Win, 0), Room(), "sfxt");
	game.generation = generation;
	return game;
}

void ReportsGoOneAtATimeAndAnUnreachableBridgeIsTriedAgain() {
	PrivateReports reports;
	CHECK(reports.Empty() && !reports.TakeDue(0));
	reports.Add(Game(1), 100);
	reports.Add(Game(2), 100);
	auto first = reports.TakeDue(100);
	CHECK(first && first->second.generation == 1 && !reports.TakeDue(100));
	reports.Finish(first->first + 1, false, 200); // another flight's answer changes nothing
	CHECK(!reports.TakeDue(200));
	// Not reached: tried again RetryMs later, up to Attempts in all.
	reports.Finish(first->first, true, 200);
	CHECK(!reports.TakeDue(200 + PrivateReports::RetryMs - 1));
	auto again = reports.TakeDue(200 + PrivateReports::RetryMs);
	CHECK(again && again->second.generation == 1);
	reports.Finish(again->first, true, 30000);
	auto last = reports.TakeDue(30000 + PrivateReports::RetryMs);
	CHECK(last && last->second.generation == 1);
	reports.Finish(last->first, true, 60000);
	// Its attempts spent, the next report goes.
	auto next = reports.TakeDue(60000);
	CHECK(next && next->second.generation == 2);
	// Any answer but an unreachable bridge ends it.
	reports.Finish(next->first, false, 60000);
	CHECK(reports.Empty());
}

void OldReportsAreDropped() {
	PrivateReports reports;
	reports.Add(Game(1), 0);
	reports.Add(Game(2), PrivateReports::KeptMs);
	auto due = reports.TakeDue(PrivateReports::KeptMs + 1);
	CHECK(due && due->second.generation == 2);
	const auto now = PrivateReports::KeptMs + 2;
	for (std::uint64_t generation = 3; generation < 3 + PrivateReports::Kept + 1; ++generation) reports.Add(Game(generation), now);
	reports.Finish(due->first, false, now);
	auto next = reports.TakeDue(now);
	CHECK(next && next->second.generation == 4); // the oldest past Kept went
}

void ALateAnswerNeverConsumesTheNextGame() {
	PrivateReports reports;
	reports.Add(Game(1), 0);
	const auto sent = reports.TakeDue(0);
	CHECK(sent && !reports.Empty());
	const auto now = PrivateReports::KeptMs + 1;
	reports.Add(Game(2), now);
	CHECK(!reports.TakeDue(now));
	reports.Finish(sent->first, true, now);
	const auto next = reports.TakeDue(now);
	CHECK(next && next->second.generation == 2);
	reports.Finish(sent->first, false, now);
	CHECK(!reports.Empty());
	reports.Finish(next->first, false, now);
	CHECK(reports.Empty());
}

} // namespace

int main() {
	AWonGameOfAPrivateRoomIsReportedAsBothPlayersShareIt();
	OnlyAPrivateRoomsWinPlayedHereIsReported();
	ReportsGoOneAtATimeAndAnUnreachableBridgeIsTriedAgain();
	OldReportsAreDropped();
	ALateAnswerNeverConsumesTheNextGame();
	std::printf("private games tests passed\n");
	return 0;
}
