#include "session_client_mock.hxx"
#include "../session/sf4e__SessionClient.hxx"
#include "../session/IrohRoom.hxx"
#include <cstdlib>
#include <iostream>

#include "test_support.hxx"

using namespace sf4e;
using nlohmann::json;
using sf4e::test::MockClient;
namespace protocol = sf4e::SessionProtocol;

static void TestFailedRoomCanLeaveAfterNativeTeardown() {
	platform::HelperClient helper;
	session::IrohRoom room(helper);
	room.Poll();
	CHECK(room.GetState() == session::IrohRoom::State::Failed);
	CHECK(!room.Coordination().writable && !room.Coordination().rebound);
	CHECK(!room.CloseFailedRoom(true));
	CHECK(room.GetState() == session::IrohRoom::State::Failed);
	CHECK(room.CloseFailedRoom(false));
	// No helper epoch was opened in this fixture, so retirement is immediate.
	CHECK(room.GetState() == session::IrohRoom::State::Idle);
	CHECK(!room.CloseFailedRoom(false));
}

// A refused join is kept as this connection's answer and cleared by the next
// connection, so a later transport failure is not mistaken for a refusal.
static void TestJoinRejectionBelongsToOneConnection() {
	SessionClient::Callbacks callbacks = {};
	callbacks.OnError = [](SessionClient::ErrorType, SessionClient*, const SessionClient::Callbacks&) {};
	std::string name = "Player";
	SessionClient client(callbacks, "build", 30000, name);
	auto* transport = new MockClient();
	CHECK(client.Connect(std::unique_ptr<session::ClientTransport>(transport), false) == 0);
	transport->state = session::ConnectionState::Connected;
	CHECK(client.Step() == 0 && !client.JoinRejection());
	protocol::SessionJoinReject reject; reject.result = protocol::JR_NAME_TAKEN;
	transport->Push(json(reject));
	CHECK(client.Step() < 0);
	CHECK(client.JoinRejection() == SessionClient::ErrorType::SCE_JOIN_REJECTED_NAME_TAKEN);
	CHECK(client.Connect(std::unique_ptr<session::ClientTransport>(new MockClient()), false) == 0);
	CHECK(!client.JoinRejection());
}

// A public room's refusals have their own words; every other refusal reads as before.
static void TestPublicJoinRejectionWording() {
	using Error = SessionClient::ErrorType;
	CHECK(std::string(SessionClient::PublicJoinRejectionKey(Error::SCE_JOIN_REJECTED_LOBBY_FULL)) == "public.failure.full_or_locked");
	CHECK(std::string(SessionClient::PublicJoinRejectionKey(Error::SCE_JOIN_REJECTED_REQUEST_INVALID)) == "public.failure.turned_away");
	CHECK(std::string(SessionClient::PublicJoinRejectionKey(Error::SCE_JOIN_REJECTED_HASH_INVALID)) == "runtime.build_mismatch");
	// A public room's name taken is often the player's own seat, still held after a drop; a private room's is a name to change.
	CHECK(std::string(SessionClient::PublicJoinRejectionKey(Error::SCE_JOIN_REJECTED_NAME_TAKEN)) == "public.failure.name_taken");
	CHECK(std::string(SessionClient::JoinRejectionKey(Error::SCE_JOIN_REJECTED_NAME_TAKEN)) == "room.reject.name_taken");
	// A PC that knows of an update is the older build; only the build refusal says so.
	CHECK(std::string(SessionClient::JoinRejectionKey(Error::SCE_JOIN_REJECTED_HASH_INVALID, true)) == "runtime.build_mismatch_update");
	CHECK(std::string(SessionClient::PublicJoinRejectionKey(Error::SCE_JOIN_REJECTED_HASH_INVALID, true)) == "runtime.build_mismatch_update");
	CHECK(std::string(SessionClient::JoinRejectionKey(Error::SCE_JOIN_REJECTED_LOBBY_FULL, true)) == "runtime.room_full");
	CHECK(std::string(SessionClient::JoinRejectionKey(Error::SCE_JOIN_REJECTED_LOBBY_FULL)) == "runtime.room_full");
	CHECK(std::string(SessionClient::JoinRejectionKey(Error::SCE_JOIN_REJECTED_REQUEST_INVALID)) == "runtime.room_request_failed");
}

// One builder serves the hello admission and the fallback join_req, and both
// carry the transport's latency route.
static void TestJoinRequestCarriesLatency() {
	SessionClient::Callbacks callbacks = {};
	callbacks.OnError = [](SessionClient::ErrorType, SessionClient*, const SessionClient::Callbacks&) {};
	std::string name = "Player";
	const auto route = LatencyRoute::Parsed(std::string(64, 'c'), "use1");
	SessionClient room(callbacks, "build", 30000, name);
	room.RequireCustomRooms();
	auto* roomTransport = new MockClient();
	roomTransport->latency = route;
	CHECK(room.Connect(std::unique_ptr<session::ClientTransport>(roomTransport), false) == 0);
	roomTransport->state = session::ConnectionState::Connected;
	CHECK(room.Step() == 0 && roomTransport->sent.size() == 1);
	const auto admission = roomTransport->sent.back().at("admission").get<protocol::SessionJoinRequest>();
	CHECK(admission.latency.endpoint == route.endpoint && admission.latency.relay == "use1" && admission.customRooms);
	SessionClient legacy(callbacks, "build", 30000, name);
	auto* legacyTransport = new MockClient();
	legacyTransport->latency = route;
	CHECK(legacy.Connect(std::unique_ptr<session::ClientTransport>(legacyTransport), false) == 0);
	legacyTransport->state = session::ConnectionState::Connected;
	CHECK(legacy.Step() == 0);
	protocol::SessionHelloResp hello; hello.cid = {"room", "player"};
	legacyTransport->Push(json(hello)); CHECK(legacy.Step() == 0);
	CHECK(legacyTransport->sent.back().at("type") == "join_req");
	CHECK(legacyTransport->sent.back().get<protocol::SessionJoinRequest>().latency.endpoint == route.endpoint);
	// A transport with no route sends no key.
	SessionClient none(callbacks, "build", 30000, name);
	none.RequireCustomRooms();
	auto* noneTransport = new MockClient();
	CHECK(none.Connect(std::unique_ptr<session::ClientTransport>(noneTransport), false) == 0);
	noneTransport->state = session::ConnectionState::Connected;
	CHECK(none.Step() == 0 && !noneTransport->sent.back().at("admission").contains("latency"));
}

static void TestTerminalAckLifecycle();

