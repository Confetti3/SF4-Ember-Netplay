// Moderation of a server-owned room as the room host reads it: the banned list
// is the committed one, so a kick that is still an uncommitted candidate (and may
// be discarded) is never reported or forwarded. Also the status line's budget.
#include "../session/sf4e__SessionServer.hxx"
#include "../../server/roomhost/RoomHostStatus.hxx"
#include "../common/SkillBadgeJson.hxx"
#include <array>
#include <string>

#include "test_support.hxx"
#include "server_transport_support.hxx"

using namespace sf4e;
namespace protocol = sf4e::SessionProtocol;
using nlohmann::json;

static void TestUncommittedKicksStayOutOfTheModerationView() {
	auto* transport = new MockTransport();
	SessionServer server("moderation", "build", std::unique_ptr<session::ServerTransport>(transport));
	std::array<std::uint8_t, 16> roomId = {};
	roomId[0] = 53;
	server.EnableMatchAuthorization(roomId, [](session::Connection connection) {
		std::string identity(64, '0');
		identity[63] = "0123456789abcdef"[static_cast<std::size_t>(connection) & 15];
		return identity;
	});
	CHECK(server.EnableServerOwnedRooms("Moderation", 8, 53));
	std::uint64_t request = 1, revision = 0;
	constexpr std::uint64_t term = 5;
	server.SetAuthority(term, revision, true);
	const auto commit = [&]() {
		CHECK(server.HasRecoveryCandidate());
		CHECK(server.ProposeCheckpoint(request, term, revision, nullptr));
		const auto proposal = server.PendingProposal();
		CHECK(server.ApplyCommit(request, term, revision + 1, proposal->checkpoint, proposal->effectsDigest));
		++request; ++revision;
	};
	const auto admit = [&](session::Connection connection, const std::string& account) {
		protocol::SessionJoinRequest join;
		join.username = "Member-" + std::to_string(connection); join.sidecarHash = "build"; join.port = 30000;
		join.customRooms = true; join.roomProtocol = room::ProtocolVersion;
		protocol::SessionHelloMsg hello; hello.admission = json(join);
		server.SetConnectionAdmission(connection, {account});
		transport->Push(connection, json(hello));
		CHECK(server.Step() == 0);
		commit();
	};
	// The kick is stepped, not committed: it is the open candidate.
	std::uint64_t actionId = 0;
	const auto kick = [&](session::Connection by, session::Connection target) {
		const auto snapshot = *server.RoomSnapshot();
		room::Action action;
		action.kind = room::ActionKind::Kick; action.roomEpoch = snapshot.roomEpoch; action.revision = snapshot.revision;
		action.tableRevision = snapshot.tables[0].revision; action.actionId = ++actionId; action.table = 0;
		action.target = server.roomMembers.at(target);
		protocol::RoomActionMessage message; message.action = action;
		transport->Push(by, json(message));
		CHECK(server.Step() == 0);
	};
	admit(1, "ember-host");
	admit(2, "ember-bad");
	CHECK(server.RoomSnapshot()->members.size() == 2 && server.BannedAccounts().empty());

	// A kick held as a candidate: the authority has banned the account, the
	// committed view has not, and the committed snapshot still has the member.
	kick(1, 2);
	CHECK(server.HasRecoveryCandidate());
	CHECK(server._roomAuthority->KickedAccounts() == std::vector<std::string>{"ember-bad"});
	CHECK(server.BannedAccounts().empty() && server.RoomSnapshot()->members.size() == 2);
	// Proposed but not committed is still not committed.
	CHECK(server.ProposeCheckpoint(request, term, revision, nullptr));
	CHECK(server.BannedAccounts().empty());
	// Discarded: nothing was ever exposed, and the account is no longer banned.
	server.DiscardProposal();
	CHECK(!server.HasRecoveryCandidate() && server.BannedAccounts().empty());
	CHECK(server._roomAuthority->KickedAccounts().empty() && server.RoomSnapshot()->members.size() == 2);

	// The same kick, committed: now it is exposed.
	kick(1, 2);
	CHECK(server.BannedAccounts().empty());
	commit();
	CHECK(server.BannedAccounts() == std::vector<std::string>{"ember-bad"});
	CHECK(server.RoomSnapshot()->members.size() == 1);
}

