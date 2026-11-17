// First-to-N sets and seat rotation at a room table.
#include "room_authority_support.hxx"
#include "../common/RematchInput.hxx"

#include <vector>

static void SetRules(RoomAuthority& authority, MemberId host, SetFormat format, RotationMode rotation) {
	Action rules = TableAction(authority, host, 0, ActionKind::SetRules);
	rules.rules.format = format;
	rules.rules.rotation = rotation;
	EXPECT(authority.Apply(host, rules).accepted);
}

static void QueueAll(RoomAuthority& authority, std::initializer_list<MemberId> members) {
	for (const auto member : members) EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Queue)).accepted);
}

// Both seated fighters ready, the game runs, ends with `result`, and every
// recipient acknowledges it. Returns the game's generation.
static std::uint64_t Play(RoomAuthority& authority, MatchResult result) {
	const auto seated = authority.SnapshotView().tables[0];
	for (const auto member : {seated.p1, seated.p2}) EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Ready)).accepted);
	EXPECT(authority.BeginMatch(0, seated.p1, seated.p2).accepted);
	const auto generation = authority.SnapshotView().tables[0].matchGeneration;
	// The rotation is the one SeatsAfterSet predicts for the post-match prompt.
	const auto predicted = SeatsAfterSet(authority.SnapshotView(), authority.SnapshotView().tables[0], GameRef{generation, 0}, result);
	EXPECT(authority.EndMatch(0, generation, result).accepted);
	const auto& after = authority.SnapshotView().tables[0];
	EXPECT(predicted == std::make_pair(MemberId(0), MemberId(0)) || predicted == std::make_pair(after.p1, after.p2));
	for (const auto member : authority.TerminalMembers(0, generation)) {
		Action acknowledgment = TableAction(authority, member, 0, ActionKind::AcknowledgeTerminal);
		acknowledgment.matchGeneration = generation;
		EXPECT(authority.Apply(member, acknowledgment).accepted);
	}
	return generation;
}

static bool Queued(const Table& table, MemberId member) {
	return std::find(table.queue.begin(), table.queue.end(), member) != table.queue.end();
}

// King of the hill: the winner keeps the seat, the loser goes to the back of the
// queue and the next queued player sits down. A spectator who never queued is
// never given a seat.
static void TestWinnerStays() {
	RoomAuthority authority("Hill", 8, 1);
	const MemberId host = Join(authority, 0, true);
	const MemberId a = Join(authority, 1), b = Join(authority, 2), c = Join(authority, 3), watcher = Join(authority, 4);
	QueueAll(authority, {a, b, c});
	EXPECT(authority.Apply(watcher, TableAction(authority, watcher, 0, ActionKind::Watch)).accepted);
	SetRules(authority, host, SetFormat::Ft2, RotationMode::WinnerStays);
	Play(authority, MatchResult::P1Win);
	Play(authority, MatchResult::P2Win);
	{
		const auto& t = authority.SnapshotView().tables[0];
		EXPECT(t.p1 == a && t.p2 == b && t.score[0] == 1 && t.score[1] == 1 && t.lastSet.generation == 0);
	}
	const auto decider = Play(authority, MatchResult::P1Win);
	{
		const auto& t = authority.SnapshotView().tables[0];
		EXPECT(t.p1 == a && t.p2 == c);
		EXPECT(t.queue == std::vector<MemberId>{b});
		EXPECT(t.score[0] == 0 && t.score[1] == 0);
		EXPECT(t.lastSet.generation == decider && t.lastSet.p1 == a && t.lastSet.p2 == b);
		EXPECT(t.lastSet.score[0] == 2 && t.lastSet.score[1] == 1 && t.lastSet.Winner() == a && t.lastSet.Loser() == b);
		EXPECT(t.streakHolder == a && t.streak == 1);
		EXPECT(!Queued(t, watcher) && t.p1 != watcher && t.p2 != watcher);
		EXPECT(t.phase == TablePhase::Waiting);
	}
	EXPECT(StatusOf(authority, b) == MemberStatus::Queued);
	EXPECT(StatusOf(authority, c) == MemberStatus::Seated);
	// The king wins again: the challenger goes to the back and b is up next.
	Play(authority, MatchResult::P1Win);
	Play(authority, MatchResult::P1Win);
	{
		const auto& t = authority.SnapshotView().tables[0];
		EXPECT(t.p1 == a && t.p2 == b && t.queue == std::vector<MemberId>{c});
		EXPECT(t.streakHolder == a && t.streak == 2);
	}
	// The challenger takes the hill: the streak moves with the win.
	Play(authority, MatchResult::P2Win);
	Play(authority, MatchResult::P2Win);
	{
		const auto& t = authority.SnapshotView().tables[0];
		EXPECT(t.p1 == c && t.p2 == b && t.queue == std::vector<MemberId>{a});
		EXPECT(t.streakHolder == b && t.streak == 1);
	}
	EXPECT(!Queued(authority.SnapshotView().tables[0], watcher));
}