struct Observer { int ready = 0, synced = 0, error = 0; };
int main() {
	TestFailedRoomCanLeaveAfterNativeTeardown();
	TestJoinRejectionBelongsToOneConnection();
	TestPublicJoinRejectionWording();
	TestJoinRequestCarriesLatency();
	TestTerminalAckLifecycle();
	Observer observer;
	SessionClient::Callbacks callbacks = {};
	callbacks.data = &observer;
	callbacks.OnReady = [](SessionClient*, const SessionClient::Callbacks& c) { ++static_cast<Observer*>(c.data)->ready; };
	callbacks.OnBattleSynced = [](SessionClient*, const SessionClient::Callbacks& c) { ++static_cast<Observer*>(c.data)->synced; };
	callbacks.OnError = [](SessionClient::ErrorType, SessionClient*, const SessionClient::Callbacks& c) { ++static_cast<Observer*>(c.data)->error; };
	std::string name = "Player";
	std::uint64_t joinMs = 0;
	SessionClient client(callbacks, "build", 30000, name, [&] { return joinMs; });
	CHECK(client.Step() == 0);
	CHECK(client.Lobby_Ready() == session::SendResult::NotConnected);
	for (int invalid : {-1, 22, 23, 30, 255, INT32_MAX})
		CHECK(client.PreBattle_SetStage(invalid) == session::SendResult::InvalidPayload);
	for (int cycle = 0; cycle < 20; ++cycle) {
		auto* transport = new MockClient();
		CHECK(client.Connect(std::unique_ptr<session::ClientTransport>(transport), false) == 0);
		CHECK(client.Step() == 0 && transport->sent.empty());
		transport->state = session::ConnectionState::Connected;
		CHECK(client.Step() == 0 && client.IsConnected());
		CHECK(transport->sent.size() == 1 && transport->sent[0]["type"] == "hello");
		CHECK(client.ServerAddress() == "127.0.0.1");
		protocol::SessionHelloResp hello; hello.cid = {"room", "player"};
		if (cycle == 0) transport->writable = false;
		transport->Push(json(hello)); CHECK(client.Step() == 0);
		if (cycle == 0) {
			// The CID and authenticated admission request are separate reliable
			// sends. A transient queue failure must leave the request pending.
			CHECK(transport->sent.size() == 1);
			transport->writable = true;
			joinMs += 100;
			CHECK(client.Step() == 0 && transport->sent.size() == 2);
			joinMs += 499;
			for (int poll = 0; poll < 80; ++poll) CHECK(client.Step() == 0);
			CHECK(transport->sent.size() == 2);
			++joinMs;
			CHECK(client.Step() == 0 && transport->sent.size() == 3);
		}
		CHECK(transport->sent.back()["type"] == "join_req");
		CHECK(transport->sent.back()["username"] == "Player");
		// Ready is a room action: before the room's first snapshot there is no
		// table to be Ready at, and nothing is sent.
		const auto beforeReady = transport->sent.size();
		CHECK(client.Lobby_Ready() == session::SendResult::NotConnected);
		CHECK(transport->sent.size() == beforeReady);
		protocol::SessionDataUpdate update;
		update.lobbyData = protocol::LobbyData::NULL_LOBBY;
		update.lobbyData.members.push_back({hello.cid, name, "", 30000, 0});
		transport->Push(json(update)); CHECK(client.Step() == 0);
		CHECK(client._lobbyData.members.size() == 1 && client._lobbyData.members[0].name == name);
		transport->Push(json(protocol::BattleSynced()));
		CHECK(client.Step() == 0);
		CHECK(client._outstandingReadyRequestNumber == -1);
		// Only an authorized match says the fighters are ready (NotifyAuthorizedReady).
		CHECK(observer.ready == 0 && observer.synced == cycle + 1);
		const auto admittedJoinRequests = std::count_if(transport->sent.begin(), transport->sent.end(), [](const json& message) {
			return message.value("type", std::string()) == "join_req";
		});
		joinMs += 3000;
		for (int tick = 0; tick < 20; ++tick) CHECK(client.Step() == 0);
		CHECK(std::count_if(transport->sent.begin(), transport->sent.end(), [](const json& message) {
			return message.value("type", std::string()) == "join_req";
		}) == admittedJoinRequests);
		for (const auto& stage : selection::StageList()) {
			CHECK(client.PreBattle_SetStage(stage.id) == session::SendResult::Queued);
			CHECK(transport->sent.back()["stageID"] == stage.id);
		}
		const auto sentCount = transport->sent.size();
		for (int invalid : {-1, 22, 23, 30, 255, INT32_MAX})
			CHECK(client.PreBattle_SetStage(invalid) == session::SendResult::InvalidPayload);
		CHECK(transport->sent.size() == sentCount);
		transport->state = session::ConnectionState::Failed;
		CHECK(client.Step() == -1 && !client.IsConnected());
		// A failed Step must leave the object alive for its owner to handle.
		CHECK(client._cid == hello.cid);
		client.Disconnect();
		CHECK(client._lobbyData.members.empty() && client._cid.host.empty());
	}
	CHECK(observer.error == 0);
	// A queued native grant may arrive after the previous match releases its
	// projection. Once the new grant freezes the selected table, room snapshots
	// must not rewrite the legacy roster until the coordinator releases it.
	std::string roomName = "Player";
	SessionClient roomClient(callbacks, "build", 30000, roomName);
	roomClient.RequireCustomRooms();
	roomClient.SetProfileMain(13);
	roomClient.SetProfileLink(NetworkLink::Wired);
	roomClient.SetProfileNat(NatClass::Strict);
	auto* roomTransport = new MockClient();
	CHECK(roomClient.Connect(std::unique_ptr<session::ClientTransport>(roomTransport), false) == 0);
	roomTransport->state = session::ConnectionState::Connected;
	CHECK(roomClient.Step() == 0);
	CHECK(roomTransport->sent.size() == 1 && roomTransport->sent.back().at("admission").value("mainFighter", -1) == 13 &&
		roomTransport->sent.back().at("admission").value("link", -1) == static_cast<int>(NetworkLink::Wired) &&
		roomTransport->sent.back().at("admission").value("nat", -1) == static_cast<int>(NatClass::Strict));
	// The player showed no Steam profile (the default), so the admission carries no key for it.
	CHECK(!roomTransport->sent.back().at("admission").contains("steamId")&&!roomTransport->sent.back().at("admission").contains("country"));
	{
		// One who shows it sends the exact decimal text, and the server's profile reads it back.
		SessionClient sharing(callbacks, "build", 30000, roomName);
		sharing.RequireCustomRooms();
		sharing.SetProfileSteam(sf4e::SteamId::Parsed("76561200000000000"));
		sharing.SetProfileCountry(sf4e::CountryCode::Parsed("JP"));
		auto* sharingTransport = new MockClient();
		CHECK(sharing.Connect(std::unique_ptr<session::ClientTransport>(sharingTransport), false) == 0);
		sharingTransport->state = session::ConnectionState::Connected;
		CHECK(sharing.Step() == 0 && sharingTransport->sent.size() == 1);
		const auto& admission = sharingTransport->sent.back().at("admission");
		CHECK(admission.at("steamId").is_string() && admission.at("steamId").get<std::string>() == "76561200000000000");
		CHECK(admission.get<protocol::SessionJoinRequest>().Profile().steamId.ToString() == "76561200000000000");
		// The country it shows travels the same way.
		CHECK(admission.at("country") == "JP" && admission.get<protocol::SessionJoinRequest>().Profile().country.ToString() == "JP");
		// A value that is not a SteamId, or not text, joins as nobody sharing.
		for (const json invalid : { json("76561190000000000"), json("x"), json(76561200000000000ull), json(nullptr) }) {
			json forged = admission;
			forged["steamId"] = invalid;
			CHECK(!forged.get<protocol::SessionJoinRequest>().Profile().steamId.Present());
		}
		sharing.Disconnect();
	}	protocol::SessionHelloResp roomHello; roomHello.cid = {"room", "player"};
	roomHello.roomMember = 1; roomHello.authenticatedEndpoint = "player"; roomHello.incarnation = 11;
	roomTransport->Push(json(roomHello)); CHECK(roomClient.Step() == 0);
	// The committed hello already performed custom-room admission. It must not
	// start the legacy join_req retry loop while the projection is in flight.
	CHECK(roomTransport->sent.size() == 1);
	room::Snapshot roomSnapshot;
	roomSnapshot.roomEpoch = 1; roomSnapshot.revision = 1; roomSnapshot.name = "Room";
	roomSnapshot.capacity = 2; roomSnapshot.host = 1; roomSnapshot.localMember = 1;
	roomSnapshot.members = {
		room::Member{1, "Player", {"room", "player"}, true, room::MemberStatus::Seated, 0, 0, 1},
		room::Member{2, "Guest", {"room", "guest"}, false, room::MemberStatus::Seated, 0, 1, 2},
	};
	for (std::size_t table = 0; table < room::TableCount; ++table) roomSnapshot.tables[table].id = static_cast<std::uint8_t>(table);
	roomSnapshot.tables[0].p1 = 1; roomSnapshot.tables[0].p2 = 2;
	protocol::RoomSnapshotMessage roomMessage; roomMessage.snapshot = roomSnapshot;
	roomTransport->Push(json(roomMessage)); CHECK(roomClient.Step() == 0);
	CHECK(roomClient._lobbyData.members.size() == 2 && roomClient._lobbyData.members[1].name == "Guest");
	CHECK(!roomClient._lobbyData.trainingMode && roomClient._lobbyData.roundTime.integral == room::DefaultRoundTime);
	{
		// A Practice room's table projects a Practice match at the longest
		// round time, whatever time its rules hold.
		SessionClient practiceClient(callbacks, "build", 30000, roomName);
		practiceClient.RequireCustomRooms();
		auto* practiceTransport = new MockClient();
		CHECK(practiceClient.Connect(std::unique_ptr<session::ClientTransport>(practiceTransport), false) == 0);
		practiceTransport->state = session::ConnectionState::Connected;
		CHECK(practiceClient.Step() == 0);
		practiceTransport->Push(json(roomHello)); CHECK(practiceClient.Step() == 0);
		auto practice = roomSnapshot;
		practice.practice = true; practice.tables[0].rules.roundTime = 60;
		protocol::RoomSnapshotMessage practiceMessage; practiceMessage.snapshot = practice;
		practiceTransport->Push(json(practiceMessage)); CHECK(practiceClient.Step() == 0);
		CHECK(practiceClient._lobbyData.trainingMode && practiceClient._lobbyData.roundTime.integral == room::PracticeRoundTime);
	}
	{
		// The client advertises roomChatDelta, and a snapshot marked
		// chat_unchanged keeps the chat it holds.
		SessionClient chatClient(callbacks, "build", 30000, roomName);
		chatClient.RequireCustomRooms();
		auto* chatTransport = new MockClient();
		CHECK(chatClient.Connect(std::unique_ptr<session::ClientTransport>(chatTransport), false) == 0);
		chatTransport->state = session::ConnectionState::Connected;
		CHECK(chatClient.Step() == 0);
		CHECK(chatTransport->sent.back().at("admission").value("roomChatDelta", false));
		chatTransport->Push(json(roomHello)); CHECK(chatClient.Step() == 0);
		auto withChat = roomSnapshot;
		room::ChatMessage line; line.sequence = 1; line.sender = withChat.members.front().id; line.text = "hi";
		withChat.chat = {line};
		protocol::RoomSnapshotMessage chatMessage; chatMessage.snapshot = withChat;
		chatTransport->Push(json(chatMessage)); CHECK(chatClient.Step() == 0);
		CHECK(chatClient.GetRoomSnapshot().chat.size() == 1);
		auto unchanged = withChat; unchanged.chat.clear(); ++unchanged.revision;
		chatMessage.snapshot = unchanged;
		json payload = chatMessage;
		payload["snapshot"].erase("chat"); payload["snapshot"]["chat_unchanged"] = true;
		const auto sequenceBefore = chatClient.RoomSnapshotSequence();
		chatTransport->Push(payload); CHECK(chatClient.Step() == 0);
		CHECK(chatClient.GetRoomSnapshot().revision == unchanged.revision);
		CHECK(chatClient.GetRoomSnapshot().chat.size() == 1 && chatClient.GetRoomSnapshot().chat.front().text == "hi");
		// Each whole replacement of the room moves the sequence.
		CHECK(chatClient.RoomSnapshotSequence() != sequenceBefore);
		// An older chat_unchanged snapshot is ignored and leaves the chat held
		// and the sequence where they were.
		const auto sequenceHeld = chatClient.RoomSnapshotSequence();
		auto stale = unchanged; stale.revision = withChat.revision - 1;
		chatMessage.snapshot = stale;
		json stalePayload = chatMessage;
		stalePayload["snapshot"].erase("chat"); stalePayload["snapshot"]["chat_unchanged"] = true;
		chatTransport->Push(stalePayload); CHECK(chatClient.Step() == 0);
		CHECK(chatClient.GetRoomSnapshot().revision == unchanged.revision);
		CHECK(chatClient.GetRoomSnapshot().chat.size() == 1 && chatClient.GetRoomSnapshot().chat.front().text == "hi");
		CHECK(chatClient.RoomSnapshotSequence() == sequenceHeld);
		// The same again at the current revision is taken, chat kept.
		chatTransport->Push(payload); CHECK(chatClient.Step() == 0);
		CHECK(chatClient.GetRoomSnapshot().chat.size() == 1 && chatClient.GetRoomSnapshot().chat.front().text == "hi");
		CHECK(chatClient.RoomSnapshotSequence() != sequenceHeld);
	}
	// Result and native-finish reports retain one exact queued action identity.
	// A later retry cannot change the generation/outcome bytes or allocate a new
	// action ID, and exact duplicates can be coalesced without dropping either
	// lifecycle kind when they interleave.
	room::Action finished;
	finished.kind = room::ActionKind::MatchFinished;
	finished.roomEpoch = roomSnapshot.roomEpoch;
	finished.revision = roomSnapshot.revision;
	finished.table = 0;
	finished.tableRevision = roomSnapshot.tables[0].revision;
	finished.matchGeneration = 7;
	std::uint64_t finishedId = 0;
	CHECK(roomClient.SendRoomAction(finished, &finishedId) == session::SendResult::Queued && finishedId != 0);
	const auto finishedPayload = roomTransport->sent.back();
	room::Action result = finished;
	result.kind = room::ActionKind::RecordResult;
	result.result = room::MatchResult::P1Win;
	std::uint64_t resultId = 0;
	CHECK(roomClient.SendRoomAction(result, &resultId) == session::SendResult::Queued && resultId > finishedId);
	const auto resultPayload = roomTransport->sent.back();
	CHECK(roomClient.RetryMatchFinished(finished, finishedId) == session::SendResult::Queued);
	CHECK(roomTransport->sent.back() == finishedPayload);
	CHECK(roomClient.RetryRoomResult(result, resultId) == session::SendResult::Queued);
	CHECK(roomTransport->sent.back() == resultPayload);
	CHECK(roomClient.RetryRoomResult(result, 0) == session::SendResult::InvalidPayload);
	CHECK(roomClient.RetryRoomResult(result, resultId + 100) == session::SendResult::InvalidPayload);
	auto changedResult = result; changedResult.result = room::MatchResult::P2Win;
	CHECK(roomClient.RetryRoomResult(changedResult, resultId) == session::SendResult::InvalidPayload);
	auto changedGeneration = result; ++changedGeneration.matchGeneration;
	CHECK(roomClient.RetryRoomResult(changedGeneration, resultId) == session::SendResult::InvalidPayload);
	CHECK(roomClient.RetryMatchFinished(result, finishedId) == session::SendResult::InvalidPayload);
	const session::Message queuedResult{7, 0, resultPayload.dump(), ""};
	CHECK(session::SameQueuedRoomRetry(queuedResult, queuedResult));
	auto otherSender = queuedResult; otherSender.connection = 8;
	CHECK(!session::SameQueuedRoomRetry(queuedResult, otherSender));
	SessionProtocol::RoomActionMessage changedResultMessage; changedResultMessage.action = changedResult;
	changedResultMessage.action.protocolVersion = room::ProtocolVersion;
	changedResultMessage.action.actionId = resultId;
	auto changedResultWire = queuedResult; changedResultWire.payload = json(changedResultMessage).dump();
	CHECK(!session::SameQueuedRoomRetry(queuedResult, changedResultWire));
	SessionProtocol::RoomActionMessage changedGenerationMessage; changedGenerationMessage.action = changedGeneration;
	changedGenerationMessage.action.protocolVersion = room::ProtocolVersion;
	changedGenerationMessage.action.actionId = resultId;
	auto changedGenerationWire = queuedResult; changedGenerationWire.payload = json(changedGenerationMessage).dump();
	CHECK(!session::SameQueuedRoomRetry(queuedResult, changedGenerationWire));
	const session::Message queuedFinished{7, 0, finishedPayload.dump(), ""};
	CHECK(session::SameQueuedRoomRetry(queuedFinished, queuedFinished));
	room::Action chat; chat.kind = room::ActionKind::Chat; chat.roomEpoch = roomSnapshot.roomEpoch;
	chat.actionId = resultId; chat.protocolVersion = room::ProtocolVersion; chat.text = "retry";
	SessionProtocol::RoomActionMessage chatMessage; chatMessage.action = chat;
	CHECK(!session::SameQueuedRoomRetry(queuedResult, {7, 0, json(chatMessage).dump(), ""}));
	roomClient.FreezeRoomProjection();
	roomSnapshot.revision = 2; roomSnapshot.members[1].name = "Guest renamed";
	roomMessage.snapshot = roomSnapshot; roomTransport->Push(json(roomMessage)); CHECK(roomClient.Step() == 0);
	CHECK(roomClient._lobbyData.members[1].name == "Guest");
	CHECK(roomClient.ReleaseRoomProjection());
	CHECK(roomClient._lobbyData.members[1].name == "Guest renamed");
	// Retain the previous match projection while the authoritative room has
	// completed it. Runtime menu gates must not lock the next selection on the
	// frozen Ready bits used by native gameplay and draining spectators.
	roomSnapshot.tables[0].phase = room::TablePhase::Playing;
	roomSnapshot.tables[0].ready[0] = roomSnapshot.tables[0].ready[1] = true;
	++roomSnapshot.revision; roomMessage.snapshot = roomSnapshot;
	roomTransport->Push(json(roomMessage)); CHECK(roomClient.Step() == 0);
	CHECK(roomClient.LocalSelectionLocked(0));
	roomClient.FreezeRoomProjection();
	roomSnapshot.tables[0].phase = room::TablePhase::Waiting;
	roomSnapshot.tables[0].ready[0] = roomSnapshot.tables[0].ready[1] = false;
	++roomSnapshot.revision; roomMessage.snapshot = roomSnapshot;
	roomTransport->Push(json(roomMessage)); CHECK(roomClient.Step() == 0);
	CHECK(roomClient._matchData.readyMessageNum[0] != -1);
	CHECK(!roomClient.LocalSelectionLocked(0));
	CHECK(roomClient.LocalSelectionLocked(1));
	CHECK(roomClient.LocalSelectionLocked(-1));
	// Seated alone, waiting for an opponent, the table is Idle: still editable.
	roomSnapshot.tables[0].phase = room::TablePhase::Idle; roomSnapshot.tables[0].p2 = 0;
	++roomSnapshot.revision; roomMessage.snapshot = roomSnapshot;
	roomTransport->Push(json(roomMessage)); CHECK(roomClient.Step() == 0);
	CHECK(!roomClient.LocalSelectionLocked(0));
	roomSnapshot.tables[0].phase = room::TablePhase::Waiting; roomSnapshot.tables[0].p2 = 2;
	for (unsigned rematch = 0; rematch < 20; ++rematch) {
		for (auto phase : {room::TablePhase::Waiting, room::TablePhase::Ready, room::TablePhase::Playing, room::TablePhase::Paused}) {
			roomSnapshot.tables[0].phase = phase;
			roomSnapshot.tables[0].ready[0] = roomSnapshot.tables[0].ready[1] = true;
			++roomSnapshot.revision; roomMessage.snapshot = roomSnapshot;
			roomTransport->Push(json(roomMessage)); CHECK(roomClient.Step() == 0);
			CHECK(roomClient.LocalSelectionLocked(0));
		}
		roomSnapshot.tables[0].phase = room::TablePhase::Waiting;
		roomSnapshot.tables[0].ready[0] = roomSnapshot.tables[0].ready[1] = false;
		++roomSnapshot.revision; roomMessage.snapshot = roomSnapshot;
		roomTransport->Push(json(roomMessage)); CHECK(roomClient.Step() == 0);
		CHECK(!roomClient.LocalSelectionLocked(0));
		CHECK(roomClient._matchData.readyMessageNum[0] != -1);
	}
	CHECK(roomClient.ReleaseRoomProjection());
	{
		// A message the client cannot use reports a catalog id the shell can word,
		// never an internal code, and the cause goes to the log.
		const auto connected = [&](SessionClient& client, MockClient*& transport) {
			client.RequireCustomRooms();
			transport = new MockClient();
			CHECK(client.Connect(std::unique_ptr<session::ClientTransport>(transport), false) == 0);
			transport->state = session::ConnectionState::Connected;
			CHECK(client.Step() == 0);
			transport->Push(json(roomHello)); CHECK(client.Step() == 0);
		};
		{
			SessionClient skewed(callbacks, "build", 30000, roomName); MockClient* transport = nullptr;
			connected(skewed, transport);
			auto other = roomMessage; other.snapshot.protocolVersion = room::ProtocolVersion + 1;
			transport->Push(json(other)); CHECK(skewed.Step() < 0);
			CHECK(skewed.RoomError() == "runtime.build_mismatch");
		}
		{
			// A room this client did not join, offered by a peer that has no custom rooms.
			SessionClient foreign(callbacks, "build", 30000, roomName); MockClient* transport = nullptr;
			connected(foreign, transport);
			auto other = roomMessage; other.snapshot.localMember = 0;
			transport->Push(json(other)); CHECK(foreign.Step() < 0);
			CHECK(foreign.RoomError() == "runtime.build_mismatch");
		}
		{
			SessionClient unreadable(callbacks, "build", 30000, roomName); MockClient* transport = nullptr;
			connected(unreadable, transport);
			auto broken = json(roomMessage); broken["snapshot"] = "broken";
			transport->Push(broken); CHECK(unreadable.Step() < 0);
			CHECK(unreadable.RoomError() == "runtime.room_request_failed");
		}
		for (const bool result : {false, true}) {
			SessionClient garbled(callbacks, "build", 30000, roomName); MockClient* transport = nullptr;
			connected(garbled, transport);
			transport->Push(json(roomMessage)); CHECK(garbled.Step() == 0);
			auto broken = result ? json(protocol::RoomResultMessage{}) : json(protocol::RoomEventMessage{});
			broken[result ? "result" : "event"] = "broken";
			transport->Push(broken); CHECK(garbled.Step() == 0);
			CHECK(garbled.RoomError() == "runtime.room_request_failed");
		}
	}
	// A native projection must be captured for the exact grant generation. A
	// later update for that generation may describe a subsequent room change,
	// but cannot rewrite the inputs already selected for the queued match.
	roomClient.RequireMatchAuthorization();
	roomClient.FreezeRoomProjection();
	protocol::SessionDataUpdate firstProjection;
	firstProjection.matchGeneration = 7;
	firstProjection.lobbyData = roomClient._lobbyData;
	firstProjection.matchData.stageID = 11;
	firstProjection.matchData.chara[0].ultraCombo = 1;
	roomTransport->Push(json(firstProjection));
	roomTransport->Push(json({{"type", "game_prepare"}, {"generation", 7}}));
	protocol::SessionDataUpdate laterProjection = firstProjection;
	laterProjection.matchData.stageID = 99;
	laterProjection.matchData.chara[0].ultraCombo = 2;
	roomTransport->Push(json(laterProjection));
	CHECK(roomClient.Step() == 0);
	CHECK(roomClient.ApplyPendingRoomProjection(7));
	CHECK(roomClient._matchData.stageID == 11);
	CHECK(roomClient._matchData.chara[0].ultraCombo == 1);
	CHECK(roomClient.ReleaseRoomProjection());
	// A match can promote queued members to spectators at BeginMatch. If the
	// committed prepare reaches this client before its generation-matched table
	// projection, accepting the grant must use the four-member projection rather
	// than the two seated members from the preceding Waiting snapshot.
	protocol::SessionDataUpdate queuedSpectatorProjection = firstProjection;
	queuedSpectatorProjection.matchGeneration = 8;
	queuedSpectatorProjection.lobbyData.members.resize(4);
	queuedSpectatorProjection.lobbyData.members[2].connId = {"room", "queued-one"};
	queuedSpectatorProjection.lobbyData.members[2].name = "Queued one";
	queuedSpectatorProjection.lobbyData.members[3].connId = {"room", "queued-two"};
	queuedSpectatorProjection.lobbyData.members[3].name = "Queued two";
	roomTransport->Push(json({{"type", "game_prepare"}, {"generation", 8}}));
	CHECK(roomClient.Step() == 0);
	CHECK(roomClient._lobbyData.members.size() == 2);
	// The matching projection may occupy the next transport poll. The match
	// coordinator retains the private grant while SessionClient buffers this
	// later update under the already frozen generation.
	roomTransport->Push(json(queuedSpectatorProjection));
	CHECK(roomClient.Step() == 0);
	CHECK(roomClient._lobbyData.members.size() == 2);
	CHECK(roomClient.ApplyPendingRoomProjection(8));
	CHECK(roomClient._lobbyData.members.size() == 4);
	CHECK(roomClient._lobbyData.members[2].connId == queuedSpectatorProjection.lobbyData.members[2].connId);
	CHECK(roomClient._lobbyData.members[3].connId == queuedSpectatorProjection.lobbyData.members[3].connId);
    // Exercise the shared protocol serializer so the action receipt cannot
    // silently drift to a different JSON field spelling than the server.
    protocol::RoomResultMessage actionResult;
    actionResult.actionId=42;
    actionResult.result.accepted=true;
    actionResult.result.snapshot=roomClient.GetRoomSnapshot();
    roomTransport->Push(json(actionResult));
    CHECK(roomClient.Step()==0);
    SessionClient::ActionReply actionReply;
	CHECK(roomClient.TakeActionReply(actionReply) && actionReply.actionId==42 && actionReply.accepted);
	CHECK(!roomClient.TakeActionReply(actionReply));
	// A Ready that raced the player's own previous table action carries a
	// table revision the authority already moved past. The rejection brings the
	// current snapshot; the client resends from it, silently, up to three times.
	// A fourth rejection is surfaced as a Ready reply so the press can fail now.
	{
		// A delay above the choice limit is normalized when it is chosen.
		roomClient.SetSelectedDelay(MaximumInputDelay + 9);
		CHECK(roomClient.Lobby_Ready() == session::SendResult::Queued);
		auto readyPayload = roomTransport->sent.back();
		CHECK(readyPayload.at("action").at("kind").get<int>() == static_cast<int>(room::ActionKind::Ready));
		CHECK(readyPayload.at("action").at("input_delay").get<int>() == MaximumInputDelay);
		roomClient.SetSelectedDelay(2);
		auto current = roomClient.GetRoomSnapshot();
		for (int attempt = 1; attempt <= 4; ++attempt) {
			protocol::RoomResultMessage stale;
			stale.actionId = readyPayload.at("action").at("action_id").get<std::uint64_t>();
			stale.result.accepted = false;
			stale.result.reason = room::RejectReason::StaleTable;
			++current.revision; ++current.tables[0].revision;
			stale.result.snapshot = current;
			const auto sentBefore = roomTransport->sent.size();
			roomTransport->Push(json(stale));
			CHECK(roomClient.Step() == 0);
			if (attempt <= 3) {
				CHECK(roomTransport->sent.size() == sentBefore + 1);
				readyPayload = roomTransport->sent.back();
				CHECK(readyPayload.at("action").at("kind").get<int>() == static_cast<int>(room::ActionKind::Ready));
				CHECK(readyPayload.at("action").at("table_revision").get<std::uint64_t>() == current.tables[0].revision);
				CHECK(!roomClient.TakeActionReply(actionReply));
				CHECK(roomClient.RoomError().empty());
			} else {
				CHECK(roomTransport->sent.size() == sentBefore);
				CHECK(roomClient.TakeActionReply(actionReply) && !actionReply.accepted && actionReply.kindKnown &&
					actionReply.kind == room::ActionKind::Ready && actionReply.reason == room::RejectReason::StaleTable);
				CHECK(!roomClient.RoomError().empty());
				CHECK(!roomClient.TakeActionReply(actionReply));
			}
		}
		// The budget belongs to that press: an unrelated one still resends.
		{
			room::Action seat;
			seat.kind = room::ActionKind::Queue; seat.table = 1;
			seat.revision = current.revision; seat.tableRevision = current.tables[1].revision;
			std::uint64_t seatId = 0;
			CHECK(roomClient.SendRoomAction(seat, &seatId) == session::SendResult::Queued);
			protocol::RoomResultMessage staleSeat;
			staleSeat.actionId = seatId;
			staleSeat.result.accepted = false;
			staleSeat.result.reason = room::RejectReason::StaleTable;
			++current.revision; ++current.tables[1].revision;
			staleSeat.result.snapshot = current;
			const auto sentBeforeSeat = roomTransport->sent.size();
			roomTransport->Push(json(staleSeat));
			CHECK(roomClient.Step() == 0);
			CHECK(roomTransport->sent.size() == sentBeforeSeat + 1);
			protocol::RoomResultMessage seatAccepted;
			seatAccepted.actionId = roomTransport->sent.back().at("action").at("action_id").get<std::uint64_t>();
			seatAccepted.result.accepted = true;
			seatAccepted.result.snapshot = current;
			roomTransport->Push(json(seatAccepted));
			CHECK(roomClient.Step() == 0);
			CHECK(roomClient.TakeActionReply(actionReply) && actionReply.accepted && actionReply.actionId == seatId);
		}
		// An accepted readiness reply re-arms the budget.
		CHECK(roomClient.Lobby_Ready() == session::SendResult::Queued);
		protocol::RoomResultMessage accepted;
		accepted.actionId = roomTransport->sent.back().at("action").at("action_id").get<std::uint64_t>();
		accepted.result.accepted = true;
		accepted.result.snapshot = current;
		roomTransport->Push(json(accepted));
		CHECK(roomClient.Step() == 0);
		CHECK(roomClient.TakeActionReply(actionReply) && actionReply.accepted && actionReply.kindKnown && actionReply.kind == room::ActionKind::Ready);
		CHECK(roomClient.Lobby_Ready() == session::SendResult::Queued);
		protocol::RoomResultMessage staleAgain;
		staleAgain.actionId = roomTransport->sent.back().at("action").at("action_id").get<std::uint64_t>();
		staleAgain.result.accepted = false;
		staleAgain.result.reason = room::RejectReason::StaleTable;
		++current.revision; ++current.tables[0].revision;
		staleAgain.result.snapshot = current;
		const auto sentBefore = roomTransport->sent.size();
		roomTransport->Push(json(staleAgain));
		CHECK(roomClient.Step() == 0);
		CHECK(roomTransport->sent.size() == sentBefore + 1);
		CHECK(!roomClient.TakeActionReply(actionReply));
		// The resend answers under the id its caller was given. Callers that
		// wait for their own id (fixtures, retry owners) must not hang.
		const auto staleAgainId = staleAgain.actionId;
		protocol::RoomResultMessage resentAccepted;
		resentAccepted.actionId = roomTransport->sent.back().at("action").at("action_id").get<std::uint64_t>();
		CHECK(resentAccepted.actionId != staleAgainId);
		resentAccepted.result.accepted = true;
		resentAccepted.result.snapshot = current;
		roomTransport->Push(json(resentAccepted));
		CHECK(roomClient.Step() == 0);
		CHECK(roomClient.TakeActionReply(actionReply) && actionReply.accepted && actionReply.actionId == staleAgainId &&
			actionReply.kindKnown && actionReply.kind == room::ActionKind::Ready);
		// It also resends the caller's own request, not the client's default Ready.
		room::Action explicitReady;
		explicitReady.kind = room::ActionKind::Ready; explicitReady.table = 0; explicitReady.inputDelay = 7;
		explicitReady.revision = current.revision; explicitReady.tableRevision = current.tables[0].revision;
		std::uint64_t callerId = 0;
		CHECK(roomClient.SendRoomAction(explicitReady, &callerId) == session::SendResult::Queued);
		protocol::RoomResultMessage staleExplicit;
		staleExplicit.actionId = callerId;
		staleExplicit.result.accepted = false;
		staleExplicit.result.reason = room::RejectReason::StaleTable;
		++current.revision; ++current.tables[0].revision;
		staleExplicit.result.snapshot = current;
		roomTransport->Push(json(staleExplicit));
		CHECK(roomClient.Step() == 0);
		CHECK(roomTransport->sent.back().at("action").at("input_delay").get<int>() == 7);
		CHECK(roomTransport->sent.back().at("action").at("table_revision").get<std::uint64_t>() == current.tables[0].revision);
		protocol::RoomResultMessage explicitAccepted;
		explicitAccepted.actionId = roomTransport->sent.back().at("action").at("action_id").get<std::uint64_t>();
		explicitAccepted.result.accepted = true;
		explicitAccepted.result.snapshot = current;
		roomTransport->Push(json(explicitAccepted));
		CHECK(roomClient.Step() == 0);
		CHECK(roomClient.TakeActionReply(actionReply) && actionReply.accepted && actionReply.actionId == callerId);
		// A Ready given against one opponent fighter is never carried to
		// another: when the fresher snapshot shows the opponent changed
		// fighter, the rejection reaches the player instead of a resend.
		{
			CHECK(current.members.size() == 2 && current.members[1].id == 2);
			const auto show = [&](int fighter) {
				++current.revision; current.members[1].fighter = fighter;
				protocol::RoomSnapshotMessage shown; shown.snapshot = current;
				roomTransport->Push(json(shown)); CHECK(roomClient.Step() == 0);
			};
			const auto staleWith = [&](int fighter) {
				protocol::RoomResultMessage stale;
				stale.actionId = roomTransport->sent.back().at("action").at("action_id").get<std::uint64_t>();
				stale.result.accepted = false;
				stale.result.reason = room::RejectReason::StaleTable;
				++current.revision; ++current.tables[0].revision; current.members[1].fighter = fighter;
				stale.result.snapshot = current;
				const auto before = roomTransport->sent.size();
				roomTransport->Push(json(stale));
				CHECK(roomClient.Step() == 0);
				return roomTransport->sent.size() - before;
			};
			// The opponent showing its first fighter is no change: resent.
			show(-1);
			CHECK(roomClient.Lobby_Ready() == session::SendResult::Queued);
			CHECK(staleWith(5) == 1);
			protocol::RoomResultMessage firstAccepted;
			firstAccepted.actionId = roomTransport->sent.back().at("action").at("action_id").get<std::uint64_t>();
			firstAccepted.result.accepted = true; firstAccepted.result.snapshot = current;
			roomTransport->Push(json(firstAccepted)); CHECK(roomClient.Step() == 0);
			CHECK(roomClient.TakeActionReply(actionReply) && actionReply.accepted);
			// A fighter the opponent already showed, changed: not resent.
			show(3);
			CHECK(roomClient.Lobby_Ready() == session::SendResult::Queued);
			CHECK(staleWith(4) == 0);
			CHECK(roomClient.TakeActionReply(actionReply) && !actionReply.accepted && actionReply.kindKnown &&
				actionReply.kind == room::ActionKind::Ready && actionReply.reason == room::RejectReason::StaleTable);
		}
		// Taking a seat races a table update the same way, e.g. right after
		// room control recovers, and resends from the fresher snapshot.
		room::Action queue;
		queue.kind = room::ActionKind::Queue; queue.table = 0; queue.seat = 1;
		queue.revision = current.revision; queue.tableRevision = current.tables[0].revision;
		std::uint64_t queueId = 0;
		CHECK(roomClient.SendRoomAction(queue, &queueId) == session::SendResult::Queued);
		protocol::RoomResultMessage staleQueue;
		staleQueue.actionId = queueId;
		staleQueue.result.accepted = false;
		staleQueue.result.reason = room::RejectReason::StaleTable;
		++current.revision; ++current.tables[0].revision;
		staleQueue.result.snapshot = current;
		roomTransport->Push(json(staleQueue));
		CHECK(roomClient.Step() == 0);
		CHECK(!roomClient.TakeActionReply(actionReply));
		CHECK(roomTransport->sent.back().at("action").at("kind").get<int>() == static_cast<int>(room::ActionKind::Queue));
		CHECK(roomTransport->sent.back().at("action").at("table_revision").get<std::uint64_t>() == current.tables[0].revision);
		CHECK(roomTransport->sent.back().at("action").at("seat").get<int>() == 1);
		protocol::RoomResultMessage queueAccepted;
		queueAccepted.actionId = roomTransport->sent.back().at("action").at("action_id").get<std::uint64_t>();
		queueAccepted.result.accepted = true;
		queueAccepted.result.snapshot = current;
		roomTransport->Push(json(queueAccepted));
		CHECK(roomClient.Step() == 0);
		CHECK(roomClient.TakeActionReply(actionReply) && actionReply.accepted && actionReply.actionId == queueId &&
			actionReply.kind == room::ActionKind::Queue);
		// A late stale reply to a press the player has since replaced for the
		// same table must not revive it: leave the seat, sit again, then the
		// first press comes back stale.
		room::Action leaveSeat = queue; leaveSeat.kind = room::ActionKind::Unqueue;
		std::uint64_t leaveSeatId = 0;
		CHECK(roomClient.SendRoomAction(leaveSeat, &leaveSeatId) == session::SendResult::Queued);
		CHECK(roomClient.SendRoomAction(queue) == session::SendResult::Queued);
		protocol::RoomResultMessage staleLeave;
		staleLeave.actionId = leaveSeatId;
		staleLeave.result.accepted = false;
		staleLeave.result.reason = room::RejectReason::StaleTable;
		++current.revision; ++current.tables[0].revision;
		staleLeave.result.snapshot = current;
		const auto sentBeforeStaleLeave = roomTransport->sent.size();
		roomTransport->Push(json(staleLeave));
		CHECK(roomClient.Step() == 0);
		CHECK(roomTransport->sent.size() == sentBeforeStaleLeave);
		CHECK(roomClient.TakeActionReply(actionReply) && !actionReply.accepted && actionReply.actionId == leaveSeatId &&
			actionReply.superseded);
		CHECK(roomClient.RoomError().empty());
		// A plain Unwatch resends too; a generation-scoped one keeps its own path.
		room::Action unwatch = queue; unwatch.kind = room::ActionKind::Unwatch;
		std::uint64_t unwatchId = 0;
		CHECK(roomClient.SendRoomAction(unwatch, &unwatchId) == session::SendResult::Queued);
		protocol::RoomResultMessage staleUnwatch;
		staleUnwatch.actionId = unwatchId;
		staleUnwatch.result.accepted = false;
		staleUnwatch.result.reason = room::RejectReason::StaleTable;
		++current.revision; ++current.tables[0].revision;
		staleUnwatch.result.snapshot = current;
		roomTransport->Push(json(staleUnwatch));
		CHECK(roomClient.Step() == 0);
		CHECK(!roomClient.TakeActionReply(actionReply));
		CHECK(roomTransport->sent.back().at("action").at("kind").get<int>() == static_cast<int>(room::ActionKind::Unwatch));
		room::Action scopedUnwatch = unwatch; scopedUnwatch.matchGeneration = 5;
		std::uint64_t scopedId = 0;
		CHECK(roomClient.SendRoomAction(scopedUnwatch, &scopedId) == session::SendResult::Queued);
		protocol::RoomResultMessage staleScoped = staleUnwatch;
		staleScoped.actionId = scopedId;
		const auto sentBeforeScoped = roomTransport->sent.size();
		roomTransport->Push(json(staleScoped));
		CHECK(roomClient.Step() == 0);
		CHECK(roomTransport->sent.size() == sentBeforeScoped);
		CHECK(roomClient.TakeActionReply(actionReply) && actionReply.actionId == scopedId && !actionReply.accepted);
	}
	roomClient.Disconnect();
	std::cout << "Client transport/readiness/lifecycle tests passed\n";
}