// The room host ends a server-owned room at once when its last member leaves
// with a Leave action, and only once that Leave has committed. A last member
// who dropped keeps the room for the supervisor's grace, as does a Leave that
// leaves somebody inside. A private room never reports it.
static void TestOnlyACleanLastLeaveEndsTheRoom() {
	struct Room {
		MockTransport* transport = new MockTransport();
		SessionServer server{"leave", "build", std::unique_ptr<session::ServerTransport>(transport)};
		std::uint64_t request = 1, revision = 0, actionId = 0;
		const std::uint64_t term = 5;
		explicit Room(bool serverOwned) {
			if (serverOwned) CHECK(server.EnableServerOwnedRooms("Leave", 8, 61));
			else server.EnableCustomRooms("Leave", 8, 61);
			server.SetAuthority(term, revision, true);
		}
		void Commit() {
			CHECK(server.HasRecoveryCandidate());
			CHECK(server.ProposeCheckpoint(request, term, revision, nullptr));
			const auto proposal = server.PendingProposal();
			CHECK(server.ApplyCommit(request, term, revision + 1, proposal->checkpoint, proposal->effectsDigest));
			++request; ++revision;
		}
		void Admit(session::Connection connection) {
			protocol::SessionJoinRequest join;
			join.username = "Member-" + std::to_string(connection); join.sidecarHash = "build"; join.port = 30000;
			join.customRooms = true; join.roomProtocol = room::ProtocolVersion;
			protocol::SessionHelloMsg hello; hello.admission = json(join);
			server.SetConnectionAdmission(connection, {"ember-" + std::to_string(connection)});
			transport->Push(connection, json(hello));
			CHECK(server.Step() == 0);
			Commit();
		}
		// Stepped, not committed: the Leave is the open candidate.
		void Leave(session::Connection connection) {
			const auto snapshot = *server.RoomSnapshot();
			room::Action action;
			action.kind = room::ActionKind::Leave; action.roomEpoch = snapshot.roomEpoch; action.revision = snapshot.revision;
			action.actionId = ++actionId;
			protocol::RoomActionMessage message; message.action = action;
			transport->Push(connection, json(message));
			CHECK(server.Step() == 0);
		}
		void Drop(session::Connection connection) {
			transport->disconnected.push_back(connection);
			CHECK(server.Step() == 0);
		}
	};

	// The last member leaves: not while the Leave is a candidate, then once it commits.
	{
		Room room(true);
		room.Admit(1);
		CHECK(!room.server.ServerOwnedRoomLeftEmpty());
		room.Leave(1);
		CHECK(room.server.HasRecoveryCandidate() && !room.server.ServerOwnedRoomLeftEmpty());
		room.Commit();
		CHECK(room.server.RoomSnapshot()->members.empty() && room.server.ServerOwnedRoomLeftEmpty());
		// Its connection closing afterwards is not a drop: the member is already gone.
		room.Drop(1);
		if (room.server.HasRecoveryCandidate()) room.Commit();
		CHECK(room.server.ServerOwnedRoomLeftEmpty());
		// Once the room host has closed the room there is nothing left to end.
		CHECK(room.server.CloseServerOwnedRoom());
		room.Commit();
		CHECK(room.server.RoomSnapshot()->closed && !room.server.ServerOwnedRoomLeftEmpty());
	}
	// A discarded Leave never ends the room.
	{
		Room room(true);
		room.Admit(1);
		room.Leave(1);
		CHECK(room.server.ProposeCheckpoint(room.request, room.term, room.revision, nullptr));
		room.server.DiscardProposal();
		CHECK(room.server.RoomSnapshot()->members.size() == 1 && !room.server.ServerOwnedRoomLeftEmpty());
		// The member then drops: the room waits for them.
		room.Drop(1);
		room.Commit();
		CHECK(room.server.RoomSnapshot()->members.empty() && !room.server.ServerOwnedRoomLeftEmpty());
	}
	// The connection is gone before its Leave is read: a drop, so the grace.
	{
		Room room(true);
		room.Admit(1);
		room.transport->disconnected.push_back(1);
		room.Leave(1);
		room.Commit();
		CHECK(room.server.RoomSnapshot()->members.empty() && !room.server.ServerOwnedRoomLeftEmpty());
	}
	// The last member drops: the room waits out its grace.
	{
		Room room(true);
		room.Admit(1);
		room.Drop(1);
		room.Commit();
		CHECK(room.server.RoomSnapshot()->members.empty() && !room.server.ServerOwnedRoomLeftEmpty());
	}
	// A Leave with somebody still inside, then that member drops: the grace again.
	{
		Room room(true);
		room.Admit(1);
		room.Admit(2);
		room.Leave(1);
		room.Commit();
		CHECK(room.server.RoomSnapshot()->members.size() == 1 && !room.server.ServerOwnedRoomLeftEmpty());
		room.Drop(2);
		room.Commit();
		CHECK(room.server.RoomSnapshot()->members.empty() && !room.server.ServerOwnedRoomLeftEmpty());
	}
	// One member drops, the last one leaves: nobody is left to wait for the room.
	{
		Room room(true);
		room.Admit(1);
		room.Admit(2);
		room.Drop(1);
		room.Commit();
		room.Leave(2);
		room.Commit();
		CHECK(room.server.RoomSnapshot()->members.empty() && room.server.ServerOwnedRoomLeftEmpty());
	}
	// A private room is never server-owned.
	{
		Room room(false);
		room.Admit(1);
		room.Admit(2);
		room.Leave(2);
		room.Commit();
		CHECK(!room.server.ServerOwnedRoomLeftEmpty());
	}
}

