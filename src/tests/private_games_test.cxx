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
room::Snapshot Room(unsigned slot = 0) {
	room::Snapshot snapshot;
	snapshot.roomEpoch = 3;
	snapshot.localMember = slot == 0 ? 4 : 5;
	auto& table = snapshot.tables[1];
	table.id = 1;
	table.matchGeneration = 7;
	table.p1 = 4;
	table.p2 = 5;
	room::Member p1, p2;
	p1.id = 4; p1.fighter = 12;
	p2.id = 5; p2.fighter = 30;
	snapshot.members = {p1, p2};
	return snapshot;
}

void AWonGameOfAPrivateRoomIsReportedAsBothPlayersShareIt() {
	const auto game = PrivateGameOf(Capture(room::MatchResult::P2Win, 0), Room());
	CHECK(game.has_value());
	CHECK(game->ToJson() == nlohmann::json({{"room", "101112131415161718191a1b1c1d1e1f"}, {"epoch", 3}, {"table", 1},
		{"generation", 7}, {"number", 2}, {"seat", 0}, {"winner", 1}, {"fighters", {12, 30}}}));
	// The other player's is the same game from the other seat.
	const auto theirs = PrivateGameOf(Capture(room::MatchResult::P2Win, 1), Room(1));
	CHECK(theirs && theirs->ToJson()["seat"] == 1 && theirs->ToJson()["winner"] == 1);
	// A fighter the room does not know leaves both out.
	auto unknown = Room(1);
	unknown.members[1].fighter = -1;
	CHECK(!PrivateGameOf(Capture(room::MatchResult::P1Win, 1), unknown)->ToJson().contains("fighters"));
}

void OnlyAPrivateRoomsWinPlayedHereIsReported() {
	CHECK(!PrivateGameOf(Capture(room::MatchResult::Draw, 0), Room()));
	CHECK(!PrivateGameOf(Capture(room::MatchResult::Abort, 0), Room()));
	CHECK(!PrivateGameOf(Capture(room::MatchResult::Cancel, 0), Room()));
	CHECK(!PrivateGameOf(Capture(room::MatchResult::P1Win, 2), Room())); // a spectator's
	auto hosted = Room();
	hosted.serverOwned = true; // a public room's host reports its games
	CHECK(!PrivateGameOf(Capture(room::MatchResult::P1Win, 0), hosted));
	auto practice = Room();
	practice.practice = true;
	CHECK(!PrivateGameOf(Capture(room::MatchResult::P1Win, 0), practice));
	auto noRoom = Capture(room::MatchResult::P1Win, 0);
	noRoom.roomId = {};
	CHECK(!PrivateGameOf(noRoom, Room()));
	CHECK(!PrivateGameOf(Capture(room::MatchResult::P1Win, 0), Room(1)));
	auto stale = Room();
	++stale.tables[1].matchGeneration;
	CHECK(!PrivateGameOf(Capture(room::MatchResult::P1Win, 0), stale));
}

void ContinuedGame(PrivateReports& reports, unsigned number, std::uint64_t now) {
	auto capture = Capture(room::MatchResult::P1Win, 0);
	capture.game = number;
	capture.continued = true;
	reports.Capture(capture, Room(), "player1", now);
}

void TheTerminalGameWaitsForItsOwnReceiptAndKeepsItsOriginalFighters() {
	PrivateReports reports;
	reports.Scope("bridge1", "player1");
	auto snapshot = Room();
	const auto capture = Capture(room::MatchResult::P2Win, 0);
	reports.Capture(capture, snapshot, "player1", 0);
	snapshot.members[1].fighter = 13;
	auto stale = capture;
	--stale.game;
	reports.Confirm(stale, 1);
	CHECK(!reports.TakeDue(1));
	reports.Confirm(capture, 2);
	reports.Confirm(capture, 3);
	auto due = reports.TakeDue(4);
	CHECK(due && due->second.fighters[1] == 30);
	reports.Finish(due->first, false, 4);
	CHECK(reports.Empty());
}

