#include "session_server_transport_support.hxx"

// Spectators hold back the fighters' start only when P1 has not accepted the
// authority's optional-spectator offer (an older P1 client).
static void TestOptionalSpectatorBarrier() {
	std::array<std::uint8_t, 16> room = {};
	room[0] = 9;
	const auto identity = [](session::Connection connection) {
		std::string value(64, '0');
		value[63] = "0123456789abcdef"[static_cast<std::size_t>(connection) & 15];
		return value;
	};
	const std::vector<session::MatchAuthority::Participant> participants = {
		{1, {"relay", "p1"}}, {2, {"relay", "p2"}}, {3, {"relay", "s1"}}, {4, {"relay", "s2"}}};
	std::vector<std::pair<session::Connection, json>> sent;
	const session::MatchAuthority::Send send = [&](session::Connection connection, const json& message) {
		sent.emplace_back(connection, message); return true;
	};
	const auto ack = [](session::Connection connection, const char* type, json extra = json::object()) {
		extra["type"] = type; extra["generation"] = 12; return extra;
	};
	const auto count = [&](const char* type, session::Connection connection) {
		return std::count_if(sent.begin(), sent.end(), [&](const std::pair<session::Connection, json>& item) {
			return item.first == connection && item.second.at("type") == type;
		});
	};
	using Phase = session::MatchAuthority::Phase;
	{
		// An older P1 does not echo the offer: every participant still gates.
		session::MatchAuthority authority(room, identity);
		CHECK(authority.BeginAtGeneration(participants, 12, send));
		for (const auto& item : sent) CHECK(item.second.at("spectators_optional") == true);
		CHECK(authority.Acknowledge(1, ack(1, "game_prepared"), send));
		CHECK(authority.Acknowledge(2, ack(2, "game_prepared"), send));
		CHECK(authority.GetPhase() == Phase::Preparing);
		CHECK(authority.Acknowledge(3, ack(3, "game_prepared"), send));
		CHECK(authority.Acknowledge(4, ack(4, "game_prepared"), send));
		CHECK(authority.GetPhase() == Phase::Connecting);
		// And a spectator leaving before the start still ends the setup.
		CHECK(authority.MemberDeparted(4, send));
		CHECK(authority.GetPhase() == Phase::Idle);
	}
	sent.clear();
	{
		session::MatchAuthority authority(room, identity);
		CHECK(authority.BeginAtGeneration(participants, 12, send));
		CHECK(authority.Acknowledge(1, ack(1, "game_prepared", {{"spectators_optional", true}}), send));
		CHECK(authority.Acknowledge(2, ack(2, "game_prepared"), send));
		// The fighters alone open Connecting; the spectators are told too.
		CHECK(authority.GetPhase() == Phase::Connecting);
		for (session::Connection connection = 1; connection <= 4; ++connection) CHECK(count("game_connect", connection) == 1);
		CHECK(authority.Acknowledge(3, ack(3, "game_ready"), send));
		CHECK(authority.Acknowledge(2, ack(2, "game_ready"), send));
		CHECK(authority.GetPhase() == Phase::Connecting); // P1 has not reported yet

		// A successor mid-Connecting keeps the agreement and the partial acks.
		const auto portable = authority.PortableCheckpoint();
		session::MatchAuthority successor(room, identity);
		CHECK(successor.RestorePortableCheckpoint(portable, [&](const protocol::ConnectionID& member) {
			for (const auto& participant : participants) if (participant.member == member) return participant.connection;
			return session::Connection(0);
		}));
		CHECK(successor.PortableCheckpoint() == portable);

		// P1 reports only s1's link up: s2 sits this generation out.
		CHECK(successor.Acknowledge(1, ack(1, "game_ready", {{"slots", json::array({2})}}), send));
		CHECK(successor.GetPhase() == Phase::Started);
		CHECK(count("game_start", 1) == 1 && count("game_start", 2) == 1 && count("game_start", 3) == 1);
		CHECK(count("game_start", 4) == 0 && count("game_end", 4) == 1);
		// The dropped spectator is departed, so a rebind need not name it.
		CHECK(successor.RebindConnections({{{"relay", "p1"}, 1}, {{"relay", "p2"}, 2}, {{"relay", "s1"}, 3}}));
	}
	sent.clear();
	{
		// A spectator leaving before the start no longer ends the fighters' setup.
		session::MatchAuthority authority(room, identity);
		CHECK(authority.BeginAtGeneration(participants, 12, send));
		CHECK(authority.Acknowledge(1, ack(1, "game_prepared", {{"spectators_optional", true}}), send));
		CHECK(authority.Acknowledge(2, ack(2, "game_prepared"), send));
		CHECK(authority.MemberDeparted(4, send));
		CHECK(authority.GetPhase() == Phase::Connecting);
		CHECK(std::any_of(sent.begin(), sent.end(), [](const std::pair<session::Connection, json>& item) {
			return item.first == 1 && item.second.at("type") == "game_peer_end" && item.second.at("slot") == 3;
		}));
		CHECK(authority.Acknowledge(2, ack(2, "game_ready"), send));
		CHECK(authority.Acknowledge(1, ack(1, "game_ready", {{"slots", json::array({2})}}), send));
		CHECK(authority.GetPhase() == Phase::Started);
		CHECK(count("game_start", 4) == 0);
		// The live roster is the fighters and the spectator that started.
		CHECK((authority.LiveParticipants() == std::vector<session::Connection>{1, 2, 3}));
		CHECK(authority.IsLiveParticipant(3) && !authority.IsLiveParticipant(4) && !authority.IsLiveParticipant(9));
		CHECK(authority.Fighter(0) == 1 && authority.Fighter(1) == 2 && authority.Fighter(2) == 0);
		CHECK(authority.End(send));
		CHECK(authority.LiveParticipants().empty() && !authority.IsLiveParticipant(1) && authority.Fighter(0) == 0);
	}
	sent.clear();
	{
		// A spectator that leaves before P1 has taken up the generation cannot be
		// told to P1 yet (P1 drops a peer end for a generation it has not adopted),
		// and ends nothing. P1 hears of it with its game_prepared.
		session::MatchAuthority authority(room, identity);
		CHECK(authority.BeginAtGeneration(participants, 12, send));
		CHECK(authority.MemberDeparted(4, send));
		CHECK(authority.GetPhase() == Phase::Preparing);
		for (session::Connection connection = 1; connection <= 4; ++connection) CHECK(count("game_end", connection) == 0);
		CHECK(count("game_peer_end", 1) == 0);
		CHECK(!authority.IsLiveParticipant(4));
		CHECK(authority.Acknowledge(1, ack(1, "game_prepared", {{"spectators_optional", true}}), send));
		CHECK(std::any_of(sent.begin(), sent.end(), [](const std::pair<session::Connection, json>& item) {
			return item.first == 1 && item.second.at("type") == "game_peer_end" && item.second.at("slot") == 3;
		}));
		CHECK(authority.Acknowledge(2, ack(2, "game_prepared"), send));
		CHECK(authority.GetPhase() == Phase::Connecting);
		for (session::Connection connection = 1; connection <= 3; ++connection) CHECK(count("game_connect", connection) == 1);
		CHECK(count("game_connect", 4) == 0);
	}
	sent.clear();
	{
		// A P1 that does not take up optional spectators still needs every one of
		// them, so the departure ends the setup when it acknowledges.
		session::MatchAuthority authority(room, identity);
		CHECK(authority.BeginAtGeneration(participants, 12, send));
		CHECK(authority.MemberDeparted(4, send));
		CHECK(authority.GetPhase() == Phase::Preparing);
		CHECK(authority.Acknowledge(1, ack(1, "game_prepared"), send));
		CHECK(authority.GetPhase() == Phase::Idle);
	}
}

