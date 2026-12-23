// Tables of pairs (docs/design/PAIR_TABLES.md) under the team catalog (team_seat_catalog.cxx), whose game plays them
// and refuses a side of one fighter twice (validPair), as SFxT's does. Its Catalog() links ahead of SF4's.
//
//   - Create makes a private Classic room one of pairs from the start (Charter::teams), with half the tables at most.
//   - The host makes a Classic table one of pairs; an Arcade room and a watched table refuse it, and the table goes
//     back to singles only with its partner seats empty.
//   - A public room's moderator makes it one of pairs too; none of its pair games is rated (GameCounted), and it
//     reopens a room of singles once the last member leaves.
//   - Four seats, filled in order from the queue: the two leads (P1, P2), then each side's partner. The queue watches competitive play.
//   - A Ready that would field one fighter twice on a side is refused; a fighter change takes back every other seat's
//     Ready. The game begins once all four are Ready, its roster the four in seat order.
//   - A result scores the sides; each member of a side counts the set; nobody rotates.
//   - A member leaving mid-game ends it for all four with no result; the three others stay seated, not Ready.
//   - A lead's Ready (a Rematch held over the WIN) ends quietly once a partner seat empties: the room takes no Ready
//     at a table short of a fighter, so it would only run out its budget and blame the previous match.
//   - The wire: a singles table writes nothing new; a pair table's teams and partner seats, its match data's partners
//     and a checkpoint's four-fighter receipt read back as written.
//   - Through the session server: check all three roster sizes, from the grants through the hash relay. Two humans
//     keep the original two-peer wire shape, even when both are on the same side.
//   - Pair play (Rules::pairPlay, Scramble or Tag): rules and a lobby at the default write nothing new; Tag reads back
//     as written, a number that is no pair play does not read. Tag is a rule of a table of pairs only: a table of
//     singles refuses it, a room created singles from rules that hold it plays Scramble, a room switched to pairs
//     starts its tables at Tag, and a room of pairs going back to singles sets its tables back to Scramble.
//   - A new public room's creator makes it one of pairs (netplay::CreatedRules): SetTeams first, then the rules chosen
//     on Create at the tables it keeps; a room that cannot take it yet is left to the host.
#include "session_server_transport_support.hxx"
#include "session_client_mock.hxx"
#include "runtime_room_fixture.hxx"
#include "../common/GameCatalog.hxx"
#include "../common/StageCatalog.hxx"
#include "../netplay/CreatedRules.hxx"
#include "../netplay/ParkedIntent.hxx"
#include "../netplay/PrivateGames.hxx"
#include "../session/MatchTopology.hxx"
#include "../session/RoomModel.hxx"

#include <string>
#include <vector>

namespace {
using namespace sf4e::room;

// A private room of `members` members (the first is its host), every member wired. `hosted`: a public room instead,
// which a room host owns (SetServerOwned): each member joins with an account, and the first in moderates.
struct Room {
	RoomAuthority authority;
	std::vector<MemberId> members;
	std::uint64_t nextAction = 1;