// A real Ember ID is 57 bytes: "emb1_" and 52 symbols of a-z2-7, the last a or q.
static std::string EmberId(std::size_t index) {
	const std::string symbols = "abcdefghijklmnopqrstuvwxyz234567";
	std::string id = "emb1_";
	for (std::size_t i = 0; i < 51; ++i) id += symbols[(index * 7 + i * 13 + i / 5) % symbols.size()];
	id += index % 2 ? 'q' : 'a';
	return id;
}

// The supervisor's line limit is 128 KiB. A full ban list of maximum-length
// Ember IDs and a generous invitation must stay under the host's own budget.
static void TestFullStatusLineFitsTheBudget() {
	std::vector<std::string> banned;
	for (std::size_t i = 0; i < room::MaximumKickedAccounts; ++i) banned.push_back(EmberId(i));
	CHECK(banned.front().size() == 57 && banned.back().size() == 57);
	std::vector<WonGame> games;
	for (std::size_t i = 0; i < MaximumWonGames; ++i)
		games.push_back({static_cast<std::uint8_t>(room::TableCount - 1), UINT64_MAX - i, EmberId(i), EmberId(i + 1)});
	const std::string invitation = "sf4e3:" + std::string(4096, 'x');
	const auto line = roomhost::StatusLine({room::MaximumMembers, room::TableCount, invitation, banned, {}, games});
	CHECK(line.size() < 60000 && line.size() < roomhost::MaximumStatusLineBytes);
	CHECK(line.size() > 512 * 57);
	const auto parsed = json::parse(line);
	CHECK(parsed.at("type") == "status" && parsed.at("banned").size() == 512 && parsed.at("invitation") == invitation);
	CHECK(parsed.at("games").size() == MaximumWonGames);
	CHECK(parsed.at("games").front() == json({{"table", room::TableCount - 1}, {"generation", UINT64_MAX},
		{"winner", EmberId(0)}, {"loser", EmberId(1)}}));
	// An empty report is a short line with the same keys, and no games until one is won.
	const auto empty = json::parse(roomhost::StatusLine({0, 0, "sf4e3:x", {}, {}}));
	CHECK(empty.at("banned").is_array() && empty.at("banned").empty() && empty.at("members") == 0);
	CHECK(!empty.contains("games"));
}

