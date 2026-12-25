// Start alone in a Training fight (TrainingPad.hxx): a tap opens the Training
// menu and a tap closes it; held half a second it is the game's, which then
// sees it go down and opens its own pause menu. The HUD's bar fills between.
#include "../common/TrainingPad.hxx"
#include "test_support.hxx"
#include <cmath>
#include <cstdint>

using namespace sf4e;
using input::PhysicalBack;
using input::PhysicalStart;
using input::TrainingCall;

namespace {
bool Owned(const input::TrainingPadEvents& events) { return (events.owned & PhysicalStart) != 0; }
// One gesture and its clock: each step is a poll `seconds` after the last.
struct Pad {
    input::TrainingPadGesture gesture;
    double now = 0;
    input::TrainingPadEvents Step(std::uint32_t physical, double seconds, bool open = false, TrainingCall call = TrainingCall::None, bool paused = false) {
        now += seconds;
        return gesture.Update(physical, open, now, call, paused);
    }
};
}

int main() {
    // FUNC (Back) held past half a second saves only as it is let go; a tap
    // under half a second resets as it is let go.
    {
        Pad pad;
        CHECK(pad.Step(PhysicalBack, .01).down);
        bool early = false;
        for (int i = 0; i < 20; ++i) { const auto e = pad.Step(PhysicalBack, .05); early = early || e.save || e.reset; }
        const auto let = pad.Step(0, .01);
        CHECK(!early && let.save && !let.reset);
        pad.Step(PhysicalBack, .01);
        const auto tap = pad.Step(0, .3);
        CHECK(tap.reset && !tap.save);
    }
    // A quick tap opens the menu once, as it is let go. The game never sees the
    // Start: it is the gesture's down, held and let go, and no hold comes of it.
    {
        Pad pad;
        auto e = pad.Step(PhysicalStart, .02);
        CHECK(Owned(e) && !e.open && !e.startTap && !e.startHold);
        e = pad.Step(PhysicalStart, .25);
        CHECK(Owned(e) && !e.open && !e.startHold);
        e = pad.Step(0, .02);
        CHECK(e.startTap && e.open && !e.close && !e.startHold && Owned(e));
        CHECK(!pad.Step(0, .02).Any() && !Owned(pad.Step(0, .02)));
    }
    // A tap just under half a second is still a tap; the hold never fires for it.
    {
        Pad pad;
        pad.Step(PhysicalStart, .01);
        bool held = false;
        for (int i = 0; i < 9; ++i) held = held || pad.Step(PhysicalStart, .05).startHold;
        const auto e = pad.Step(0, .02);
        CHECK(!held && e.open && e.startTap);
    }
    // Held half a second: the hold fires once and Start stops being the
    // gesture's from that sample, so the game takes it as a fresh press. Its
    // release is the game's and opens nothing.
    {
        Pad pad;
        pad.Step(PhysicalStart, .01);
        auto e = pad.Step(PhysicalStart, .3);
        CHECK(Owned(e) && !e.startHold);
        e = pad.Step(PhysicalStart, .2);
        CHECK(e.startHold && !Owned(e) && !e.open && !e.Any());
        e = pad.Step(PhysicalStart, 1);
        CHECK(!e.startHold && !Owned(e) && !e.Any());
        e = pad.Step(0, .02);
        CHECK(!e.open && !e.startTap && !Owned(e));
    }
    // The HUD's bar: nothing shown at 0.1 s, shown empty at 0.12 s, part full
    // at 0.3 s and full at the hold; startHeld is -1 once nothing is held.
    {
        Pad pad;
        pad.Step(PhysicalStart, 0);
        auto e = pad.Step(PhysicalStart, .1);
        CHECK(std::fabs(e.startHeld - .1) < 1e-9 && !input::StartHoldShown(e.startHeld) && e.startFill == 0);
        e = pad.Step(PhysicalStart, .02);
        CHECK(input::StartHoldShown(e.startHeld) && e.startFill < 1e-6f);
        e = pad.Step(PhysicalStart, .18);
        CHECK(std::fabs(e.startFill - .18f / .38f) < 1e-4f);
        CHECK(input::StartHoldFill(.5) == 1 && input::StartHoldFill(2) == 1 && input::StartHoldFill(.05) == 0);
        e = pad.Step(PhysicalStart, .2);
        CHECK(e.startHold && e.startHeld < 0);
        CHECK(pad.Step(0, .02).startHeld < 0);
    }
    // With the menu open Start is Ember's: a tap closes it, and so does a long
    // press, which never goes to the game and fills no bar.
    {
        Pad pad;
        pad.Step(PhysicalStart, .01, true);
        auto e = pad.Step(0, .1, true);
        CHECK(e.close && !e.open && e.startTap);
        pad.Step(PhysicalStart, .01, true);
        e = pad.Step(PhysicalStart, 1, true);
        CHECK(Owned(e) && !e.startHold && e.startHeld < 0);
        e = pad.Step(0, .01, false);
        CHECK(e.close && !e.open);
    }
    // Under the game's pause and under a room's call Start is the game's.
    {
        Pad pad;
        auto e = pad.Step(PhysicalStart, .01, false, TrainingCall::None, true);
        CHECK(!Owned(e));
        e = pad.Step(0, .1, false, TrainingCall::None, true);
        CHECK(!e.open && !e.startTap);
        // The menu open over the game's pause: a tap still closes it, and the
        // game never gets that Start (Ember holds every button while it is open).
        pad.Step(PhysicalStart, .01, true, TrainingCall::None, true);
        e = pad.Step(0, .1, true, TrainingCall::None, true);
        CHECK(e.close && e.startTap && !e.open && Owned(e));
        for (const TrainingCall call : {TrainingCall::Called, TrainingCall::GoNow}) {
            e = pad.Step(PhysicalStart, .01, false, call);
            CHECK(!Owned(e));
            e = pad.Step(0, .1, false, call);
            CHECK(!e.open && !e.startTap);
        }
    }
    // Back pressed under Start spends it: nothing opens, nothing resets, and
    // the Start stays the gesture's until it is let go.
    {
        Pad pad;
        pad.Step(PhysicalStart, .01);
        auto e = pad.Step(PhysicalStart | PhysicalBack, .05);
        CHECK(!e.Any() && Owned(e));
        e = pad.Step(PhysicalStart | PhysicalBack, 1);
        CHECK(!e.Any() && !e.startHold && Owned(e));
        e = pad.Step(PhysicalStart, .02);
        CHECK(!e.Any());
        e = pad.Step(0, .02);
        CHECK(!e.Any() && !e.startTap);
    }
    // Back held, then Start, is still the chord that opens the menu.
    {
        Pad pad;
        pad.Step(PhysicalBack, .01);
        const auto e = pad.Step(PhysicalBack | PhysicalStart, .05);
        CHECK(e.open && !e.startTap && Owned(e));
    }
    // A Start held through a reset (Training began with it down) does nothing
    // until it is pressed again.
    {
        Pad pad;
        pad.gesture.Reset();
        auto e = pad.Step(PhysicalStart, .01);
        CHECK(!Owned(e));
        e = pad.Step(0, .1);
        CHECK(!e.open && !e.startTap);
        pad.Step(PhysicalStart, .01);
        CHECK(pad.Step(0, .1).open);
    }
    // Through the pad's controller: a tap opens the menu and a second closes
    // it; on standby a tap still opens the menu (the chord records there); a
    // tap whose owner went before it was let go opens nothing.
    {
        input::TrainingPadInput pad; input::TrainingControls controls; double now = 0;
        const float place[2] = {0, 0};
        input::PadOwner owner; owner.generation = 1; owner.epoch = controls.Epoch();
        const auto step = [&](std::uint32_t physical, const input::PadOwner& by, bool standby = false) {
            now += .05; return pad.Update(physical, controls, now, TrainingCall::None, by, place, standby).events;
        };
        step(PhysicalStart, owner); step(0, owner);
        CHECK(controls.Open());
        step(PhysicalStart, owner); step(0, owner);
        CHECK(!controls.Open());
        step(PhysicalStart, owner, true);
        const auto e = step(0, owner, true);
        CHECK(e.open && !e.record && controls.Open());
        controls.Close();
        // The focus goes and comes back while Start is down: the poll's owner
        // is the new one, so the press is dropped and its release opens nothing.
        step(PhysicalStart, owner);
        controls.LoseFocus(); controls.GainFocus();
        input::PadOwner fresh = owner; fresh.epoch = controls.Epoch();
        step(0, fresh);
        CHECK(!controls.Open());
        // A release read under the old owner after the focus changed is refused by the controller.
        step(PhysicalStart, fresh);
        controls.LoseFocus(); controls.GainFocus();
        step(0, fresh);
        CHECK(!controls.Open());
    }
    // The controller keeps the held time for the HUD, and forgets it when the
    // owner changes.
    {
        input::TrainingControls controls;
        CHECK(controls.StartHeld() < 0);
        controls.SetStartHeld(.3);
        CHECK(controls.StartHeld() == .3);
        controls.Invalidate();
        CHECK(controls.StartHeld() < 0);
        controls.SetStartHeld(.3); controls.LoseFocus();
        CHECK(controls.StartHeld() < 0);
    }
    // Shortcut Settings: with the hold Off a long Start is still a tap; with the tap Off
    // a Start alone is the game's and not owned, but still closes an open menu.
    {
        Pad pad;
        pad.gesture.SetStartRules(true, false);
        pad.Step(PhysicalStart, .01);
        bool hold = false, filled = false;
        for (int i = 0; i < 20; ++i) { const auto e = pad.Step(PhysicalStart, .05); hold = hold || e.startHold; filled = filled || e.startHeld >= 0; }
        const auto let = pad.Step(0, .01);
        CHECK(!hold && !filled && let.startTap && let.open);
    }
    {
        Pad pad;
        pad.gesture.SetStartRules(false, true);
        const auto down = pad.Step(PhysicalStart, .01);
        CHECK(!Owned(down));
        const auto let = pad.Step(0, .1);
        CHECK(!let.startTap && !let.open && !Owned(let));
        // Open already, a tap still closes it.
        pad.Step(PhysicalStart, .01, true);
        const auto close = pad.Step(0, .1, true);
        CHECK(close.startTap && close.close);
        // The rules survive a Reset.
        pad.gesture.Reset();
        pad.Step(0, .01); pad.Step(PhysicalStart, .01);
        CHECK(!pad.Step(0, .1).open);
    }
    // Every other shortcut Off drops only its own event.
    {
        input::TrainingPadEvents events; events.reset = events.save = events.record = true; events.wall = 1;
        input::ShortcutFlags flags; flags.padBack = false;
        auto e = events; input::ApplyShortcutFlags(e, flags);
        CHECK(!e.reset && !e.save && e.record && e.wall == 1);
        flags = {}; flags.cornerYou = false; e = events; input::ApplyShortcutFlags(e, flags);
        CHECK(e.wall == 1);
        e.backToWall = true; events.backToWall = true; e = events; input::ApplyShortcutFlags(e, flags);
        CHECK(e.wall == 0 && !e.backToWall);
        flags = {}; flags.cornerDummy = false; e = events; input::ApplyShortcutFlags(e, flags);
        CHECK(e.wall == 1 && e.backToWall);
        flags = {}; flags.record = false; e = events; input::ApplyShortcutFlags(e, flags);
        CHECK(!e.record && e.reset);
    }
    std::puts("Training pad gesture: Start tap and hold passed");
    return 0;
}