	explicit Room(std::size_t count = 5, Charter charter = Charter(), bool hosted = false) : authority("Pairs", 16, 3, Rules(), charter) {
		authority.AdvanceTime(1000);
		if (hosted) CHECK(authority.SetServerOwned());
		for (std::size_t i = 0; i < count; ++i) {
			MemberProfile profile;
			profile.link = NetworkLink::Wired;
			if (hosted) profile.admission.account = "emb1-player" + std::to_string(i + 1);
			const auto joined = authority.Join("player" + std::to_string(i + 1), ConnectionRef{"host", std::to_string(i)}, i == 0, profile);
			CHECK(joined.accepted);
			members.push_back(joined.snapshot.members.back().id);
		}
	}
	const Snapshot& View() const { return authority.SnapshotView(); }
	const Table& At() const { return View().tables[0]; }
	Action Make(ActionKind kind) {
		Action action;
		action.kind = kind;
		action.roomEpoch = View().roomEpoch;
		action.revision = View().revision;
		action.tableRevision = At().revision;
		action.actionId = nextAction++;
		return action;
	}
	Result Act(std::size_t who, ActionKind kind) { return authority.Apply(members[who], Make(kind)); }
	Result SetTeams(Teams teams, std::size_t who = 0) {
		auto action = Make(ActionKind::SetTeams);
		action.teams = teams;
		return authority.Apply(members[who], action);
	}
	// Members 0..3 sit at a table of pairs: seats 0, 1, 2, 3 in that order.
	void SeatFour() {
		CHECK(SetTeams(Teams::Pairs).accepted);
		for (std::size_t i = 0; i < 4; ++i) CHECK(Act(i, ActionKind::Queue).accepted);
	}
	// Member `who` shows fighter `fighter` with partner `partner` (a team pick; at a pair table only its point plays).
	void Pick(std::size_t who, int fighter) { CHECK(authority.SetMemberChara(members[who], {fighter, 14, 0, 0, (fighter + 1) % 20})); }
	const Member& M(std::size_t who) const { return *FindMember(View(), members[who]); }
};

void TestOffered() {
	{
		Room room;
		CHECK(PairsOffered(room.View()));
		CHECK(room.SetTeams(Teams::Pairs, 1).reason == RejectReason::NotHost);
		CHECK(room.SetTeams(Teams::Pairs).accepted && room.View().teams == Teams::Pairs && SeatCount(room.At()) == 4);
		CHECK(room.View().tables[3].teams == Teams::Pairs);
		CHECK(room.SetTeams(Teams::Singles).accepted && SeatCount(room.At()) == 2);
	}
	{
		// A room of pairs has half the tables: eight becomes four when the tables past four are empty, and the
		// room never grows past four while it plays pairs.
		Charter eight; eight.tableCount = 8;
		Room room(5, eight);
		CHECK(TableLimit(room.View()) == TableCount);
		CHECK(room.SetTeams(Teams::Pairs).accepted && room.View().tableCount == TableCount / 2 && TableLimit(room.View()) == TableCount / 2);
		auto grow = room.Make(ActionKind::SetTableCount);
		grow.tableCount = static_cast<std::uint8_t>(TableCount);
		CHECK(room.authority.Apply(room.members[0], grow).reason == RejectReason::InvalidCapacity);
		// Back to singles: twice the tables again.
		CHECK(room.SetTeams(Teams::Singles).accepted && room.View().tableCount == TableCount);
		// Four singles tables are two of pairs.
		grow = room.Make(ActionKind::SetTableCount);
		grow.tableCount = 4;
		CHECK(room.authority.Apply(room.members[0], grow).accepted);
		CHECK(room.SetTeams(Teams::Pairs).accepted && room.View().tableCount == 2);
		CHECK(room.SetTeams(Teams::Singles).accepted);
		grow = room.Make(ActionKind::SetTableCount);
		grow.tableCount = static_cast<std::uint8_t>(TableCount);
		CHECK(room.authority.Apply(room.members[0], grow).accepted && room.View().tableCount == TableCount);
		// Someone at a table past the limit keeps the room singles.
		auto sit = room.Make(ActionKind::Queue); sit.table = 6; sit.tableRevision = room.View().tables[6].revision;
		CHECK(room.authority.Apply(room.members[2], sit).accepted);
		CHECK(room.SetTeams(Teams::Pairs).reason == RejectReason::InvalidRules);
	}
	{
		// An Arcade room seats by cabinet: no pairs.
		Charter arcade; arcade.type = RoomType::Arcade;
		Room room(2, arcade);
		CHECK(!PairsOffered(room.View()));
	}
	{
		// Changing layouts requires releasing a watch first. The new table accepts a fresh watch.
		Room room;
		CHECK(room.Act(4, ActionKind::Watch).accepted);
		CHECK(room.SetTeams(Teams::Pairs).reason == RejectReason::InvalidRules);
		CHECK(room.Act(4, ActionKind::Unwatch).accepted && room.SetTeams(Teams::Pairs).accepted);
		CHECK(room.Act(4, ActionKind::Watch).accepted);
	}
}

// Create's Teams: a room created as one of pairs (Charter::teams) seats four at every table from the start, with at
// most a room of pairs' tables; one that does not offer pairs (Arcade) is created singles, and a room replacing it
// (CharterOf) is one of pairs again.
void TestCreatedAsPairs() {
	{
		Charter pairs; pairs.teams = Teams::Pairs; pairs.tableCount = static_cast<std::uint8_t>(TableCount);
		Room room(4, pairs);
		CHECK(room.View().teams == Teams::Pairs && room.View().tableCount == TableCount / 2);
		for (const auto& table : room.View().tables) CHECK(table.teams == Teams::Pairs);
		for (std::size_t i = 0; i < 4; ++i) CHECK(room.Act(i, ActionKind::Queue).accepted);
		CHECK(SeatCount(room.At()) == 4 && Seat(room.At(), 3).member == room.members[3]);
		CHECK(CharterOf(room.View()).teams == Teams::Pairs);
		RoomAuthority replacement("Pairs", 16, 4, Rules(), CharterOf(room.View()));
		CHECK(replacement.SnapshotView().teams == Teams::Pairs && replacement.SnapshotView().tableCount == TableCount / 2);
	}
	{
		// Two tables asked for are two tables of pairs.
		Charter two; two.teams = Teams::Pairs; two.tableCount = 2;
		Room room(1, two);
		CHECK(room.View().teams == Teams::Pairs && room.View().tableCount == 2);
	}
	{
		Charter arcade; arcade.type = RoomType::Arcade; arcade.teams = Teams::Pairs;
		Room room(1, arcade);
		CHECK(room.View().teams == Teams::Singles && room.View().tables[0].teams == Teams::Singles);
	}
}

// A singles table has two players, but each of their picks names two fighters.
void TestPointsForBothFighters() {
	Room room(2, Charter(), true);
	for (auto who : {0u, 1u}) CHECK(room.Act(who, ActionKind::Queue).accepted);
	room.Pick(0, 1);
	room.Pick(1, 7);
	for (auto who : {0u, 1u}) CHECK(room.Act(who, ActionKind::Ready).accepted);
	CHECK(room.authority.BeginMatch(0, room.At().p1, room.At().p2, MatchStage::Unsent()).accepted);
	auto snapshot = room.View();
	const auto generation = room.At().matchGeneration;
	for (unsigned game : {0u, 1u}) {
		for (auto who : {0u, 1u}) {
			auto report = room.Make(ActionKind::RecordResult);
			report.matchGeneration = generation;
			report.game = game;
			report.continued = game == 0;
			report.result = game == 0 ? MatchResult::P2Win : MatchResult::P1Win;
			CHECK(room.authority.Apply(room.members[who], report).accepted);
		}
	}
	const auto won = room.authority.WonGames();
	const nlohmann::json written = won;
	CHECK(written.size() == 2);
	CHECK(written[0].at("fighters") == nlohmann::json::array({7, 1}));
	CHECK(written[0].at("partners") == nlohmann::json::array({8, 2}));
	CHECK(written[1].at("partners") == nlohmann::json::array({2, 8}));
	RoomAuthority restored("Restored");
	CHECK(restored.RestoreCheckpoint(room.authority.Checkpoint()) && restored.WonGames() == won);

	// The private reports keep seat order even when P2 wins. The terminal
	// receipt can arrive after the next pair has selected their fighters.
	snapshot.serverOwned = false;
	sf4e::netplay::MatchResultCapture capture;
	capture.roomId[0] = 1;
	capture.roomEpoch = snapshot.roomEpoch;
	capture.generation = generation;
	capture.slot = 1;
	capture.result = MatchResult::P2Win;
	sf4e::netplay::levels::PrivateReports reports;
	capture.continued = true;
	reports.Capture(capture, snapshot, "sfxt", 100);
	const auto first = reports.TakeDue(100);
	CHECK(first && first->second.ToJson().at("partners") == nlohmann::json::array({2, 8}));
	reports.Finish(first->first, false, 101);
	capture.game = 1;
	capture.continued = false;
	reports.Capture(capture, snapshot, "sfxt", 102);
	snapshot.members[0].ultra = 28;
	auto stale = capture;
	stale.game = 0;
	reports.Confirm(stale, 103);
	CHECK(reports.Empty());
	reports.Confirm(capture, 104);
	reports.Confirm(capture, 105);
	const auto last = reports.TakeDue(105);
	CHECK(last && last->second.ToJson().at("partners") == nlohmann::json::array({2, 8}));
	reports.Finish(last->first, false, 106);
	CHECK(reports.Empty());
	snapshot.members[1].ultra = -1;
	CHECK(!sf4e::netplay::levels::PrivateGameOf(capture, snapshot, "sfxt")->ToJson().contains("partners"));
}

// A public room starts in singles. Its creator can change it to pairs,
// which never counts a win for the leads alone. The last exit resets it.
void TestPublicRoomOfPairs() {
	Room room(4, Charter(), true);
	CHECK(room.View().serverOwned && room.View().host == room.members[0] && PairsOffered(room.View()));
	CHECK(room.SetTeams(Teams::Pairs, 1).reason == RejectReason::NotHost);
	room.SeatFour();
	CHECK(room.View().teams == Teams::Pairs && room.View().tableCount == ClassicTableCount / 2 && SeatCount(room.At()) == 4);
	auto rules = room.At().rules; rules.format = SetFormat::Ft1;
	auto setRules = room.Make(ActionKind::SetRules); setRules.rules = rules;
	CHECK(room.authority.Apply(room.members[0], setRules).accepted);
	for (std::size_t i = 0; i < 4; ++i) { room.Pick(i, static_cast<int>(i) + 1); CHECK(room.Act(i, ActionKind::Ready).accepted); }
	const auto& table = room.At();
	CHECK(room.authority.BeginMatch(0, table.p1, table.p2, MatchStage::Unsent()).accepted);
	const auto generation = table.matchGeneration;
	for (std::size_t who : {0u, 1u}) {
		auto report = room.Make(ActionKind::RecordResult);
		report.matchGeneration = generation; report.result = MatchResult::P1Win;
		CHECK(room.authority.Apply(room.members[who], report).accepted);
	}
	CHECK(table.lastSet.generation == generation && room.M(2).setsWon == 1 && room.M(3).setsLost == 1);
	CHECK(!GameCounted(table) && room.authority.WonGames().empty());
	for (const MemberId member : room.members) CHECK(room.authority.Leave(member).accepted);
	const auto& reopened = room.View();
	CHECK(!reopened.closed && reopened.members.empty() && reopened.teams == Teams::Singles && reopened.tableCount == ClassicTableCount);
	for (const auto& at : reopened.tables) CHECK(at.teams == Teams::Singles && at.rules == PublicRoomRules() && PartnerSeatsEmpty(at));
}

// The creator's runtime sets what Create chose on the public room it is first into (netplay::CreatedRules): 2v2 goes
// first, as SetTeams, which starts the tables at Tag and leaves the room two of its four tables; then each of those
// takes the chosen rules (Scramble here), and last the one table chosen. A room someone already watches cannot be made
// one of pairs: that is left to the host, and nothing is sent.
void TestCreatorMakesItPairs() {
	Charter created; created.teams = Teams::Pairs; created.tableCount = 1;
	Rules chosen = PublicRoomRules(); chosen.roundCount = 5;
	const auto run = [&](Room& room, netplay::CreatedRules& rules) {
		std::vector<Action> sent;
		for (std::uint64_t now = 1000; now < 6000 && rules.Active(); now += 16) {
			Action action;
			if (!rules.Next(room.authority.SnapshotFor(room.members[0]), true, now, action)) continue;
			action.protocolVersion = ProtocolVersion; action.actionId = room.nextAction++;
			rules.Sent(action, now);
			CHECK(room.authority.Apply(room.members[0], action).accepted);
			if (action.kind == ActionKind::SetTeams) for (const auto& table : room.View().tables) CHECK(table.rules.pairPlay == PairPlay::Tag);
			sent.push_back(action);
		}
		return sent;
	};
	{
		Room room(1, Charter(), true);
		netplay::CreatedRules rules;
		rules.Start(netplay::TableSetup::Same(chosen), 1000, created);
		const auto sent = run(room, rules);
		CHECK(sent.size() >= 3 && sent.front().kind == ActionKind::SetTeams && sent.front().teams == Teams::Pairs);
		CHECK(!sent.empty() && sent.back().kind == ActionKind::SetTableCount && sent.back().tableCount == 1);
		CHECK(std::string(rules.Ended()) == "done" && room.View().teams == Teams::Pairs && room.View().tableCount == 1);
		CHECK(room.View().tables[0].rules == chosen && room.View().tables[1].rules == chosen);
	}
	{
		Room room(2, Charter(), true);
		CHECK(room.Act(1, ActionKind::Watch).accepted);
		netplay::CreatedRules rules;
		rules.Start(netplay::TableSetup::Same(chosen), 1000, created);
		CHECK(run(room, rules).empty() && std::string(rules.Ended()) == "teams_not_allowed" && room.View().teams == Teams::Singles);
	}
}

void TestSeatsAndReady() {
	Room room;
	room.SeatFour();
	const auto& table = room.At();
	CHECK(table.p1 == room.members[0] && table.p2 == room.members[1]);
	CHECK(table.partners.member[0] == room.members[2] && table.partners.member[1] == room.members[3]);
	CHECK(table.phase == TablePhase::Waiting);
	for (std::size_t i = 0; i < 4; ++i) CHECK(room.M(i).seat == static_cast<int>(i) && room.M(i).status == MemberStatus::Seated);
	// The fifth stays in the queue and receives a spectator grant.
	CHECK(room.Act(4, ActionKind::Queue).accepted && room.M(4).status == MemberStatus::Queued);
	// Side 0 (seats 0 and 2) on one fighter twice: the second Ready is refused.
	room.Pick(0, 5); room.Pick(1, 6); room.Pick(2, 5); room.Pick(3, 5);
	CHECK(room.Act(0, ActionKind::Ready).accepted);
	CHECK(room.Act(2, ActionKind::Ready).reason == RejectReason::PairNotAllowed);
	// The other side may mirror: seat 3 plays side 0's fighter.
	CHECK(room.Act(1, ActionKind::Ready).accepted && room.Act(3, ActionKind::Ready).accepted);
	// The partner changes fighter: every other seat's Ready is taken back.
	room.Pick(2, 7);
	CHECK(!table.ready[0] && !table.ready[1] && !table.partners.ready[1] && table.phase == TablePhase::Waiting);
	std::vector<Event> events;
	for (std::size_t i = 0; i < 4; ++i) {
		const auto result = room.Act(i, ActionKind::Ready);
		CHECK(result.accepted);
		CHECK((table.phase == TablePhase::Ready) == (i == 3));
		events = result.events;
	}
	CHECK(events.size() == 1 && events[0].kind == Event::Kind::MatchReady);
	CHECK(room.authority.BeginMatch(0, table.p1, table.p2, MatchStage::Unsent()).accepted && table.phase == TablePhase::Playing);
	CHECK(room.authority.MatchRoster(0) == room.members && room.authority.LiveMatchRoster(0) == room.members);
	for (std::size_t i = 0; i < 4; ++i) CHECK(room.M(i).status == MemberStatus::Playing);
	CHECK(room.M(4).status == MemberStatus::Queued); // watching preserves FIFO priority
	// Every fighter plays at the highest Ready delay; Lower input lag needs all four.
	CHECK(MatchDelay(table) == 2 && !MatchLowerLag(table));
}

void TestResultAndSets() {
	Room room;
	room.SeatFour();
	auto rules = room.At().rules; rules.format = SetFormat::Ft1;
	auto setRules = room.Make(ActionKind::SetRules); setRules.rules = rules;
	CHECK(room.authority.Apply(room.members[0], setRules).accepted);
	for (std::size_t i = 0; i < 4; ++i) { room.Pick(i, static_cast<int>(i) + 1); CHECK(room.Act(i, ActionKind::Ready).accepted); }
	const auto& table = room.At();
	CHECK(room.authority.BeginMatch(0, table.p1, table.p2, MatchStage::Unsent()).accepted);
	const auto generation = table.matchGeneration;
	// Two fighters agree on side 1's win (a partner may report).
	for (std::size_t who : {3u, 0u}) {
		auto report = room.Make(ActionKind::RecordResult);
		report.matchGeneration = generation; report.result = MatchResult::P2Win;
		CHECK(room.authority.Apply(room.members[who], report).accepted);
	}
	CHECK(table.phase == TablePhase::Waiting && table.lastSet.generation == generation && table.lastSet.winnerSeat == 1);
	CHECK(room.M(1).setsWon == 1 && room.M(3).setsWon == 1 && room.M(0).setsLost == 1 && room.M(2).setsLost == 1);
	// Nobody rotates: the four keep their seats.
	CHECK(SeatedMembers(table) == std::vector<MemberId>(room.members.begin(), room.members.begin() + 4));
}

void TestLeaveMidGame() {
	Room room;
	room.SeatFour();
	CHECK(room.Act(4, ActionKind::Queue).accepted);
	for (std::size_t i = 0; i < 4; ++i) { room.Pick(i, static_cast<int>(i) + 1); CHECK(room.Act(i, ActionKind::Ready).accepted); }
	const auto& table = room.At();
	CHECK(room.authority.BeginMatch(0, table.p1, table.p2, MatchStage::Unsent()).accepted);
	const auto generation = table.matchGeneration;
	const auto left = room.authority.Leave(room.members[2]);
	CHECK(left.accepted);
	bool ended = false;
	for (const auto& event : left.events) ended = ended || (event.kind == Event::Kind::MatchEnded && event.matchGeneration == generation && event.result == MatchResult::Abort);
	CHECK(ended);
	// The game is over for all four with no score; the queued member takes the free seat; nobody is Ready.
	CHECK(table.phase == TablePhase::Waiting && table.score[0] == 0 && table.score[1] == 0);
	CHECK(table.partners.member[0] == room.members[4] && !table.ready[0] && !table.ready[1] && !table.partners.ready[1]);
	const auto receipt = room.authority.TerminalMembers(0, generation);
	CHECK(receipt == room.members); // the queued watcher also receives the abort, after the four fighters
	// Back to singles only once the partner seats are empty.
	CHECK(room.SetTeams(Teams::Singles).reason == RejectReason::InvalidRules);
	for (std::size_t who : {4u, 3u}) CHECK(room.Act(who, ActionKind::Unqueue).accepted);
	CHECK(PartnerSeatsEmpty(table) && room.SetTeams(Teams::Singles).accepted);
}

void TestPartnerLeavingEndsTheLeadsReady() {
	using Intent = sf4e::netplay::ParkedIntent<int>;
	const sf4e::netplay::Generation generation{1, 1};
	Room room;
	room.SeatFour();
	const auto sent = [&] {
		Intent ready(20000, Intent::Completion::OnCommit);
		ready.Defer(1, generation, 0, Intent::Budget::Timed);
		return ready;
	};
	auto ready = sent();
	CHECK(!sf4e::netplay::DropReadyWithoutSeat(ready, room.authority.SnapshotFor(room.members[0])) && ready.Active());
	// The other side's partner stands up: the lead's seat and the opponent's are still taken.
	CHECK(room.Act(3, ActionKind::Unqueue).accepted);
	CHECK(SeatOpponent(room.View(), 0, room.members[0]) != nullptr);
	CHECK(sf4e::netplay::DropReadyWithoutSeat(ready, room.authority.SnapshotFor(room.members[0])) && !ready.Active());
	CHECK(!ready.Expired(20000));
}

void TestWire() {
	{
		// A singles table writes nothing of pairs.
		Room room;
		const nlohmann::json snapshot = room.View();
		const auto& table = snapshot.at("tables").at(0);
		CHECK(!table.contains("partners") && !table.contains("teams") && !snapshot.contains("teams"));
		CHECK(!nlohmann::json(SessionProtocol::MatchData()).contains("partners"));
	}
	Room room;
	room.SeatFour();
	for (std::size_t i = 0; i < 4; ++i) { room.Pick(i, static_cast<int>(i) + 1); CHECK(room.Act(i, ActionKind::Ready).accepted); }
	CHECK(room.authority.BeginMatch(0, room.At().p1, room.At().p2, MatchStage::Unsent()).accepted);
	const nlohmann::json snapshot = room.View();
	CHECK(snapshot.at("teams") == 1 && snapshot.at("tables").at(0).at("teams") == 1);
	const auto read = snapshot.get<Snapshot>();
	CHECK(read.tables[0].partners == room.At().partners && read.tables[0].teams == Teams::Pairs && read.teams == Teams::Pairs);
	auto mixed = snapshot;
	mixed["tables"][1].erase("teams"); mixed["tables"][1].erase("partners"); // a singles table in a room of pairs
	bool refusedMixed = false;
	try { (void)mixed.get<Snapshot>(); } catch (const std::exception&) { refusedMixed = true; }
	CHECK(refusedMixed);
	auto bad = snapshot;
	bad["tables"][0]["partners"]["members"] = nlohmann::json::array({room.members[0], 0}); // a lead twice
	bool threw = false;
	try { (void)bad.get<Snapshot>(); } catch (const std::exception&) { threw = true; }
	CHECK(threw);
	// A checkpoint with a live game of four, then its abort receipt, restores.
	RoomAuthority restored("Restored");
	CHECK(restored.RestoreCheckpoint(room.authority.Checkpoint()) && restored.MatchRoster(0).size() == 4);
	CHECK(room.authority.Leave(room.members[3]).accepted);
	RoomAuthority afterLeave("Restored");
	CHECK(afterLeave.RestoreCheckpoint(room.authority.Checkpoint()));
	// Match data's partners: written for a pair match only, read back whole.
	SessionProtocol::MatchData match;
	match.partners.resize(2);
	match.partners[1].chara.charaID = 9;
	match.partners[1].inputDelay = 4;
	const nlohmann::json written = match;
	const auto back = written.get<SessionProtocol::MatchData>();
	CHECK(back.Fighters() == 4 && back.CharaOf(3).charaID == 9 && back.DelayOf(3) == 4);
	SessionProtocol::MatchData duoMatch;
	duoMatch.partners.resize(1);
	duoMatch.partners[0].chara.charaID = 11;
	duoMatch.partners[0].inputDelay = 5;
	const nlohmann::json duoWritten = duoMatch;
	CHECK(duoWritten.at("partners").size() == 1);
	const auto duoBack = duoWritten.get<SessionProtocol::MatchData>();
	CHECK(duoBack.Fighters() == 3 && duoBack.partners.size() == 1 &&
		duoBack.CharaOf(2).charaID == 11 && duoBack.DelayOf(2) == 5);
	auto three = written; three["partners"].push_back(three["partners"][0]);
	threw = false;
	try { (void)three.get<SessionProtocol::MatchData>(); } catch (const std::exception&) { threw = true; }
	CHECK(threw);
}

// A table's pair play rides its rules and the lobby the session server fills from them; the default writes nothing, so
// every SF4 and SFV table and lobby keeps its form.
void TestPairPlayWire() {
	Rules rules;
	CHECK(rules.pairPlay == PairPlay::Scramble && !nlohmann::json(rules).contains("pair_play"));
	CHECK(!nlohmann::json(SessionProtocol::LobbyData()).contains("pairPlay"));
	rules.pairPlay = PairPlay::Tag;
	CHECK(rules.Valid() && ember::PlayableRules(rules, Teams::Pairs) && !ember::PlayableRules(rules, Teams::Singles));
	for (const long long number : {-1LL, 4LL, 255LL}) CHECK(!ValidPairPlay(number) && !ValidTeams(number));
	CHECK(ValidPairPlay(0) && ValidPairPlay(1) && ValidPairPlay(2) && ValidPairPlay(3) && ValidTeams(0) && ValidTeams(1));
	const nlohmann::json tag = rules;
	CHECK(tag.at("pair_play") == 1 && tag.get<Rules>() == rules && !(tag.get<Rules>() == Rules()));
	SessionProtocol::LobbyData lobby;
	lobby.pairPlay = PairPlay::Tag;
	const nlohmann::json written = lobby;
	CHECK(written.at("pairPlay") == 1 && written.get<SessionProtocol::LobbyData>().pairPlay == PairPlay::Tag);
	for (const auto play : {PairPlay::DuoVsSolo, PairPlay::CoopTraining}) {
		Rules pairRules; pairRules.pairPlay = play;
		const nlohmann::json pairTag = pairRules;
		CHECK(pairTag.at("pair_play") == static_cast<int>(play) && pairTag.get<Rules>() == pairRules);
		SessionProtocol::LobbyData pairLobby; pairLobby.pairPlay = play;
		const nlohmann::json pairLobbyTag = pairLobby;
		CHECK(pairLobbyTag.at("pairPlay") == static_cast<int>(play) && pairLobbyTag.get<SessionProtocol::LobbyData>().pairPlay == play);
	}
	auto badRules = tag;
	badRules["pair_play"] = 4;
	auto badLobby = written;
	badLobby["pairPlay"] = 4;
	bool rulesThrew = false, lobbyThrew = false;
	try { (void)badRules.get<Rules>(); } catch (const std::exception&) { rulesThrew = true; }
	try { (void)badLobby.get<SessionProtocol::LobbyData>(); } catch (const std::exception&) { lobbyThrew = true; }
	CHECK(rulesThrew && lobbyThrew);
}

// Tag only at a table of pairs: the room's authority refuses it at a table of singles, takes it at a table of pairs,
// and a room going back to singles keeps its tables' other rules with Scramble.
void TestPairPlayNeedsPairs() {
	const auto setRules = [](Room& room, PairPlay play) {
		auto action = room.Make(ActionKind::SetRules);
		action.rules = room.At().rules; action.rules.pairPlay = play; action.rules.roundCount = 5;
		return room.authority.Apply(room.members[0], action);
	};
	Room room;
	CHECK(setRules(room, PairPlay::Tag).reason == RejectReason::InvalidRules && room.At().rules.pairPlay == PairPlay::Scramble);
	// Switched to pairs, every table starts at Tag (RulesSwitchedTo); the host may choose Scramble, and Tag again.
	CHECK(room.SetTeams(Teams::Pairs).accepted);
	for (const auto& table : room.View().tables) CHECK(table.rules.pairPlay == PairPlay::Tag);
	CHECK(setRules(room, PairPlay::Scramble).accepted && room.At().rules.pairPlay == PairPlay::Scramble);
	CHECK(setRules(room, PairPlay::Tag).accepted && room.At().rules.pairPlay == PairPlay::Tag);
	CHECK(room.SetTeams(Teams::Singles).accepted);
	for (const auto& table : room.View().tables) CHECK(table.rules.pairPlay == PairPlay::Scramble);
	CHECK(room.At().rules.roundCount == 5);
	// Created from rules that hold Tag: a room of pairs plays it, one of singles (asked for, or an Arcade room that
	// offers no pairs) plays Scramble with the rest of the rules.
	Rules tag; tag.pairPlay = PairPlay::Tag; tag.roundCount = 5;
	Charter pairs; pairs.teams = Teams::Pairs;
	Charter arcade; arcade.type = RoomType::Arcade; arcade.teams = Teams::Pairs;
	const RoomAuthority asPairs("Pairs", 16, 1, tag, pairs), asSingles("Singles", 16, 1, tag, Charter()), asArcade("Arcade", 16, 1, tag, arcade);
	CHECK(asPairs.SnapshotView().tables[0].rules == tag);
	for (const RoomAuthority* singles : {&asSingles, &asArcade}) {
		const Rules& made = singles->SnapshotView().tables[0].rules;
		CHECK(made.pairPlay == PairPlay::Scramble && made.roundCount == 5);
	}
}

Result SetPairPlay(Room& room, PairPlay play) {
	auto action = room.Make(ActionKind::SetRules);
	action.rules = room.At().rules;
	action.rules.pairPlay = play;
	return room.authority.Apply(room.members[0], action);
}

void TestLayoutFacts() {
	const auto singles = LayoutOf(Teams::Singles, PairPlay::Tag);
	CHECK(singles.Seats() == 2 && singles.Scored() && !singles.SameSide());
	CHECK(singles.IsSingles() && !singles.IsTeam() && singles.SoloSeat(0) && singles.SoloSeat(1) && !singles.SoloSeat(2) && singles.HasSoloSeat());
	CHECK(singles.Side(0) == 0 && singles.Side(1) == 1 && singles.Side(2) == -1);
	CHECK(singles.Teammate(0) == -1 && singles.Opponent(0) == 1 && singles.Opponent(1) == 0);
	CHECK(singles.Walk(0) == 0 && singles.Walk(1) == 1 && singles.Walk(2) == -1);
	const auto tag = LayoutOf(Teams::Pairs, PairPlay::Tag);
	CHECK(tag.Seats() == 4 && tag.Scored() && !tag.SameSide());
	CHECK(!tag.IsSingles() && tag.IsTeam() && !tag.SoloSeat(0) && !tag.SoloSeat(1) && !tag.SoloSeat(2) && !tag.SoloSeat(3) && !tag.HasSoloSeat());
	CHECK(tag.Side(0) == 0 && tag.Side(1) == 1 && tag.Side(2) == 0 && tag.Side(3) == 1);
	CHECK(tag.Teammate(0) == 2 && tag.Teammate(1) == 3 && tag.Teammate(2) == 0 && tag.Teammate(3) == 1);
	CHECK(tag.Opponent(0) == 1 && tag.Opponent(1) == 0 && tag.Opponent(2) == 3 && tag.Opponent(3) == 2);
	CHECK(tag.Walk(0) == 0 && tag.Walk(1) == 2 && tag.Walk(2) == 1 && tag.Walk(3) == 3 && tag.Walk(4) == -1);
	const auto duo = LayoutOf(Teams::Pairs, PairPlay::DuoVsSolo);
	CHECK(duo.Seats() == 3 && duo.Scored() && !duo.SameSide());
	CHECK(!duo.IsSingles() && duo.IsTeam() && !duo.SoloSeat(0) && duo.SoloSeat(1) && !duo.SoloSeat(2) && !duo.SoloSeat(3) && duo.HasSoloSeat());
	CHECK(duo.Side(0) == 0 && duo.Side(1) == 1 && duo.Side(2) == 0 && duo.Side(3) == -1);
	CHECK(duo.Teammate(0) == 2 && duo.Teammate(1) == -1 && duo.Teammate(2) == 0);
	CHECK(duo.Opponent(0) == 1 && duo.Opponent(1) == 0 && duo.Opponent(2) == 1 && duo.Opponent(3) == -1);
	CHECK(duo.Walk(0) == 0 && duo.Walk(1) == 2 && duo.Walk(2) == 1 && duo.Walk(3) == -1);
	const auto coop = LayoutOf(Teams::Pairs, PairPlay::CoopTraining);
	CHECK(coop.Seats() == 2 && !coop.Scored() && coop.SameSide());
	CHECK(!coop.IsSingles() && coop.IsTeam() && !coop.SoloSeat(0) && !coop.SoloSeat(1) && !coop.HasSoloSeat());
	CHECK(coop.Side(0) == 0 && coop.Side(1) == 0 && coop.Side(2) == -1);
	CHECK(coop.Teammate(0) == 1 && coop.Teammate(1) == 0 && coop.Teammate(2) == -1);
	CHECK(coop.Opponent(0) == -1 && coop.Opponent(1) == -1 && coop.Opponent(2) == -1);
	CHECK(coop.Walk(0) == 0 && coop.Walk(1) == 1 && coop.Walk(2) == -1);
	CHECK(PlayersAt(Teams::Singles, PairPlay::CoopTraining) == 2 && PlayersAt(Teams::Pairs, PairPlay::DuoVsSolo) == 3);
}

void TestPrivatePairLayouts() {
	Room singles(5);
	CHECK(SetPairPlay(singles, PairPlay::DuoVsSolo).reason == RejectReason::InvalidRules);
	CHECK(SetPairPlay(singles, PairPlay::CoopTraining).reason == RejectReason::InvalidRules);
	CHECK(singles.At().rules.pairPlay == PairPlay::Scramble);
	Room publicRoom(5, Charter(), true);
	CHECK(publicRoom.SetTeams(Teams::Pairs).accepted);
	CHECK(SetPairPlay(publicRoom, PairPlay::DuoVsSolo).reason == RejectReason::InvalidRules);
	CHECK(SetPairPlay(publicRoom, PairPlay::CoopTraining).reason == RejectReason::InvalidRules);
	CHECK(publicRoom.At().rules.pairPlay == PairPlay::Tag && SeatCount(publicRoom.At()) == 4);

	Rules duoRules; duoRules.pairPlay = PairPlay::DuoVsSolo; duoRules.roundCount = 5;
	Charter pairsCharter; pairsCharter.teams = Teams::Pairs;
	const RoomAuthority asDuo("Duo", 16, 1, duoRules, pairsCharter);
	CHECK(asDuo.SnapshotView().tables[0].rules == duoRules && SeatCount(asDuo.SnapshotView().tables[0]) == 3);
	const RoomAuthority asSingles("Singles", 16, 1, duoRules, Charter());
	CHECK(asSingles.SnapshotView().tables[0].rules.pairPlay == PairPlay::Scramble && asSingles.SnapshotView().tables[0].rules.roundCount == 5);
	Charter arcade; arcade.type = RoomType::Arcade; arcade.teams = Teams::Pairs;
	const RoomAuthority asArcade("Arcade", 16, 1, duoRules, arcade);
	CHECK(asArcade.SnapshotView().tables[0].rules.pairPlay == PairPlay::Scramble && asArcade.SnapshotView().tables[0].rules.roundCount == 5);
	Rules coopRules = duoRules; coopRules.pairPlay = PairPlay::CoopTraining;
	RoomAuthority publicDefault("Public", 16, 1, coopRules, pairsCharter);
	CHECK(publicDefault.SnapshotView().teams == Teams::Pairs && publicDefault.SnapshotView().tables[0].rules.pairPlay == PairPlay::CoopTraining);
	CHECK(!publicDefault.SetServerOwned() && !publicDefault.SnapshotView().serverOwned);

	Room duo(5);
	CHECK(duo.SetTeams(Teams::Pairs).accepted && SetPairPlay(duo, PairPlay::DuoVsSolo).accepted);
	auto duoSet = duo.Make(ActionKind::SetRules);
	duoSet.rules = duo.At().rules;
	duoSet.rules.format = SetFormat::Ft1;
	CHECK(duo.authority.Apply(duo.members[0], duoSet).accepted);
	const auto& dtable = duo.At();
	CHECK(SeatCount(dtable) == 3 && PlayersAt(Teams::Pairs, PairPlay::DuoVsSolo) == 3);
	CHECK(LayoutOf(dtable).Scored() && SetGoal(duo.View(), dtable) == 1);
	CHECK(TeammateSeat(dtable, 0) == 2 && TeammateSeat(dtable, 2) == 0 && TeammateSeat(dtable, 1) == -1 && TeammateSeat(dtable, 3) == -1);
	CHECK(SideOfSeat(dtable, 0) == 0 && SideOfSeat(dtable, 1) == 1 && SideOfSeat(dtable, 2) == 0);
	CHECK(Watchable(dtable) && !GameCounted(dtable));
	for (std::size_t who = 0; who < 3; ++who) CHECK(duo.Act(who, ActionKind::Queue).accepted);
	CHECK(dtable.p1 == duo.members[0] && dtable.p2 == duo.members[1] && dtable.partners.member[0] == duo.members[2] && !dtable.partners.member[1]);
	CHECK(HasOpponent(dtable, 0) && HasOpponent(dtable, 1) && HasOpponent(dtable, 2) && !HasOpponent(dtable, 3));
	const auto* solo = SeatOpponent(duo.View(), 0, duo.members[0]);
	const auto* partnerFace = SeatOpponent(duo.View(), 0, duo.members[2]);
	const auto* soloFace = SeatOpponent(duo.View(), 0, duo.members[1]);
	CHECK(solo && solo->id == duo.members[1] && partnerFace && partnerFace->id == duo.members[1] && soloFace && soloFace->id == duo.members[0]);
	CHECK(SetPairPlay(duo, PairPlay::CoopTraining).reason == RejectReason::InvalidRules); // seat 2 is occupied
	duo.Pick(0, 5); duo.Pick(2, 5); duo.Pick(1, 6);
	CHECK(duo.Act(0, ActionKind::Ready).accepted);
	CHECK(duo.Act(2, ActionKind::Ready).reason == RejectReason::PairNotAllowed);
	duo.Pick(2, 7);
	CHECK(duo.Act(0, ActionKind::Ready).accepted && duo.Act(2, ActionKind::Ready).accepted && duo.Act(1, ActionKind::Ready).accepted);
	CHECK(duo.authority.BeginMatch(0, dtable.p1, dtable.p2, MatchStage::Unsent()).accepted);
	const auto trioTarget = dtable.matchGeneration;
	for (const std::size_t who : {0u, 1u}) {
		auto report = duo.Make(ActionKind::RecordResult);
		report.matchGeneration = trioTarget; report.result = MatchResult::P1Win;
		CHECK(duo.authority.Apply(duo.members[who], report).accepted);
	}
	CHECK(dtable.lastSet.generation == trioTarget && dtable.lastSet.winnerSeat == 0);
	CHECK(duo.M(0).setsWon == 1 && duo.M(2).setsWon == 1 && duo.M(1).setsLost == 1);
	CHECK(duo.authority.TerminalMembers(0, trioTarget).size() == 3);
	RoomAuthority restoredDuo("Restored duo");
	CHECK(restoredDuo.RestoreCheckpoint(duo.authority.Checkpoint()));
	CHECK(restoredDuo.TerminalMembers(0, trioTarget).size() == 3);

	Room coop(5);
	CHECK(coop.SetTeams(Teams::Pairs).accepted && SetPairPlay(coop, PairPlay::CoopTraining).accepted);
	const auto& ctable = coop.At();
	CHECK(SeatCount(ctable) == 2 && PlayersAt(Teams::Pairs, PairPlay::CoopTraining) == 2);
	CHECK(TeammateSeat(ctable, 0) == 1 && TeammateSeat(ctable, 1) == 0 && SideOfSeat(ctable, 0) == 0 && SideOfSeat(ctable, 1) == 0);
	CHECK(!Watchable(ctable) && !GameCounted(ctable));
	CHECK(coop.Act(2, ActionKind::Watch).reason == RejectReason::NotWatchable);
	CHECK(coop.Act(0, ActionKind::Queue).accepted && coop.Act(1, ActionKind::Queue).accepted);
	CHECK(ctable.p1 == coop.members[0] && ctable.p2 == coop.members[1] && ctable.partners == PartnerSeats());
	CHECK(!HasOpponent(ctable, 0) && !HasOpponent(ctable, 1));
	CHECK(SeatOpponent(coop.View(), 0, coop.members[0]) == nullptr && SeatOpponent(coop.View(), 0, coop.members[1]) == nullptr);
	Rules coopSet = ctable.rules; coopSet.format = SetFormat::Ft1; coopSet.rotation = RotationMode::WinnerStays;
	auto setRules = coop.Make(ActionKind::SetRules); setRules.rules = coopSet;
	CHECK(coop.authority.Apply(coop.members[0], setRules).accepted);
	CHECK(!LayoutOf(ctable).Scored() && SetGoal(coop.View(), ctable) == 0 && RematchInPlaceOffered(coop.View(), ctable, MatchResult::P1Win));
	coop.Pick(0, 5); coop.Pick(1, 5);
	CHECK(coop.Act(0, ActionKind::Ready).accepted);
	CHECK(coop.Act(1, ActionKind::Ready).reason == RejectReason::PairNotAllowed);
	coop.Pick(1, 6);
	CHECK(coop.Act(0, ActionKind::Ready).accepted && coop.Act(1, ActionKind::Ready).accepted);
	CHECK(coop.authority.BeginMatch(0, ctable.p1, ctable.p2, MatchStage::Unsent()).accepted);
	auto generation = ctable.matchGeneration;
	Result end;
	for (const std::size_t who : {0u, 1u}) {
		auto report = coop.Make(ActionKind::RecordResult);
		report.matchGeneration = generation; report.result = MatchResult::P1Win;
		end = coop.authority.Apply(coop.members[who], report);
		CHECK(end.accepted);
	}
	CHECK(end.events.size() >= 1 && end.events[0].kind == Event::Kind::MatchEnded && end.events[0].result == MatchResult::P1Win);
	const auto coopStanding = StandingAfter(coop.View(), ctable, generation, MatchResult::P1Win);
	CHECK(coopStanding.score[0] == 0 && coopStanding.score[1] == 0 && !coopStanding.over && RematchInPlaceOffered(coop.View(), ctable, MatchResult::P1Win));
	CHECK(ctable.lastSet.generation != generation && ctable.score[0] == 0 && ctable.score[1] == 0);
	CHECK(ctable.p1 == coop.members[0] && ctable.p2 == coop.members[1] && ctable.phase == TablePhase::Waiting);
	CHECK(coop.M(0).setsWon == 0 && coop.M(1).setsWon == 0 && coop.M(0).setsLost == 0 && coop.M(1).setsLost == 0 && ctable.streak == 0);
	for (const std::size_t who : {0u, 1u}) {
		auto ack = coop.Make(ActionKind::AcknowledgeTerminal); ack.matchGeneration = generation;
		CHECK(coop.authority.Apply(coop.members[who], ack).accepted);
	}
	CHECK(coop.Act(0, ActionKind::Ready).accepted && coop.Act(1, ActionKind::Ready).accepted);
	CHECK(coop.authority.BeginMatch(0, ctable.p1, ctable.p2, MatchStage::Unsent()).accepted);
	generation = ctable.matchGeneration;
	for (const std::size_t who : {0u, 1u}) {
		auto report = coop.Make(ActionKind::RecordResult);
		report.matchGeneration = generation; report.result = MatchResult::P2Win;
		end = coop.authority.Apply(coop.members[who], report);
		CHECK(end.accepted);
	}
	CHECK(end.events.size() >= 1 && end.events[0].kind == Event::Kind::MatchEnded && end.events[0].result == MatchResult::P2Win);
	CHECK(ctable.lastSet.generation != generation && ctable.score[0] == 0 && ctable.score[1] == 0);
	CHECK(ctable.p1 == coop.members[0] && ctable.p2 == coop.members[1]);
	CHECK(coop.M(0).setsWon == 0 && coop.M(1).setsWon == 0 && coop.M(0).setsLost == 0 && coop.M(1).setsLost == 0 && ctable.streak == 0);

	Room shrink(5);
	shrink.SeatFour();
	CHECK(SetPairPlay(shrink, PairPlay::DuoVsSolo).reason == RejectReason::InvalidRules);
	CHECK(shrink.Act(3, ActionKind::Unqueue).accepted);
	CHECK(SetPairPlay(shrink, PairPlay::DuoVsSolo).accepted && SeatCount(shrink.At()) == 3 &&
		!shrink.At().partners.member[1] && !shrink.At().partners.ready[1]);
	Room grow(5);
	CHECK(grow.SetTeams(Teams::Pairs).accepted && SetPairPlay(grow, PairPlay::CoopTraining).accepted);
	for (std::size_t who = 0; who < 4; ++who) CHECK(grow.Act(who, ActionKind::Queue).accepted);
	CHECK(SeatCount(grow.At()) == 2 && grow.At().queue.size() == 2);
	CHECK(SetPairPlay(grow, PairPlay::Tag).accepted);
	CHECK(SeatCount(grow.At()) == 4 && grow.At().partners.member[0] == grow.members[2] &&
		grow.At().partners.member[1] == grow.members[3] && grow.At().queue.empty());
}

void TestPairPlaySnapshots() {
	Room duo(5);
	CHECK(duo.SetTeams(Teams::Pairs).accepted && SetPairPlay(duo, PairPlay::DuoVsSolo).accepted);
	for (std::size_t who = 0; who < 3; ++who) CHECK(duo.Act(who, ActionKind::Queue).accepted);
	const auto good = nlohmann::json(duo.View());
	const auto read = good.get<Snapshot>();
	CHECK(read.tables[0].rules.pairPlay == PairPlay::DuoVsSolo && SeatCount(read.tables[0]) == 3);
	auto publicCopy = good; publicCopy["server_owned"] = true;
	bool threw = false;
	try { (void)publicCopy.get<Snapshot>(); } catch (const std::exception&) { threw = true; }
	CHECK(threw);
	auto hiddenMember = good; hiddenMember["tables"][0]["partners"]["members"][1] = duo.members[0];
	threw = false;
	try { (void)hiddenMember.get<Snapshot>(); } catch (const std::exception&) { threw = true; }
	CHECK(threw);
	auto hiddenReady = good; hiddenReady["tables"][0]["partners"]["ready"][1] = true;
	threw = false;
	try { (void)hiddenReady.get<Snapshot>(); } catch (const std::exception&) { threw = true; }
	CHECK(threw);
	auto stored = duo.authority.Checkpoint(); stored["snapshot"]["server_owned"] = true;
	RoomAuthority restored("Restored");
	CHECK(!restored.RestoreCheckpoint(stored));
	TournamentBinding binding;
	binding.matchId = "emt_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a12";
	binding.assignmentGeneration = 1;
	binding.bindingRevision = 1;
	binding.gamesToWin = 2;
	binding.fighters[0] = {std::string(64, 'a'), "emb1_aaaa"};
	binding.fighters[1] = {std::string(64, 'b'), "emb1_bbbb"};
	const auto bound = duo.authority.BindTournament(binding);
	CHECK(!bound.accepted && bound.reason == RejectReason::InvalidRules && !duo.View().tournament.Active());
}

// A team pick of `point` with `partner`, as the wire carries it.
wire::ConfirmedCharaConditions TeamPick(int point, int partner) {
	selection::Pick pick;
	pick.fighter = point; pick.ultra = partner;
	wire::ConfirmedCharaConditions chara{};
	selection::ToNative(pick, chara);
	return chara;
}
selection::SeatPayload Colours(std::uint8_t first) {
	std::vector<std::uint8_t> ids;
	for (int i = 0; i < 20; ++i) ids.push_back(static_cast<std::uint8_t>((first + i) % 64));
	selection::SeatPayload payload;
	CHECK(payload.Assign(ids.data(), ids.size()));
	return payload;
}

// Run each roster through the real server: joining, picks, Ready, grants, hash relay and departure.
void TestThroughTheServer(PairPlay play, std::size_t players) {
	const bool watching = play != PairPlay::CoopTraining;
	const auto participants = players + (watching ? 1u : 0u);
	MockTransport* transport = new MockTransport();
	SessionServer server{"custom-room", "build", std::unique_ptr<session::ServerTransport>(transport)};
	std::array<std::uint8_t, 16> roomId{{2}};
	server.EnableMatchAuthorization(roomId, ParticipantRoom::IdentityOf, ParticipantRoom::IncarnationOf);
	server.EnableCustomRooms("Pairs", 16, 4);
	CHECK(server.Listen(0) == 0);
	std::uint64_t actionId = 0;
	const auto step = [&] { CHECK(server.Step() == 0); };
	const auto act = [&](session::Connection connection, ActionKind kind, Teams teams = Teams::Singles) {
		const auto* snapshot = server.RoomSnapshot();
		protocol::RoomActionMessage message;
		message.action.kind = kind; message.action.roomEpoch = snapshot->roomEpoch; message.action.revision = snapshot->revision;
		message.action.tableRevision = snapshot->tables[0].revision; message.action.actionId = ++actionId;
		message.action.rules = snapshot->tables[0].rules; message.action.teams = teams;
		transport->Push(connection, json(message)); step();
	};
	for (session::Connection connection = 1; connection <= participants; ++connection) {
		transport->Push(connection, json(protocol::SessionHelloMsg())); step();
		protocol::SessionJoinRequest request;
		request.username = "player" + std::to_string(connection); request.sidecarHash = "build"; request.port = 30000;
		request.customRooms = true; request.roomProtocol = ProtocolVersion;
		transport->Push(connection, json(request)); step();
	}
	const auto host = server.RoomSnapshot()->host;
	session::Connection hostConnection = 0;
	for (const auto& [connection, member] : server.roomMembers) if (member == host) hostConnection = connection;
	act(hostConnection, ActionKind::SetTeams, Teams::Pairs);
	CHECK(server.RoomSnapshot()->teams == Teams::Pairs && server.RoomSnapshot()->tables[0].teams == Teams::Pairs);
	{
		// Select the layout before seating anyone.
		const auto* snapshot = server.RoomSnapshot();
		protocol::RoomActionMessage message;
		message.action.kind = ActionKind::SetRules; message.action.roomEpoch = snapshot->roomEpoch; message.action.revision = snapshot->revision;
		message.action.tableRevision = snapshot->tables[0].revision; message.action.actionId = ++actionId;
		message.action.rules = snapshot->tables[0].rules; message.action.rules.pairPlay = play;
		transport->Push(hostConnection, json(message)); step();
		CHECK(server.RoomSnapshot()->tables[0].rules.pairPlay == play);
	}
	for (session::Connection connection = 1; connection <= players; ++connection) act(connection, ActionKind::Queue);
	if (watching) act(participants, ActionKind::Watch);
	const auto& table = server.RoomSnapshot()->tables[0];
	CHECK(SeatsFilled(table));
	protocol::PreBattleSetStage stage;
	stage.stageID = selection::StageList()[0].id;
	transport->Push(1, json(stage)); step();
	for (session::Connection connection = 1; connection <= players; ++connection) {
		protocol::PreBattleSetChara pick;
		pick.chara = TeamPick(static_cast<int>(connection), static_cast<int>(connection) + 4);
		pick.seatPayload = Colours(static_cast<std::uint8_t>(connection * 10));
		transport->Push(connection, json(pick)); step();
	}
	const auto& match = server._roomMatchData[0];
	CHECK(match.Fighters() == players && match.partners.size() == players - 2);
	transport->outgoing.clear();
	for (session::Connection connection = 1; connection <= players; ++connection) act(connection, ActionKind::Ready);
	CHECK(table.phase == TablePhase::Playing);
	for (session::Connection connection = 1; connection <= participants; ++connection) {
		json grant, update;
		for (const auto& sent : transport->outgoing) if (sent.first == connection) {
			if (sent.second.at("type") == "game_prepare") grant = sent.second;
			if (sent.second.at("type") == "data_update") update = sent.second;
		}
		CHECK(grant.contains("fighters") == (players > FighterCount));
		CHECK(session::match_topology::ReadFighters(grant, participants) == players);
		CHECK(grant.at("links").size() == session::match_topology::EndsOf(connection - 1, players, participants).size());
		auto data = update.at("matchData").get<protocol::MatchData>();
		const auto lobby = update.at("lobbyData").get<protocol::LobbyData>();
		CHECK(data.Fighters() == players && lobby.pairPlay == play);
		CHECK(update.at("lobbyData").at("members").size() == participants);
		CHECK(protocol::FindMatchProblem(lobby, data) == protocol::MatchProblem::None);
		for (std::size_t seat = 0; seat < data.Fighters(); ++seat) {
			CHECK(data.CharaOf(seat).charaID == static_cast<int>(seat + 1));
			CHECK(data.PayloadOf(seat) == Colours(static_cast<std::uint8_t>((seat + 1) * 10)) && data.DelayOf(seat) == 2);
		}
		if (play == PairPlay::DuoVsSolo) {
			data.chara[1] = data.chara[0]; // an opponent may mirror the point
			CHECK(protocol::FindMatchProblem(lobby, data) == protocol::MatchProblem::None);
		}
		if (play == PairPlay::CoopTraining) data.chara[1] = data.chara[0];
		else data.partners.at(0).chara = data.chara[0];
		CHECK(protocol::FindMatchProblem(lobby, data) == protocol::MatchProblem::Fighter);
	}
	// Start the generation, then relay a checkpoint hash from the last fighter.
	const auto generation = table.matchGeneration;
	const auto ack = [&](session::Connection connection, const char* type, json extra = json::object()) {
		extra["type"] = type; extra["generation"] = generation; transport->Push(connection, extra); step();
	};
	ack(1, "game_prepared", {{"spectators_optional", true}});
	for (session::Connection connection = 2; connection <= participants; ++connection) ack(connection, "game_prepared");
	for (session::Connection connection = 2; connection <= participants; ++connection) ack(connection, "game_ready");
	ack(1, "game_ready", {{"slots", watching ? json::array({players}) : json::array()}});
	for (session::Connection connection = 1; connection <= participants; ++connection)
		CHECK(std::any_of(transport->outgoing.begin(), transport->outgoing.end(), [&](const std::pair<session::Connection, json>& sent) {
			return sent.first == connection && sent.second.at("type") == "game_start"; }));
	transport->outgoing.clear();
	protocol::BattleHashV2 hash;
	hash.frameIdx = 30; hash.overall = 0xabc; hash.fromPlayer = true; hash.parts = {7, 8, 0xFFFFFFFFu};
	transport->Push(static_cast<session::Connection>(players), json(hash)); step();
	std::size_t relayed = 0;
	for (const auto& sent : transport->outgoing) {
		if (sent.second.at("type") != "battle_hash") continue;
		CHECK(sent.first != players);
		if (players > FighterCount) CHECK(sent.second.at("fromSlot") == players - 1);
		else CHECK(!sent.second.contains("fromSlot"));
		CHECK(sent.second.get<protocol::BattleHashV2>().parts == hash.parts);
		++relayed;
	}
	CHECK(relayed == participants - 1);
	// A fighter leaves mid-game: no result, the others seated and not Ready.
	act(2, ActionKind::Leave);
	CHECK(table.phase == TablePhase::Idle && table.score[0] == 0 && table.score[1] == 0 && !table.p2);
	for (int seat = 0; seat < SeatCount(table); ++seat)
		if (seat != 1) CHECK(Seat(table, seat).member && !Seat(table, seat).ready);
}

// The room client keeps each stamped sender's hashes apart, and a match of two's where it always did.
void TestClientKeysHashesBySender() {
	SessionClient::Callbacks callbacks = {};
	callbacks.OnError = [](SessionClient::ErrorType, SessionClient*, const SessionClient::Callbacks&) {};
	std::string name = "player1";
	SessionClient client(callbacks, "build", 30000, name);
	auto* transport = new test::MockClient();
	CHECK(client.Connect(std::unique_ptr<session::ClientTransport>(transport), false) == 0);
	transport->state = session::ConnectionState::Connected;
	CHECK(client.Step() == 0);
	protocol::BattleHashV2 hash;
	hash.frameIdx = 60; hash.overall = 1;
	transport->Push(json(hash));
	for (int slot : {1, 2}) { json stamped = hash; stamped["fromSlot"] = slot; stamped["overall"] = 10 + slot; transport->Push(stamped); }
	json foreign = hash; foreign["fromSlot"] = 9; transport->Push(foreign);
	// A sender's part sums come with its hash; a list out of bounds drops the message.
	protocol::BattleHashV2 withParts = hash;
	withParts.frameIdx = 90; withParts.parts = {1, 2, 3};
	json stampedParts = withParts; stampedParts["fromSlot"] = 1; transport->Push(stampedParts);
	json tooMany = hash; tooMany["frameIdx"] = 120; tooMany["parts"] = std::vector<std::uint32_t>(protocol::BattleHashV2::MaxParts + 1, 0);
	transport->Push(tooMany);
	json wide = hash; wide["frameIdx"] = 150; wide["parts"] = json::array({std::uint64_t{1} << 32}); transport->Push(wide);
	CHECK(client.Step() == 0);
	CHECK(client.pendingRemoteHashes.size() == 1 && client.pendingRemoteHashes.at(60).overall == 1);
	CHECK(client.pendingRemoteHashes.at(60).parts.empty());
	CHECK(client.pendingSlotHashes.size() == 2 && client.pendingSlotHashes.at(2).at(60).overall == 12);
	CHECK(client.pendingSlotHashes.at(1).at(90).parts == withParts.parts);
}

// `canProbe` follows the table's layout opponent, not the seat-0/1 fields: a
// DuoVsSolo partner faces the solo even with seat 0 empty; a four-seat partner
// has no opponent while the opposite partner is empty; Co-op Training has no
// opponent to check against.
void TestLayoutGates() {
	struct Case { Teams teams; PairPlay play; int localSeat; bool occupied[4]; bool expected; };
	const Case cases[] = {
		{Teams::Pairs, PairPlay::DuoVsSolo, 2, {false, true, true, false}, true},
		{Teams::Pairs, PairPlay::DuoVsSolo, 0, {true, true, true, false}, true},
		{Teams::Pairs, PairPlay::Tag, 2, {true, true, true, false}, false},
		{Teams::Pairs, PairPlay::Tag, 2, {true, true, true, true}, true},
		{Teams::Pairs, PairPlay::CoopTraining, 0, {true, true, false, false}, false},
		{Teams::Singles, PairPlay::Scramble, 0, {true, true, false, false}, true},
		{Teams::Singles, PairPlay::Scramble, 0, {true, false, false, false}, false},
	};
	for (const auto& c : cases) {
		sf4e::test::RuntimeRoom r;
		Snapshot snapshot;
		snapshot.roomEpoch = 71; snapshot.revision = 3; snapshot.name = "Layout";
		snapshot.capacity = 8; snapshot.host = 1; snapshot.teams = c.teams;
		snapshot.tableCount = 1; snapshot.localMember = 1;
		for (std::size_t i = 0; i < snapshot.tables.size(); ++i) {
			snapshot.tables[i].id = static_cast<std::uint8_t>(i);
			snapshot.tables[i].teams = c.teams;
		}
		Table& t = snapshot.tables[0];
		t.rules.pairPlay = c.play; t.phase = TablePhase::Waiting;
		for (int seat = 0; seat < 4; ++seat) {
			if (!c.occupied[seat]) continue;
			const MemberId id = seat == c.localSeat ? 1 : static_cast<MemberId>(10 + seat);
			SeatAt(t, seat).member = id;
			Member member; member.id = id; member.name = id == 1 ? "Local" : "Peer";
			member.table = 0; member.seat = static_cast<std::int8_t>(seat); member.status = MemberStatus::Seated;
			snapshot.members.push_back(member);
		}
		r.Snapshot(snapshot);
		CHECK_MSG(sf4e::NetplayFacade::internal::CurrentGates().canProbe == c.expected,
			"teams %d play %d seat %d", static_cast<int>(c.teams), static_cast<int>(c.play), c.localSeat);
	}
	std::printf("TestLayoutGates passed\n");
}
}

int main() {
	CHECK(ember::Catalog().validPair != nullptr);
	TestOffered();
	TestCreatedAsPairs();
	TestPointsForBothFighters();
	TestPublicRoomOfPairs();
	TestCreatorMakesItPairs();
	TestSeatsAndReady();
	TestResultAndSets();
	TestLeaveMidGame();
	TestPartnerLeavingEndsTheLeadsReady();
	TestWire();
	TestPairPlayWire();
	TestPairPlayNeedsPairs();
	TestLayoutFacts();
	TestPrivatePairLayouts();
	TestPairPlaySnapshots();
	TestThroughTheServer(PairPlay::Tag, 4);
	TestThroughTheServer(PairPlay::DuoVsSolo, 3);
	TestThroughTheServer(PairPlay::CoopTraining, 2);
	TestClientKeysHashesBySender();
	TestLayoutGates();
	if (TEST_FAILURES()) { std::printf("%d failures\n", TEST_FAILURES()); return 1; }
	std::printf("Room pair tables passed.\n");
	return 0;
}
