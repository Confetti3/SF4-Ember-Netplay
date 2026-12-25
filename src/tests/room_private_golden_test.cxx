// Private rooms are byte-identical to the revision before server-owned rooms
// (f95cef2), but for the eight tables room protocol 4 gives every room, the
// age a finished game's receipt carries until it is acknowledged (steps "result
// b" to "acknowledge a"), and the protocol version (5: a set can end in a later
// game of its battle, and a Ready carries the opponent's least delay). A scripted private room runs from creation to a host transfer; after each step
// the SHA-256 of the room snapshot's JSON and of the authority's Checkpoint()
// JSON are compared with the values the protocol 5 sources produced for this
// same script. `--print` writes the table in the form kGolden below. The
// script uses only API that exists at f95cef2 and fixed times, so it can be
// built against either revision.
#include "../session/SessionRecovery.hxx"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

using namespace sf4e::room;
using sf4e::session::recovery_detail::Sha256Portable;

namespace {
struct Step {
	const char* name;
	bool accepted;
	const char* snapshot;
	const char* checkpoint;
};

// From the protocol 5 sources: the same script built against that revision's room model.
const Step kGolden[] = {
	{"create", true,
		"a270a8cc9d73bc80ff4dbbdcdaf4caa09f9b1e014f9801bb14f23a57578da1bd",
		"18a79e3cadd470151a0a5a2281a97bd53d820c1765f8209037fa18696b0d9f47"},
	{"join host", true,
		"9574cd678cb6138020a1a0432154000962a46d549ba707c16e2dd787f662734c",
		"904ef85f1398a2aa65b70780f2fcb3d65b073e2582fb34718055bd5f7df81436"},
	{"join a", true,
		"064cd9c9b11fb5b7a5b0e11eaeed09f01afab6528bca91e819dc5da045f22a0e",
		"41cd448fd372264e36cebea96f058230c5a50d2b9ce336ca50dbaa6411fe0600"},
	{"join b", true,
		"305e329df7c90ed93de044f10b14bb2515ec499e52f5efdb6e6e414e33ad2304",
		"73bf771a69257db271d28c49dee54450aabb113e8063a234ba316a16f9a7bfe5"},
	{"join c", true,
		"b06270403715c839e31d545b9dc54dad60534ac273031503583a6e26e8547473",
		"09d5620fc373ce1b74453ff1788bdcd1f2a1cf3e424d4a9cb2457b6a2958eaf5"},
	{"queue a", true,
		"8b9baf658cfda0ff8c5b614d9049754be3e495090c3cd75385cbf076310f932a",
		"2054c48458d1613bb66c8ff71e9b57feec3731e1da11227b2724a4975ffa2bb5"},
	{"queue b", true,
		"c7936b2820668df7020716b282f99ef4b001e8b7a565964fdad9bb0f7753bdfe",
		"eda3cd3d756efdfc8096f2fe3d6e5714fb226857a0e0303b94302841af3dfe76"},
	{"ready a", true,
		"9200830d1a57f5ab89c4433eb2a34a109b6ae68e99a5cbf4f251a9d9e7aff421",
		"13aa5b64d3749d3db698c9288319f0d187c7be9d1758540594d86836abff992a"},
	{"ready b", true,
		"2f4df1b5f8b576d5be1dd6a92884c500d6ad88e4c922e013a17e76686a9e0196",
		"7df5b73e0ed8516b522ef777183262b07944543d2fb0f835391ef40cd5e63765"},
	{"begin match", true,
		"490fa8190cec47dd1296526ccd907489b22b57d9c3161a32829ec205178fff5e",
		"ff5934b9599c89f4eaa42b006f509be627a0c320de1ea831c2571149b32483f9"},
	{"advance time", true,
		"490fa8190cec47dd1296526ccd907489b22b57d9c3161a32829ec205178fff5e",
		"0fe086084e3fb31a35a30151812706e9535187f17688d5a6e473f81159f91189"},
	{"result a", true,
		"447320da339503d47fcd909a4d858c093f40734ff780b736d83c05d43aaf2368",
		"ba8c3405d778d5ecb656b19b06944e2c1aac641ae0fd68d1a9165b6eabe4cc66"},
	{"result b", true,
		"ca6e09a1474dc312555f343e02690de7efefc13d959924db1338844d31ba6d37",
		"8b56908022a8c9db9fe84e10efd735f4245c4dc69526eecc8cb22978e89af7f9"},
	{"end match", false,
		"ca6e09a1474dc312555f343e02690de7efefc13d959924db1338844d31ba6d37",
		"8b56908022a8c9db9fe84e10efd735f4245c4dc69526eecc8cb22978e89af7f9"},
	{"acknowledge a", true,
		"8b211e2fe3c445b411cbd1b1401078d435591e57e973c01f51f36562682374a2",
		"8f48675473819de258273682a8f2bee11c4fa8392b3c0d31a16863e6cb53bf58"},
	{"acknowledge b", true,
		"c3246955f68b50094ac93ada792a0faaef338d4a03d4513f4e4cbf0ce3e45b97",
		"3e1174b62766d7a1c0612fd99a2502e931281901514b30f6c0a06e059eec143e"},
	{"chat", true,
		"a689e069add2879cc6bc82778ecd37b6942f669a7447f86ff7371fe6e911dd79",
		"89a87c01e87d3ac7b5075aaabee9ed438fef85d44de498267423b3a9b231bdfc"},
	{"kick c", true,
		"f1d2d45af10e0cb63cfae883e3079e1fc124661bafad8c163adbb1987c961b18",
		"969db4bb126912a6adc53a14298feeb2918d4c84537fd85bdaa0aeefa74795b3"},
	{"rejoin kicked", false,
		"f1d2d45af10e0cb63cfae883e3079e1fc124661bafad8c163adbb1987c961b18",
		"969db4bb126912a6adc53a14298feeb2918d4c84537fd85bdaa0aeefa74795b3"},
	{"leave b", true,
		"e9cfa0038d96984b0d5d3eec1716f140a466cb7b2bf212cdfb12ec1be4fa27ec",
		"e4649c03287548f604913ada38b3887d12165b22b7e03c14297b96ab88773f7b"},
	{"transfer host", true,
		"6525a5aeff4972a70b193db2b92dfe587abc743cda7dd5e05e39bfd01eee5d3a",
		"9fdecddefee62769d37c2a1f407aea90a633103fbbe26805597b8943ce341e4e"},
	{"leave host", true,
		"3fd1d862933939557b3051ecb9b02755714886cc102b6482baa4f26d9d66babb",
		"59e0d15e4e69c8ecda03a2649094bfcce02e107be1fe93ad30a471cb851ca513"},
};

struct Line { std::string name; bool accepted; std::string snapshot, checkpoint; };

std::vector<Line> Run() {
	std::vector<Line> lines;
	RoomAuthority authority("Golden", 8, 11);
	const auto record = [&](const char* name, bool accepted) {
		lines.push_back({name, accepted, Sha256Portable(nlohmann::json(authority.SnapshotCopy()).dump()),
			Sha256Portable(authority.Checkpoint().dump())});
	};
	const auto peer = [](int index) { return ConnectionRef{"host", std::to_string(index)}; };
	const auto act = [&](MemberId member, ActionKind kind) {
		Action action;
		action.kind = kind;
		action.roomEpoch = authority.SnapshotView().roomEpoch;
		action.revision = authority.SnapshotView().revision;
		action.table = 0;
		action.tableRevision = authority.SnapshotView().tables[0].revision;
		action.actionId = member * 1000 + authority.SnapshotView().revision + 1;
		return action;
	};
	record("create", true);
	const auto join = [&](const char* name, int index, bool host) {
		const auto result = authority.Join(name, peer(index), host);
		record(name, result.accepted);
		return result.accepted ? result.snapshot.members.back().id : MemberId(0);
	};
	const auto host = join("join host", 0, true);
	const auto a = join("join a", 1, false);
	const auto b = join("join b", 2, false);
	const auto c = join("join c", 3, false);
	const auto apply = [&](const char* name, MemberId member, const Action& action) {
		record(name, authority.Apply(member, action).accepted);
	};
	apply("queue a", a, act(a, ActionKind::Queue));
	apply("queue b", b, act(b, ActionKind::Queue));
	apply("ready a", a, act(a, ActionKind::Ready));
	apply("ready b", b, act(b, ActionKind::Ready));
	authority.AdvanceTime(1000);
	const auto begun = authority.BeginMatch(0, a, b);
	record("begin match", begun.accepted);
	authority.AdvanceTime(2000);
	record("advance time", true);
	const auto generation = authority.SnapshotView().tables[0].matchGeneration;
	auto report = act(a, ActionKind::RecordResult);
	report.matchGeneration = generation; report.result = MatchResult::P1Win;
	apply("result a", a, report);
	report = act(b, ActionKind::RecordResult);
	report.matchGeneration = generation; report.result = MatchResult::P1Win;
	apply("result b", b, report);
	record("end match", authority.EndMatch(0, generation, MatchResult::P1Win).accepted);
	for (const auto member : {a, b}) {
		auto ack = act(member, ActionKind::AcknowledgeTerminal);
		ack.matchGeneration = generation;
		apply(member == a ? "acknowledge a" : "acknowledge b", member, ack);
	}
	authority.AdvanceTime(5000);
	auto chat = act(c, ActionKind::Chat);
	chat.text = "hello table";
	apply("chat", c, chat);
	auto kick = act(host, ActionKind::Kick);
	kick.target = c;
	apply("kick c", host, kick);
	record("rejoin kicked", authority.Join("c again", peer(3)).accepted);
	record("leave b", authority.Leave(b).accepted);
	record("transfer host", authority.TransferHost(host, a).accepted);
	record("leave host", authority.Leave(host).accepted);
	return lines;
}
}

