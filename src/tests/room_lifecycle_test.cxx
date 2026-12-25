#include "room_authority_support.hxx"
#include "../netplay/ParkedIntent.hxx"
#include "../common/MatchTelemetry.hxx"

static void TestQueueWatchAndReplay() {
	RoomAuthority authority("Roster", 8, 1);
	const MemberId host = Join(authority, 0, true);
	const MemberId p1 = Join(authority, 1);
	const MemberId p2 = Join(authority, 2);
	const MemberId p3 = Join(authority, 3);
	const MemberId p4 = Join(authority, 4);
	for (const auto member : {p1, p2, p3, p4}) EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Queue)).accepted);
	const auto queued = authority.SnapshotView().tables[0];
	for (const auto member : {queued.p1, queued.p2}) EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Ready)).accepted);
	EXPECT(authority.BeginMatch(0, queued.p1, queued.p2).accepted);
	const auto playing = authority.SnapshotView().tables[0];
	EXPECT(playing.queue.size() == 2 && playing.spectators.size() == 2);
	const auto generation = playing.matchGeneration;
	Action exactGeneration = TableAction(authority, p3, 0, ActionKind::Unwatch);
	exactGeneration.matchGeneration = generation;
	exactGeneration.tableRevision = playing.revision - 1; // stale UI revision, current native generation
	EXPECT(authority.Apply(p3, exactGeneration).accepted);
	Action staleGeneration = TableAction(authority, p4, 0, ActionKind::Unwatch);
	staleGeneration.matchGeneration = generation + 1;
	EXPECT(!authority.Apply(p4, staleGeneration).accepted);
	EXPECT(authority.EndMatch(0, playing.matchGeneration, MatchResult::P1Win).accepted);
	const auto rematched = authority.SnapshotView().tables[0];
	EXPECT(rematched.p1 == p1 && rematched.p2 == p2 && rematched.score[0] == 1);
	const auto terminalCheckpoint = authority.Checkpoint();
	EXPECT(terminalCheckpoint.at("terminal_receipts").at(0).at("recipients").size() == 4);
	Action spectatorAck = TableAction(authority, p3, 0, ActionKind::AcknowledgeTerminal);
	spectatorAck.matchGeneration = playing.matchGeneration;
	EXPECT(authority.Apply(p3, spectatorAck).accepted);
	EXPECT(std::find(rematched.queue.begin(), rematched.queue.end(), p3) != rematched.queue.end());
	Action stop = TableAction(authority, p2, 0, ActionKind::Unqueue);
	EXPECT(authority.Apply(p2, stop).accepted);
	const auto rotated = authority.SnapshotView().tables[0];
	EXPECT(rotated.p2 == p3 && std::find(rotated.queue.begin(), rotated.queue.end(), p3) == rotated.queue.end());
	EXPECT(rotated.score[0] == 0 && rotated.score[1] == 0);
	Action replay = TableAction(authority, host, 0, ActionKind::Chat);
	replay.text = "replay-safe";
	replay.actionId = 9001;
	const auto first = authority.Apply(host, replay);
	const auto revision = authority.SnapshotView().revision;
	const auto repeat = authority.Apply(host, replay);
	EXPECT(first.accepted && repeat.accepted && authority.SnapshotView().revision == revision && repeat.events.empty());

	// A seated fighter cannot silently join another table as a watcher.
	Action watch = TableAction(authority, rotated.p2, 1, ActionKind::Watch);
	const auto before = authority.SnapshotCopy();
	EXPECT(!authority.Apply(rotated.p2, watch).accepted);
	EXPECT(authority.SnapshotView().revision == before.revision);
}

static void TestQueueTakesAskedSeatAndEndsWatching() {
	RoomAuthority authority("Seats", 8, 5);
	Join(authority, 0, true);
	const auto first = Join(authority, 1), second = Join(authority, 2), watcher = Join(authority, 3);
	const auto queue = [&](MemberId member, std::uint8_t table, int seat) {
		auto action = TableAction(authority, member, table, ActionKind::Queue);
		action.seat = static_cast<std::int8_t>(seat);
		return authority.Apply(member, action).accepted;
	};
	EXPECT(queue(first, 0, 1));
	EXPECT(authority.SnapshotView().tables[0].p2 == first && authority.SnapshotView().tables[0].p1 == 0);
	// The asked-for seat is taken: refused, never swapped for the other one.
	EXPECT(!queue(second, 0, 1));
	EXPECT(authority.SnapshotView().tables[0].p1 == 0 && authority.SnapshotView().tables[0].queue.empty());
	EXPECT(queue(second, 0, 0));
	EXPECT(authority.SnapshotView().tables[0].p1 == second);
	// A watcher sits down straight from watching, and stops watching.
	EXPECT(authority.Apply(watcher, TableAction(authority, watcher, 0, ActionKind::Watch)).accepted);
	EXPECT(queue(watcher, 1, 0));
	const auto& tables = authority.SnapshotView().tables;
	EXPECT(tables[1].p1 == watcher && tables[0].spectators.empty() && tables[0].watchingNext.empty());
}

