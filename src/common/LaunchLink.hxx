#pragma once

// What a link the browser handed to a launcher (--join-link "<uri>") asks for, whichever product's launcher it is:
// a room (<scheme>://join/<code>), a tournament match, a public room, a Discord connect, or an archived replay to
// play. A link is exactly one of them or none (Link); the kinds are tried in that order, each only while the ones
// before it did not read. The product's own launcher hands it to the running game, or names it to the game it starts,
// which takes it once at its start (platform/LaunchLink.hxx). Pure: no Windows. C++17.

#include <string>
#include <utility>
#include <variant>

#include "JoinLink.hxx"
#include "TournamentLink.hxx"

namespace sf4e {
namespace launch_link {

struct Room {
	std::string code; // the room's short code
};
struct Connect {
	std::string bridge; // the service a Discord connect link names
};
struct Replay {
	std::string file; // the replay a replay link names, as the product resolves it
};
// None, or one link: a room, a tournament match, a public room, a Discord connect, a replay. Each kind held is a valid
// one (a code, a checked ID pair, a service ID, a file).
using Link = std::variant<std::monostate, Room, tournament_link::MatchLink, tournament_link::RoomLink, Connect, Replay>;

inline bool Empty(const Link& link) { return std::holds_alternative<std::monostate>(link); }

// What a log says of `link`: its kind, never a code or an ID ("room link", ..., "no link").
inline const char* Describe(const Link& link) {
	struct Name {
		const char* operator()(std::monostate) const { return "no link"; }
		const char* operator()(const Room&) const { return "room link"; }
		const char* operator()(const tournament_link::MatchLink&) const { return "tournament match link"; }
		const char* operator()(const tournament_link::RoomLink&) const { return "public room link"; }
		const char* operator()(const Connect&) const { return "Discord connect link"; }
		const char* operator()(const Replay&) const { return "replay link"; }
	};
	return std::visit(Name{}, link);
}

// The link in `uri`. `resolveReplay` turns a replay link into the file to play, or "" (a product that has no replays
// answers "" for every link).
template <class ResolveReplay>
Link Parse(const std::string& uri, ResolveReplay&& resolveReplay) {
	if (uri.empty()) return {};
	if (std::string code = join_link::ParseUri(uri); !code.empty()) return Room{std::move(code)};
	if (tournament_link::MatchLink match = tournament_link::ParseLink(uri); match.Valid()) return match;
	if (tournament_link::RoomLink room = tournament_link::ParseRoomLink(uri); room.Valid()) return room;
	if (std::string bridge = tournament_link::ParseConnectLink(uri); !bridge.empty()) return Connect{std::move(bridge)};
	if (std::string file = std::forward<ResolveReplay>(resolveReplay)(uri); !file.empty()) return Replay{std::move(file)};
	return {};
}

} // namespace launch_link
} // namespace sf4e