static void TestLoserStaysAndBothRotate() {
	{
		RoomAuthority authority("Loser", 8, 1);
		const MemberId host = Join(authority, 0, true);
		const MemberId a = Join(authority, 1), b = Join(authority, 2), c = Join(authority, 3);
		QueueAll(authority, {a, b, c});
		SetRules(authority, host, SetFormat::Ft1, RotationMode::LoserStays);
		Play(authority, MatchResult::P1Win);
		const auto& t = authority.SnapshotView().tables[0];
		EXPECT(t.p1 == c && t.p2 == b && t.queue == std::vector<MemberId>{a});
		// The winner left the seat, so there is no streak to carry.
		EXPECT(t.streakHolder == 0 && t.streak == 0);
		EXPECT(t.lastSet.Winner() == a);
	}
	{
		RoomAuthority authority("Both", 8, 1);
		const MemberId host = Join(authority, 0, true);
		const MemberId a = Join(authority, 1), b = Join(authority, 2), c = Join(authority, 3), d = Join(authority, 4);
		QueueAll(authority, {a, b, c, d});
		SetRules(authority, host, SetFormat::Ft1, RotationMode::BothRotate);
		Play(authority, MatchResult::P2Win);
		const auto& t = authority.SnapshotView().tables[0];
		EXPECT(t.p1 == c && t.p2 == d);
		// Winner first, then loser.
		EXPECT((t.queue == std::vector<MemberId>{b, a}));
	}
	{
		// Both rotate with one player queued: the winner is next in line after them.
		RoomAuthority authority("Short", 8, 1);
		const MemberId host = Join(authority, 0, true);
		const MemberId a = Join(authority, 1), b = Join(authority, 2), c = Join(authority, 3);
		QueueAll(authority, {a, b, c});
		SetRules(authority, host, SetFormat::Ft1, RotationMode::BothRotate);
		Play(authority, MatchResult::P1Win);
		const auto& t = authority.SnapshotView().tables[0];
		EXPECT(t.p1 == c && t.p2 == a && t.queue == std::vector<MemberId>{b});
	}
}

// With nobody queued the same two start a new set. Draws never end one, and an
// open-ended table never rotates.
static void TestEmptyQueueDrawsAndNoSetLength() {
	RoomAuthority authority("Pair", 8, 1);
	const MemberId host = Join(authority, 0, true);
	const MemberId a = Join(authority, 1), b = Join(authority, 2);
	QueueAll(authority, {a, b});
	SetRules(authority, host, SetFormat::Ft1, RotationMode::WinnerStays);
	Play(authority, MatchResult::Draw);
	EXPECT(authority.SnapshotView().tables[0].lastSet.generation == 0);
	Play(authority, MatchResult::Abort);
	EXPECT(authority.SnapshotView().tables[0].lastSet.generation == 0);
	const auto decider = Play(authority, MatchResult::P2Win);
	{
		const auto& t = authority.SnapshotView().tables[0];
		EXPECT(t.p1 == a && t.p2 == b && t.queue.empty());
		EXPECT(t.score[0] == 0 && t.score[1] == 0 && t.lastSet.generation == decider && t.lastSet.Winner() == b);
		EXPECT(t.streakHolder == b && t.streak == 1);
	}
	Play(authority, MatchResult::P2Win);
	EXPECT(authority.SnapshotView().tables[0].streak == 2);
	SetRules(authority, host, SetFormat::Unlimited, RotationMode::WinnerStays);
	for (int game = 0; game < 3; ++game) Play(authority, MatchResult::P1Win);
	const auto& t = authority.SnapshotView().tables[0];
	EXPECT(t.p1 == a && t.p2 == b && t.score[0] == 3 && t.streak == 0);
}