// A host, fighters a and b at table 0 with the next player q queued behind them,
// and w watching. A game is under way: q is listed as a spectator of it, and w
// asked to watch the next one.
struct LiveTable {
	RoomAuthority authority{"Live table", 8, 5};
	MemberId host = 0, a = 0, b = 0, q = 0, w = 0;
	std::uint64_t generation = 0;
	LiveTable() {
		host = Join(authority, 0, true); a = Join(authority, 1); b = Join(authority, 2);
		q = Join(authority, 3); w = Join(authority, 4);
		for (const auto member : {a, b, q}) EXPECT(Do(member, ActionKind::Queue).accepted);
		for (const auto member : {a, b}) EXPECT(Do(member, ActionKind::Ready).accepted);
		EXPECT(authority.BeginMatch(0, a, b).accepted);
		generation = table().matchGeneration;
		EXPECT(Do(w, ActionKind::Watch).accepted);
	}
	Result Do(MemberId member, ActionKind kind) { return authority.Apply(member, TableAction(authority, member, 0, kind)); }
	const Table& table() const { return authority.SnapshotView().tables[0]; }
	const Member& member(MemberId id) const {
		const auto& members = authority.SnapshotView().members;
		return *std::find_if(members.begin(), members.end(), [id](const Member& value) { return value.id == id; });
	}
	bool Has(const std::vector<MemberId>& list, MemberId id) const { return std::find(list.begin(), list.end(), id) != list.end(); }
	void Acknowledge(MemberId id, std::uint64_t forGeneration) {
		Action ack = TableAction(authority, id, 0, ActionKind::AcknowledgeTerminal);
		ack.matchGeneration = forGeneration;
		EXPECT(authority.Apply(id, ack).accepted);
	}
};

// A fighter who leaves, or is kicked, mid-game ends that game for everyone: the
// watcher who asked for the next game joins it, the survivor's delay unlocks
// and the old spectators stop reading as watching.
static void TestFighterDepartureClosesTheGame() {
	for (int how = 0; how < 3; ++how) {
		LiveTable live;
		EXPECT(live.table().watchingNext.size() == 1 && live.member(live.w).status == MemberStatus::WatchingNext);
		EXPECT(live.member(live.b).delayLocked);
		if (how == 2) {
			// A disputed result pauses the table; leaving it closes the game too.
			const std::pair<MemberId, MatchResult> reports[] = {{live.a, MatchResult::P1Win}, {live.b, MatchResult::P2Win}};
			for (const auto& entry : reports) {
				Action report = TableAction(live.authority, entry.first, 0, ActionKind::RecordResult);
				report.matchGeneration = live.generation; report.result = entry.second;
				EXPECT(live.authority.Apply(entry.first, report).accepted);
			}
			EXPECT(live.table().phase == TablePhase::Paused);
		}
		Result departure;
		if (how == 1) {
			Action kick = TableAction(live.authority, live.host, 0, ActionKind::Kick);
			kick.target = live.a;
			departure = live.authority.Apply(live.host, kick);
		} else departure = live.authority.Leave(live.a);
		EXPECT(departure.accepted);
		EXPECT(std::any_of(departure.events.begin(), departure.events.end(), [](const Event& event) { return event.kind == Event::Kind::MatchEnded; }));
		const auto& table = live.table();
		EXPECT(table.phase == TablePhase::Waiting && table.p1 == live.q && table.p2 == live.b);
		EXPECT(table.watchingNext.empty() && live.Has(table.spectators, live.w));
		EXPECT(live.authority.MatchRoster(0).empty());
		EXPECT(live.member(live.b).status == MemberStatus::Seated && !live.member(live.b).delayLocked);
		EXPECT(live.member(live.w).status == MemberStatus::WatchingNext);
		// The watcher is granted the game that replaces it.
		live.Acknowledge(live.b, live.generation); live.Acknowledge(live.q, live.generation);
		for (const auto member : {live.q, live.b}) EXPECT(live.Do(member, ActionKind::Ready).accepted);
		EXPECT(live.authority.BeginMatch(0, live.q, live.b).accepted);
		EXPECT(live.Has(live.authority.MatchRoster(0), live.w) && live.member(live.w).status == MemberStatus::Watching);
	}
}