// A table of pairs (docs/design/PAIR_TABLES.md): four fighters linked each to each, the lower slot waiting for the
// higher one's dial, P1 also linked to the spectator; all four fighters gate the start; any fighter leaving ends the
// generation; the count survives a checkpoint. A 1v1's grant names no count.
static void TestFourFighterMesh() {
	std::array<std::uint8_t, 16> room = {};
	room[0] = 7;
	const auto identity = [](session::Connection connection) {
		std::string value(64, '0');
		value[63] = "0123456789abcdef"[static_cast<std::size_t>(connection) & 15];
		return value;
	};
	const std::vector<session::MatchAuthority::Participant> participants = {
		{1, {"relay", "a1"}}, {2, {"relay", "b1"}}, {3, {"relay", "a2"}}, {4, {"relay", "b2"}}, {5, {"relay", "s1"}}};
	std::vector<std::pair<session::Connection, json>> sent;
	const session::MatchAuthority::Send send = [&](session::Connection connection, const json& message) {
		sent.emplace_back(connection, message); return true;
	};
	const auto ack = [](const char* type, json extra = json::object()) {
		extra["type"] = type; extra["generation"] = 3; return extra;
	};
	const auto grantOf = [&](session::Connection connection) {
		for (const auto& item : sent) if (item.first == connection && item.second.at("type") == "game_prepare") return item.second;
		return json();
	};
	using Phase = session::MatchAuthority::Phase;
	{
		session::MatchAuthority authority(room, identity);
		CHECK(!authority.BeginAtGeneration(participants, 3, send, 5)); // more fighters than a match has seats
		CHECK(!authority.BeginAtGeneration({participants.begin(), participants.begin() + 3}, 3, send, 4));
		CHECK(authority.BeginAtGeneration(participants, 3, send, 4));
		CHECK(authority.Fighters() == 4);
		const std::size_t expected[] = {4, 3, 3, 3, 1};
		for (std::size_t slot = 0; slot < participants.size(); ++slot) {
			const json grant = grantOf(participants[slot].connection);
			CHECK(grant.at("fighters") == 4);
			CHECK(grant.at("links").size() == expected[slot]);
			std::set<std::size_t> linked;
			for (const auto& link : grant.at("links")) {
				const std::size_t other = link.at("slot");
				CHECK(link.at("dial") == (other < slot));
				CHECK(slot < 4 ? (other < 4 || slot == 0) : other == 0);
				linked.insert(other);
			}
			CHECK(linked.size() == expected[slot]);
		}
		// Each edge's two ends hold the same capability.
		// Slot 1's second edge is to slot 2, and slot 2's second to slot 1: one edge, one capability.
		CHECK(grantOf(2).at("links")[1].at("slot") == 2 && grantOf(3).at("links")[1].at("slot") == 1);
		CHECK(grantOf(2).at("links")[1].at("capability") == grantOf(3).at("links")[1].at("capability"));
		CHECK(authority.Acknowledge(1, ack("game_prepared", {{"spectators_optional", true}}), send));
		CHECK(authority.Acknowledge(2, ack("game_prepared"), send));
		CHECK(authority.Acknowledge(3, ack("game_prepared"), send));
		CHECK(authority.GetPhase() == Phase::Preparing); // the fourth fighter has not prepared
		CHECK(authority.Expects(4, "game_prepared", 3));
		CHECK(!authority.Expects(5, "game_prepared", 3));
		const auto fourthGrant = grantOf(4);
		sent.clear();
		CHECK(authority.Reconnected(4, send));
		CHECK(sent.size() == 1 && sent.front().first == 4 && sent.front().second == fourthGrant);
		CHECK(authority.Acknowledge(4, ack("game_prepared"), send));
		CHECK(authority.GetPhase() == Phase::Connecting);
		for (session::Connection connection : {2, 3, 4}) CHECK(authority.Acknowledge(connection, ack("game_ready"), send));
		CHECK(authority.Acknowledge(1, ack("game_ready", {{"slots", json::array({4})}}), send));
		CHECK(authority.GetPhase() == Phase::Started);
		CHECK(authority.Fighter(2) == 3 && authority.Fighter(3) == 4 && authority.Fighter(4) == 0);
		const json portable = authority.PortableCheckpoint();
		CHECK(portable.at("fighters") == 4);
		session::MatchAuthority successor(room, identity);
		CHECK(successor.RestorePortableCheckpoint(portable, [&](const protocol::ConnectionID& member) {
			for (const auto& participant : participants) if (participant.member == member) return participant.connection;
			return session::Connection(0);
		}));
		CHECK(successor.Fighters() == 4 && successor.PortableCheckpoint() == portable);
		// The spectator leaving leaves the fighters playing; a partner leaving ends the generation for all four.
		CHECK(successor.MemberDeparted(5, send));
		CHECK(successor.GetPhase() == Phase::Started);
		CHECK(successor.MemberDeparted(4, send));
		CHECK(successor.GetPhase() == Phase::Idle);
	}
	sent.clear();
	{
		session::MatchAuthority authority(room, identity);
		CHECK(authority.BeginAtGeneration(participants, 3, send, 4));
		CHECK(authority.MemberDeparted(3, send)); // a fighter before the start: the setup ends
		CHECK(authority.GetPhase() == Phase::Idle && authority.Fighters() == 2);
	}
	sent.clear();
	{
		session::MatchAuthority authority(room, identity);
		CHECK(authority.BeginAtGeneration({participants.begin(), participants.begin() + 3}, 3, send));
		for (const auto& item : sent) CHECK(!item.second.contains("fighters"));
		CHECK(!authority.PortableCheckpoint().contains("fighters"));
	}
}

