#pragma once
#include <optional>

#include "PauseTell.hxx"

// One tick of the music player, decided under the game side's lock from its
// models, then carried out after the lock by one executor (sf4e__Music.cxx):
// the pause told. Plain code, on the game thread.
namespace sf4e { namespace music {
struct TickPlan {
    // The player's own Pause, told to the game's players.
    PauseTell::Calls told;
};

// `menuLoading`: the menus load their music again, which holds the game's players.
inline TickPlan PlanTick(const std::optional<Players>& players, bool menuLoading, PauseTell& pauses) {
    TickPlan plan;
    plan.told = pauses.Tick(players, menuLoading);
    return plan;
}
} }