// The delay lock goes with the ready flag on every path that clears it.
static void TestReadinessClearsTheDelayLock() {
	RoomAuthority authority("Delay lock", 8, 6);
	const MemberId host = Join(authority, 0, true), p1 = Join(authority, 1), p2 = Join(authority, 2);
	const auto locked = [&](MemberId id) {
		for (const auto& member : authority.SnapshotView().members) if (member.id == id) return member.delayLocked;
		return false;
	};
	const auto Do = [&](MemberId member, ActionKind kind) { return authority.Apply(member, TableAction(authority, member, 0, kind)); };
	for (const auto member : {p1, p2}) EXPECT(Do(member, ActionKind::Queue).accepted);
	// The opponent stands up.
	EXPECT(Do(p1, ActionKind::Ready).accepted && locked(p1));
	EXPECT(Do(p2, ActionKind::Unqueue).accepted);
	EXPECT(!locked(p1) && !locked(p2));
	// The host changes the rules.
	EXPECT(Do(p2, ActionKind::Queue).accepted);
	EXPECT(Do(p1, ActionKind::Ready).accepted && locked(p1));
	Action rules = TableAction(authority, host, 0, ActionKind::SetRules);
	rules.rules = authority.SnapshotView().tables[0].rules;
	rules.rules.roundCount = rules.rules.roundCount == 3 ? 5 : 3;
	EXPECT(authority.Apply(host, rules).accepted);
	EXPECT(!locked(p1) && !authority.SnapshotView().tables[0].ready[0]);
	// The opponent leaves after both readied. That ends no game.
	for (const auto member : {p1, p2}) EXPECT(Do(member, ActionKind::Ready).accepted);
	EXPECT(authority.SnapshotView().tables[0].phase == TablePhase::Ready);
	const auto leaving = authority.Leave(p2);
	EXPECT(leaving.accepted);
	EXPECT(std::none_of(leaving.events.begin(), leaving.events.end(), [](const Event& event) { return event.kind == Event::Kind::MatchEnded; }));
	EXPECT(!locked(p1));
	for (const auto& member : authority.SnapshotView().members) if (member.id == p1) EXPECT(member.status == MemberStatus::Seated);
}

// A queued member watches the game it waits out without having chosen to. Once
// it leaves the queue that place ends with the game it is watching, or at once
// when that game is over.
static void TestLeavingQueueEndsTheQueuedWatch() {
	{
		LiveTable live;
		EXPECT(live.Has(live.table().spectators, live.q) && live.member(live.q).status == MemberStatus::Queued);
		EXPECT(live.authority.EndMatch(0, live.generation, MatchResult::P1Win).accepted);
		for (const auto member : {live.a, live.b, live.q}) live.Acknowledge(member, live.generation);
		// Between games the grant is spent: leaving the queue leaves the table.
		EXPECT(live.Do(live.q, ActionKind::Unqueue).accepted);
		const auto& table = live.table();
		EXPECT(!live.Has(table.queue, live.q) && !live.Has(table.spectators, live.q) && !live.Has(table.watchingNext, live.q));
		EXPECT(live.member(live.q).status == MemberStatus::Idle && live.member(live.q).table == -1);
		EXPECT(!WatchesByChoice(table, live.q));
		for (const auto member : {live.a, live.b}) EXPECT(live.Do(member, ActionKind::Ready).accepted);
		EXPECT(live.authority.BeginMatch(0, live.a, live.b).accepted);
		// (w asked to watch the next game, and does.)
		EXPECT((live.authority.MatchRoster(0) == std::vector<MemberId>{live.a, live.b, live.w}));
	}
	{
		LiveTable live;
		// During the game it keeps the stream it is watching, but not by choice.
		EXPECT(live.Do(live.q, ActionKind::Unqueue).accepted);
		EXPECT(live.Has(live.table().spectators, live.q) && live.Has(live.table().endingWatchers, live.q));
		EXPECT(live.Has(live.authority.MatchRoster(0), live.q) && live.member(live.q).status == MemberStatus::Watching);
		EXPECT(!WatchesByChoice(live.table(), live.q));
		// The marker is part of the room state a follower restores.
		RoomAuthority replica("Replica");
		EXPECT(replica.RestoreCheckpoint(nlohmann::json::parse(live.authority.Checkpoint().dump())));
		EXPECT(replica.Checkpoint() == live.authority.Checkpoint());
		EXPECT(live.Has(replica.SnapshotView().tables[0].endingWatchers, live.q));
		auto broken = live.authority.Checkpoint();
		broken["snapshot"]["tables"][0]["spectators"] = nlohmann::json::array();
		RoomAuthority rejecting("Rejecting");
		EXPECT(!rejecting.RestoreCheckpoint(broken));
		// The game ends and the place goes with it.
		EXPECT(live.authority.EndMatch(0, live.generation, MatchResult::P2Win).accepted);
		const auto& table = live.table();
		EXPECT(!live.Has(table.spectators, live.q) && table.endingWatchers.empty());
		EXPECT(live.member(live.q).status == MemberStatus::Idle);
		for (const auto member : {live.a, live.b, live.q}) live.Acknowledge(member, live.generation);
		for (const auto member : {live.a, live.b}) EXPECT(live.Do(member, ActionKind::Ready).accepted);
		EXPECT(live.authority.BeginMatch(0, live.a, live.b).accepted);
		EXPECT(!live.Has(live.authority.MatchRoster(0), live.q));
	}
	{
		LiveTable live;
		// Watching on purpose makes the place its own.
		EXPECT(live.Do(live.q, ActionKind::Unqueue).accepted);
		EXPECT(live.Do(live.q, ActionKind::Watch).accepted);
		EXPECT(live.table().endingWatchers.empty() && WatchesByChoice(live.table(), live.q));
		EXPECT(live.authority.EndMatch(0, live.generation, MatchResult::P1Win).accepted);
		EXPECT(live.Has(live.table().spectators, live.q) && live.member(live.q).status == MemberStatus::WatchingNext);
	}
	{
		// A fighter leaving mid-game skips EndMatch; the place still ends.
		LiveTable live;
		const MemberId r = Join(live.authority, 5);
		EXPECT(live.Do(r, ActionKind::Queue).accepted);
		EXPECT(live.authority.Leave(live.b).accepted);
		EXPECT(live.table().p2 == live.q && live.Has(live.table().queue, r));
		EXPECT(live.Do(r, ActionKind::Unqueue).accepted);
		EXPECT(!live.Has(live.table().spectators, r) && live.member(r).status == MemberStatus::Idle);
	}
	{
		// A leaving watcher takes its marker along.
		LiveTable live;
		EXPECT(live.Do(live.q, ActionKind::Unqueue).accepted);
		EXPECT(live.authority.Leave(live.q).accepted);
		EXPECT(live.table().endingWatchers.empty());
	}
}