// A spectator still retiring the last generation is left out of the next
// grant. Every native projection of that generation must leave it out too,
// or the fighters' AcceptGrant rejects the rematch as invalid_match_roster.
static void TestRetiringSpectatorProjection() {
	auto* transport = new MockTransport();
	SessionServer server("retiring-spectator", "build",
		std::unique_ptr<session::ServerTransport>(transport));
	std::array<std::uint8_t, 16> authorizationRoom = {};
	authorizationRoom[0] = 75;
	server.EnableMatchAuthorization(authorizationRoom, [](session::Connection connection) {
		std::string identity(64, '0');
		identity[63] = "0123456789abcdef"[static_cast<std::size_t>(connection) & 15];
		return identity;
	});
	server.EnableCustomRooms("Retiring spectator", 4, 81);
	CHECK(server.Listen(0) == 0);
	for (session::Connection connection = 1; connection <= 3; ++connection) {
		protocol::SessionJoinRequest join;
		join.username = "Retire-" + std::to_string(connection);
		join.sidecarHash = "build";
		join.port = static_cast<std::uint16_t>(35000 + connection);
		join.customRooms = true;
		join.roomProtocol = room::ProtocolVersion;
		protocol::SessionHelloMsg hello;
		hello.admission = json(join);
		transport->Push(connection, json(hello));
		CHECK(server.Step() == 0);
	}
	std::uint64_t nextAction = 0;
	const auto act = [&](session::Connection connection, room::ActionKind kind, std::uint64_t generation = 0) {
		room::Action action;
		const auto* snapshot = server.RoomSnapshot();
		action.kind = kind;
		action.roomEpoch = snapshot->roomEpoch;
		action.revision = snapshot->revision;
		action.table = 0;
		action.tableRevision = snapshot->tables[0].revision;
		action.matchGeneration = generation;
		action.actionId = ++nextAction;
		protocol::RoomActionMessage message;
		message.action = action;
		transport->Push(connection, json(message));
		CHECK(server.Step() == 0);
	};
	const auto begin = [&]() {
		transport->outgoing.clear();
		act(1, room::ActionKind::Ready); act(2, room::ActionKind::Ready);
		CHECK(server.RoomSnapshot()->tables[0].phase == room::TablePhase::Playing);
		return server.RoomSnapshot()->tables[0].matchGeneration;
	};
	// Every projection of this generation lists exactly the grant roster.
	const auto checkProjections = [&](std::uint64_t generation, std::size_t rosterSize) {
		std::size_t grants = 0, projections = 0;
		for (const auto& sent : transport->outgoing) {
			const auto type = sent.second.value("type", std::string());
			if (type == "game_prepare") {
				CHECK(sent.second.at("roster").size() == rosterSize);
				++grants;
			} else if (type == "data_update" && sent.second.value("matchGeneration", std::uint64_t(0)) == generation) {
				CHECK(sent.second.at("lobbyData").at("members").size() == rosterSize);
				++projections;
			}
		}
		CHECK(grants == rosterSize && projections >= rosterSize);
	};
	act(1, room::ActionKind::Queue); act(2, room::ActionKind::Queue); act(3, room::ActionKind::Watch);
	const auto first = begin();
	checkProjections(first, 3);
	act(1, room::ActionKind::AbortMatch, first);
	CHECK(server.RoomSnapshot()->tables[0].phase != room::TablePhase::Playing);
	act(1, room::ActionKind::AcknowledgeTerminal, first);
	act(2, room::ActionKind::AcknowledgeTerminal, first);
	// Connection 3 has not acknowledged generation one.
	const auto second = begin();
	CHECK(second > first);
	checkProjections(second, 2);
	// A later broadcast in the same generation keeps the frozen roster.
	transport->outgoing.clear();
	act(3, room::ActionKind::AcknowledgeTerminal, first);
	for (const auto& sent : transport->outgoing)
		if (sent.second.value("type", std::string()) == "data_update" && sent.first != 3 &&
			sent.second.value("matchGeneration", std::uint64_t(0)) == second)
			CHECK(sent.second.at("lobbyData").at("members").size() == 2);
}

