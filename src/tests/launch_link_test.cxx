// What a launcher takes from the link a browser hands it (common/LaunchLink.hxx): the one kind it names, tried in the
// order room, match, public room, connect, replay; anything else is no link. SF4 Ember's ember:// scheme.
#include "../common/LaunchLink.hxx"

#include <string>

#include "test_support.hxx"

using sf4e::launch_link::Link;
using sf4e::launch_link::Parse;

namespace {

const std::string Bridge = "brg_0dbc0598-2312-4ce3-9df8-e160330565e6";
const std::string Match = "emt_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a12";
const std::string Room = "0123456789abcdef0123456789abcdef";

// A product's replay resolver: a replay link names "<file>" after "replay/open?file=" and the file exists.
std::string ReplayOf(const std::string& uri) {
	static const std::string prefix = "ember://replay/open?file=";
	return uri.compare(0, prefix.size(), prefix) == 0 ? uri.substr(prefix.size()) : std::string();
}

std::string NoReplays(const std::string&) { return std::string(); }

void EachKindIsReadAlone() {
	Link link = Parse("ember://join/7K3M-0X1R-T9PZ", ReplayOf);
	CHECK(link.room == "7K3M0X1RT9PZ" && !link.match.Valid() && !link.publicRoom.Valid() && link.connectBridge.empty() && link.replayFile.empty());
	link = Parse("ember://tournament/open?bridge=" + Bridge + "&match=" + Match, ReplayOf);
	CHECK(link.match.Valid() && link.match.matchId == Match && link.room.empty() && !link.publicRoom.Valid() && link.replayFile.empty());
	link = Parse("ember://room/open?bridge=" + Bridge + "&room=" + Room, ReplayOf);
	CHECK(link.publicRoom.Valid() && link.publicRoom.roomId == Room && link.room.empty() && !link.match.Valid() && link.replayFile.empty());
	link = Parse("ember://discord/connect?bridge=" + Bridge, ReplayOf);
	CHECK(link.connectBridge == Bridge && link.room.empty() && !link.match.Valid() && !link.publicRoom.Valid() && link.replayFile.empty());
	link = Parse("ember://replay/open?file=a.emberreplay", ReplayOf);
	CHECK(link.replayFile == "a.emberreplay" && link.room.empty() && link.connectBridge.empty());
}

void NothingElseIsALink() {
	for (const char* uri : {"", "https://example.com/", "ember://join/", "ember://unknown/x", "emberx://join/7K3M-0X1R-T9PZ"}) {
		CHECK(Parse(uri, ReplayOf).Empty());
	}
	// A product with no replays reads a replay link as nothing.
	CHECK(Parse("ember://replay/open?file=a.emberreplay", NoReplays).Empty());
}

void AReplayResolverRunsOnlyForTheLastKind() {
	int asked = 0;
	const auto counting = [&asked](const std::string&) { ++asked; return std::string(); };
	CHECK(!Parse("ember://join/7K3M-0X1R-T9PZ", counting).Empty());
	CHECK(!Parse("ember://discord/connect?bridge=" + Bridge, counting).Empty());
	CHECK(asked == 0);
	CHECK(Parse("ember://something/else", counting).Empty() && asked == 1);
}

} // namespace

int main() {
	EachKindIsReadAlone();
	NothingElseIsALink();
	AReplayResolverRunsOnlyForTheLastKind();
	std::puts("Launch link tests passed.");
	return 0;
}