// A different set length or rotation starts a new set; other rules keep it.
static void TestRulesChangeStartsANewSet() {
	RoomAuthority authority("Rules", 8, 1);
	const MemberId host = Join(authority, 0, true);
	const MemberId a = Join(authority, 1), b = Join(authority, 2);
	QueueAll(authority, {a, b});
	SetRules(authority, host, SetFormat::Ft3, RotationMode::WinnerStays);
	Play(authority, MatchResult::P1Win);
	Action rounds = TableAction(authority, host, 0, ActionKind::SetRules);
	rounds.rules = authority.SnapshotView().tables[0].rules;
	rounds.rules.roundCount = 5;
	EXPECT(authority.Apply(host, rounds).accepted);
	EXPECT(authority.SnapshotView().tables[0].score[0] == 1);
	SetRules(authority, host, SetFormat::Ft2, RotationMode::WinnerStays);
	EXPECT(authority.SnapshotView().tables[0].score[0] == 0);
	EXPECT(authority.SnapshotView().tables[0].rules.format == SetFormat::Ft2);
	// Every first to 1 through 10 is a set length (best of 7 included); 11 is not.
	SetRules(authority, host, SetFormat::Ft4, RotationMode::WinnerStays);
	SetRules(authority, host, SetFormat::Ft10, RotationMode::WinnerStays);
	EXPECT(authority.SnapshotView().tables[0].rules.format == SetFormat::Ft10);
	{
		Action longer = TableAction(authority, host, 0, ActionKind::SetRules);
		longer.rules.format = static_cast<SetFormat>(MaxSetLength + 1);
		EXPECT(!authority.Apply(host, longer).accepted);
		EXPECT(authority.SnapshotView().tables[0].rules.format == SetFormat::Ft10);
	}
	SetRules(authority, host, SetFormat::Ft2, RotationMode::LoserStays);
	EXPECT(authority.SnapshotView().tables[0].rules.rotation == RotationMode::LoserStays);
	// Rules a room was created with are kept, not reset to an open table.
	Rules defaults;
	defaults.format = SetFormat::Ft5;
	defaults.rotation = RotationMode::BothRotate;
	RoomAuthority created("Created", 8, 1, defaults);
	EXPECT(created.SnapshotView().tables[1].rules.format == SetFormat::Ft5);
	EXPECT(created.SnapshotView().tables[1].rules.rotation == RotationMode::BothRotate);
}

// The fighter rotated out still owns the game's receipt: a retried result is
// answered from it and its acknowledgement still counts.
static void TestRotatedFighterKeepsItsReceipt() {
	RoomAuthority authority("Receipt", 8, 1);
	const MemberId host = Join(authority, 0, true);
	const MemberId a = Join(authority, 1), b = Join(authority, 2), c = Join(authority, 3);
	QueueAll(authority, {a, b, c});
	SetRules(authority, host, SetFormat::Ft1, RotationMode::WinnerStays);
	for (const auto member : {a, b}) EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Ready)).accepted);
	EXPECT(authority.BeginMatch(0, a, b).accepted);
	const auto generation = authority.SnapshotView().tables[0].matchGeneration;
	for (const auto member : {a, b}) {
		Action report = TableAction(authority, member, 0, ActionKind::RecordResult);
		report.matchGeneration = generation;
		report.result = MatchResult::P1Win;
		EXPECT(authority.Apply(member, report).accepted);
	}
	EXPECT(authority.SnapshotView().tables[0].p2 == c);
	Action retry = TableAction(authority, b, 0, ActionKind::RecordResult);
	retry.matchGeneration = generation;
	retry.result = MatchResult::P1Win;
	retry.actionId += 50;
	const auto replay = authority.Apply(b, retry);
	EXPECT(replay.accepted && replay.terminalReplay);
	EXPECT(authority.SnapshotView().tables[0].lastSet.score[0] == 1);
	const auto acknowledge = [&](MemberId member) {
		Action acknowledgment = TableAction(authority, member, 0, ActionKind::AcknowledgeTerminal);
		acknowledgment.matchGeneration = generation;
		EXPECT(authority.Apply(member, acknowledgment).accepted);
	};
	// The next game waits for both of the last game's fighters, the one who
	// left the seat included.
	acknowledge(a); acknowledge(c);
	EXPECT(authority.Apply(a, TableAction(authority, a, 0, ActionKind::Ready)).accepted);
	EXPECT(!authority.Apply(c, TableAction(authority, c, 0, ActionKind::Ready)).accepted);
	acknowledge(b);
	EXPECT(authority.Apply(c, TableAction(authority, c, 0, ActionKind::Ready)).accepted);
	EXPECT(authority.BeginMatch(0, a, c).accepted);
	// The rotated fighter waits in the queue and watches the next game.
	const auto& t = authority.SnapshotView().tables[0];
	EXPECT(Queued(t, b) && std::find(t.spectators.begin(), t.spectators.end(), b) != t.spectators.end());
}