// The native load barrier (battle_loaded / battle_synced) and punch barrier
// belong to one generation: they are built from its roster, the fighters gate
// them, nothing carries over from the last game, and a spectator that loads
// after the fighters is released at once.
namespace {
struct BarrierRoom {
	MockTransport* transport = new MockTransport();
	SessionServer server;
	std::uint64_t nextAction = 0;

	BarrierRoom(const char* name, std::uint8_t seed, int members)
		: server(name, "build", std::unique_ptr<session::ServerTransport>(transport)) {
		std::array<std::uint8_t, 16> authorizationRoom = {};
		authorizationRoom[0] = seed;
		server.EnableMatchAuthorization(authorizationRoom, [](session::Connection connection) {
			std::string identity(64, '0');
			identity[63] = "0123456789abcdef"[static_cast<std::size_t>(connection) & 15];
			return identity;
		});
		server.EnableCustomRooms(name, 4, 90 + seed);
		CHECK(server.Listen(0) == 0);
		for (session::Connection connection = 1; connection <= static_cast<session::Connection>(members); ++connection) {
			protocol::SessionJoinRequest join;
			join.username = std::string(name) + "-" + std::to_string(connection);
			join.sidecarHash = "build";
			join.port = static_cast<std::uint16_t>(36000 + connection);
			join.customRooms = true;
			join.roomProtocol = room::ProtocolVersion;
			protocol::SessionHelloMsg hello;
			hello.admission = json(join);
			transport->Push(connection, json(hello));
			CHECK(server.Step() == 0);
		}
	}
	void Act(session::Connection connection, room::ActionKind kind, std::uint64_t generation = 0) {
		room::Action action;
		const auto* snapshot = server.RoomSnapshot();
		action.kind = kind;
		action.roomEpoch = snapshot->roomEpoch;
		action.revision = snapshot->revision;
		action.table = 0;
		action.tableRevision = snapshot->tables[0].revision;
		action.matchGeneration = generation;
		action.actionId = ++nextAction;
		protocol::RoomActionMessage message;
		message.action = action;
		transport->Push(connection, json(message));
		CHECK(server.Step() == 0);
	}
	void Send(session::Connection connection, const char* type, std::uint64_t generation = 0, json extra = json::object()) {
		extra["type"] = type;
		if (generation) extra["generation"] = generation;
		transport->Push(connection, extra);
		CHECK(server.Step() == 0);
	}
	bool Got(const char* type, session::Connection connection) const {
		return std::any_of(transport->outgoing.begin(), transport->outgoing.end(), [&](const auto& sent) {
			return sent.first == connection && sent.second.value("type", std::string()) == type;
		});
	}
	// Starts a game for the queued fighters (connections 1 and 2) and takes it to
	// Started. `startSlots` is the spectator slots P1 reports up.
	std::uint64_t Start(std::uint64_t spectators, const json& startSlots) {
		transport->outgoing.clear();
		Act(1, room::ActionKind::Ready); Act(2, room::ActionKind::Ready);
		CHECK(server.RoomSnapshot()->tables[0].phase == room::TablePhase::Playing);
		const auto generation = server.RoomSnapshot()->tables[0].matchGeneration;
		Send(1, "game_prepared", generation, {{"spectators_optional", true}});
		Send(2, "game_prepared", generation);
		for (session::Connection spectator = 3; spectator < 3 + spectators; ++spectator) Send(spectator, "game_prepared", generation);
		Send(1, "game_ready", generation, {{"slots", startSlots}});
		Send(2, "game_ready", generation);
		for (session::Connection spectator = 3; spectator < 3 + spectators; ++spectator) Send(spectator, "game_ready", generation);
		return generation;
	}
	void Loaded(session::Connection connection) { transport->outgoing.clear(); Send(connection, "battle_loaded"); }
};
}

