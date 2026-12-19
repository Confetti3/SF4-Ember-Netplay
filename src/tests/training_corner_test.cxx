// The pad's corner resets, as SF6's Select with a direction: Back pressed
// with Left or Right held resets to that side's corner, with the dummy's back
// to the wall, or the player's with Down held too (TrainingPad.hxx:
// TrainingPadGesture), and where the runtime then puts the fighters
// (FighterPlacement.hxx: CornerPlace, CornerFor; TrainingSession.hxx:
// Action::Corner).
#include "../common/TrainingPad.hxx"
#include "../training/FighterPlacement.hxx"
#include "../training/TrainingSession.hxx"
#include "test_support.hxx"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

using namespace sf4e;
using input::PhysicalBack;
using input::PhysicalDown;
using input::PhysicalLeft;
using input::PhysicalRight;
using input::PhysicalStart;

namespace {
// What one press asked for over its samples, each .05 s after the last.
struct Press {
    input::TrainingPadEvents seen;
    int corners = 0;
};
Press Run(std::initializer_list<std::uint32_t> samples, bool open = false, input::TrainingCall call = input::TrainingCall::None, bool paused = false) {
    input::TrainingPadGesture gesture;
    double now = 0;
    Press press;
    for (const auto physical : samples) {
        now += .05;
        const auto events = gesture.Update(physical, open, now, call, paused);
        if (events.wall) { press.seen.wall = events.wall; press.seen.backToWall = events.backToWall; ++press.corners; }
        press.seen.reset = press.seen.reset || events.reset; press.seen.save = press.seen.save || events.save;
        press.seen.goNow = press.seen.goNow || events.goNow; press.seen.open = press.seen.open || events.open;
    }
    return press;
}
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
}