int main(int argc, char** argv) {
	const auto lines = Run();
	if (argc > 1 && !std::strcmp(argv[1], "--print")) {
		for (const auto& line : lines)
			std::printf("\t{\"%s\", %s,\n\t\t\"%s\",\n\t\t\"%s\"},\n", line.name.c_str(), line.accepted ? "true" : "false",
				line.snapshot.c_str(), line.checkpoint.c_str());
		return 0;
	}
	int failures = 0;
	const auto count = sizeof(kGolden) / sizeof(kGolden[0]);
	if (lines.size() != count) { std::printf("FAIL: %zu steps, %zu expected\n", lines.size(), count); ++failures; }
	for (std::size_t i = 0; i < lines.size() && i < count; ++i) {
		const auto& golden = kGolden[i];
		if (lines[i].name != golden.name || lines[i].accepted != golden.accepted) {
			std::printf("FAIL step %zu (%s): outcome %d, expected %s %d\n", i, lines[i].name.c_str(), lines[i].accepted, golden.name, golden.accepted);
			++failures;
		}
		if (lines[i].snapshot != golden.snapshot) { std::printf("FAIL step %zu (%s): snapshot JSON differs\n", i, golden.name); ++failures; }
		if (lines[i].checkpoint != golden.checkpoint) { std::printf("FAIL step %zu (%s): checkpoint JSON differs\n", i, golden.name); ++failures; }
	}
	if (failures) return 1;
	std::puts("RoomPrivateGolden test passed");
	return 0;
}