// The set record and streak survive a checkpoint and the wire, and a member
// who left is dropped from them.
static void TestSetHistoryOnTheWire() {
	RoomAuthority authority("Wire", 8, 1);
	const MemberId host = Join(authority, 0, true);
	const MemberId a = Join(authority, 1), b = Join(authority, 2), c = Join(authority, 3);
	QueueAll(authority, {a, b, c});
	SetRules(authority, host, SetFormat::Ft1, RotationMode::WinnerStays);
	const auto decider = Play(authority, MatchResult::P1Win);
	RoomAuthority restored("Restored");
	EXPECT(restored.RestoreCheckpoint(authority.Checkpoint()));
	{
		const auto& t = restored.SnapshotView().tables[0];
		EXPECT(t.lastSet.generation == decider && t.lastSet.p1 == a && t.lastSet.p2 == b && t.lastSet.score[0] == 1);
		EXPECT(t.streakHolder == a && t.streak == 1 && t.rules.format == SetFormat::Ft1);
	}
	const nlohmann::json wire = authority.SnapshotView();
	EXPECT(wire.at("protocol_version").get<int>() == static_cast<int>(ProtocolVersion));
	// A set the battle's first game ended names no game, so the wire is as it was.
	EXPECT(!wire.at("tables").at(0).at("last_set").contains("game"));
	Snapshot read = wire.get<Snapshot>();
	EXPECT(read.tables[0].lastSet.Winner() == a && read.tables[0].streak == 1);
	auto departed = wire;
	auto& members = departed["members"];
	members.erase(std::remove_if(members.begin(), members.end(), [&](const nlohmann::json& m) { return m.at("id").get<MemberId>() == a; }), members.end());
	departed["tables"][0]["p1"] = std::uint64_t(0);
	read = departed.get<Snapshot>();
	EXPECT(read.tables[0].lastSet.p1 == 0 && read.tables[0].lastSet.p2 == b);
	EXPECT(read.tables[0].streakHolder == 0 && read.tables[0].streak == 0);
	// Leaving the room clears the record and ends the streak.
	EXPECT(authority.Leave(a).accepted);
	const auto& t = authority.SnapshotView().tables[0];
	EXPECT(t.lastSet.p1 == 0 && t.streakHolder == 0 && t.streak == 0);
}

