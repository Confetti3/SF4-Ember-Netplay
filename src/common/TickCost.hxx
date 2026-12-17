#pragma once
#include <cstdint>

namespace sf4e {
// What one kind of per-frame work cost over a log window: its longest run and
// how many runs took more than SlowMs, a quarter of a frame at 60 fps. Work
// that long is felt once the game's own frame is added to it.
struct TickCost {
    static constexpr double SlowMs = 4.0;
    double longestMs = 0.0;
    std::uint32_t slow = 0;

    void Add(double ms) {
        if (ms > longestMs) longestMs = ms;
        if (ms > SlowMs) ++slow;
    }
};
}
