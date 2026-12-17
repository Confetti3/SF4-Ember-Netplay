// The match strip's model of a match (MatchStripOf): a singles match is its two
// fighters as before, with no team and no terms; a table of pairs' side is its
// lead and partner, each with their own name, link and live ping, and the strip
// carries the set's terms. The status is already in HUD side order: 2v1 is its
// left pair against the right solo, and co-op puts both humans on the left
// with the dummy's right side empty and no set terms or score.
#include "../sf4e/sf4e__MatchStrip.hxx"
#include "../sf4e/sf4e__NetplayFacade.hxx"
#include "../netplay/PlayerPreferences.hxx"
#include "../common/Localization.hxx"
#include "../ui/MenuRows.hxx"

#include "test_support.hxx"

using namespace sf4e;

namespace {

NetplayStatus Singles() {
	NetplayStatus status;
	status.matchSeats[0] = {"Player 1", NetworkLink::Wired};
	status.matchSeats[1] = {"Player 2", NetworkLink::Wireless};
	status.seatLinks[1] = {74, false};
	status.terms = NetplayStatus::Terms{2, room::SetFormat::Ft2, 2, 99, 0};
	return status;
}

void TestSinglesHasNoTeam() {
	const auto strip = MatchStripOf(Singles(), netplay::PlayerPreferences{});
	EXPECT(strip.names[0] == "Player 1" && strip.names[1] == "Player 2");
	EXPECT(strip.links[0] == NetworkLink::Wired && strip.links[1] == NetworkLink::Wireless);
	EXPECT(strip.team[0].empty() && strip.team[1].empty());
	EXPECT(strip.terms.empty());
}

void TestPairsAreTheirFighters() {
	NetplayStatus status = Singles();
	status.matchSeats[2] = {"Player 3", NetworkLink::Wireless};
	status.matchSeats[3] = {"Player 4", NetworkLink::Unknown};
	status.seatLinks[2] = {186, false};
	status.seatLinks[3] = {-1, true};
	const auto strip = MatchStripOf(status, netplay::PlayerPreferences{});
	// The leads stay the strip's names; each side's fighters are lead then partner, seat 2 P1's and seat 3 P2's.
	EXPECT(strip.names[0] == "Player 1" && strip.names[1] == "Player 2");
	EXPECT(strip.team[0].size() == 2 && strip.team[1].size() == 2);
	EXPECT(strip.team[0][0].name == "Player 1" && strip.team[0][0].pingMs == -1 && !strip.team[0][0].interrupted);
	EXPECT(strip.team[0][1].name == "Player 3" && strip.team[0][1].pingMs == 186 && strip.team[0][1].link == NetworkLink::Wireless);
	EXPECT(strip.team[1][0].name == "Player 2" && strip.team[1][0].pingMs == 74);
	EXPECT(strip.team[1][1].name == "Player 4" && strip.team[1][1].interrupted);
	// "Game 2 · First to 2 · Rounds 2, 99 s", then the game's own rule where the catalog has one.
	const std::string expected = loc::Tf("match.game_n", 2) + " \xc2\xb7 " + ui::SetLengthText(room::SetFormat::Ft2) + " \xc2\xb7 " +
		loc::Tf("room.rules_summary_no_edition", 2, 99);
	EXPECT_MSG(strip.terms.rfind(expected, 0) == 0, "%s", strip.terms.c_str());
	// A decided set names no game of it.
	status.terms->game = 0;
	EXPECT(MatchStripOf(status, netplay::PlayerPreferences{}).terms.rfind(ui::SetLengthText(room::SetFormat::Ft2), 0) == 0);
}

void TestDuoVsSoloLeftPairFacesSolo() {
	NetplayStatus status = Singles();
	status.matchSeats[2] = {"Player 3", NetworkLink::Wired};
	status.seatLinks[2] = {53, false};
	status.hasMatchScore = true;
	status.matchScore[0] = 1; status.matchScore[1] = 0;
	const auto strip = MatchStripOf(status, netplay::PlayerPreferences{});
	// The left side is its two fighters; the right solo stays names[1]/links[1], not a team.
	EXPECT(strip.names[0] == "Player 1" && strip.names[1] == "Player 2");
	EXPECT(strip.links[1] == NetworkLink::Wireless);
	EXPECT(strip.team[0].size() == 2 && strip.team[1].empty());
	EXPECT(strip.team[0][0].name == "Player 1" && strip.team[0][1].name == "Player 3");
	EXPECT(strip.team[0][1].link == NetworkLink::Wired && strip.team[0][1].pingMs == 53 && !strip.team[0][1].interrupted);
	EXPECT(!strip.terms.empty());
	EXPECT(strip.score == ui::SetScoreText(status.matchScore));
}

void TestCoopHumansShareLeftSide() {
	// The shape NetplayPresentation::StatusOf publishes for co-op: table seat 0's human at 0, table seat 1's human
	// moved to the HUD's second left-fighter slot 2, seats 1 and 3 empty (no dummy name or link).
	NetplayStatus status;
	status.matchSeats[0] = {"Player 1", NetworkLink::Wired};
	status.matchSeats[2] = {"Player 2", NetworkLink::Wireless};
	status.seatLinks[0] = {31, false};
	status.seatLinks[2] = {47, true};
	const auto strip = MatchStripOf(status, netplay::PlayerPreferences{});
	EXPECT(strip.names[0] == "Player 1" && strip.names[1].empty());
	EXPECT(strip.links[0] == NetworkLink::Wired && strip.links[1] == NetworkLink::Unknown);
	EXPECT(strip.team[0].size() == 2 && strip.team[1].empty());
	EXPECT(strip.team[0][0].name == "Player 1" && strip.team[0][0].pingMs == 31 && !strip.team[0][0].interrupted);
	EXPECT(strip.team[0][1].name == "Player 2" && strip.team[0][1].link == NetworkLink::Wireless);
	EXPECT(strip.team[0][1].pingMs == 47 && strip.team[0][1].interrupted);
	EXPECT(strip.terms.empty() && strip.score.empty());
}

} // namespace

int main() {
	TestSinglesHasNoTeam();
	TestPairsAreTheirFighters();
	TestDuoVsSoloLeftPairFacesSolo();
	TestCoopHumansShareLeftSide();
	return TEST_EXIT_CODE();
}