void ReportsGoOneAtATimeAndAnUnreachableBridgeIsTriedAgain() {
	PrivateReports reports;
	reports.Scope("bridge1", "player1");
	CHECK(reports.Empty() && !reports.TakeDue(0));
	ContinuedGame(reports, 1, 100);
	ContinuedGame(reports, 2, 100);
	auto first = reports.TakeDue(100);
	CHECK(first && first->second.game == 1 && !reports.TakeDue(100));
	reports.Finish(first->first + 1, false, 200); // another flight's answer changes nothing
	CHECK(!reports.TakeDue(200));
	// Not reached: tried again RetryMs later, up to Attempts in all.
	reports.Finish(first->first, true, 200);
	CHECK(!reports.TakeDue(200 + PrivateReports::RetryMs - 1));
	auto again = reports.TakeDue(200 + PrivateReports::RetryMs);
	CHECK(again && again->second.game == 1);
	reports.Finish(again->first, true, 30000);
	auto last = reports.TakeDue(30000 + PrivateReports::RetryMs);
	CHECK(last && last->second.game == 1);
	reports.Finish(last->first, true, 60000);
	// Its attempts spent, the next report goes.
	auto next = reports.TakeDue(60000);
	CHECK(next && next->second.game == 2);
	// Any answer but an unreachable bridge ends it.
	reports.Finish(next->first, false, 60000);
	CHECK(reports.Empty());
}

void OldReportsAreDropped() {
	PrivateReports reports;
	reports.Scope("bridge1", "player1");
	const auto now = PrivateReports::KeptMs + 1;
	ContinuedGame(reports, 1, 0);
	ContinuedGame(reports, 2, now);
	auto due = reports.TakeDue(now);
	CHECK(due && due->second.game == 2);
	for (unsigned n = 3; n < 3 + PrivateReports::Kept + 1; ++n) ContinuedGame(reports, n, now);
	CHECK(!reports.TakeDue(now));
	reports.Finish(due->first, false, now);
	auto next = reports.TakeDue(now);
	CHECK(next && next->second.game == 5); // 2 was in flight; 3 and 4 were the oldest waiting games.
}

void ReportsStayWithTheirServiceAndIdentity() {
	PrivateReports reports;
	ContinuedGame(reports, 1, 0);
	CHECK(!reports.TakeDue(0));
	reports.Scope("bridge1", "player1");
	ContinuedGame(reports, 2, 1);
	reports.Scope("bridge1", "player1");
	auto first = reports.TakeDue(1);
	CHECK(first && first->second.game == 2);
	reports.Scope("bridge2", "player1");
	CHECK(reports.Empty());
	ContinuedGame(reports, 3, 2);
	auto second = reports.TakeDue(2);
	CHECK(second && second->second.game == 3);
	reports.Finish(first->first, false, 3);
	CHECK(!reports.Empty() && !reports.TakeDue(3));
	const auto capture = Capture(room::MatchResult::P1Win, 0);
	reports.Capture(capture, Room(), "player1", 4);
	reports.Scope("bridge2", "player2");
	reports.Confirm(capture, 5);
	ContinuedGame(reports, 4, 6); // still captured under player1
	CHECK(reports.Empty() && !reports.TakeDue(6));
}

} // namespace

int main() {
	AWonGameOfAPrivateRoomIsReportedAsBothPlayersShareIt();
	OnlyAPrivateRoomsWinPlayedHereIsReported();
	TheTerminalGameWaitsForItsOwnReceiptAndKeepsItsOriginalFighters();
	ReportsGoOneAtATimeAndAnUnreachableBridgeIsTriedAgain();
	OldReportsAreDropped();
	ReportsStayWithTheirServiceAndIdentity();
	std::printf("private games tests passed\n");
	return 0;
}