static room::Member Joined(room::MemberId id, const std::string& name, std::uint64_t order, int main) {
	room::Member member;
	member.id = id;
	member.name = name;
	member.joinOrder = order;
	member.mainFighter = main;
	return member;
}

// The details object the bridge lists: exact keys, the moderator first, the
// host name omitted without a moderator, and a line that never exceeds the budget.
static void TestStatusLineDetails() {
	roomhost::RoomDetails details;
	details.name = "Late night";
	details.hostName = "Kate";
	details.capacity = 8;
	details.locked = true;
	details.fighters = {3, 255, 12};
	details.setFormat = 3;
	details.rotation = 2;
	const auto line = roomhost::StatusLine({3, 1, "sf4e3:x", {}, details});
	CHECK(json::parse(line).at("details") == json::parse(
		R"({"name":"Late night","capacity":8,"locked":true,"host_name":"Kate","fighters":[3,255,12],"set_format":3,"rotation":2,"room_type":0,"creator_in":false})"));
	details.hostName.clear();
	const auto bare = json::parse(roomhost::StatusLine({3, 1, "sf4e3:x", {}, details})).at("details");
	CHECK(!bare.contains("host_name") && bare.size() == 8);
	// A room whose fighters each play at their own delay says so, and only that room.
	auto ownDetails = details;
	ownDetails.ownDelay = true;
	const auto own = json::parse(roomhost::StatusLine({3, 1, "sf4e3:x", {}, ownDetails})).at("details");
	CHECK(own.at("own_delay") == true && own.size() == bare.size() + 1);
	CHECK(!(ownDetails == details) && roomhost::StatusLine({3, 1, "sf4e3:x", {}, ownDetails}) != roomhost::StatusLine({3, 1, "sf4e3:x", {}, details}));
	// The room's type is always said, so a Classic room reads as one, and a
	// type set after the room opened changes the line.
	auto kingDetails = details;
	kingDetails.roomType = static_cast<int>(room::RoomType::King);
	CHECK(json::parse(roomhost::StatusLine({3, 1, "sf4e3:x", {}, kingDetails})).at("details").at("room_type") == 2);
	CHECK(!(kingDetails == details) && roomhost::StatusLine({3, 1, "sf4e3:x", {}, kingDetails}) != roomhost::StatusLine({3, 1, "sf4e3:x", {}, details}));
	// Whether the creator is inside is said either way, and changes the line.
	auto creatorDetails = details;
	creatorDetails.creatorIn = true;
	CHECK(json::parse(roomhost::StatusLine({3, 1, "sf4e3:x", {}, creatorDetails})).at("details").at("creator_in") == true);
	CHECK(!(creatorDetails == details) && roomhost::StatusLine({3, 1, "sf4e3:x", {}, creatorDetails}) != roomhost::StatusLine({3, 1, "sf4e3:x", {}, details}));
	// A room for wired players says so, and only that room; turning it on changes the line.
	auto wiredDetails = details;
	wiredDetails.wiredOnly = true;
	const auto wired = json::parse(roomhost::StatusLine({3, 1, "sf4e3:x", {}, wiredDetails})).at("details");
	CHECK(wired.at("wired_only") == true && wired.size() == bare.size() + 1 && !bare.contains("wired_only"));
	CHECK(!(wiredDetails == details));
	room::Snapshot wiredRoom;
	wiredRoom.wiredOnly = true;
	CHECK(roomhost::DetailsOf(wiredRoom).wiredOnly && !roomhost::DetailsOf(room::Snapshot()).wiredOnly);
	// A room of pairs says so, and only that room; switching it changes the line.
	auto pairsDetails = details;
	pairsDetails.teams = room::Teams::Pairs;
	const auto pairs = json::parse(roomhost::StatusLine({3, 1, "sf4e3:x", {}, pairsDetails})).at("details");
	CHECK(pairs.at("pairs") == true && pairs.size() == bare.size() + 1 && !bare.contains("pairs"));
	CHECK(!(pairsDetails == details));
	room::Snapshot pairsRoom;
	pairsRoom.teams = room::Teams::Pairs;
	CHECK(roomhost::DetailsOf(pairsRoom).teams == room::Teams::Pairs && roomhost::DetailsOf(room::Snapshot()).teams == room::Teams::Singles);
	// A room name that is not UTF-8 is replaced instead of throwing.
	details.name = std::string("bad\xff");
	CHECK(json::parse(roomhost::StatusLine({0, 0, "sf4e3:x", {}, details})).at("details").at("name").is_string());
	CHECK(roomhost::StatusLine({0, 0, "sf4e3:x", {}, details}) != line);
}

