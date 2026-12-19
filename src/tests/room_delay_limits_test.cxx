#include "room_authority_support.hxx"

#include <array>
#include <functional>

// The input delay limits. A fighter can choose up to MaximumInputDelay (60
// frames), and snapshots, checkpoints and actions hold the same range, which
// takes in what earlier builds stored (up to 10).

using sf4e::InputDelayWireCeiling;
using sf4e::MaximumInputDelay;
using nlohmann::json;

static void Walk(json& value, const std::function<void(json&)>& visit) {
	if (value.is_object()) {
		visit(value);
		for (auto& item : value.items()) Walk(item.value(), visit);
	} else if (value.is_array()) {
		for (auto& item : value) Walk(item, visit);
	}
}

// A room with two fighters seated at table 0, both Ready at `delay`.
static void ReadyBoth(RoomAuthority& authority, MemberId& p1, MemberId& p2, int delay) {
	Join(authority, 0, true);
	p1 = Join(authority, 1);
	p2 = Join(authority, 2);
	for (const auto member : {p1, p2}) EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Queue)).accepted);
	for (const auto member : {p1, p2}) {
		Action action = TableAction(authority, member, 0, ActionKind::Ready);
		action.inputDelay = static_cast<std::uint8_t>(delay);
		EXPECT(authority.Apply(member, action).accepted);
	}
}

static void TestReadyIsRecordedAsChosenUpToTheLimit() {
	for (const int asked : {0, 5, 6, 10, 11, 30, MaximumInputDelay}) {
		RoomAuthority authority("Limit", 4, 1);
		MemberId p1 = 0, p2 = 0;
		ReadyBoth(authority, p1, p2, asked);
		const int expected = asked;
		const auto& table = authority.SnapshotView().tables[0];
		EXPECT(table.inputDelay[0] == expected && table.inputDelay[1] == expected && MatchDelay(table) == expected);
		for (const auto member : {p1, p2}) {
			const auto* item = FindMember(authority.SnapshotView(), member);
			EXPECT(item && item->selectedDelay == expected && item->frozenDelay == expected && item->delayLocked);
		}
	}
	// Past the limit an action is refused, and changes nothing.
	RoomAuthority authority("Limit", 4, 1);
	Join(authority, 0, true);
	const MemberId p1 = Join(authority, 1);
	const MemberId p2 = Join(authority, 2);
	for (const auto member : {p1, p2}) EXPECT(authority.Apply(member, TableAction(authority, member, 0, ActionKind::Queue)).accepted);
	Action over = TableAction(authority, p1, 0, ActionKind::Ready);
	over.inputDelay = static_cast<std::uint8_t>(InputDelayWireCeiling + 1);
	const auto refused = authority.Apply(p1, over);
	EXPECT(!refused.accepted && refused.reason == RejectReason::Unauthorized);
	EXPECT(!authority.SnapshotView().tables[0].ready[0] && !authority.SnapshotView().tables[0].ready[1]);
}

static void TestStoredDelaysLoad() {
	RoomAuthority authority("Stored", 4, 1);
	MemberId p1 = 0, p2 = 0;
	ReadyBoth(authority, p1, p2, 2);
	// What a fighter who chose 8 and one who chose the most wrote.
	const auto older = [](json& state) {
		Walk(state, [](json& object) {
			if (object.contains("selected_delay")) object["selected_delay"] = 8;
			if (object.contains("frozen_delay")) object["frozen_delay"] = 8;
			if (object.contains("input_delay") && object["input_delay"].is_array()) object["input_delay"] = json::array({8, InputDelayWireCeiling});
		});
	};

	json snapshot = authority.SnapshotView();
	older(snapshot);
	const auto decoded = snapshot.get<Snapshot>();
	EXPECT(decoded.tables[0].inputDelay[0] == 8 && decoded.tables[0].inputDelay[1] == InputDelayWireCeiling);
	EXPECT(MatchDelay(decoded.tables[0]) == InputDelayWireCeiling);
	for (const auto& member : decoded.members)
		if (member.delayLocked) EXPECT(member.selectedDelay == 8 && member.frozenDelay == 8);

	json checkpoint = authority.Checkpoint();
	older(checkpoint);
	RoomAuthority restored("Restored", 4, 1);
	EXPECT(restored.RestoreCheckpoint(json::parse(checkpoint.dump())));
	EXPECT(restored.SnapshotView().tables[0].inputDelay[0] == 8);
	EXPECT(FindMember(restored.SnapshotView(), p1)->frozenDelay == 8);
	// A committed match keeps the delay it recorded.
	EXPECT(MatchDelay(restored.SnapshotView().tables[0]) == InputDelayWireCeiling);

	// An action carries the wire range too.
	Action action = TableAction(authority, p1, 0, ActionKind::Ready);
	for (const int delay : {0, 5, 8, 11, InputDelayWireCeiling}) {
		json wire = action;
		wire["input_delay"] = delay;
		EXPECT(wire.get<Action>().inputDelay == delay);
	}
}