int main() {
    // Back with Right: the right corner, the dummy against the wall; it fires
    // as Back goes down, once, and the release neither resets nor saves.
    {
        const auto press = Run({PhysicalBack | PhysicalRight, PhysicalBack | PhysicalRight, PhysicalBack, 0});
        CHECK(press.corners == 1 && press.seen.wall == 1 && !press.seen.backToWall && !press.seen.reset && !press.seen.save);
    }
    // Back with Left, and with Left and Down: the left corner, the dummy and
    // then the player against the wall.
    {
        const auto left = Run({PhysicalBack | PhysicalLeft, 0});
        CHECK(left.corners == 1 && left.seen.wall == -1 && !left.seen.backToWall && !left.seen.reset);
        const auto swapped = Run({PhysicalBack | PhysicalLeft | PhysicalDown, 0});
        CHECK(swapped.corners == 1 && swapped.seen.wall == -1 && swapped.seen.backToWall && !swapped.seen.reset);
        const auto rightSwapped = Run({PhysicalBack | PhysicalRight | PhysicalDown, 0});
        CHECK(rightSwapped.seen.wall == 1 && rightSwapped.seen.backToWall);
    }
    // Held past half a second with the direction, it is still the corner and no save.
    {
        input::TrainingPadGesture gesture;
        CHECK(gesture.Update(PhysicalBack | PhysicalRight, false, 0).wall == 1);
        const auto held = gesture.Update(PhysicalBack | PhysicalRight, false, 1);
        const auto let = gesture.Update(0, false, 1.1);
        CHECK(!held.save && !held.wall && !let.save && !let.reset);
    }
    // Back alone keeps its tap and hold: reset and save, no corner.
    {
        const auto tap = Run({PhysicalBack, 0});
        CHECK(tap.corners == 0 && tap.seen.reset && !tap.seen.save);
        const auto hold = Run({PhysicalBack, PhysicalBack, PhysicalBack, PhysicalBack, PhysicalBack, PhysicalBack, PhysicalBack, PhysicalBack, PhysicalBack, PhysicalBack, PhysicalBack, 0});
        CHECK(hold.corners == 0 && hold.seen.save && !hold.seen.reset);
    }
    // The direction counts only as Back goes down: one pressed after is the
    // fight's, and Back is still a tap.
    {
        const auto late = Run({PhysicalBack, PhysicalBack | PhysicalRight, 0});
        CHECK(late.corners == 0 && late.seen.reset);
    }
    // Left and Right together, and Down alone, are no corner.
    {
        const auto both = Run({PhysicalBack | PhysicalLeft | PhysicalRight, 0});
        CHECK(both.corners == 0 && both.seen.reset);
        const auto down = Run({PhysicalBack | PhysicalDown, 0});
        CHECK(down.corners == 0 && down.seen.reset);
    }
    // Never with the controls open, the game's pause up, Start held first (the
    // pause's), or while the call offers go now, which takes the press whole.
    {
        CHECK(Run({PhysicalBack | PhysicalRight, 0}, true).corners == 0);
        CHECK(Run({PhysicalBack | PhysicalRight, 0}, false, input::TrainingCall::None, true).corners == 0);
        CHECK(Run({PhysicalStart | PhysicalBack | PhysicalRight, 0}).corners == 0);
        const auto goNow = Run({PhysicalBack | PhysicalRight, 0}, false, input::TrainingCall::GoNow);
        CHECK(goNow.corners == 0 && goNow.seen.goNow);
    }
    // Back left to the fight (View on the pad off, or an attack on View) is no corner either.
    {
        input::TrainingPadGesture gesture;
        CHECK(gesture.Update(PhysicalBack | PhysicalRight, false, .05, input::TrainingCall::None, false, 0, true).wall == 0);
    }
    // The chord still opens the controls after a corner, as it does after a save.
    {
        const auto chord = Run({PhysicalBack | PhysicalRight, PhysicalBack | PhysicalStart, 0});
        CHECK(chord.corners == 1 && chord.seen.open);
    }
    // TrainingPadInput carries the corner with the press's owner and place.
    {
        input::TrainingPadInput pad;
        input::TrainingControls controls;
        input::PadOwner owner; owner.generation = 3; owner.epoch = controls.Epoch();
        const float place[2] = {-1, 2};
        const auto result = pad.Update(PhysicalBack | PhysicalLeft | PhysicalDown, controls, .1, input::TrainingCall::None, owner, place);
        CHECK(result.events.wall == -1 && result.events.backToWall && result.owner == owner && result.place[0] == -1 && result.place[1] == 2);
    }
    // Where the fighters go: the cornered side at the wall, the other in
    // front at the gap, whichever order they stood in; at most the stage wide.
    {
        using training::CornerPlace;
        const float wall = training::combo_check::StageWall;
        float x[2];
        CornerPlace(1, 1, 2, x); CHECK(Near(x[1], wall) && Near(x[0], wall - 2));
        CornerPlace(1, 0, -2, x); CHECK(Near(x[0], wall) && Near(x[1], wall - 2));
        CornerPlace(-1, 1, -3, x); CHECK(Near(x[1], -wall) && Near(x[0], -wall + 3));
        CornerPlace(-1, 0, 3, x); CHECK(Near(x[0], -wall) && Near(x[1], -wall + 3));
        CornerPlace(1, 1, 40, x); CHECK(Near(x[1], wall) && Near(x[0], -wall));
    }
    // The runtime's move: both to the wall at the gap they stand apart, or
    // neither when a fighter is not there.
    {
        float p1[3] = {1, 0, 0}, p2[3] = {3.5f, 0, 0}, x[2] = {9, 9};
        CHECK(training::CornerFor({p1, p2}, -1, 1, x));
        CHECK(Near(x[1], -training::combo_check::StageWall) && Near(x[0], x[1] + 2.5f));
        float none[2] = {9, 9};
        CHECK(!training::CornerFor({p1, nullptr}, 1, 1, none) && none[0] == 9 && none[1] == 9);
    }
    // The session takes a corner whether or not a position is saved, for the
    // battle it is in, with a wall and a side that exist; not before the fight runs.
    {
        training::Session session; session.Enter(); session.SetReady(true);
        const auto generation = session.GetView().generation;
        const auto corner = [&](int wall, int cornered, std::uint64_t battle) {
            training::Command command; command.action = training::Action::Corner; command.generation = battle; command.wall = wall; command.cornered = cornered;
            return session.Apply(command);
        };
        CHECK(!session.GetView().checkpoint && corner(1, 1, generation) && corner(-1, 0, generation));
        CHECK(!corner(0, 1, generation) && !corner(2, 1, generation) && !corner(1, 2, generation) && !corner(1, 1, generation + 1));
        session.SetReady(false);
        CHECK(!corner(1, 1, generation));
    }
    std::puts("Training corner checks passed.");
    return 0;
}