static void TestRoomBattleBarrier() {
	{
		// Two games at one table with a spectator live in both.
		BarrierRoom fixture("barrier-rematch", 1, 3);
		fixture.Act(1, room::ActionKind::Queue); fixture.Act(2, room::ActionKind::Queue); fixture.Act(3, room::ActionKind::Watch);
		const auto first = fixture.Start(1, json::array({2}));
		fixture.Loaded(1);
		CHECK(!fixture.Got("battle_synced", 1) && !fixture.Got("battle_synced", 3));
		fixture.Loaded(2);
		CHECK(fixture.Got("battle_synced", 1) && fixture.Got("battle_synced", 2));
		// The spectator loads after the fighters and is released at once.
		fixture.Loaded(3);
		CHECK(fixture.Got("battle_synced", 3) && !fixture.Got("battle_synced", 1));
		fixture.Act(1, room::ActionKind::AbortMatch, first);
		for (session::Connection connection = 1; connection <= 3; ++connection) fixture.Act(connection, room::ActionKind::AcknowledgeTerminal, first);
		const auto second = fixture.Start(1, json::array({2}));
		CHECK(second > first);
		// Nothing loaded last game counts for this one: the first fighter waits.
		fixture.Loaded(1);
		CHECK(!fixture.Got("battle_synced", 1) && !fixture.Got("battle_synced", 2) && !fixture.Got("battle_synced", 3));
		fixture.Loaded(2);
		CHECK(fixture.Got("battle_synced", 1) && fixture.Got("battle_synced", 2) && !fixture.Got("battle_synced", 3));
		fixture.Loaded(3);
		CHECK(fixture.Got("battle_synced", 3));
		// The punch barrier is scoped the same way: the fighters gate it.
		fixture.Loaded(1);
		fixture.transport->outgoing.clear(); fixture.Send(1, "punch_ready");
		CHECK(!fixture.Got("punch_go", 1));
		fixture.Send(2, "punch_ready");
		CHECK(fixture.Got("punch_go", 1) && fixture.Got("punch_go", 2));
	}
	{
		// A spectator whose link was not up at the start is dropped from the
		// generation. It never loads, and it never holds the fighters.
		BarrierRoom fixture("barrier-late", 2, 3);
		fixture.Act(1, room::ActionKind::Queue); fixture.Act(2, room::ActionKind::Queue); fixture.Act(3, room::ActionKind::Watch);
		fixture.transport->outgoing.clear();
		fixture.Act(1, room::ActionKind::Ready); fixture.Act(2, room::ActionKind::Ready);
		const auto generation = fixture.server.RoomSnapshot()->tables[0].matchGeneration;
		fixture.Send(1, "game_prepared", generation, {{"spectators_optional", true}});
		fixture.Send(2, "game_prepared", generation);
		fixture.Send(1, "game_ready", generation, {{"slots", json::array()}});
		fixture.Send(2, "game_ready", generation);
		CHECK(fixture.Got("game_end", 3) && fixture.Got("game_start", 1) && fixture.Got("game_start", 2));
		// The dropped spectator is still listed at the table.
		CHECK(fixture.server.RoomSnapshot()->tables[0].spectators.size() == 1);
		fixture.Loaded(1);
		CHECK(!fixture.Got("battle_synced", 1));
		fixture.Loaded(2);
		CHECK(fixture.Got("battle_synced", 1) && fixture.Got("battle_synced", 2) && !fixture.Got("battle_synced", 3));
		// It cannot join a barrier of a generation that left it out.
		fixture.Loaded(3);
		CHECK(!fixture.Got("battle_synced", 3));
	}
	{
		// A spectator still retiring the last game stays in the table's list but
		// out of the next generation, and so out of its barrier.
		BarrierRoom fixture("barrier-retiring", 3, 3);
		fixture.Act(1, room::ActionKind::Queue); fixture.Act(2, room::ActionKind::Queue); fixture.Act(3, room::ActionKind::Watch);
		const auto first = fixture.Start(1, json::array({2}));
		fixture.Act(1, room::ActionKind::AbortMatch, first);
		fixture.Act(1, room::ActionKind::AcknowledgeTerminal, first);
		fixture.Act(2, room::ActionKind::AcknowledgeTerminal, first);
		const auto second = fixture.Start(0, json::array());
		CHECK(second > first);
		CHECK(fixture.server.RoomSnapshot()->tables[0].spectators.size() == 1);
		fixture.Loaded(1);
		fixture.Loaded(2);
		CHECK(fixture.Got("battle_synced", 1) && fixture.Got("battle_synced", 2));
	}
}

