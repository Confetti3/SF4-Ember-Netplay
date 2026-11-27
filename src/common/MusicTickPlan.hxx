#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "OwnPlay.hxx"
#include "PauseTell.hxx"

// One tick of what Ember plays in place of the game's music, decided under
// the game side's lock from its models, then carried out after the lock by
// one executor (sf4e__Music.cxx) in this order: the voice stopped, the game's
// players resumed, the voice started, the game's players held, the pause
// told. Plain code, on the game thread.
namespace sf4e { namespace music {
struct TickPlan {
    bool voiceStop = false;
    std::vector<std::uint32_t> resume, hold;
    // The start: `track` on the voice.
    bool start = false;
    TrackId track;
    // The player's own Pause, told to the game's players.
    PauseTell::Calls told;
};

// `menuLoading`: the menus load their music again, which holds the game's players too.
inline TickPlan PlanTick(OwnPlay& own, const std::optional<Players>& players, bool menuLoading, PauseTell& pauses) {
    TickPlan plan;
    const OwnPlay::Calls calls = own.Tick(players);
    plan.voiceStop = calls.stop;
    plan.resume = calls.resume;
    plan.hold = calls.pause;
    plan.start = calls.start;
    plan.track = calls.track;
    plan.told = pauses.Tick(players, menuLoading || own.Playing());
    return plan;
}
} }
