// A seat's payload (docs/design/SEAT_PAYLOAD.md) under a game whose seats carry
// one: the team catalog (team_seat_catalog.cxx), whose picks are SFxT's teams
// and whose payload is SFxT's colours, 20 palette ids of 0 to 63. Its
// Catalog() links ahead of SF4's (cmake/sf4e_test_targets.cmake).
//
//   - SeatPayload holds at most MaxSeatPayloadBytes, and its wire form is
//     lowercase hex that a reader refuses whole when it is anything else.
//   - A message whose payloads are empty is written as before: no key.
//   - ValidSeatPick wants the catalog's exact size and the game's rule.
//   - In a room, each fighter's payload rides with their pick to the room's
//     authority, which refuses a wrong one and keeps a Ready seat's; a change
//     made while not Ready reaches every member and takes back no Ready; and
//     at the match's start each participant, fighters and spectator, reads
//     both seats' payloads intact from the match data a game's battle reads;
//     the room keeps each on its member as well, for every member's board.
#include "session_server_transport_support.hxx"
#include "session_client_mock.hxx"
#include "../common/GameCatalog.hxx"
#include "../common/StageCatalog.hxx"

#include <cstring>
#include <vector>

namespace {
using selection::MaxSeatPayloadBytes;
using selection::SeatPayload;

SeatPayload Payload(std::vector<std::uint8_t> bytes) {
	SeatPayload payload;
	CHECK(payload.Assign(bytes.data(), bytes.size()));
	return payload;
}
// Twenty palette ids, `first` and counting up (wrapping at 64).
SeatPayload Colours(std::uint8_t first) {
	std::vector<std::uint8_t> ids;
	for (int i = 0; i < 20; ++i) ids.push_back(static_cast<std::uint8_t>((first + i) % 64));
	return Payload(ids);
}
// A team: `point` with partner `partner`, each in its first costume and colour.
wire::ConfirmedCharaConditions Team(int point, int partner) {
	selection::Pick pick;
	pick.fighter = point; pick.ultra = partner;
	wire::ConfirmedCharaConditions chara{};
	selection::ToNative(pick, chara);
	return chara;
}
template <class T> bool Refused(const json& value) {
	try { value.get<T>(); } catch (const json::exception&) { return true; }
	return false;
}

void TestPayloadBounds() {
	SeatPayload payload;
	CHECK(payload.empty() && payload.size() == 0 && payload == SeatPayload());
	std::vector<std::uint8_t> bytes(MaxSeatPayloadBytes + 1, 7);
	CHECK(!payload.Assign(bytes.data(), bytes.size()) && payload.empty());
	CHECK(payload.Assign(bytes.data(), MaxSeatPayloadBytes) && payload.size() == MaxSeatPayloadBytes);
	const auto full = payload;
	CHECK(!payload.Assign(bytes.data(), bytes.size()) && payload == full);
	// A shorter payload leaves nothing of the longer one behind.
	CHECK(payload.Assign(bytes.data(), 3) && payload.size() == 3 && payload != full && payload == Payload({7, 7, 7}));
	CHECK(Payload({1, 2}) != Payload({1, 2, 0}) && Payload({1, 2}) != Payload({2, 1}));
}

void TestPayloadWire() {
	CHECK(json(SeatPayload()) == "");
	CHECK(json(Payload({0x00, 0x3f, 0xa5, 0xff})) == "003fa5ff");
	CHECK(json("003fa5ff").get<SeatPayload>() == Payload({0x00, 0x3f, 0xa5, 0xff}));
	CHECK(json("").get<SeatPayload>().empty());
	const std::vector<std::uint8_t> most(MaxSeatPayloadBytes, 0xab);
	CHECK(json(json(Payload(most)).get<std::string>()).get<SeatPayload>() == Payload(most));
	for (const json& bad : {json("003FA5FF"), json("003"), json("0g"), json(" 00"), json(std::string(2 * MaxSeatPayloadBytes + 2, '0')),
		json(12), json(nullptr), json::array({0, 63}), json::object()})
		CHECK(Refused<SeatPayload>(bad));
}

// Empty payloads write nothing, so a game whose seats carry none (SF4, SFV) sends
// the bytes it sent before them (RoomPrivateGolden pins those bytes).
void TestEmptyPayloadsWriteNothing() {
	protocol::PreBattleSetChara setChara;
	setChara.chara = Team(12, 3);
	CHECK(json(setChara).dump() == json({{"type", setChara.type}, {"chara", setChara.chara}}).dump());
	CHECK(!json(protocol::MatchData()).contains("seatPayload"));
	setChara.seatPayload = Colours(5);
	const json carried = setChara;
	CHECK(carried.at("seatPayload") == json(Colours(5)));
	CHECK(carried.get<protocol::PreBattleSetChara>().seatPayload == Colours(5));
	json oversize = carried; oversize["seatPayload"] = std::string(2 * MaxSeatPayloadBytes + 2, '1');
	CHECK(Refused<protocol::PreBattleSetChara>(oversize));

	protocol::MatchData match;
	match.seatPayload[1] = Colours(9);
	const json written = match;
	CHECK(written.at("seatPayload") == json::array({"", json(Colours(9))}));
	const auto read = written.get<protocol::MatchData>();
	CHECK(read.seatPayload[0].empty() && read.seatPayload[1] == Colours(9));
	for (const json& bad : {json::array({""}), json::array({"", "", ""}), json("00"), json::array({"", "0G"})}) {
		json value = written; value["seatPayload"] = bad;
		CHECK(Refused<protocol::MatchData>(value));
	}
	match.Clear();
	CHECK(match.seatPayload[1].empty());
}

void TestCatalogRule() {
	CHECK(ember::Usable(ember::Catalog()) && ember::Catalog().seatPayloadBytes == 20);
	const auto team = selection::FromNative(Team(1, 2));
	CHECK(ember::ValidSeatPick(team, Colours(0), false, 0));
	CHECK(ember::ValidSeatPick(team, Colours(44), false, 0)); // ids up to 63, wrapping
	CHECK(!ember::ValidSeatPick(team, SeatPayload(), false, 0));
	CHECK(!ember::ValidSeatPick(team, Payload(std::vector<std::uint8_t>(19, 0)), false, 0));
	CHECK(!ember::ValidSeatPick(team, Payload(std::vector<std::uint8_t>(21, 0)), false, 0));
	std::vector<std::uint8_t> ids(20, 0); ids[19] = 64;
	CHECK(!ember::ValidSeatPick(team, Payload(ids), false, 0));
	// The pick's own rule still holds: a team of one fighter twice is no team.
	CHECK(!ember::ValidSeatPick(selection::FromNative(Team(2, 2)), Colours(0), false, 0));
	// The table's game rule reaches the game's payload rule, and only the game's own choices are a rule.
	const SeatPayload plain = Payload(std::vector<std::uint8_t>(20, 0));
	CHECK(ember::ValidSeatPick(team, plain, false, 1) && !ember::ValidSeatPick(team, Colours(9), false, 1));
	CHECK(!ember::ValidSeatPick(team, plain, false, 2));
	sf4e::room::Rules rules;
	rules.gameRule = 1;
	CHECK(ember::PlayableRules(rules, sf4e::room::Teams::Singles));
	rules.gameRule = 2;
	CHECK(rules.Valid() && !ember::PlayableRules(rules, sf4e::room::Teams::Singles));
	// A catalog that declares a size must judge it; one that declares none needs no rule.
	ember::GameCatalog catalog = ember::Catalog();
	catalog.validSeatPayload = nullptr;
	CHECK(!ember::Usable(catalog));
	catalog.seatPayloadBytes = 0;
	CHECK(ember::Usable(catalog));
	catalog.seatPayloadBytes = static_cast<int>(MaxSeatPayloadBytes) + 1;
	catalog.validSeatPayload = ember::Catalog().validSeatPayload;
	CHECK(!ember::Usable(catalog));
}

// The last data_update the room sent `connection`, or null.
const json* LastDataUpdate(const MockTransport& transport, session::Connection connection) {
	const json* last = nullptr;
	for (const auto& sent : transport.outgoing)
		if (sent.first == connection && sent.second.at("type") == "data_update") last = &sent.second;
	return last;
}

// What a member's room client holds once `update` reaches it: the match data
// its game's battle reads (SessionClient::_matchData), and whether the game's
// entry check takes the match (FindMatchProblem).
struct Received { protocol::MatchData match; protocol::MatchProblem problem; };
Received Receive(const json& update) {
	SessionClient::Callbacks callbacks = {};
	callbacks.OnError = [](SessionClient::ErrorType, SessionClient*, const SessionClient::Callbacks&) {};
	std::string name = "Player 1";
	SessionClient client(callbacks, "build", 30000, name);
	auto* transport = new test::MockClient();
	CHECK(client.Connect(std::unique_ptr<session::ClientTransport>(transport), false) == 0);
	transport->state = session::ConnectionState::Connected;
	CHECK(client.Step() == 0);
	transport->Push(update);
	CHECK(client.Step() == 0);
	return {client._matchData, protocol::FindMatchProblem(client._lobbyData, client._matchData)};
}

void TestRoomCarriesEachSeatsPayload() {
	ParticipantRoom fixture(SetupStage::Seated);
	auto& server = fixture.server;
	auto* transport = fixture.transport;
	const auto& table = server.RoomSnapshot()->tables[0];
	const session::Connection p1 = table.p1 == server.roomMembers.at(2) ? 2 : 3;
	const session::Connection p2 = p1 == 2 ? 3 : 2;
	const session::Connection spectator = 4;
	const auto& match = server._roomMatchData[0];
	const auto share = [&](session::Connection connection, const wire::ConfirmedCharaConditions& chara, const SeatPayload& payload) {
		protocol::PreBattleSetChara message;
		message.chara = chara; message.seatPayload = payload;
		transport->Push(connection, json(message)); fixture.Step();
	};

	protocol::PreBattleSetStage stage;
	stage.stageID = selection::StageList()[0].id;
	transport->Push(p1, json(stage)); fixture.Step();
	share(p1, Team(1, 2), Colours(0));
	share(p2, Team(3, 4), Colours(30));
	CHECK(match.seatPayload[0] == Colours(0) && match.seatPayload[1] == Colours(30));

	// The authority refuses a payload the game does not play, and keeps the seat's last.
	const json good = [&] { protocol::PreBattleSetChara m; m.chara = Team(3, 4); m.seatPayload = Colours(31); return json(m); }();
	std::vector<std::uint8_t> outOfPalette(20, 1); outOfPalette[0] = 64;
	for (const json& payload : {json(""), json(Payload(std::vector<std::uint8_t>(19, 1))), json(Payload(std::vector<std::uint8_t>(21, 1))),
		json(Payload(outOfPalette)), json(std::string(2 * MaxSeatPayloadBytes + 2, '1')), json("XYZ"), json(5)}) {
		json message = good; message["seatPayload"] = payload;
		transport->Push(p2, message); fixture.Step();
		CHECK(match.seatPayload[1] == Colours(30) && match.chara[1].charaID == 3);
	}
	json missing = good; missing.erase("seatPayload");
	transport->Push(p2, missing); fixture.Step();
	CHECK(match.seatPayload[1] == Colours(30));

	// P1 readies; P2, not Ready, edits their colours. The change reaches every
	// member and takes back nobody's Ready, as a costume or colour change does not.
	fixture.Act(p1, room::ActionKind::Ready);
	CHECK(server.RoomSnapshot()->tables[0].ready[0]);
	transport->outgoing.clear();
	share(p2, Team(3, 4), Colours(40));
	CHECK(match.seatPayload[1] == Colours(40) && server.RoomSnapshot()->tables[0].ready[0]);
	for (const auto member : {p1, p2, spectator}) {
		const json* update = LastDataUpdate(*transport, member);
		CHECK(update && Receive(*update).match.seatPayload[1] == Colours(40));
	}
	// The room keeps it on the member too, for every member's board (Member::seatPayload), and its snapshot carries it;
	// a member's payload of the wrong size or not hex reads as none.
	const auto* shared = room::FindMember(*server.RoomSnapshot(), server.roomMembers.at(p2));
	CHECK(shared && shared->seatPayload == Colours(40));
	CHECK(json(*shared).get<room::Member>().seatPayload == Colours(40));
	json malformed = json(*shared);
	malformed["seat_payload"] = json(Payload(std::vector<std::uint8_t>(19, 1)));
	CHECK(malformed.get<room::Member>().seatPayload.empty());
	malformed["seat_payload"] = "XYZ";
	CHECK(malformed.get<room::Member>().seatPayload.empty());
	// P1 is Ready: their payload is the one P2 sees at the start, whatever they send.
	share(p1, Team(1, 2), Colours(7));
	CHECK(match.seatPayload[0] == Colours(0));

	// The match starts, and every participant's match data holds both seats' payloads.
	transport->outgoing.clear();
	fixture.Act(p2, room::ActionKind::Ready);
	CHECK(transport->Contains("game_prepare"));
	for (const auto member : {p1, p2, spectator}) {
		const json* update = LastDataUpdate(*transport, member);
		CHECK(update);
		const auto received = Receive(*update);
		CHECK(received.match.seatPayload[0] == Colours(0) && received.match.seatPayload[1] == Colours(40));
		CHECK(received.match.chara[0].charaID == 1 && received.match.chara[1].charaID == 3);
		CHECK(received.problem == protocol::MatchProblem::None);
	}
	// A seat whose payload the game cannot play is a fighter the game cannot take.
	protocol::MatchData wrong = match;
	wrong.seatPayload[0] = SeatPayload();
	protocol::LobbyData lobby;
	lobby.editionSelect = false;
	CHECK(protocol::FindMatchProblem(lobby, match) == protocol::MatchProblem::None);
	CHECK(protocol::FindMatchProblem(lobby, wrong) == protocol::MatchProblem::Fighter);
	// The room's recovery checkpoint carries them too.
	const auto replica = fixture.Replica();
	CHECK(ParticipantRoom::Imports(*replica, server.RecoveryCheckpoint()));
	CHECK(replica->_roomMatchData[0].seatPayload[0] == Colours(0) && replica->_roomMatchData[0].seatPayload[1] == Colours(40));
}

// The member's own send refuses a payload the game does not play before it leaves.
void TestClientRefusesBeforeSending() {
	SessionClient::Callbacks callbacks = {};
	callbacks.OnError = [](SessionClient::ErrorType, SessionClient*, const SessionClient::Callbacks&) {};
	std::string name = "Player 1";
	SessionClient client(callbacks, "build", 30000, name);
	auto* transport = new test::MockClient();
	CHECK(client.Connect(std::unique_ptr<session::ClientTransport>(transport), false) == 0);
	transport->state = session::ConnectionState::Connected;
	CHECK(client.Step() == 0);
	transport->sent.clear();
	CHECK(client.PreBattle_SetChara(Team(1, 2), SeatPayload()) == session::SendResult::InvalidPayload);
	CHECK(client.PreBattle_SetChara(Team(1, 2), Payload(std::vector<std::uint8_t>(20, 64))) == session::SendResult::InvalidPayload);
	CHECK(transport->sent.empty());
	CHECK(client.PreBattle_SetChara(Team(1, 2), Colours(12)) == session::SendResult::Queued);
	CHECK(transport->sent.size() == 1 && transport->sent.back().at("seatPayload") == json(Colours(12)));
}
}

int main() {
	TestPayloadBounds();
	TestPayloadWire();
	TestEmptyPayloadsWriteNothing();
	TestCatalogRule();
	TestRoomCarriesEachSeatsPayload();
	TestClientRefusesBeforeSending();
	std::cout << "Seat payload tests passed\n";
}