// A spectator that leaves before P1 has taken up the generation waits for P1's
// game_prepared to be told. It ends no game.
static void TestSpectatorLeavesBeforeP1Prepared() {
	BarrierRoom fixture("early-leave", 4, 3);
	fixture.Act(1, room::ActionKind::Queue); fixture.Act(2, room::ActionKind::Queue); fixture.Act(3, room::ActionKind::Watch);
	fixture.transport->outgoing.clear();
	fixture.Act(1, room::ActionKind::Ready); fixture.Act(2, room::ActionKind::Ready);
	const auto generation = fixture.server.RoomSnapshot()->tables[0].matchGeneration;
	fixture.transport->outgoing.clear();
	fixture.Act(3, room::ActionKind::Unwatch);
	CHECK(fixture.server.RoomSnapshot()->tables[0].phase == room::TablePhase::Playing);
	CHECK(!fixture.Got("game_end", 1) && !fixture.Got("game_end", 2) && !fixture.Got("game_peer_end", 1));
	// P1 takes up the generation and only now hears the spectator is gone.
	fixture.transport->outgoing.clear();
	fixture.Send(1, "game_prepared", generation, {{"spectators_optional", true}});
	CHECK(fixture.Got("game_peer_end", 1));
	fixture.transport->outgoing.clear();
	fixture.Send(2, "game_prepared", generation);
	CHECK(fixture.Got("game_connect", 1) && fixture.Got("game_connect", 2) && !fixture.Got("game_connect", 3));
	fixture.Send(1, "game_ready", generation, {{"slots", json::array()}});
	fixture.Send(2, "game_ready", generation);
	CHECK(fixture.server.RoomSnapshot()->tables[0].phase == room::TablePhase::Playing);
	CHECK(fixture.Got("game_start", 1) && fixture.Got("game_start", 2) && !fixture.Got("game_start", 3));
}

// Nothing sends `forward` or `battle_ggpo_frame`: the server drops both, even
// from a fighter at a live table, rather than relay and journal what a peer
// chose to send.
static void TestUnsentRelaysDropped() {
	ParticipantRoom fixture(SetupStage::Started);
	auto& server = fixture.server;
	const json src = server.cidMap.at(2), dest = server.cidMap.at(3);
	fixture.transport->outgoing.clear();
	fixture.transport->Push(2, {{"type", "forward"}, {"src", src}, {"dest", dest}, {"msg", {{"chosen", true}}}});
	fixture.transport->Push(2, {{"type", "battle_ggpo_frame"}, {"src", src}, {"dest", dest}, {"data", {1, 2, 3}}});
	fixture.Step();
	CHECK(fixture.transport->outgoing.empty());
}

// A participant whose control came back is sent again, unchanged and from the
// authority's own state, the setup step it may have missed while sends to it
// were dropped: its grant while Preparing, game_connect while Connecting.
// Nothing once it acknowledged that step, nothing from the start.
static void TestReconnectRepeatsSetupStep() {
	std::array<std::uint8_t, 16> room = {};
	room[0] = 11;
	const auto identity = [](session::Connection connection) {
		std::string value(64, '0');
		value[63] = "0123456789abcdef"[static_cast<std::size_t>(connection) & 15];
		return value;
	};
	const std::vector<session::MatchAuthority::Participant> participants = {
		{1, {"relay", "p1"}}, {2, {"relay", "p2"}}, {3, {"relay", "s1"}}};
	const auto rebind = [&](const protocol::ConnectionID& member) {
		for (const auto& participant : participants) if (participant.member == member) return participant.connection;
		return session::Connection(0);
	};
	std::vector<std::pair<session::Connection, json>> sent;
	const session::MatchAuthority::Send send = [&](session::Connection connection, const json& message) {
		sent.emplace_back(connection, message); return true;
	};
	const auto ack = [](const char* type, json extra = json::object()) {
		extra["type"] = type; extra["generation"] = 7; return extra;
	};
	using Phase = session::MatchAuthority::Phase;
	session::MatchAuthority authority(room, identity);
	CHECK(authority.BeginAtGeneration(participants, 7, send));
	const auto grants = sent; // one game_prepare per slot, in slot order
	CHECK(grants.size() == 3 && grants[1].first == 2);
	sent.clear();
	// Preparing: P2's own grant again, capability and all.
	CHECK(authority.Reconnected(2, send));
	CHECK(sent.size() == 1 && sent[0].first == 2 && sent[0].second == grants[1].second);
	sent.clear();
	// Nothing for P1 once it acknowledged its grant, or for a non-participant.
	CHECK(authority.Acknowledge(1, ack("game_prepared", {{"spectators_optional", true}}), send));
	sent.clear();
	CHECK(authority.Reconnected(1, send) && authority.Reconnected(9, send));
	CHECK(sent.empty());
	// Grants never cross a checkpoint: a successor has none to repeat. A
	// restore of the same preparation keeps them, as its digest names them.
	session::MatchAuthority successor(room, identity);
	CHECK(successor.RestorePortableCheckpoint(authority.PortableCheckpoint(), rebind));
	CHECK(successor.Reconnected(2, send) && sent.empty());
	CHECK(authority.RestorePortableCheckpoint(authority.PortableCheckpoint(), rebind));
	CHECK(authority.Reconnected(2, send));
	CHECK(sent.size() == 1 && sent[0].second == grants[1].second);
	// Connecting: game_connect again, also to the spectator still preparing.
	CHECK(authority.Acknowledge(2, ack("game_prepared"), send));
	CHECK(authority.GetPhase() == Phase::Connecting);
	sent.clear();
	CHECK(authority.Reconnected(2, send) && authority.Reconnected(3, send));
	CHECK(sent.size() == 2 && sent[0].first == 2 && sent[1].first == 3);
	for (const auto& item : sent) CHECK(item.second.at("type") == "game_connect" && item.second.at("generation") == 7);
	sent.clear();
	// Nothing once it reported ready, and nothing from the start.
	CHECK(authority.Acknowledge(2, ack("game_ready"), send));
	sent.clear();
	CHECK(authority.Reconnected(2, send) && sent.empty());
	CHECK(authority.Acknowledge(1, ack("game_ready", {{"slots", json::array({2})}}), send));
	CHECK(authority.GetPhase() == Phase::Started);
	sent.clear();
	CHECK(authority.Reconnected(2, send) && authority.Reconnected(3, send) && sent.empty());
}