// A queued member watching the game it waits out leaves that game alone (Leave
// this game: a generation-scoped Unwatch that keeps watching). It keeps its
// queue place and its listing, and the next game takes it in again.
static void TestQueuedWatcherLeavesOneGame() {
	LiveTable live;
	Action leave = TableAction(live.authority, live.q, 0, ActionKind::Unwatch);
	leave.matchGeneration = live.generation;
	leave.tableRevision = 0; // a generation-scoped action skips the table revision fence
	leave.keepWatching = true;
	EXPECT(live.authority.Apply(live.q, leave).accepted);
	EXPECT(live.Has(live.table().queue, live.q) && live.Has(live.table().spectators, live.q));
	EXPECT(!WatchesByChoice(live.table(), live.q) && live.member(live.q).status == MemberStatus::Queued);
	EXPECT(live.authority.EndMatch(0, live.generation, MatchResult::P1Win).accepted);
	for (const auto member : {live.a, live.b, live.q}) live.Acknowledge(member, live.generation);
	for (const auto member : {live.a, live.b}) EXPECT(live.Do(member, ActionKind::Ready).accepted);
	EXPECT(live.authority.BeginMatch(0, live.a, live.b).accepted);
	EXPECT(live.Has(live.authority.MatchRoster(0), live.q) && live.Has(live.table().queue, live.q));
}

// A queued member's place, as a spectator's HUD shows it: from 1 for the next
// to play; a seat is not a queue place.
static void TestQueuePlaceCountsFromNext() {
	LiveTable live;
	EXPECT(PlaceOf(live.authority.SnapshotView(), live.q).position == 1);
	EXPECT(live.Do(live.w, ActionKind::Queue).accepted);
	const auto later = PlaceOf(live.authority.SnapshotView(), live.w);
	EXPECT(later.kind == Place::Kind::Queue && later.table == 0 && later.position == 2);
	EXPECT(PlaceOf(live.authority.SnapshotView(), live.a).position == 0);
}

// A spectator's HUD keeps the score the watched game started with, however far
// the room has moved on; a fighter's follows the table.
static void TestHudScoreFollowsTheWatchedGame() {
	LiveTable live;
	EXPECT(live.authority.EndMatch(0, live.generation, MatchResult::P1Win).accepted);
	for (const auto member : {live.a, live.b, live.q}) live.Acknowledge(member, live.generation);
	for (const auto member : {live.a, live.b}) EXPECT(live.Do(member, ActionKind::Ready).accepted);
	EXPECT(live.authority.BeginMatch(0, live.a, live.b).accepted);
	const std::uint32_t start[2] = { live.table().score[0], live.table().score[1] };
	EXPECT(start[0] == 1 && start[1] == 0);
	std::uint32_t shown[2] = { 9, 9 };
	const auto fromTable = [&](bool spectating) {
		const std::uint32_t current[2] = { live.table().score[0], live.table().score[1] };
		return sf4e::HudScore(spectating, true, start, true, current, shown);
	};
	EXPECT(fromTable(true) && shown[0] == 1 && shown[1] == 0);
	// The room counts the game the spectator is still watching.
	EXPECT(live.authority.EndMatch(0, live.table().matchGeneration, MatchResult::P1Win).accepted);
	EXPECT(fromTable(true) && shown[0] == 1 && shown[1] == 0);
	EXPECT(fromTable(false) && shown[0] == 2 && shown[1] == 0);
	// The loser leaves and the table's score resets.
	EXPECT(live.authority.Leave(live.b).accepted);
	EXPECT(live.table().score[0] == 0 && live.table().score[1] == 0);
	EXPECT(fromTable(true) && shown[0] == 1 && shown[1] == 0);
	EXPECT(fromTable(false) && shown[0] == 0 && shown[1] == 0);
	// Nothing known, nothing shown.
	const std::uint32_t none[2] = { 0, 0 };
	EXPECT(!sf4e::HudScore(true, false, none, true, start, shown));
	EXPECT(!sf4e::HudScore(false, true, start, false, none, shown));
}