static void TestHostDisplayName() {
	using roomhost::HostDisplayName;
	CHECK(HostDisplayName("Kate") == "Kate");
	CHECK(HostDisplayName("  Kate\t") == "Kate");
	CHECK(HostDisplayName("Ka\nte") == "Ka te");
	CHECK(HostDisplayName("Ka\xC2\x85te") == "Ka te");
	// U+3000 and U+00A0 are whitespace to the bridge's trim.
	CHECK(HostDisplayName("\xE3\x80\x80Kate\xC2\xA0") == "Kate");
	CHECK(HostDisplayName("").empty() && HostDisplayName(" \t ").empty());
	CHECK(HostDisplayName(std::string(32, 'a')) == std::string(32, 'a'));
	CHECK(HostDisplayName(std::string(40, 'a')) == std::string(32, 'a'));
	// 11 three-byte characters are 33 bytes: the cut keeps 10, never half of one.
	std::string han;
	for (int i = 0; i < 11; ++i) han += "\xE6\x97\xA5";
	CHECK(HostDisplayName(han).size() == 30);
	// A cut that lands after a space drops the space.
	CHECK(HostDisplayName(std::string(31, 'a') + " b") == std::string(31, 'a'));
	// Malformed UTF-8 never survives.
	CHECK(HostDisplayName("a\xFFz") == "a z");
	CHECK(HostDisplayName("a\xE6\x97") == "a");
}

