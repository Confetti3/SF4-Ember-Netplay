#pragma once
#include <cstdint>

namespace sf4e { namespace room {
// One game of a room match: the match's generation and the game's place in its
// battle. A rematch in place plays several games, and several sets, on one
// generation, so a set or a game is named by both.
struct GameRef {
	std::uint64_t generation = 0;
	std::uint32_t game = 0;
	bool operator==(const GameRef& o) const { return generation == o.generation && game == o.game; }
	bool operator!=(const GameRef& o) const { return !(*this == o); }
};
} }