// Each fighter's name, link and class reach the HUD as a public room shows
// them, the opponent's as well as the player's own, and a spectator of the
// same game reads the same two sides from the same roster. A class comes only
// from the room as the runtime shows it: a private room (no class kept) or
// class emblems hidden (none kept) shows none, whatever the client's own room
// holds. An empty seat or a name the room no longer has leaves its side bare.
static void TestMatchSidesCarryBothClasses() {
	struct Seat { std::string name; };
	const auto member = [](const char* name, sf4e::NetworkLink link, sf4e::SkillBadge badge) {
		Member m; m.name = name; m.link = link; m.badge = badge; return m;
	};
	const auto a = sf4e::SkillBadge::OfClass(7, true), aPlus = sf4e::SkillBadge::OfClass(8, true);
	// The client's own room: what a private room's host could write there too.
	const std::vector<Member> room = {member("Player 3", sf4e::NetworkLink::Wired, a),
		member("Player 1", sf4e::NetworkLink::Wired, a), member("Player 2", sf4e::NetworkLink::Wireless, aPlus)};
	// The room as the runtime shows it in a public room with emblems on: the
	// same classes. With emblems hidden, or in a private room, none are kept.
	const std::vector<Member> shown = room;
	std::vector<Member> bare = room;
	for (auto& m : bare) m.badge = sf4e::SkillBadge();
	const std::vector<Seat> fighters = {{"Player 1"}, {"Player 2"}};
	const std::vector<Seat> watching = {{"Player 1"}, {"Player 2"}, {"Player 3"}};
	sf4e::MatchSide fighter[2], spectator[2];
	sf4e::CaptureMatchSides(fighters, room, &shown, fighter);
	sf4e::CaptureMatchSides(watching, room, &shown, spectator);
	EXPECT(fighter[0].name == "Player 1" && fighter[0].link == sf4e::NetworkLink::Wired && fighter[0].badge == a);
	EXPECT(fighter[1].name == "Player 2" && fighter[1].link == sf4e::NetworkLink::Wireless && fighter[1].badge == aPlus);
	for (int side = 0; side < 2; ++side)
		EXPECT(spectator[side].name == fighter[side].name && spectator[side].link == fighter[side].link && spectator[side].badge == fighter[side].badge);
	// Hidden or private: names and links stay, classes go; the client's own room is never read for one.
	sf4e::CaptureMatchSides(fighters, room, &bare, fighter);
	EXPECT(fighter[0].name == "Player 1" && fighter[0].link == sf4e::NetworkLink::Wired && !fighter[0].badge.Present() && !fighter[1].badge.Present());
	sf4e::CaptureMatchSides(fighters, room, static_cast<const std::vector<Member>*>(nullptr), fighter);
	EXPECT(fighter[1].name == "Player 2" && fighter[1].link == sf4e::NetworkLink::Wireless && !fighter[0].badge.Present() && !fighter[1].badge.Present());
	// A previous match's sides are not kept: an empty seat, a name the room
	// no longer has and a short roster each leave their side bare.
	sf4e::CaptureMatchSides(std::vector<Seat>{{""}, {"Player 4"}}, room, &shown, fighter);
	EXPECT(fighter[0].name.empty() && !fighter[0].badge.Present() && fighter[1].name == "Player 4" &&
		fighter[1].link == sf4e::NetworkLink::Unknown && !fighter[1].badge.Present());
	sf4e::CaptureMatchSides(std::vector<Seat>{{"Player 2"}}, room, &shown, fighter);
	EXPECT(fighter[0].name == "Player 2" && fighter[0].badge == aPlus && fighter[1].name.empty() && !fighter[1].badge.Present());
}

// Both fighters chose Rematch over the WIN, so one stream shows the whole set:
// the spectator's score counts each game its stream showed ending, and a
// draw or an unknown winner counts nothing.
static void TestHudScoreCountsInPlaceGames() {
	std::uint32_t watched[2] = { 1, 1 };
	sf4e::CountWatchedGame(0, 0, watched);
	EXPECT(watched[0] == 2 && watched[1] == 1);
	sf4e::CountWatchedGame(1, 0, watched);
	EXPECT(watched[0] == 2 && watched[1] == 2);
	sf4e::CountWatchedGame(-1, 0, watched);
	sf4e::CountWatchedGame(2, 0, watched);
	EXPECT(watched[0] == 2 && watched[1] == 2);
	const std::uint32_t live[2] = { 0, 0 };
	std::uint32_t shown[2] = { 9, 9 };
	EXPECT(sf4e::HudScore(true, true, watched, true, live, shown) && shown[0] == 2 && shown[1] == 2);
	// A first-to-3 set's last game went on in place to the next set: 0-0.
	sf4e::CountWatchedGame(1, 3, watched);
	EXPECT(watched[0] == 0 && watched[1] == 0);
	sf4e::CountWatchedGame(0, 3, watched);
	EXPECT(watched[0] == 1 && watched[1] == 0);
}

