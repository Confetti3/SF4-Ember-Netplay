// What a launcher takes from the link a browser hands it (common/LaunchLink.hxx): the one kind it names, tried in the
// order room, match, public room, connect, replay; anything else is no link; and what a log calls each. SF4 Ember's
// ember:// scheme.
#include "../common/LaunchLink.hxx"

#include <string>

#include "test_support.hxx"

using sf4e::launch_link::Connect;
using sf4e::launch_link::Describe;
using sf4e::launch_link::Empty;
using sf4e::launch_link::Link;
using sf4e::launch_link::Parse;
using sf4e::launch_link::Replay;
using sf4e::launch_link::Room;
using sf4e::tournament_link::MatchLink;
using sf4e::tournament_link::RoomLink;

namespace {

const std::string Bridge = "brg_0dbc0598-2312-4ce3-9df8-e160330565e6";
const std::string Match = "emt_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a12";
const std::string RoomId = "0123456789abcdef0123456789abcdef";

// A product's replay resolver: a replay link names "<file>" after "replay/open?file=" and the file exists.
std::string ReplayOf(const std::string& uri) {
	static const std::string prefix = "ember://replay/open?file=";
	return uri.compare(0, prefix.size(), prefix) == 0 ? uri.substr(prefix.size()) : std::string();
}

std::string NoReplays(const std::string&) { return std::string(); }

void EachKindIsReadAlone() {
	Link link = Parse("ember://join/7K3M-0X1R-T9PZ", ReplayOf);
	CHECK(std::get_if<Room>(&link) && std::get<Room>(link).code == "7K3M0X1RT9PZ" && std::string(Describe(link)) == "room link");
	link = Parse("ember://tournament/open?bridge=" + Bridge + "&match=" + Match, ReplayOf);
	CHECK(std::get_if<MatchLink>(&link) && std::get<MatchLink>(link).matchId == Match &&
		std::string(Describe(link)) == "tournament match link");
	link = Parse("ember://room/open?bridge=" + Bridge + "&room=" + RoomId, ReplayOf);
	CHECK(std::get_if<RoomLink>(&link) && std::get<RoomLink>(link).roomId == RoomId && std::string(Describe(link)) == "public room link");
	link = Parse("ember://discord/connect?bridge=" + Bridge, ReplayOf);
	CHECK(std::get_if<Connect>(&link) && std::get<Connect>(link).bridge == Bridge && std::string(Describe(link)) == "Discord connect link");
	link = Parse("ember://replay/open?file=a.emberreplay", ReplayOf);
	CHECK(std::get_if<Replay>(&link) && std::get<Replay>(link).file == "a.emberreplay" && std::string(Describe(link)) == "replay link");
}

void NothingElseIsALink() {
	for (const char* uri : {"", "https://example.com/", "ember://join/", "ember://unknown/x", "emberx://join/7K3M-0X1R-T9PZ"}) {
		CHECK(Empty(Parse(uri, ReplayOf)) && std::string(Describe(Parse(uri, ReplayOf))) == "no link");
	}
	// A product with no replays reads a replay link as nothing.
	CHECK(Empty(Parse("ember://replay/open?file=a.emberreplay", NoReplays)));
}

void AReplayResolverRunsOnlyForTheLastKind() {
	int asked = 0;
	const auto counting = [&asked](const std::string&) { ++asked; return std::string(); };
	CHECK(!Empty(Parse("ember://join/7K3M-0X1R-T9PZ", counting)));
	CHECK(!Empty(Parse("ember://discord/connect?bridge=" + Bridge, counting)));
	CHECK(asked == 0);
	CHECK(Empty(Parse("ember://something/else", counting)) && asked == 1);
}

} // namespace

int main() {
	EachKindIsReadAlone();
	NothingElseIsALink();
	AReplayResolverRunsOnlyForTheLastKind();
	std::puts("Launch link tests passed.");
	return 0;
}