// Games played in place in one battle (an instant rematch) report into the
// match that started it: each counts at once, the match stays open for its
// spectators, and the last one ends it.
static void TestGamesPlayedInPlace() {
	RoomAuthority authority("Rematch", 8, 1);
	const MemberId host = Join(authority, 0, true);
	const MemberId a = Join(authority, 1), b = Join(authority, 2);
	QueueAll(authority, {a, b});
	SetRules(authority, host, SetFormat::Ft3, RotationMode::WinnerStays);
	for (const auto member : {a, b}) CHECK(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Ready)).accepted);
	CHECK(authority.BeginMatch(0, a, b).accepted);
	const auto generation = authority.SnapshotView().tables[0].matchGeneration;
	const auto report = [&](MemberId member, unsigned game, bool continued, MatchResult result) {
		Action action = TableAction(authority, member, 0, ActionKind::RecordResult);
		action.matchGeneration = generation; action.game = game; action.continued = continued; action.result = result;
		return authority.Apply(member, action);
	};
	CHECK(report(a, 0, true, MatchResult::P1Win).accepted);
	const auto scored = report(b, 0, true, MatchResult::P1Win);
	CHECK(scored.accepted && scored.events.empty());
	{
		const auto& t = authority.SnapshotView().tables[0];
		CHECK(t.phase == TablePhase::Playing && t.matchGeneration == generation && !t.resultPending);
		CHECK(t.score[0] == 1 && t.score[1] == 0);
	}
	// A late retry of a counted game counts nothing again.
	CHECK(report(a, 0, true, MatchResult::P1Win).reason == RejectReason::DuplicateResult);
	CHECK(authority.SnapshotView().tables[0].score[0] == 1);
	// One side's battle closed instead: the match ends with this game.
	CHECK(report(b, 1, true, MatchResult::P2Win).accepted);
	CHECK(report(a, 1, false, MatchResult::P2Win).accepted);
	const auto& t = authority.SnapshotView().tables[0];
	CHECK(t.phase == TablePhase::Waiting && t.score[0] == 1 && t.score[1] == 1);
	CHECK(!authority.TerminalMembers(0, generation).empty());
}

// A set's last game that goes on in place starts the next set in the same
// battle: the room records the set and keeps the pair seated and the match
// live. Whoever queued during it sits at that set's end; a continuation whose
// next set would swap the sides ends the match as ever.
static void TestSetGoesOnInPlace() {
	RoomAuthority authority("Sets", 8, 1);
	const MemberId host = Join(authority, 0, true);
	const MemberId a = Join(authority, 1), b = Join(authority, 2), c = Join(authority, 3);
	QueueAll(authority, {a, b});
	SetRules(authority, host, SetFormat::Ft1, RotationMode::BothRotate);
	for (const auto member : {a, b}) CHECK(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Ready)).accepted);
	CHECK(authority.BeginMatch(0, a, b).accepted);
	const auto generation = authority.SnapshotView().tables[0].matchGeneration;
	const auto report = [&](MemberId member, unsigned game, bool continued, MatchResult result) {
		Action action = TableAction(authority, member, 0, ActionKind::RecordResult);
		action.matchGeneration = generation; action.game = game; action.continued = continued; action.result = result;
		return authority.Apply(member, action);
	};
	CHECK(report(a, 0, true, MatchResult::P1Win).accepted);
	CHECK(report(b, 0, true, MatchResult::P1Win).accepted);
	{
		const auto& t = authority.SnapshotView().tables[0];
		CHECK(t.phase == TablePhase::Playing && t.matchGeneration == generation && t.p1 == a && t.p2 == b && t.queue.empty());
		CHECK(t.score[0] == 0 && t.score[1] == 0);
		CHECK(t.lastSet.EndedBy({generation, 0}) && t.lastSet.Winner() == a && t.lastSet.score[0] == 1);
		CHECK(t.streakHolder == a && t.streak == 1);
		CHECK(authority.TerminalMembers(0, generation).empty());
	}
	// c queues while the next set already plays: it goes on, c waits for its end.
	CHECK(authority.Apply(c, TableAction(authority, c, 0, ActionKind::Queue)).accepted);
	CHECK(report(b, 1, true, MatchResult::P1Win).accepted);
	CHECK(report(a, 1, true, MatchResult::P1Win).accepted);
	{
		const auto& t = authority.SnapshotView().tables[0];
		CHECK(t.phase == TablePhase::Playing && t.p1 == a && t.p2 == b && t.queue == std::vector<MemberId>{c});
		CHECK(t.lastSet.EndedBy({generation, 1}) && t.streak == 2);
		// The set's game is on the wire and in the checkpoint.
		const nlohmann::json wire = authority.SnapshotView();
		CHECK(wire.at("tables").at(0).at("last_set").at("game").get<int>() == 1);
		RoomAuthority restored("Restored");
		CHECK(restored.RestoreCheckpoint(authority.Checkpoint()) && restored.SnapshotView().tables[0].lastSet.EndedBy({generation, 1}));
	}
	// P2 wins the third set: both rotating would seat P2 first, so the match ends
	// with this game and the table rotates, c first.
	CHECK(report(a, 2, true, MatchResult::P2Win).accepted);
	CHECK(report(b, 2, true, MatchResult::P2Win).accepted);
	const auto& t = authority.SnapshotView().tables[0];
	CHECK(t.phase == TablePhase::Waiting && t.lastSet.EndedBy({generation, 2}) && t.lastSet.Winner() == b);
	CHECK(t.p1 == c && t.p2 == b && t.queue == std::vector<MemberId>{a});
	CHECK(!authority.TerminalMembers(0, generation).empty());
}

