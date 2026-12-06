// A browser link's way from a launcher to the game (LaunchLink.hxx).
#include "LaunchLink.hxx"

#include <windows.h>

#include <iterator>

#include "JoinLinkMailbox.hxx"
#include "Utf8.hxx"

namespace sf4e {
namespace platform {
namespace {

constexpr const wchar_t* RoomVariable = L"SF4E_JOIN_LINK";
constexpr const wchar_t* MatchVariable = L"SF4E_MATCH_LINK";
constexpr const wchar_t* PublicRoomVariable = L"SF4E_PUBLIC_ROOM_LINK";
constexpr const wchar_t* ConnectVariable = L"SF4E_CONNECT_LINK";
constexpr const wchar_t* ReplayVariable = L"SF4E_REPLAY_LINK";

// The variable's text, at most `most` - 1 characters (more reads as none), and the variable cleared.
template <std::size_t most>
std::string Take(const wchar_t* name) {
	wchar_t text[most] = {};
	const DWORD length = GetEnvironmentVariableW(name, text, static_cast<DWORD>(most));
	SetEnvironmentVariableW(name, nullptr);
	return length && length < most ? WideToUtf8(std::wstring(text, length)) : std::string();
}

// "<bridge id> <second id>" split at its space; both empty without one.
std::pair<std::string, std::string> Pair(const std::string& value) {
	const auto split = value.find(' ');
	if (split == std::string::npos) return {};
	return {value.substr(0, split), value.substr(split + 1)};
}

} // namespace

const char* DeliverLaunchLink(const launch_link::Link& link) {
	struct Deliver {
		bool operator()(std::monostate) const { return false; }
		bool operator()(const launch_link::Room& room) const { return DeliverJoinLink(room.code); }
		bool operator()(const tournament_link::MatchLink& match) const { return DeliverMatchLink(match); }
		bool operator()(const tournament_link::RoomLink& room) const { return DeliverPublicRoomLink(room); }
		bool operator()(const launch_link::Connect& connect) const { return DeliverConnectLink(connect.bridge); }
		bool operator()(const launch_link::Replay& replay) const { return DeliverReplayLink(replay.file); }
	};
	return std::visit(Deliver{}, link) ? launch_link::Describe(link) : nullptr;
}

void PassLaunchLink(const launch_link::Link& link) {
	for (const wchar_t* name : {RoomVariable, MatchVariable, PublicRoomVariable, ConnectVariable, ReplayVariable})
		SetEnvironmentVariableW(name, nullptr);
	struct Name {
		std::pair<const wchar_t*, std::string> operator()(std::monostate) const { return {nullptr, {}}; }
		std::pair<const wchar_t*, std::string> operator()(const launch_link::Room& room) const { return {RoomVariable, room.code}; }
		std::pair<const wchar_t*, std::string> operator()(const tournament_link::MatchLink& match) const {
			return {MatchVariable, match.bridgeId + " " + match.matchId};
		}
		std::pair<const wchar_t*, std::string> operator()(const tournament_link::RoomLink& room) const {
			return {PublicRoomVariable, room.bridgeId + " " + room.roomId};
		}
		std::pair<const wchar_t*, std::string> operator()(const launch_link::Connect& connect) const { return {ConnectVariable, connect.bridge}; }
		std::pair<const wchar_t*, std::string> operator()(const launch_link::Replay& replay) const { return {ReplayVariable, replay.file}; }
	};
	const auto [name, value] = std::visit(Name{}, link);
	if (name) SetEnvironmentVariableW(name, Utf8ToWide(value.c_str()).c_str());
}

launch_link::Link TakeLaunchLink() {
	// Each is read and cleared, whichever holds a link; the sizes are the longest each kind can be.
	const std::string room = join_link::ParseCode(Take<64>(RoomVariable));
	const auto match = Pair(Take<128>(MatchVariable));
	const auto publicRoom = Pair(Take<128>(PublicRoomVariable));
	const std::string connect = Take<64>(ConnectVariable);
	const std::string replay = Take<1100>(ReplayVariable);
	if (!room.empty()) return launch_link::Room{room};
	if (auto link = tournament_link::Checked(match.first, match.second); link.Valid()) return link;
	if (auto link = tournament_link::CheckedRoom(publicRoom.first, publicRoom.second); link.Valid()) return link;
	if (tournament_link::IsBridgeId(connect)) return launch_link::Connect{connect};
	if (!replay.empty()) return launch_link::Replay{replay};
	return {};
}

} // namespace platform
} // namespace sf4e
