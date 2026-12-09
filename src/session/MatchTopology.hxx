#pragma once
// The links of one match's native session (docs/design/PAIR_TABLES.md): who is linked to whom, who dials, and the
// fighter count's wire form. The match authority grants these links and each participant's match session checks its
// grant against them, so both read the one rule here. Header only.
//
// The fighters are the roster's first slots: two (every 1v1), or up to room::MaxFighterSeats at a table of pairs. They
// are linked each to each, the lower slot waiting for the higher slot's dial; each spectator is linked to P1, which owns
// the spectator stream, and dials it.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "../common/RoomLimits.hxx"

namespace sf4e { namespace session { namespace match_topology {

// One link: the slot that waits and the slot that dials.
using Edge = std::pair<std::size_t, std::size_t>;

inline bool SpectatorSlot(std::size_t slot, std::size_t fighters) { return slot >= fighters; }

// Every link of a roster of `participants` with `fighters` fighters, in grant order: the fighters' pairs, then P1 to
// each spectator. With two fighters: P1 to every other slot in slot order, as every grant before tables of pairs.
inline std::vector<Edge> Edges(std::size_t fighters, std::size_t participants) {
	std::vector<Edge> edges;
	for (std::size_t low = 0; low < fighters; ++low)
		for (std::size_t high = low + 1; high < fighters; ++high) edges.emplace_back(low, high);
	for (std::size_t spectator = fighters; spectator < participants; ++spectator) edges.emplace_back(0, spectator);
	return edges;
}

// A link as one end sees it: the slot at the other end, and whether this end dials.
struct End {
	std::size_t peer;
	bool dial;
	bool operator<(const End& other) const { return peer != other.peer ? peer < other.peer : dial < other.dial; }
	bool operator==(const End& other) const { return peer == other.peer && dial == other.dial; }
};
// Slot `slot`'s ends of the roster's links, ordered by peer.
inline std::vector<End> EndsOf(std::size_t slot, std::size_t fighters, std::size_t participants) {
	std::vector<End> ends;
	for (const auto& edge : Edges(fighters, participants)) {
		if (edge.first == slot) ends.push_back({edge.second, false});
		else if (edge.second == slot) ends.push_back({edge.first, true});
	}
	std::sort(ends.begin(), ends.end());
	return ends;
}

// The fighter count as a grant or checkpoint carries it: absent is two; otherwise 2 to room::MaxFighterSeats and at most
// `participants` (a roster of that many). Nothing when it is none of those.
inline std::optional<std::size_t> ReadFighters(const nlohmann::json& value, std::size_t participants) {
	const nlohmann::json count = value.value("fighters", nlohmann::json(room::FighterCount));
	if (!count.is_number_unsigned()) return std::nullopt;
	const auto fighters = count.get<std::uint64_t>();
	if (fighters < room::FighterCount || fighters > room::MaxFighterSeats || fighters > participants) return std::nullopt;
	return static_cast<std::size_t>(fighters);
}
// Writes the count only when it is not two, so a 1v1's grant and checkpoints keep every byte they had.
inline void WriteFighters(nlohmann::json& value, std::size_t fighters) {
	if (fighters != room::FighterCount) value["fighters"] = fighters;
}

} } } // namespace sf4e::session::match_topology