// The server hands each connection whose control came back to the match
// authorities. The 1.7.1 tournament's cancelled games: P2's control dropped
// while the fighters were told to connect, P2 never dialled, and the setup
// timed out. Now P2 is told again once its control is back.
static void TestReconnectedFighterIsToldAgain() {
	// The game_prepare and game_connect the server sent since `from`.
	const auto setupSent = [](const ParticipantRoom& fixture, std::size_t from = 0) {
		std::vector<std::pair<session::Connection, json>> setup;
		for (std::size_t i = from; i < fixture.transport->outgoing.size(); ++i) {
			const auto& item = fixture.transport->outgoing[i];
			const auto type = item.second.value("type", std::string());
			if (type == "game_prepare" || type == "game_connect") setup.push_back(item);
		}
		return setup;
	};
	{
		// Preparing: the fighter that has not prepared gets its own grant again.
		ParticipantRoom fixture(SetupStage::P1Prepared);
		const auto grants = setupSent(fixture);
		const auto grant = std::find_if(grants.begin(), grants.end(), [](const auto& item) { return item.first == 3; });
		CHECK(grant != grants.end());
		const auto from = fixture.transport->outgoing.size();
		fixture.transport->reconnected = {1, 2, 3};
		fixture.Step();
		const auto again = setupSent(fixture, from);
		CHECK(again.size() == 1 && again[0].first == 3 && again[0].second == grant->second);
	}
	{
		// Connecting: game_connect again, to the fighter that came back only.
		ParticipantRoom fixture(SetupStage::FightersPrepared);
		const auto connects = setupSent(fixture);
		CHECK(std::count_if(connects.begin(), connects.end(), [](const auto& item) {
			return item.first == 3 && item.second.at("type") == "game_connect";
		}) == 1);
		const auto from = fixture.transport->outgoing.size();
		fixture.transport->reconnected = {3};
		fixture.Step();
		const auto again = setupSent(fixture, from);
		CHECK(again.size() == 1 && again[0].first == 3);
		CHECK(again[0].second.at("type") == "game_connect" && again[0].second.at("generation") == fixture.generation);
	}
	for (const bool opponentLeft : {false, true}) {
		ParticipantRoom fixture(SetupStage::FightersPrepared);
		auto& transport = *fixture.transport;
		auto& server = fixture.server;
		transport.outgoing.clear();
		server.SetAuthority(7, 0, true);
		transport.reconnected = {3};
		if (opponentLeft) transport.disconnected = {2};
		fixture.Step();
		CHECK(transport.outgoing.empty() && server.HasRecoveryCandidate());
		CHECK(server.ProposeCheckpoint(1, 7, 0, nullptr));
		const auto proposal = server.PendingProposal();
		CHECK(proposal && transport.outgoing.empty());
		CHECK(server.ApplyCommit(1, 7, 1, proposal->checkpoint, proposal->effectsDigest));
		const auto again = setupSent(fixture);
		if (opponentLeft) {
			CHECK(again.empty() && transport.Contains("game_end"));
		} else {
			CHECK(again.size() == 1 && again[0].first == 3);
			CHECK(again[0].second.at("type") == "game_connect" && again[0].second.at("generation") == fixture.generation);
		}
	}
	{
		// Started: the native sessions own the match; nothing is repeated.
		ParticipantRoom fixture(SetupStage::Started);
		fixture.server.SetAuthority(7, 0, true);
		const auto builds = fixture.server.RecoveryCheckpointBuilds();
		const auto from = fixture.transport->outgoing.size();
		fixture.transport->reconnected = {2, 3, 4};
		fixture.Step();
		CHECK(setupSent(fixture, from).empty());
		CHECK(!fixture.server.HasRecoveryCandidate() && fixture.server.RecoveryCheckpointBuilds() == builds);
	}
}