static void TestDetailsOfSnapshot() {
	room::Snapshot snapshot;
	snapshot.name = "Room";
	snapshot.capacity = 6;
	snapshot.locked = true;
	snapshot.host = 7;
	snapshot.members = {Joined(3, "Late", 5, 20), Joined(7, "Mod", 9, 1), Joined(4, "Early", 2, -1), Joined(5, "Odd", 4, 44)};
	snapshot.tables[0].rules.format = room::SetFormat::Ft5;
	snapshot.tables[0].rules.rotation = room::RotationMode::BothRotate;
	auto details = roomhost::DetailsOf(snapshot);
	CHECK(details.name == "Room" && details.capacity == 6 && details.locked && details.hostName == "Mod");
	// Moderator first, then join order; -1 and an id past the roster read as none.
	CHECK((details.fighters == std::vector<int>{1, 255, 255, 20}));
	CHECK(details.setFormat == 5 && details.rotation == 2);
	// A host whose game's players have no main lists the pick each member
	// shared, else none, whatever their main, in the same order; a shared pick
	// changes nothing for a host that lists mains.
	snapshot.members[0].fighter = 2;
	snapshot.members[1].fighter = -1;
	snapshot.members[2].fighter = 7;
	snapshot.members[3].fighter = 44;
	const auto picks = roomhost::DetailsOf(snapshot, roomhost::ListedFaces::Picks);
	CHECK((picks.fighters == std::vector<int>{255, 7, 255, 2}));
	CHECK(picks.hostName == "Mod" && picks.setFormat == 5 && picks.rotation == 2 && picks.capacity == 6 && picks.locked);
	CHECK(roomhost::DetailsOf(snapshot) == details && roomhost::DetailsOf(snapshot, roomhost::ListedFaces::Mains) == details);
	snapshot.tables[0].rules.format = room::SetFormat::Unlimited;
	snapshot.tables[0].rules.rotation = room::RotationMode::LoserStays;
	details = roomhost::DetailsOf(snapshot);
	CHECK(details.setFormat == 0 && details.rotation == 1);
	// No moderator: no host name, and the order is join order alone.
	snapshot.host = 0;
	details = roomhost::DetailsOf(snapshot);
	CHECK(details.hostName.empty() && (details.fighters == std::vector<int>{255, 255, 20, 1}));
	// At most 16 faces.
	snapshot.members.clear();
	for (int i = 0; i < 20; ++i) snapshot.members.push_back(Joined(10 + i, "m" + std::to_string(i), i, i));
	snapshot.host = 10;
	CHECK(roomhost::DetailsOf(snapshot).fighters.size() == 16);
	// The delay policy is the room's: Own is reported, Shared is not.
	CHECK(!roomhost::DetailsOf(snapshot).ownDelay);
	snapshot.delayPolicy = room::DelayPolicy::Own;
	CHECK(roomhost::DetailsOf(snapshot).ownDelay);
	// The room's type is the snapshot's.
	CHECK(roomhost::DetailsOf(snapshot).roomType == 0);
	snapshot.type = room::RoomType::Arcade;
	CHECK(roomhost::DetailsOf(snapshot).roomType == 1);
	snapshot.type = room::RoomType::King;
	CHECK(roomhost::DetailsOf(snapshot).roomType == 2);
}