// Each fighter's Ready asks the least delay the other plays at. Safe, which a
// Ready asks unless it carries a number, is one frame, and two when both
// fighters readied with Lower input lag; a number is asked as chosen, but
// never below that (0 is not played). What each seat is granted is the higher of that and its own
// delay (the higher of both in a Shared room); the table keeps the delays as
// readied, and Unready puts the ask back to Safe.
static void TestRoomGamesPlayAtWhatTheOpponentAsked() {
	using sf4e::MaximumInputDelay;
	using sf4e::SafeOpponentDelayChoice;
	struct Case { bool lowerA, lowerB; int safe; };
	for (const auto policy : {DelayPolicy::Shared, DelayPolicy::Own})
		for (const Case c : {Case{false, false, 1}, Case{true, false, 1}, Case{true, true, 2}}) {
			RoomAuthority authority("Asked", 8, 7, Rules(), Charter{RoomType::Classic, false, policy});
			Join(authority, 0, true);
			const auto a = Join(authority, 1), b = Join(authority, 2);
			for (const auto member : {a, b}) EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Queue)).accepted);
			const auto ready = [&](MemberId member, std::uint8_t delay, bool lowerLag, int asked) {
				auto action = TableAction(authority, member, 0, ActionKind::Ready);
				action.inputDelay = delay;
				action.lowerLag = lowerLag;
				action.opponentDelay = static_cast<std::int8_t>(asked);
				EXPECT(authority.Apply(member, action).accepted);
			};
			const auto unready = [&](MemberId member) { EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Unready)).accepted); };
			ready(a, 0, c.lowerA, SafeOpponentDelayChoice); ready(b, 0, c.lowerB, SafeOpponentDelayChoice);
			const auto& room = authority.SnapshotView();
			const auto& table = room.tables[0];
			EXPECT(table.inputDelay[0] == 0 && table.inputDelay[1] == 0);
			EXPECT(SeatMatchDelay(room, table, 0) == c.safe && SeatMatchDelay(room, table, 1) == c.safe);
			// Above Safe a delay is kept: the higher one in a Shared room,
			// each its own in an Own one.
			unready(b);
			ready(b, 3, c.lowerB, SafeOpponentDelayChoice);
			EXPECT(SeatMatchDelay(room, table, 0) == (policy == DelayPolicy::Own ? c.safe : 3) && SeatMatchDelay(room, table, 1) == 3);
			// Both ask 0 of each other (a modified client): both still play at the floor.
			unready(a); unready(b);
			EXPECT(table.opponentDelay[0] == SafeOpponentDelayChoice && table.opponentDelay[1] == SafeOpponentDelayChoice);
			ready(a, 0, c.lowerA, 0); ready(b, 0, c.lowerB, 0);
			EXPECT(table.opponentDelay[0] == 0 && table.opponentDelay[1] == 0);
			EXPECT(SeatMatchDelay(room, table, 0) == c.safe && SeatMatchDelay(room, table, 1) == c.safe);
			// One asks the most of the other: only the other plays at it.
			unready(a);
			ready(a, 0, c.lowerA, MaximumInputDelay);
			EXPECT(SeatMatchDelay(room, table, 1) == MaximumInputDelay &&
				SeatMatchDelay(room, table, 0) == c.safe);
		}
	// An ask past the limit, or below Safe, is refused.
	RoomAuthority authority("Asked", 8, 7);
	Join(authority, 0, true);
	const auto a = Join(authority, 1), b = Join(authority, 2);
	for (const auto member : {a, b}) EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Queue)).accepted);
	for (const int asked : {MaximumInputDelay + 1, SafeOpponentDelayChoice - 1}) {
		auto action = TableAction(authority, a, 0, ActionKind::Ready);
		action.opponentDelay = static_cast<std::int8_t>(asked);
		const auto refused = authority.Apply(a, action);
		EXPECT(!refused.accepted && refused.reason == RejectReason::Unauthorized && !authority.SnapshotView().tables[0].ready[0]);
	}
	// The rule itself, as the room panel asks it before a game.
	EXPECT(GrantedDelay(DelayPolicy::Shared, 1, 1, SafeOpponentDelayChoice, true) == 2 &&
		GrantedDelay(DelayPolicy::Shared, 1, 4, SafeOpponentDelayChoice, true) == 4 &&
		GrantedDelay(DelayPolicy::Own, 1, 4, SafeOpponentDelayChoice, false) == 1 &&
		GrantedDelay(DelayPolicy::Own, 3, 1, SafeOpponentDelayChoice, true) == 3 &&
		GrantedDelay(DelayPolicy::Own, 0, 4, 0, true) == 2 && GrantedDelay(DelayPolicy::Shared, 0, 0, 4, false) == 4 &&
		GrantedDelay(DelayPolicy::Own, 0, 0, SafeOpponentDelayChoice, false) == 1);
}