static void TestTerminalAckLifecycle() {
	std::uint64_t nowMs = 10000;
	std::string name = "Player";
	SessionClient roomClient({}, "build", 30000, name, [&] { return nowMs; });
	roomClient.RequireCustomRooms();
	SessionClient::ActionReply actionReply;
	protocol::RoomSnapshotMessage roomMessage;
	auto& roomSnapshot = roomMessage.snapshot;
	roomSnapshot.roomEpoch = 1;
	roomSnapshot.name = "Room";
	roomSnapshot.revision = 1;
	roomSnapshot.capacity = 2;
	roomSnapshot.host = roomSnapshot.localMember = 1;
	roomSnapshot.members = {room::Member{1, name, {"room", "player"}, true, room::MemberStatus::Seated, 0, 0, 1}};
	roomSnapshot.members.front().incarnation = 11;
	for (std::size_t table = 0; table < room::TableCount; ++table) roomSnapshot.tables[table].id = static_cast<std::uint8_t>(table);
	roomSnapshot.tables[0].p1 = 1;
	const auto connect = [&]() {
		auto* transport = new MockClient();
		CHECK(roomClient.Connect(std::unique_ptr<session::ClientTransport>(transport), false) == 0);
		transport->state = session::ConnectionState::Connected;
		transport->Push(json(roomMessage));
		CHECK(roomClient.Step() == 0 && roomClient.RoomSnapshotReceivedMs() == nowMs);
		return transport;
	};
	auto* roomTransport = connect();
	// MatchEnded is an outcome notification, not an automatic receipt release.
	// The explicit acknowledgement remains in the client queue until the
	// authenticated action reply arrives, which lets the native owner fence it
	// behind profile persistence and helper/socket retirement.
	const auto sentBeforeTerminal = roomTransport->sent.size();
	room::Event terminal{room::Event::Kind::MatchEnded, 0, 7, 0, room::MatchResult::P1Win, true};
	protocol::RoomEventMessage terminalMessage; terminalMessage.event = terminal;
	roomTransport->Push(json(terminalMessage));
	CHECK(roomClient.Step() == 0);
	CHECK(roomTransport->sent.size() == sentBeforeTerminal);
	CHECK(roomClient.AcknowledgeTerminal(0, 7) == session::SendResult::Queued);
	CHECK(roomClient.AcknowledgeTerminal(0, 7) == session::SendResult::Queued);
	CHECK(roomClient.Step() == 0);
	CHECK(roomTransport->sent.back()["type"] == "room_action");
	CHECK(roomTransport->sent.back()["action"]["kind"] == static_cast<int>(room::ActionKind::AcknowledgeTerminal));
	const auto terminalActionId = roomTransport->sent.back()["action"]["action_id"].get<std::uint64_t>();
	CHECK(roomClient.AcknowledgeTerminal(0, 7) == session::SendResult::Queued);
	protocol::RoomResultMessage terminalReply; terminalReply.actionId = terminalActionId;
	terminalReply.result.accepted = true; terminalReply.result.snapshot = roomClient.GetRoomSnapshot();
	roomTransport->Push(json(terminalReply));
	CHECK(roomClient.Step() == 0);
	CHECK(roomClient.TakeActionReply(actionReply) && actionReply.actionId == terminalActionId && actionReply.accepted);
	// An unsent action retries promptly, but a fast poll loop on a congested
	// relay must not fill the authority's journal with duplicate receipts.
	const auto beforeAck = roomTransport->sent.size();
	roomTransport->writable = false;
	CHECK(roomClient.AcknowledgeTerminal(0, 8) == session::SendResult::Queued);
	CHECK(roomClient.Step() == 0);
	roomTransport->writable = true;
	nowMs += 99;
	CHECK(roomClient.Step() == 0 && roomTransport->sent.size() == beforeAck);
	++nowMs;
	CHECK(roomClient.Step() == 0 && roomTransport->sent.size() == beforeAck + 1);
	const auto delayedAckId = roomTransport->sent.back()["action"]["action_id"].get<std::uint64_t>();
	for (const auto waitMs : {500, 1000, 2000, 2000}) {
		const auto beforeRetry = roomTransport->sent.size();
		nowMs += waitMs - 1;
		for (int tick = 0; tick < 80; ++tick) CHECK(roomClient.Step() == 0);
		CHECK(roomTransport->sent.size() == beforeRetry);
		++nowMs;
		if (waitMs == 1000) {
			roomTransport->writable = false;
			CHECK(roomClient.Step() == 0);
			roomTransport->writable = true;
			nowMs += 99;
			CHECK(roomClient.Step() == 0 && roomTransport->sent.size() == beforeRetry);
			++nowMs;
		}
		CHECK(roomClient.Step() == 0 && roomTransport->sent.size() == beforeRetry + 1);
		CHECK(roomTransport->sent.back()["action"]["action_id"].get<std::uint64_t>() == delayedAckId);
	}
	protocol::RoomResultMessage delayedAckReply; delayedAckReply.actionId = delayedAckId;
	delayedAckReply.result.accepted = true; delayedAckReply.result.snapshot = roomClient.GetRoomSnapshot();
	const auto beforeReply = roomTransport->sent.size();
	nowMs += 2000;
	roomTransport->Push(json(delayedAckReply)); CHECK(roomClient.Step() == 0);
	CHECK(roomClient.RoomSnapshotReceivedMs() == nowMs);
	nowMs += 3000;
	CHECK(roomClient.Step() == 0 && roomTransport->sent.size() == beforeReply);
	CHECK(roomClient.TakeActionReply(actionReply) && actionReply.actionId == delayedAckId && actionReply.accepted);

	// If the action reply is lost entirely, a newer authenticated projection can
	// confirm completion only after this client observed the obligation pending.
	// A preterminal false snapshot, even at a newer revision, is not proof.
	roomSnapshot = roomClient.GetRoomSnapshot();
	// A pending receipt for an older generation on the same table cannot prove
	// the newly queued generation. Its subsequent false snapshot is stale with
	// respect to the new terminal ACK even though the room revision advances.
	roomSnapshot.localTerminalPending = true;
	roomSnapshot.terminalPending[0] = true;
	roomSnapshot.localTerminalGenerations[0] = 7;
	++roomSnapshot.revision;
	roomTransport->Push(json(roomMessage)); CHECK(roomClient.Step() == 0);
	CHECK(roomClient.AcknowledgeTerminal(0, 9) == session::SendResult::Queued);
	CHECK(roomClient.Step() == 0);
	const auto lostReplyAction = roomTransport->sent.back()["action"]["action_id"].get<std::uint64_t>();
	roomSnapshot.localTerminalPending = false;
	roomSnapshot.terminalPending[0] = false;
	roomSnapshot.localTerminalGenerations[0] = 0;
	++roomSnapshot.revision;
	roomTransport->Push(json(roomMessage)); CHECK(roomClient.Step() == 0);
	const auto beforeRequiredRetry = roomTransport->sent.size();
	nowMs += 500;
	CHECK(roomClient.Step() == 0 && roomTransport->sent.size() == beforeRequiredRetry + 1);
	CHECK(roomTransport->sent.back()["action"]["action_id"].get<std::uint64_t>() == lostReplyAction);
	roomSnapshot.localTerminalPending = true;
	roomSnapshot.terminalPending[0] = true;
	roomSnapshot.localTerminalGenerations[0] = 9;
	++roomSnapshot.revision;
	roomTransport->Push(json(roomMessage)); CHECK(roomClient.Step() == 0);
	roomSnapshot.localTerminalPending = false;
	roomSnapshot.terminalPending[0] = false;
	roomSnapshot.localTerminalGenerations[0] = 0;
	++roomSnapshot.revision;
	const auto beforeConfirmation = roomTransport->sent.size();
	nowMs += 1000;
	roomTransport->Push(json(roomMessage)); CHECK(roomClient.Step() == 0);
	nowMs += 3000;
	CHECK(roomClient.Step() == 0 && roomTransport->sent.size() == beforeConfirmation);

	// A refusal isn't queue pressure. Keep the same schedule, dropping only
	// after three WrongGeneration replies, not any three refusals.
	CHECK(roomClient.AcknowledgeTerminal(0, 10) == session::SendResult::Queued);
	CHECK(roomClient.Step() == 0);
	protocol::RoomResultMessage refused;
	refused.actionId = roomTransport->sent.back()["action"]["action_id"].get<std::uint64_t>();
	refused.result.snapshot = roomSnapshot;
	refused.result.accepted = false;
	const auto reject = [&](room::RejectReason reason, unsigned waitMs, bool expectRetry) {
		refused.result.reason = reason;
		const auto count = roomTransport->sent.size();
		roomTransport->Push(json(refused));
		CHECK(roomClient.Step() == 0);
		nowMs += waitMs - 1;
		CHECK(roomClient.Step() == 0 && roomTransport->sent.size() == count);
		++nowMs;
		CHECK(roomClient.Step() == 0);
		CHECK(roomTransport->sent.size() == count + (expectRetry ? 1 : 0));
		if (expectRetry) CHECK(roomTransport->sent.back()["action"]["action_id"] == refused.actionId);
	};
	reject(room::RejectReason::Unauthorized, 500, true);
	reject(room::RejectReason::WrongGeneration, 1000, true);
	reject(room::RejectReason::WrongGeneration, 2000, true);
	reject(room::RejectReason::WrongGeneration, 2000, false);
	CHECK(roomClient.AcknowledgeTerminal(0, 11) == session::SendResult::Queued);
	CHECK(roomClient.Step() == 0);
	roomClient.Disconnect();
	CHECK(roomClient.RoomSnapshotReceivedMs() == 0);
	nowMs += 3000;
	roomTransport = connect();
	CHECK(roomClient.Step() == 0 && roomTransport->sent.size() == 1 && roomTransport->sent.front()["type"] == "hello");
}