// A public member's class and card token are the ones the room's ticket
// vouched for: they reach every member's snapshot, and a joiner who writes its
// own into the join request gets nothing for them.
static void TestAdmissionCarriesTheClassAndCard() {
	auto* transport = new MockTransport();
	SessionServer server("classes", "build", std::unique_ptr<session::ServerTransport>(transport));
	CHECK(server.EnableServerOwnedRooms("Classes", 8, 61));
	std::uint64_t request = 1, revision = 0;
	constexpr std::uint64_t term = 5;
	server.SetAuthority(term, revision, true);
	const auto admit = [&](session::Connection connection, Admission admission, const json& extra) {
		protocol::SessionJoinRequest join;
		join.username = "Member-" + std::to_string(connection); join.sidecarHash = "build"; join.port = 30000;
		join.customRooms = true; join.roomProtocol = room::ProtocolVersion;
		json written = join;
		written.update(extra);
		protocol::SessionHelloMsg hello; hello.admission = written;
		server.SetConnectionAdmission(connection, std::move(admission));
		transport->Push(connection, json(hello));
		CHECK(server.Step() == 0);
		CHECK(server.ProposeCheckpoint(request, term, revision, nullptr));
		const auto proposal = server.PendingProposal();
		CHECK(server.ApplyCommit(request, term, revision + 1, proposal->checkpoint, proposal->effectsDigest));
		++request; ++revision;
	};
	const auto aPlus = SkillBadge::OfClass(8, true);
	const std::string token = "c1." + std::string(75, 'x') + "_";
	// The helper's "connected" event names the card as the ticket had it.
	const auto card = ReadCardToken({{"type", "connected"}, {"account", "ember-a"}, {"card", token}});
	CHECK(card.Present() && card.ToString() == token);
	admit(1, {"ember-a", aPlus, card}, json::object());
	admit(2, {"ember-b", {}}, {{"badge", {{"band", 10}, {"settled", true}}}, {"card", "c1." + std::string(76, 'y')}});
	const auto& members = server.RoomSnapshot()->members;
	CHECK(members.size() == 2);
	CHECK(members[0].badge == aPlus && !members[1].badge.Present());
	CHECK(members[0].card == card && !members[1].card.Present());
	// The wire form round-trips, and a member without a class or a card has no key.
	const json first = members[0], second = members[1];
	CHECK(first.at("badge") == json({{"band", 8}, {"settled", true}}) && !second.contains("badge"));
	CHECK(first.at("card") == token && !second.contains("card"));
	CHECK(first.get<room::Member>().badge == members[0].badge);
	CHECK(first.get<room::Member>().card == card);
	// A card that is not shaped like a token reads as none, in a snapshot and
	// on the helper's event alike.
	for (const json& malformed : {json("c2." + std::string(76, 'x')), json("c1."), json("c1." + std::string(97, 'x')),
		json("c1.abc="), json("c1.ab+c"), json("c1.ab/c"), json(42), json::array({token})}) {
		auto forged = first;
		forged["card"] = malformed;
		CHECK(!forged.get<room::Member>().card.Present());
		CHECK(!ReadCardToken({{"card", malformed}}).Present());
	}
	// The longest body a token may have still reads.
	CHECK(CardToken::Parsed("c1." + std::string(CardToken::MaximumBody, '-')).Present());
	// A badge that is not one reads as none.
	auto forged = first;
	forged["badge"]["band"] = SkillBadge::Classes + 1;
	CHECK(!forged.get<room::Member>().badge.Present());
	forged["badge"] = {{"band", 0}, {"settled", true}};
	CHECK(!forged.get<room::Member>().badge.Present());
	forged["badge"] = {{"band", 3}, {"settled", true}, {"developer", true}};
	CHECK(!forged.get<room::Member>().badge.Present());
	// Placing and the developer mark travel as themselves.
	for (const auto& badge : {SkillBadge::Placing(), SkillBadge::Developer()}) {
		auto marked = first;
		marked["badge"] = SkillBadgeJson(badge);
		CHECK(marked.get<room::Member>().badge == badge && json(marked.get<room::Member>()).at("badge") == marked["badge"]);
	}
}

