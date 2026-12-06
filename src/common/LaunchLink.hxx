#pragma once

// What a link the browser handed to a launcher (--join-link "<uri>") asks for, whichever product's launcher it is:
// a room (<scheme>://join/<code>), a tournament match, a public room, a Discord connect, or an archived replay to
// play. A link is one of them or none; the kinds are tried in that order, each only while the ones before it did not
// read. The product's own launcher hands it to the running game (platform/LaunchLink.hxx) or, when it starts the game,
// to the game it starts. Pure: no Windows.

#include <string>
#include <utility>

#include "JoinLink.hxx"
#include "TournamentLink.hxx"

namespace sf4e {
namespace launch_link {

struct Link {
	std::string room;                   // a room's short code
	tournament_link::MatchLink match;
	tournament_link::RoomLink publicRoom;
	std::string connectBridge;          // the service a Discord connect link names
	std::string replayFile;             // the replay a replay link names, as the product resolves it

	bool Empty() const { return room.empty() && !match.Valid() && !publicRoom.Valid() && connectBridge.empty() && replayFile.empty(); }
};

// The link in `uri`. `resolveReplay` turns a replay link into the file to play, or "" (a product that has no replays
// answers "" for every link).
template <class ResolveReplay>
Link Parse(const std::string& uri, ResolveReplay&& resolveReplay) {
	Link link;
	if (uri.empty()) return link;
	link.room = join_link::ParseUri(uri);
	if (!link.room.empty()) return link;
	link.match = tournament_link::ParseLink(uri);
	if (link.match.Valid()) return link;
	link.publicRoom = tournament_link::ParseRoomLink(uri);
	if (link.publicRoom.Valid()) return link;
	link.connectBridge = tournament_link::ParseConnectLink(uri);
	if (!link.connectBridge.empty()) return link;
	link.replayFile = std::forward<ResolveReplay>(resolveReplay)(uri);
	return link;
}

} // namespace launch_link
} // namespace sf4e