static void TestMalformedDelaysStayRejected() {
	RoomAuthority authority("Malformed", 4, 1);
	MemberId p1 = 0, p2 = 0;
	ReadyBoth(authority, p1, p2, 2);
	const json bad[] = {json(-1), json(InputDelayWireCeiling + 1), json(255), json(1.5), json("3"), json(nullptr), json(true)};
	for (const auto& value : bad) {
		for (const char* key : {"selected_delay", "frozen_delay"}) {
			json snapshot = authority.SnapshotView();
			bool changed = false;
			Walk(snapshot, [&](json& object) { if (object.contains(key)) { object[key] = value; changed = true; } });
			bool threw = false;
			try { (void)snapshot.get<Snapshot>(); } catch (const std::exception&) { threw = true; }
			EXPECT(changed && threw);
		}
		json table = authority.SnapshotView();
		Walk(table, [&](json& object) { if (object.contains("input_delay") && object["input_delay"].is_array()) object["input_delay"] = json::array({2, value}); });
		bool tableThrew = false;
		try { (void)table.get<Snapshot>(); } catch (const std::exception&) { tableThrew = true; }
		EXPECT(tableThrew);

		json checkpoint = authority.Checkpoint();
		Walk(checkpoint, [&](json& object) { if (object.contains("frozen_delay")) object["frozen_delay"] = value; });
		RoomAuthority restored("Restored", 4, 1);
		EXPECT(!restored.RestoreCheckpoint(json::parse(checkpoint.dump())));

		json action = TableAction(authority, p1, 0, ActionKind::Ready);
		action["input_delay"] = value;
		bool actionThrew = false;
		try { (void)action.get<Action>(); } catch (const std::exception&) { actionThrew = true; }
		EXPECT(actionThrew);
	}
}

// The least delay each fighter asks of the other travels in Ready and in the
// table, and through a checkpoint: Safe is written as nothing, so a Ready or a
// table without it reads as Safe; a delay from 0 to the limit is kept; and
// anything else is refused.
static void TestOpponentDelayRoundTrip() {
	using sf4e::SafeOpponentDelayChoice;
	RoomAuthority authority("Asked", 4, 1);
	MemberId p1 = 0, p2 = 0;
	ReadyBoth(authority, p1, p2, 2);
	Action action = TableAction(authority, p1, 0, ActionKind::Ready);
	EXPECT(action.opponentDelay == SafeOpponentDelayChoice && !json(action).contains("opponent_delay"));
	EXPECT(json(action).get<Action>().opponentDelay == SafeOpponentDelayChoice);
	for (const int asked : {0, 1, 7, MaximumInputDelay}) {
		action.opponentDelay = static_cast<std::int8_t>(asked);
		const json wire = action;
		EXPECT(wire.at("opponent_delay") == asked && wire.get<Action>().opponentDelay == asked);
	}
	const json table = authority.SnapshotView();
	EXPECT(!table.at("tables").at(0).contains("opponent_delay"));
	for (const auto& pair : {std::array<int, 2>{0, MaximumInputDelay}, std::array<int, 2>{SafeOpponentDelayChoice, 5}}) {
		Snapshot asked = authority.SnapshotView();
		asked.tables[0].opponentDelay[0] = static_cast<std::int8_t>(pair[0]);
		asked.tables[0].opponentDelay[1] = static_cast<std::int8_t>(pair[1]);
		const json wire = asked;
		EXPECT(wire.at("tables").at(0).at("opponent_delay") == json::array({pair[0], pair[1]}));
		const auto decoded = wire.get<Snapshot>();
		EXPECT(decoded.tables[0].opponentDelay[0] == pair[0] && decoded.tables[0].opponentDelay[1] == pair[1]);
	}
	// What Ready recorded comes back from a checkpoint.
	RoomAuthority asking("Asking", 4, 1);
	Join(asking, 0, true);
	const MemberId a = Join(asking, 1), b = Join(asking, 2);
	for (const auto member : {a, b}) EXPECT(asking.Apply(member, TableAction(asking, member, 0, ActionKind::Queue)).accepted);
	Action ready = TableAction(asking, a, 0, ActionKind::Ready);
	ready.opponentDelay = 12;
	EXPECT(asking.Apply(a, ready).accepted && asking.SnapshotView().tables[0].opponentDelay[0] == 12);
	RoomAuthority restored("Restored", 4, 1);
	EXPECT(restored.RestoreCheckpoint(json::parse(asking.Checkpoint().dump())));
	EXPECT(restored.SnapshotView().tables[0].opponentDelay[0] == 12 && restored.SnapshotView().tables[0].opponentDelay[1] == SafeOpponentDelayChoice);
	// Malformed asks are refused, in an action and in a table.
	for (const json& bad : {json(-1), json(-2), json(MaximumInputDelay + 1), json(1.5), json("3"), json(nullptr), json(true)}) {
		json wire = action;
		wire["opponent_delay"] = bad;
		bool threw = false;
		try { (void)wire.get<Action>(); } catch (const std::exception&) { threw = true; }
		EXPECT(threw);
		json snapshot = authority.SnapshotView();
		snapshot["tables"][0]["opponent_delay"] = json::array({0, bad});
		threw = false;
		try { (void)snapshot.get<Snapshot>(); } catch (const std::exception&) { threw = true; }
		// A table writes Safe as -1 beside a number; an action leaves it out.
		EXPECT(threw == (bad != json(-1)));
	}
}

int main() {
	TestReadyIsRecordedAsChosenUpToTheLimit();
	TestStoredDelaysLoad();
	TestMalformedDelaysStayRejected();
	TestOpponentDelayRoundTrip();
	if (TEST_FAILURES()) return 1;
	std::puts("RoomDelayLimits test passed");
	return 0;
}