// A silenced account says nothing in a server-owned room: the embedding
// process names the accounts, the server refuses their chat and their typing
// with the reason their client explains, and everyone else is heard. The set
// is replaced whole, so an account left out of the next one speaks again.
static void TestSilencedAccountsSayNothing() {
	auto* transport = new MockTransport();
	SessionServer server("silenced", "build", std::unique_ptr<session::ServerTransport>(transport));
	CHECK(server.EnableServerOwnedRooms("Silenced", 8, 67));
	const auto admit = [&](session::Connection connection, const std::string& account) {
		protocol::SessionJoinRequest join;
		join.username = "Member-" + std::to_string(connection); join.sidecarHash = "build"; join.port = 30000;
		join.customRooms = true; join.roomProtocol = room::ProtocolVersion;
		protocol::SessionHelloMsg hello; hello.admission = json(join);
		server.SetConnectionAdmission(connection, {account});
		transport->Push(connection, json(hello));
		CHECK(server.Step() == 0 && server.roomMembers.count(connection) == 1);
	};
	std::uint64_t actionId = 0, now = 10000;
	// What the server answered `by` doing `kind`; each a few seconds after the last, clear of the chat rate.
	const auto answer = [&](session::Connection by, room::ActionKind kind) {
		server.AdvanceCustomRoom(now += 3000);
		const auto snapshot = *server.RoomSnapshot();
		protocol::RoomActionMessage message;
		message.action.kind = kind; message.action.roomEpoch = snapshot.roomEpoch; message.action.revision = snapshot.revision;
		message.action.actionId = ++actionId;
		if (kind == room::ActionKind::Chat) message.action.text = "hello";
		if (kind == room::ActionKind::Typing) message.action.typing = true;
		transport->outgoing.clear();
		transport->Push(by, json(message));
		CHECK(server.Step() == 0);
		for (const auto& sent : transport->outgoing)
			if (sent.first == by && sent.second.at("type") == "room_result")
				return sent.second.get<protocol::RoomResultMessage>();
		CHECK(false);
		return protocol::RoomResultMessage();
	};
	const auto lines = [&]() { return server.RoomSnapshot()->chat.size(); };
	admit(1, "ember-host");
	admit(2, "ember-loud");
	CHECK(answer(2, room::ActionKind::Chat).result.accepted && lines() == 1);

	server.SetSilencedAccounts({"ember-loud", "ember-elsewhere"});
	const auto refused = answer(2, room::ActionKind::Chat);
	CHECK(!refused.result.accepted && refused.result.reason == room::RejectReason::Silenced);
	// The answer names the action and carries the room as it is, so the client settles it like any refusal.
	CHECK(refused.actionId == actionId && refused.result.snapshot.chat.size() == 1 && lines() == 1);
	const auto typing = answer(2, room::ActionKind::Typing);
	CHECK(!typing.result.accepted && typing.result.reason == room::RejectReason::Silenced);
	// Nothing else of theirs is refused, and nobody else is silenced.
	CHECK(answer(2, room::ActionKind::Queue).result.accepted);
	CHECK(answer(1, room::ActionKind::Chat).result.accepted && lines() == 2);
	CHECK(answer(1, room::ActionKind::Typing).result.accepted);

	// A new connection of the same account is as silenced as the old one.
	admit(3, "ember-quiet");
	server.SetSilencedAccounts({"ember-quiet"});
	CHECK(answer(3, room::ActionKind::Chat).result.reason == room::RejectReason::Silenced);
	CHECK(answer(2, room::ActionKind::Chat).result.accepted && lines() == 3);
	server.SetSilencedAccounts({});
	CHECK(answer(3, room::ActionKind::Chat).result.accepted && lines() == 4);
	// The reason travels: the wire reads it (it is not past the wire's last).
	CHECK(json(refused.result).get<room::Result>().reason == room::RejectReason::Silenced);
	CHECK(static_cast<int>(room::RejectReason::Silenced) <= static_cast<int>(room::LastRejectReason));
	CHECK(room::IsSpeech(room::ActionKind::Chat) && room::IsSpeech(room::ActionKind::Typing) && !room::IsSpeech(room::ActionKind::Rename));
}

// The room host opens a public room with the public rules, and the list's
// card reads them from table 0.
static void TestPublicRoomListsFirstToTwo() {
	SessionServer server("public", "build", std::unique_ptr<session::ServerTransport>(new MockTransport()));
	CHECK(server.EnableServerOwnedRooms("Public", 8, 71, room::PublicRoomRules()));
	const auto details = roomhost::DetailsOf(*server.RoomSnapshot());
	CHECK(details.setFormat == 2 && details.rotation == 0);
	const auto line = json::parse(roomhost::StatusLine({0, 0, "sf4e3:x", {}, details})).at("details");
	CHECK(line.at("set_format") == 2 && line.at("rotation") == 0);
}

int main() {
	TestUncommittedKicksStayOutOfTheModerationView();
	TestOnlyACleanLastLeaveEndsTheRoom();
	TestFullStatusLineFitsTheBudget();
	TestStatusLineDetails();
	TestHostDisplayName();
	TestDetailsOfSnapshot();
	TestPublicRoomListsFirstToTwo();
	TestAdmissionCarriesTheClassAndCard();
	TestSilencedAccountsSayNothing();
	std::puts("SessionServerModeration test passed");
	return 0;
}