// A spectator's HUD keeps the delay its game was granted with, taken as the
// stream starts. The room ends that game and its fighters ready the next at
// other delays while the stream still plays: the table's delays change, the
// HUD's do not. An Own room's game says Own throughout.
static void TestHudDelayFollowsTheWatchedGame() {
	for (const auto policy : {DelayPolicy::Shared, DelayPolicy::Own}) {
		RoomAuthority authority("Delays", 8, 7, Rules(), Charter{RoomType::Classic, false, policy});
		Join(authority, 0, true);
		const auto a = Join(authority, 1), b = Join(authority, 2), w = Join(authority, 3);
		const auto ready = [&](MemberId member, std::uint8_t delay) {
			auto action = TableAction(authority, member, 0, ActionKind::Ready);
			action.inputDelay = delay;
			EXPECT(authority.Apply(member, action).accepted);
		};
		for (const auto member : {a, b}) EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Queue)).accepted);
		EXPECT(authority.Apply(w, TableAction(authority, w, 0, ActionKind::Watch)).accepted);
		ready(a, 3); ready(b, 5);
		EXPECT(authority.BeginMatch(0, a, b).accepted);
		// What the grant's seats carry, as the host projects them (SeatMatchDelay).
		const auto& room = authority.SnapshotView();
		const auto& table = room.tables[0];
		const auto granted = WatchedGameDelay(room.delayPolicy, SeatMatchDelay(room, table, 0), SeatMatchDelay(room, table, 1));
		sf4e::MatchTelemetry telemetry;
		telemetry.Reset(true);
		telemetry.GrantedDelay(granted.frames, granted.own);
		EXPECT(telemetry.appliedDelay == 5 && telemetry.ownDelays == (policy == DelayPolicy::Own));
		const auto generation = table.matchGeneration;
		EXPECT(authority.EndMatch(0, generation, MatchResult::P1Win).accepted);
		for (const auto member : {a, b}) {
			auto ack = TableAction(authority, member, 0, ActionKind::AcknowledgeTerminal);
			ack.matchGeneration = generation;
			EXPECT(authority.Apply(member, ack).accepted);
		}
		ready(a, 1); ready(b, 2);
		EXPECT(MatchDelay(table) == 2);
		EXPECT(telemetry.appliedDelay == 5 && telemetry.ownDelays == (policy == DelayPolicy::Own));
	}
	// A Shared game whose seats differ, after an opponent asked one fighter
	// for more, shows each fighter's own delay too.
	EXPECT(WatchedGameDelay(DelayPolicy::Shared, 2, 5).own && WatchedGameDelay(DelayPolicy::Shared, 2, 5).frames == 5 &&
		!WatchedGameDelay(DelayPolicy::Shared, 4, 4).own);
}

// A Ready belongs to its seat. Once the committed room gives the client no
// seat, a sent or parked press ends instead of running out its budget.
static void TestLeavingTheSeatEndsItsReady() {
	using Intent = sf4e::netplay::ParkedIntent<int>;
	const sf4e::netplay::Generation generation{1, 1};
	RoomAuthority authority("Stand up", 8, 9);
	Join(authority, 0, true);
	const auto fighter = Join(authority, 1), second = Join(authority, 2), third = Join(authority, 3);
	const auto act = [&](MemberId member, ActionKind kind, int seat = -1) {
		auto action = TableAction(authority, member, 0, kind);
		action.seat = static_cast<std::int8_t>(seat);
		return authority.Apply(member, action).accepted;
	};
	const auto sent = [&] {
		Intent ready(20000, Intent::Completion::OnCommit);
		ready.Arm(0, generation);
		ready.Defer(1, generation, 0, Intent::Budget::Timed);
		ready.Take();
		ready.Settle(sf4e::netplay::DispatchOutcome::Dispatched);
		return ready;
	};
	EXPECT(act(fighter, ActionKind::Queue, 0) && act(second, ActionKind::Queue, 1));
	// Seated: the press stays, and so does a parked one.
	auto ready = sent();
	EXPECT(!sf4e::netplay::DropReadyWithoutSeat(ready, authority.SnapshotFor(fighter)) && ready.AwaitingCommit());
	// A refused leave changes nothing: Queue while seated is rejected.
	EXPECT(!act(fighter, ActionKind::Queue, 1));
	EXPECT(!sf4e::netplay::DropReadyWithoutSeat(ready, authority.SnapshotFor(fighter)) && ready.Expired(20000));
	// Stood up: the sent press ends and never reports a stall.
	EXPECT(act(fighter, ActionKind::Unqueue));
	EXPECT(sf4e::netplay::DropReadyWithoutSeat(ready, authority.SnapshotFor(fighter)));
	EXPECT(!ready.Active() && !ready.Expired(20000));
	// Nothing armed, nothing to end.
	EXPECT(!sf4e::netplay::DropReadyWithoutSeat(ready, authority.SnapshotFor(fighter)));
	// A parked press ends the same way, and a queue place is not a seat.
	EXPECT(act(third, ActionKind::Queue, 0) && act(fighter, ActionKind::Queue));
	Intent parked(20000, Intent::Completion::OnCommit);
	parked.Defer(2, generation, 0, Intent::Budget::Timed);
	EXPECT(PlaceOf(authority.SnapshotView(), fighter).kind == Place::Kind::Queue);
	EXPECT(sf4e::netplay::DropReadyWithoutSeat(parked, authority.SnapshotFor(fighter)) && !parked.Active());
	// The opponent leaves the table: the seat stays, but the room takes no Ready
	// facing an empty seat, so the press ends instead of stalling.
	EXPECT(act(fighter, ActionKind::Unqueue));
	auto alone = sent();
	EXPECT(!sf4e::netplay::DropReadyWithoutSeat(alone, authority.SnapshotFor(third)) && alone.AwaitingCommit());
	EXPECT(act(second, ActionKind::Unqueue));
	EXPECT(PlaceOf(authority.SnapshotView(), third).kind == Place::Kind::Seat);
	EXPECT(sf4e::netplay::DropReadyWithoutSeat(alone, authority.SnapshotFor(third)) && !alone.Active());
	// No longer a member (the snapshot names no local member).
	auto removed = sent();
	EXPECT(sf4e::netplay::DropReadyWithoutSeat(removed, authority.SnapshotFor(9999)) && !removed.Active());
	// A legacy lobby has no seats to lose.
	auto legacy = sent();
	EXPECT(!sf4e::netplay::DropReadyWithoutSeat(legacy, Snapshot{}) && legacy.AwaitingCommit());
}