// One battle can play several sets in place, so the set the room recorded is
// the one game `game` of the battle ended, not every game of its generation.
static void TestStandingKeysTheSetByGame() {
	Snapshot snapshot;
	auto& table = snapshot.tables[0];
	table.rules.format = SetFormat::Ft2;
	table.matchGeneration = 7; table.phase = TablePhase::Playing;
	table.p1 = 1; table.p2 = 2;
	table.lastSet.generation = 7; table.lastSet.game = 2; table.lastSet.p1 = 1; table.lastSet.p2 = 2;
	table.lastSet.score[0] = 2; table.lastSet.score[1] = 1;
	auto standing = StandingAfter(snapshot, table, GameRef{7, 2}, MatchResult::P1Win);
	EXPECT(standing.over && standing.score[0] == 2 && standing.score[1] == 1);
	// The next set's first game, in the same battle: 1-0, not the old set's end.
	standing = StandingAfter(snapshot, table, GameRef{7, 3}, MatchResult::P1Win);
	EXPECT(!standing.over && standing.score[0] == 1 && standing.score[1] == 0);
	EXPECT(KeepsSeatAfterGame(snapshot, table, GameRef{7, 3}, MatchResult::P1Win, 2));
	EXPECT(table.lastSet.EndedBy({7, 2}) && !table.lastSet.EndedBy({7, 3}) && table.lastSet.Ended() != (GameRef{7, 3}));
}

// The offer is read again every frame over the WIN (ReadRuntimeMatchInput asks
// rematch::Due): a member who queues before both Rematch bits ended it takes
// the set point's offer back, that fighter's bits stop, and the WIN runs out
// as ever.
static void TestQueueOverTheWinTakesTheOfferBack() {
	using namespace sf4e::rematch;
	Snapshot snapshot;
	auto& table = snapshot.tables[0];
	table.rules.format = SetFormat::Ft2;
	table.p1 = 1; table.p2 = 2; table.score[0] = 1; table.matchGeneration = 7; table.phase = TablePhase::Playing;
	const GameRef game{7, 0};
	const auto due = [&] { return Due(true, true, false, false, RematchGoesOnInPlace(RematchLeads(snapshot, table, game, MatchResult::P1Win))); };
	EXPECT(due() && Decide(LocalBits(due(), true, 0), ChoiceBit) == Win::End);
	table.queue.push_back(3);
	EXPECT(!due() && LocalBits(due(), true, 0) == 0 && Decide(LocalBits(due(), true, 0), ChoiceBit) == Win::Run);
	// Every other reason not to ride in the inputs holds as before.
	EXPECT(Due(true, true, false, false, true) && !Due(false, true, false, false, true) && !Due(true, false, false, false, true));
	EXPECT(!Due(true, true, true, false, true) && !Due(true, true, false, true, true));
}

int main() {
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	try {
		TestWinnerStays();
		TestLoserStaysAndBothRotate();
		TestEmptyQueueDrawsAndNoSetLength();
		TestRulesChangeStartsANewSet();
		TestRotatedFighterKeepsItsReceipt();
		TestSetHistoryOnTheWire();
		TestGamesPlayedInPlace();
		TestSetGoesOnInPlace();
		TestStandingKeysTheSetByGame();
		TestQueueOverTheWinTakesTheOfferBack();
	} catch (const std::exception& error) {
		std::printf("room sets threw: %s\n", error.what());
		return 1;
	}
	if (TEST_FAILURES()) std::printf("%d room set check(s) failed\n", TEST_FAILURES());
	else std::printf("room sets: ok\n");
	return TEST_EXIT_CODE();
}