// The second fighter is behind every viewer in both bursts. One proposal
// must suffice for each phase, even with a full room.
static void TestReplicatedSetupPrefix(int members, bool classified) {
	ParticipantRoom fixture(SetupStage::Seated);
	auto& server = fixture.server;
	auto& transport = *fixture.transport;
	for (int i = 5; i <= members; ++i) {
		fixture.Join(i);
		fixture.Act(i, room::ActionKind::Watch);
	}
	fixture.Act(1, room::ActionKind::Watch);
	fixture.Act(2, room::ActionKind::Ready);
	fixture.Act(3, room::ActionKind::Ready);
	const auto generation = server.RoomSnapshot()->tables[0].matchGeneration;
	CHECK(generation != 0);
	server.SetAuthority(7, 0, true);
	transport.outgoing.clear();

	const auto burst = [&](const char* type, json p1) {
		const auto push = [&](int connection, json payload = json::object()) {
			payload["type"] = type; payload["generation"] = generation;
			transport.Push(connection, payload);
			if (classified) transport.incoming.back().tag = session::ClassifyRoomMessage(payload);
		};
		push(2, std::move(p1));
		push(1);
		for (int i = 4; i <= members; ++i) push(i);
		push(3);
	};
	auto slots = json::array();
	for (int slot = 2; slot < members; ++slot) slots.push_back(slot);
	burst("game_prepared", {{"spectators_optional", true}});
	burst("game_ready", {{"slots", std::move(slots)}});

	std::uint64_t revision = 0;
	for (const auto* effect : {"game_connect", "game_start"}) {
		fixture.Step();
		CHECK(transport.outgoing.empty());
		CHECK(server.ProposeCheckpoint(revision + 1, 7, revision, nullptr));
		const auto proposal = server.PendingProposal();
		CHECK(proposal && transport.outgoing.empty());
		CHECK(server.ApplyCommit(revision + 1, 7, revision + 1, proposal->checkpoint, proposal->effectsDigest));
		++revision;
		std::set<session::Connection> recipients;
		for (const auto& sent : transport.outgoing) {
			CHECK(sent.second.at("type") == effect && sent.second.at("generation") == generation);
			CHECK(recipients.insert(sent.first).second);
		}
		for (int i = 1; i <= members; ++i) CHECK(recipients.count(i));
		transport.outgoing.clear();
	}
	CHECK(transport.incoming.empty());
}

static void TestSetupReplyBoundaries() {
	ParticipantRoom fixture(SetupStage::P1Prepared);
	auto& transport = *fixture.transport;
	transport.outgoing.clear();
	fixture.server.SetAuthority(7, 0, true);
	const auto generation = fixture.generation;
	// Optional viewers trickling in over several ticks cannot advance the
	// phase. Their replies must not fence the fighter behind a checkpoint.
	for (int retry = 0; retry < 2; ++retry) {
		fixture.Acknowledge(4, "game_prepared");
		CHECK(!fixture.server.HasRecoveryCandidate() && transport.outgoing.empty());
	}
	// A different generation stops the prefix. The live reply stays queued.
	transport.Push(3, {{"type", "game_prepared"}, {"generation", generation + 1}});
	json live = {{"type", "game_prepared"}, {"generation", static_cast<std::int64_t>(generation)}};
	transport.Push(3, live);
	transport.incoming.back().tag = session::ClassifyRoomMessage(live);
	fixture.Step();
	CHECK(!fixture.server.HasRecoveryCandidate() && transport.incoming.size() == 1);
	fixture.Step();
	CHECK(fixture.server.ProposeCheckpoint(1, 7, 0, nullptr));
	const auto proposal = fixture.server.PendingProposal();
	CHECK(proposal && transport.outgoing.empty());
	CHECK(fixture.server.ApplyCommit(1, 7, 1, proposal->checkpoint, proposal->effectsDigest));
	CHECK(transport.Contains("game_connect"));
	transport.outgoing.clear();
	fixture.Acknowledge(4, "game_ready");
	CHECK(!fixture.server.HasRecoveryCandidate() && transport.outgoing.empty());
}

int main() {
	TestReconnectRepeatsSetupStep();
	TestReconnectedFighterIsToldAgain();
	TestReplicatedSetupPrefix(4, false);
	TestReplicatedSetupPrefix(room::MaximumMembers, true);
	TestSetupReplyBoundaries();
	TestOptionalSpectatorBarrier();
	TestFourFighterMesh();
	TestRetiringSpectatorProjection();
	TestRoomBattleBarrier();
	TestSpectatorLeavesBeforeP1Prepared();
	TestUnsentRelaysDropped();
	std::cout << "Session server mock transport barriers tests passed\n";
}