// A finished game's receipt holds its table and its members only
// TerminalReceiptTimeoutMs: a fighter whose acknowledgement never comes no
// longer keeps the next game from starting. Recovery carries the deadline.
static void TestUnacknowledgedReceiptLapses() {
	RoomAuthority authority("Lapsed receipt", 8, 1);
	const MemberId p1 = Join(authority, 0, true), p2 = Join(authority, 1);
	authority.AdvanceTime(1000);
	for (const auto member : {p1, p2}) EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Queue)).accepted);
	for (const auto member : {p1, p2}) EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Ready)).accepted);
	EXPECT(authority.BeginMatch(0, p1, p2).accepted);
	const auto generation = authority.SnapshotView().tables[0].matchGeneration;
	EXPECT(authority.EndMatch(0, generation, MatchResult::P1Win).accepted);
	auto ack = TableAction(authority, p1, 0, ActionKind::AcknowledgeTerminal);
	ack.matchGeneration = generation;
	EXPECT(authority.Apply(p1, ack).accepted);
	// p2 never acknowledges: the table, and p2 itself, are held.
	EXPECT(authority.SnapshotFor(p1).terminalPending[0] && authority.SnapshotFor(p2).localTerminalPending);
	EXPECT(!authority.Apply(p2, TableAction(authority, p2, 0, ActionKind::Ready)).accepted);
	EXPECT(authority.NextDueMs(1000) == TerminalReceiptTimeoutMs);

	// Paused for recovery 5 s before the deadline, the receipt keeps its age.
	authority.AdvanceTime(1000 + TerminalReceiptTimeoutMs - 5000);
	authority.PauseForRecovery();
	const auto paused = authority.Checkpoint();
	EXPECT(paused.at("terminal_receipts").at(0).at("age").get<std::uint64_t>() == TerminalReceiptTimeoutMs - 5000);
	RoomAuthority follower("Follower");
	EXPECT(follower.RestoreCheckpoint(paused));
	follower.AdvancePausedTimers(4999);
	EXPECT(!follower.HasDueTimerTransition(0));
	follower.AdvancePausedTimers(1);
	EXPECT(follower.HasDueTimerTransition(0));
	const auto lapsed = follower.AdvanceTime(0);
	EXPECT(std::any_of(lapsed.begin(), lapsed.end(), [&](const Event& event) {
		return event.kind == Event::Kind::SnapshotChanged && event.matchGeneration == generation;
	}));
	EXPECT(!follower.SnapshotFor(p1).terminalPending[0] && !follower.SnapshotFor(p2).localTerminalPending);
	EXPECT(!follower.HasDueTimerTransition(0));
	// A late acknowledgement is still taken, and the table starts again.
	auto late = TableAction(follower, p2, 0, ActionKind::AcknowledgeTerminal);
	late.matchGeneration = generation;
	EXPECT(follower.Apply(p2, late).accepted);
	for (const auto member : {p1, p2}) EXPECT(follower.Apply(member, TableAction(follower, member, 0, ActionKind::Ready)).accepted);
	EXPECT(follower.BeginMatch(0, p1, p2).accepted);

	// A checkpoint written before receipts had a deadline counts it from the restore.
	auto legacy = paused;
	legacy["terminal_receipts"][0].erase("age");
	RoomAuthority old("Old");
	EXPECT(old.RestoreCheckpoint(legacy));
	old.AdvancePausedTimers(TerminalReceiptTimeoutMs - 1);
	EXPECT(!old.HasDueTimerTransition(0));
	old.AdvancePausedTimers(1);
	EXPECT(old.HasDueTimerTransition(0));
}

int main() {
	TestUnacknowledgedReceiptLapses();
	TestLeavingTheSeatEndsItsReady();
	TestQueueTakesAskedSeatAndEndsWatching();
	TestQueueWatchAndReplay();
	TestFighterDepartureClosesTheGame();
	TestReadinessClearsTheDelayLock();
	TestLeavingQueueEndsTheQueuedWatch();
	TestQueuedWatcherLeavesOneGame();
	TestHudScoreFollowsTheWatchedGame();
	TestHudScoreCountsInPlaceGames();
	TestMatchSidesCarryBothClasses();
	TestRoomGamesPlayAtWhatTheOpponentAsked();
	TestHudDelayFollowsTheWatchedGame();
	TestQueuePlaceCountsFromNext();

	if (TEST_FAILURES()) return 1;
	std::puts("RoomLifecycle test passed");
	return 0;
}
