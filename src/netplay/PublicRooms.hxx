#pragma once

#include "../common/Area.hxx"
#include "../common/RoomRules.hxx"
#include "../session/RoomTypes.hxx"
#include "Moderation.hxx"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// What the interface sees of the bridge's public rooms (docs/design/PUBLIC_ROOMS.md):
// the list from the last refresh, and the answer to the last create or ticket
// request. The helper answers by request id; the runtime decodes each answer
// completely into these types, or reports the answer as invalid.
namespace sf4e { namespace netplay { namespace publicrooms {

// A signed ticket is a few hundred bytes; the bound only keeps a bad answer small.
constexpr std::size_t MaxTicketBytes = 4096;
constexpr std::size_t MaxRooms = 100;

// The most faces a listed room shows, and the longest moderator name.
constexpr std::size_t MaxRoomFighters = 16;
constexpr std::size_t MaxHostNameBytes = 32;

// One row of the bridge's RoomSummary the interface shows. The details after
// `playing` come from a bridge new enough to send them (a list asked for with
// detail=1) and are decoded leniently: a field that is absent or invalid keeps
// its default here, never failing the row.
struct Room {
	std::string id, name;
	// Where the room's creator plays from, when they said: the room's place.
	// None for a creator who hid it, a build before areas, or an area this
	// build does not know. The relay code the bridge also lists is not read.
	Area area = Area::None;
	unsigned members = 0, capacity = 0, playing = 0;
	// When the room opened, in the bridge's seconds; Status::listedAt is the
	// bridge's clock for the same list, so the difference is the room's age.
	std::uint64_t createdAt = 0;
	// The moderator's name, one line of at most MaxHostNameBytes; empty when the
	// room has none or the bridge sent none.
	std::string hostName;
	// Main fighter ids, moderator first and then in join order, -1 for a member
	// with none (the bridge's 255). At most MaxRoomFighters.
	std::vector<int> fighters;
	bool locked = false;
	// The room takes wired players only (an opt-in room rule). The bridge sends it
	// only for such a room, so an absent key is a room open to every connection.
	bool wiredOnly = false;
	// Who plays its games (room::Snapshot::teams). The bridge sends it only for a room of
	// pairs, so an absent key is a room of singles. Its host can switch it while it is open.
	room::Teams teams = room::Teams::Singles;
	// Each fighter plays at their own input delay (room::DelayPolicy::Own). The
	// bridge sends it only for such a room, so an absent key is the shared delay.
	// Part of the room itself, not a detail: it comes without detail=1.
	bool ownDelay = false;
	// True when the bridge sent any of the details above or below.
	bool hasDetails = false;
	// Table 0's set length (0 unlimited, else first to 1 to 10) and rotation (0 winner
	// stays, 1 loser stays, 2 both rotate); -1 when unknown, and a room of pairs' rotation (which never rotates).
	int setFormat = -1, rotation = -1;
	// The room's type, when known: a room with details but no type is Classic (its
	// room host predates types); none when the bridge sent no details or a type this
	// build does not know.
	std::optional<room::RoomType> type;
	// One class band per member (0 for none), ascending as the service lists them and
	// never in member order; empty when the service lists no classes.
	std::vector<std::uint8_t> classes;
	// The members a newcomer would play at once (room::WaitingAlone); at most room::MaximumWaiting.
	// Their class is 0 for every one while the service hides classes.
	std::vector<room::WaitingPlayer> waiting;
	// No free seat, and whether anyone could still take one.
	bool Full() const { return members >= capacity; }
	bool Joinable() const { return !locked && !Full(); }
};

// The lowest and highest class among a room's members who have one.
struct ClassSpan {
	std::uint8_t low = 0, high = 0;
};
// None when the service lists no classes or no member has one.
inline std::optional<ClassSpan> ClassesOf(const Room& room) {
	std::optional<ClassSpan> span;
	for (const auto band : room.classes) {
		if (!band) continue;
		if (!span) span = ClassSpan{band, band};
		span->low = band < span->low ? band : span->low;
		span->high = band > span->high ? band : span->high;
	}
	return span;
}

// A room_list answer: the rooms in the order received and the bridge's clock
// when it listed them (0 when it sent none).
struct RoomList {
	std::vector<Room> rooms;
	std::uint64_t listedAt = 0;
	bool otherBuilds = false;
};

// What creating or joining a room returns: the room, the room host's
// invitation, and the signed ticket exactly as received (JSON text), which
// join_public hands to the helper unchanged. `reports`: the room's bridge
// takes players' reports, which the helper says only when it does.
struct Admission {
	Room room;
	std::string invitation, ticket;
	bool reports = false;
};

struct Status {
	// The service the list is for, the rooms it listed in the order received,
	// and whether a refresh is in flight.
	std::string bridge;
	std::vector<Room> rooms;
	bool loading = false;
	// The helper's code when the last refresh failed.
	std::string error;
	// Refreshes finished so far, answered or not.
	std::uint64_t listed = 0;
	// The bridge's clock for the last list that carried one, in the same seconds
	// as Room::createdAt; 0 before one arrives or from a bridge that sends none.
	std::uint64_t listedAt = 0;
	// No compatible rooms, but another build of this game has at least one.
	bool otherBuilds = false;
	// The identity (Command::request) of the create or ticket request in flight,
	// 0 when none. Only one is: a newer request supersedes it, and its answer is
	// never published.
	std::uint64_t admitting = 0;
	// The identity of the request the answer below belongs to, 0 before the
	// first. `failure` is the helper's code when it was refused; otherwise
	// `admission` is what to join.
	std::uint64_t answered = 0;
	std::string failure;
	Admission admission;
	// The answer to the moderation request last sent (the conduct, a warning,
	// the standing behind a refusal), which the panel asks for on this door.
	moderation::Answer moderation;
	// The answer to the report of another player last sent, from a room's
	// member page (reports::Reporter).
	moderation::ReportAnswer report;
};

} } }
