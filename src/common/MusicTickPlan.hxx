#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "LiveTrack.hxx"
#include "MoveTheme.hxx"
#include "OwnPlay.hxx"
#include "PauseTell.hxx"

// One tick of what Ember plays in place of the game's music, decided under
// the game side's lock from its models, then carried out after the lock by
// one executor (sf4e__Music.cxx) in this order: the stops, the game's players
// resumed, the start on its output, the game's players held, the live sheet
// polled and the next one made, the given-up sheets released, the pause told.
// A sheet given up is released no sooner than the tick after its player was
// stopped (Retired). Plain code, on the game thread.
namespace sf4e { namespace music {
template <class Sheet>
struct TickPlan {
    static const std::uint32_t NoHandle = 0xffffffffu;
    // Each output that stops, apart: the theme's player, the live player, the voice.
    std::uint32_t themeStop = NoHandle, liveStop = NoHandle;
    bool voiceStop = false;
    std::vector<std::uint32_t> resume, hold;
    // The start: `track` on `output`. The theme plays its sheet (`borrowed`:
    // the battle bank's) on the player taken for it; a live track its sheet
    // on Ember's player.
    bool start = false;
    Output output = Output::Voice;
    TrackId track;
    std::uint32_t sheet = NoHandle, player = NoHandle;
    bool borrowed = false;
    // The live track's sheet that loads, to poll, and a track whose sheet to make.
    Sheet* livePolled = nullptr;
    TrackId liveLoad;
    std::vector<Sheet*> release;
    // The player's own Pause, told to the game's players, the theme's and the live one.
    PauseTell::Calls told, themeTold, liveTold;
};

// `menuLoading`: the menus load their music again, which holds the game's players too.
template <class Sheet>
TickPlan<Sheet> PlanTick(OwnPlay& own, const std::optional<Players>& players, bool menuLoading, MoveTheme& move,
                         LiveTrack<Sheet>& live, Retired<Sheet>& retired, PauseTell& pauses) {
    TickPlan<Sheet> plan;
    const OwnPlay::Calls calls = own.Tick(players);
    if (calls.stop && move.HasPlayer()) { plan.themeStop = move.StopPlayer(); pauses.Forget(Where::Theme); }
    if (calls.stop && calls.stopped == Output::Live) { plan.liveStop = live.Player(); pauses.Forget(Where::Live); }
    plan.voiceStop = calls.stop && calls.stopped == Output::Voice;
    plan.resume = calls.resume;
    plan.hold = calls.pause;
    plan.start = calls.start;
    plan.output = calls.started;
    plan.track = calls.track;
    if (plan.start && plan.output == Output::Theme) { plan.sheet = move.Sheet(); plan.borrowed = move.Borrowed(); plan.player = move.Reserve(); }
    if (plan.start && plan.output == Output::Live) { plan.sheet = live.Handle(); plan.player = live.Player(); }
    plan.liveLoad = live.TakeAsk();
    plan.livePolled = live.Loading();
    plan.release = retired.Take();
    plan.told = pauses.Tick(players, menuLoading || own.Playing());
    std::optional<Players> theme, mine;
    if (move.HasPlayer()) theme = Players{Where::Theme, {move.Player()}};
    plan.themeTold = pauses.Tick(theme, false);
    if (own.Playing() && OutputOf(own.Now()) == Output::Live && live.Works()) mine = Players{Where::Live, {live.Player()}};
    plan.liveTold = pauses.Tick(mine, false);
    return plan;
}
} }
