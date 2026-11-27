#include "../common/LiveTrack.hxx"
#include "../common/MoveTheme.hxx"
#include "../common/MusicTickPlan.hxx"
#include "../common/OwnPlay.hxx"
#include "../training/ConfirmedSamples.hxx"
#include <array>
#include <optional>
#include <vector>

#include "test_support.hxx"

using namespace sf4e;
using namespace sf4e::music;
using Handles = std::vector<std::uint32_t>;

namespace {
const int Other = 1;
const MoveCue& Cue() { return ThemeCue; }
// The cue: its fighter only, once per launch, from its action's frame on, and only with a sheet to play.
void Trigger() {
    MoveTheme theme;
    CHECK(theme.Wanted(Cue().fighter, Other) && theme.Wanted(Other, Cue().fighter) && !theme.Wanted(Other, Other));
    // No sheet yet: nothing, and it stays unused.
    CHECK(!theme.Confirmed(Cue().fighter, Cue().action, Cue().frame) && !theme.Used());
    theme.Loading();
    CHECK(theme.IsLoading() && !theme.Confirmed(Cue().fighter, Cue().action, Cue().frame + 5) && !theme.Used());
    theme.Loaded(41);
    CHECK(!theme.IsLoading() && theme.Sheet() == 41);
    // Another fighter, another action, a frame before.
    CHECK(!theme.Confirmed(Other, Cue().action, Cue().frame) && !theme.Confirmed(Cue().fighter, Cue().action + 1, Cue().frame));
    CHECK(!theme.Confirmed(Cue().fighter, Cue().action, Cue().frame - 1) && !theme.Used());
    CHECK(theme.Confirmed(Cue().fighter, Cue().action, Cue().frame) && theme.Used());
    // Once a launch: not again, and no sheet is wanted for a later battle.
    CHECK(!theme.Confirmed(Cue().fighter, Cue().action, Cue().frame + 3) && !theme.Wanted(Cue().fighter, Cue().fighter));
    // A sheet that failed, or loaded with no handle, never plays.
    MoveTheme failed;
    failed.Loading(); failed.Failed();
    CHECK(!failed.Confirmed(Cue().fighter, Cue().action, Cue().frame) && failed.Sheet() == MoveTheme::NoHandle);
    MoveTheme empty;
    empty.Loading(); empty.Loaded(MoveTheme::NoHandle);
    CHECK(!empty.Confirmed(Cue().fighter, Cue().action, Cue().frame) && !empty.Used());
    // The battle's own music is the theme: its sheet is the game's and plays at once.
    MoveTheme borrowed;
    borrowed.Borrow();
    CHECK(borrowed.Borrowed() && borrowed.Sheet() == MoveTheme::NoHandle && borrowed.Confirmed(Cue().fighter, Cue().action, Cue().frame));
}
// A predicted frame is never read: only a frame whose inputs are all confirmed, as a rollback last left it.
void ConfirmedOnly() {
    MoveTheme theme;
    theme.Loading(); theme.Loaded(41);
    training::ConfirmedSamples samples;
    std::array<training::FighterSample, 2> frame;
    frame[0].action = Cue().action; frame[0].actionFrame = Cue().frame; frame[0].valid = frame[1].valid = true;
    const int fighters[2] = {Cue().fighter, Other};
    const auto met = [&](int lastConfirmed) {
        int at = 0; std::array<training::FighterSample, 2> next;
        bool hit = false;
        while (samples.Next(lastConfirmed, at, next))
            for (int side = 0; side < 2; ++side) hit |= next[side].valid && theme.Confirmed(fighters[side], next[side].action, next[side].actionFrame);
        return hit;
    };
    for (int at = 1; at < 10; ++at) samples.Capture(at, {});
    CHECK(!met(9));
    // Predicted on frame 10: not confirmed yet, nothing.
    samples.Capture(10, frame);
    CHECK(!met(8) && !theme.Used());
    // A rollback plays frame 10 again without the move; confirmed, it is that frame that counts.
    samples.Capture(10, {});
    CHECK(!met(10) && !theme.Used());
    samples.Capture(11, frame);
    CHECK(met(11) && theme.Used());
}
// What goes back on every way out: the player, Ember's sheet, and the game's paused players.
void Release() {
    // Battle end with nothing played: Ember's sheet only.
    MoveTheme loaded;
    loaded.Loading(); loaded.Loaded(41);
    auto release = loaded.End();
    CHECK(release.resource && release.player == MoveTheme::NoHandle && loaded.Sheet() == MoveTheme::NoHandle);
    CHECK(!loaded.End().resource);
    // A player taken at the load but never played on goes at the end too.
    MoveTheme unplayed;
    unplayed.Loading(); unplayed.Reserved(79);
    CHECK(unplayed.End().player == 79 && unplayed.Reserve() == MoveTheme::NoHandle);
    // None was free: it cannot play.
    MoveTheme none;
    none.Borrow(); none.Reserved(MoveTheme::NoHandle); none.Playing();
    CHECK(!none.HasPlayer());
    // Still loading or failed: released too.
    MoveTheme loading;
    loading.Loading();
    CHECK(loading.End().resource);
    // Borrowed: nothing of Ember's to release.
    MoveTheme borrowed;
    borrowed.Borrow();
    CHECK(!borrowed.End().resource);
    // Played: the player and the sheet at the end.
    MoveTheme played;
    played.Loading(); played.Loaded(41);
    played.Confirmed(Cue().fighter, Cue().action, Cue().frame);
    played.Reserved(77);
    CHECK(!played.HasPlayer() && played.Player() == MoveTheme::NoHandle && played.Reserve() == 77);
    played.Playing();
    CHECK(played.HasPlayer() && played.Player() == 77);
    release = played.End();
    CHECK(release.player == 77 && release.resource && !played.HasPlayer());
    // Stopped before the end (another track asked for): the player goes, the sheet stays for the end.
    MoveTheme stopped;
    stopped.Loading(); stopped.Loaded(41);
    stopped.Reserved(78);
    CHECK(stopped.StopPlayer() == MoveTheme::NoHandle);
    stopped.Playing();
    CHECK(stopped.StopPlayer() == 78 && !stopped.HasPlayer() && stopped.StopPlayer() == MoveTheme::NoHandle);
    release = stopped.End();
    CHECK(release.player == MoveTheme::NoHandle && release.resource);

    // The game's music players: paused while the theme plays, and given back when it stops.
    const std::optional<Players> battle = Players{Where::Battle, {21, 22}};
    OwnPlay own;
    own.Start(MoveTrack);
    auto calls = own.Tick(battle);
    CHECK(calls.start && calls.track == MoveTrack && calls.pause == Handles({21, 22}));
    // It plays on from tick to tick.
    calls = own.Tick(battle);
    CHECK(!calls.stop && own.Track() == MoveTrack);
    // The battle ends: it stops; the game's players are gone with it, so none is resumed.
    own.End();
    calls = own.Tick(std::nullopt);
    CHECK(calls.stop && calls.resume.empty() && !own.Playing());
    // It wins over a file on Ember's voice: the voice stops, the theme starts, the players stay paused.
    OwnPlay voice;
    voice.Start(TrackId::Own("a.mp3"));
    voice.Tick(battle);
    voice.Start(MoveTrack);
    calls = voice.Tick(battle);
    CHECK(calls.stop && calls.start && calls.track == MoveTrack && calls.pause == Handles({21, 22}));
    // Another track asked for while it plays: it stops and that one starts.
    voice.Start(TrackId::Own("b.mp3"));
    calls = voice.Tick(battle);
    CHECK(calls.stop && calls.start && calls.track == TrackId::Own("b.mp3"));
    // The game releases its music: the theme stops with nothing left to resume.
    OwnPlay gone;
    gone.Start(MoveTrack);
    gone.Tick(battle);
    calls = gone.Tick(Players{Where::Battle, {}});
    CHECK(calls.stop && calls.resume.empty() && !gone.Asked());
}
// A sheet given up is taken a tick later than it was given up, and destroyed only after a poll
// finds it no longer loading.
void Retire() {
    int one = 0, two = 0;
    Retired<int> retired;
    retired.Add(nullptr);
    CHECK(retired.Empty());
    retired.Add(&one);
    retired.Add(&two);
    CHECK(retired.Take().empty() && !retired.Empty());
    auto taken = retired.Take();
    CHECK(taken == std::vector<int*>({&one, &two}) && retired.Empty());
    // The first still loads: it waits; the second is done and goes.
    retired.StillLoading(&one);
    CHECK(retired.Take() == std::vector<int*>({&one}));
    // Done on the next poll: nothing waits any more.
    CHECK(retired.Empty() && retired.Take().empty());
}
// A battle's track changed while it runs: the newest sheet asked for loads, the
// ready one plays over the battle's paused players, and every sheet given up
// is handed back to retire.
void LiveChange() {
    int a = 0, b = 0, c = 0;
    const TrackId one = StageTrack(9), two = FighterTrack(1), three = StageTrack(3);
    LiveTrack<int> live;
    CHECK(!live.Works());
    live.Reserved(40);
    CHECK(live.Works() && live.Player() == 40);
    live.Ask(one);
    CHECK(live.TakeAsk() == one && live.TakeAsk() == TrackId());
    CHECK(live.Load(one, &a) == nullptr && live.Loading() == &a);
    // Asked again before it is ready: the first load is given up.
    CHECK(live.Load(two, &b) == &a && live.Loading() == &b);
    CHECK(live.Loaded(&a, 7) == nullptr && live.Track() == TrackId());
    CHECK(live.Loaded(&b, 7) == nullptr && live.Track() == two && live.Handle() == 7 && live.Loading() == nullptr);
    // It plays through OwnPlay, which holds the battle's players.
    OwnPlay own;
    const std::optional<Players> battle = Players{Where::Battle, {21, 22}};
    own.Start(live.Track());
    auto calls = own.Tick(battle);
    CHECK(calls.start && calls.track == two && calls.pause == Handles({21, 22}) && own.Now() == two);
    // The next ready sheet takes over; the one before is handed back once the track changes.
    live.Load(three, &c);
    CHECK(live.Loaded(&c, 8) == &b && live.Track() == three);
    own.Start(live.Track());
    calls = own.Tick(battle);
    CHECK(calls.stop && calls.start && calls.track == three && calls.pause == Handles({21, 22}) && own.Now() == three);
    // A load that fails, or is ready without a handle, is handed back; what plays stays.
    live.Load(one, &a);
    CHECK(live.Failed(&b) == nullptr && live.Failed(&a) == &a && live.Loading() == nullptr && live.Track() == three);
    live.Load(one, &a);
    CHECK(live.Loaded(&a, LiveTrack<int>::NoHandle) == &a && live.Track() == three && live.Handle() == 8);
    // Another choice: nothing asked or loading is wanted.
    live.Ask(two);
    live.Load(one, &a);
    CHECK(live.Cancel() == &a && live.TakeAsk() == TrackId() && live.Loading() == nullptr);
    // The battle ends: its player and every sheet go.
    live.Load(one, &a);
    const auto release = live.End();
    CHECK(release.player == 40 && release.loading == &a && release.current == &c);
    CHECK(!live.Works() && live.Track() == TrackId() && live.Loading() == nullptr);
}
// The plan of a tick: a sheet given up as a changed track's next one is ready is released only on a
// tick after the one that stops its player, and every output that stops is stopped.
void Plan() {
    int b = 0, c = 0;
    const TrackId two = FighterTrack(1), three = StageTrack(3);
    const std::optional<Players> battle = Players{Where::Battle, {21}};
    OwnPlay own;
    MoveTheme move;
    LiveTrack<int> live;
    Retired<int> retired;
    PauseTell pauses;
    live.Reserved(40);
    live.Load(two, &b);
    CHECK(live.Loaded(&b, 7) == nullptr);
    own.Start(live.Track());
    auto plan = PlanTick(own, battle, false, move, live, retired, pauses);
    CHECK(plan.start && plan.output == Output::Live && plan.sheet == 7 && plan.player == 40 && plan.hold == Handles({21}));
    // The next sheet is ready (the executor's poll): the one before is given up, and the track changes.
    live.Load(three, &c);
    retired.Add(live.Loaded(&c, 8));
    own.Start(live.Track());
    plan = PlanTick(own, battle, false, move, live, retired, pauses);
    CHECK(plan.liveStop == 40 && plan.start && plan.sheet == 8 && plan.release.empty());
    plan = PlanTick(own, battle, false, move, live, retired, pauses);
    CHECK(plan.liveStop == TickPlan<int>::NoHandle && !plan.start && plan.release == std::vector<int*>({&b}));
    // The theme's player and the live one both play: a stop stops both, and not the voice.
    move.Reserved(50);
    move.Playing();
    own.End();
    plan = PlanTick(own, battle, false, move, live, retired, pauses);
    CHECK(plan.themeStop == 50 && plan.liveStop == 40 && !plan.voiceStop && plan.resume == Handles({21}));
    CHECK(!move.HasPlayer() && plan.release.empty());
}
}

int main() {
    LiveChange();
    Retire();
    Plan();
    Trigger();
    ConfirmedOnly();
    Release();
    return 0;
}
