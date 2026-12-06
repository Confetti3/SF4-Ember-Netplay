// A launcher's hand-over of a browser link (LaunchLink.hxx).
#include "LaunchLink.hxx"

#include <windows.h>

#include "JoinLinkMailbox.hxx"
#include "Utf8.hxx"

namespace sf4e {
namespace platform {

const char* DeliverLaunchLink(const launch_link::Link& link) {
	if (!link.room.empty()) return DeliverJoinLink(link.room) ? "room link" : nullptr;
	if (link.match.Valid()) return DeliverMatchLink(link.match) ? "tournament match link" : nullptr;
	if (link.publicRoom.Valid()) return DeliverPublicRoomLink(link.publicRoom) ? "public room link" : nullptr;
	if (!link.connectBridge.empty()) return DeliverConnectLink(link.connectBridge) ? "Discord connect link" : nullptr;
	if (!link.replayFile.empty()) return DeliverReplayLink(link.replayFile) ? "replay link" : nullptr;
	return nullptr;
}

void PassLaunchLink(const launch_link::Link& link) {
	const auto set = [](const wchar_t* name, const std::string& value) {
		SetEnvironmentVariableW(name, value.empty() ? nullptr : Utf8ToWide(value.c_str()).c_str());
	};
	set(L"SF4E_JOIN_LINK", link.room);
	// A match link as "<bridge id> <match id>".
	set(L"SF4E_MATCH_LINK", link.match.Valid() ? link.match.bridgeId + " " + link.match.matchId : std::string());
	// A public room link as "<bridge id> <room id>".
	set(L"SF4E_PUBLIC_ROOM_LINK", link.publicRoom.Valid() ? link.publicRoom.bridgeId + " " + link.publicRoom.roomId : std::string());
	// A connect link as the service's ID.
	set(L"SF4E_CONNECT_LINK", link.connectBridge);
	// A replay link as the file's path (wide text: a path need not be ASCII).
	set(L"SF4E_REPLAY_LINK", link.replayFile);
}

} // namespace platform
} // namespace sf4e
