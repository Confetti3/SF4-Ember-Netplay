// The pad's chord, Back then Start, by the dummy's mode: on standby it is Record
// and opens nothing, so a pad alone can record; at rest, while
// recording and while playing it opens the controls, which interrupts a
// recording and keeps it (TrainingSession.hxx: ChordStartsRecording,
// TrainingPad.hxx: TrainingPadInput).
#include "../common/TrainingPad.hxx"
#include "../training/TrainingSession.hxx"
#include "test_support.hxx"
#include <algorithm>
#include <cstdint>
#include <cstdio>

using namespace sf4e;
// One chord and its release, as the pad poll sees it, for a mode; what it
// asked for over the three samples.
struct Chord {
    input::TrainingPadInput pad;
    input::TrainingControls controls;
    double now = 0;
    input::TrainingPadEvents Press(training::Mode mode) {
        const float place[2] = {0, 0};
        input::PadOwner owner; owner.generation = 1; owner.epoch = controls.Epoch();
        input::TrainingPadEvents seen;
        for (const std::uint32_t physical : {input::PhysicalBack, input::PhysicalBack | input::PhysicalStart, 0u}) {
            now += .05;
            const auto events = pad.Update(physical, controls, now, input::TrainingCall::None, owner, place,
                training::ChordStartsRecording(mode)).events;
            seen.open = seen.open || events.open; seen.close = seen.close || events.close;
            seen.record = seen.record || events.record;
            seen.reset = seen.reset || events.reset; seen.save = seen.save || events.save;
            seen.owned |= events.owned;
        }
        return seen;
    }
};

int main() {
    using training::Mode;
    // Back that is the fight's (View off in Training, or an attack on it in
    // the layout): its tap and hold neither reset nor save, and holding it
    // then pressing Start is still the chord, whose Start the game never takes.
    {
        input::TrainingPadGesture pad; double now = 0;
        const auto step = [&](std::uint32_t physical, bool open = false, double seconds = 1.0 / 60) {
            now += seconds; return pad.Update(physical, open, now, input::TrainingCall::None, false, 0, true);
        };
        const auto back = input::PhysicalBack, both = input::PhysicalBack | input::PhysicalStart;
        CHECK(!step(back).Any() && !step(0).Any());
        step(back); CHECK(!step(back, false, .6).Any() && !step(0).Any());
        step(back); auto e = step(both);
        CHECK(e.open && !e.reset && !e.save && (e.owned & input::PhysicalStart));
        step(0); step(back, true); e = step(both, true); CHECK(e.close);
        // Nor is it go now when a room's banner offers it: the press is the fight's.
        step(0);
        e = pad.Update(back, false, now += .05, input::TrainingCall::GoNow, false, 0, true);
        CHECK(!e.goNow && !e.down);
        CHECK(!pad.Update(0, false, now += .05, input::TrainingCall::GoNow, false, 0, true).Any());
        CHECK(pad.Update(back, false, now += .05, input::TrainingCall::GoNow).goNow);
    }
    // Standby: the recording starts; the controls stay shut, the Start is
    // still the chord's so the game never pauses on it, and Back neither
    // resets nor saves.
    {
        Chord chord;
        const auto seen = chord.Press(Mode::Standby);
        CHECK(seen.record && !seen.open && !chord.controls.Open());
        CHECK((seen.owned & input::PhysicalStart) != 0 && !seen.reset && !seen.save);
    }
    // At rest, recording and playing: the chord opens the controls, as ever.
    for (const Mode mode : {Mode::Idle, Mode::Recording, Mode::Playback}) {
        Chord chord;
        const auto seen = chord.Press(mode);
        CHECK(seen.open && !seen.record && chord.controls.Open() && !seen.reset && !seen.save);
    }
    using Kind = input::TrainingPadEvent::Kind;
    const auto Fired = [](const std::vector<Kind>& pressed, Kind kind) { return std::find(pressed.begin(), pressed.end(), kind) != pressed.end(); };
    // The player's own Record and Play buttons (the stick clicks): a fresh
    // press, alone, with the controls shut and the fight holding the pad.
    {
        input::TrainingButtons buttons;
        buttons[gamepads::TrainingRecordButton].mask = input::xinput::LS; buttons[gamepads::TrainingPlayButton].mask = input::xinput::RS;
        input::TrainingButtonPresses presses;
        const auto press = [&](std::uint32_t physical, bool open = false, input::TrainingCall call = input::TrainingCall::None, bool live = true) {
            return presses.Update(physical, buttons, open, call, live);
        };
        CHECK(Fired(press(input::xinput::LS), Kind::Record) && !Fired(press(0), Kind::Record));
        // Held, it does not repeat; let go and pressed again, it does.
        CHECK(Fired(press(input::xinput::RS), Kind::Play) && !Fired(press(input::xinput::RS), Kind::Play) && !Fired(press(0), Kind::Play));
        CHECK(Fired(press(input::xinput::LS | input::xinput::RS), Kind::Record) && !Fired(press(0), Kind::Play));
        // Neither with Back held, nor while the controls are open, a room calls, or the pad is not the fight's.
        CHECK(!Fired(press(input::PhysicalBack | input::xinput::LS), Kind::Record) && !Fired(press(0), Kind::Record));
        CHECK(!Fired(press(input::xinput::LS, true), Kind::Record) && !Fired(press(0), Kind::Record));
        CHECK(!Fired(press(input::xinput::LS, false, input::TrainingCall::Called), Kind::Record) && !Fired(press(0), Kind::Record));
        CHECK(!Fired(press(input::xinput::LS, false, input::TrainingCall::None, false), Kind::Record) && !Fired(press(0), Kind::Record));
        // A button held through any of that fires on its next press, not when it ends.
        CHECK(!Fired(press(input::xinput::LS, true), Kind::Record) && !Fired(press(input::xinput::LS), Kind::Record) && !Fired(press(0), Kind::Record) && Fired(press(input::xinput::LS), Kind::Record));
        // Reset drops a press under way: held across it, nothing fires until it is pressed again.
        presses.Reset();
        CHECK(!Fired(press(input::xinput::LS), Kind::Record) && !Fired(press(0), Kind::Record) && Fired(press(input::xinput::LS), Kind::Record) && !Fired(press(0), Kind::Record));
        // No binding, no presses: the stick click does nothing in Training.
        input::TrainingButtonPresses bare;
        CHECK(bare.Update(input::xinput::LS, {}, false, input::TrainingCall::None, true).empty());
    }
    // The player's own Reset and Save buttons act as Record and Play do: a
    // fresh press, alone, with the controls shut and the fight holding the pad.
    {
        input::TrainingButtons buttons;
        buttons[gamepads::TrainingResetButton].mask = input::xinput::LS; buttons[gamepads::TrainingSaveButton].mask = input::xinput::RS;
        input::TrainingButtonPresses presses;
        const auto press = [&](std::uint32_t physical, bool open = false, bool backFights = false) { return presses.Update(physical, buttons, open, input::TrainingCall::None, true, backFights); };
        CHECK(press(input::xinput::LS) == std::vector<Kind>{Kind::Reset} && !Fired(press(input::xinput::LS), Kind::Reset) && !Fired(press(0), Kind::Reset));
        CHECK(Fired(press(input::xinput::RS), Kind::Save) && !Fired(press(input::xinput::RS), Kind::Save) && !Fired(press(0), Kind::Save));
        CHECK(!Fired(press(input::PhysicalBack | input::xinput::RS), Kind::Save) && !Fired(press(0), Kind::Save));
        // Back held blocks them only while it is the gesture's: one that is the
        // fight's is held with the attack on it, and a press under it counts.
        CHECK(Fired(press(input::PhysicalBack | input::xinput::LS, false, true), Kind::Reset) && Fired(press(input::PhysicalBack | input::xinput::RS, false, true), Kind::Save) &&
            !Fired(press(0, false, true), Kind::Save));
        CHECK(!Fired(press(input::xinput::LS, true), Kind::Reset) && !Fired(press(input::xinput::LS), Kind::Reset) && !Fired(press(0), Kind::Reset) && Fired(press(input::xinput::LS), Kind::Reset));
    }
    // Record and Play are posted as the position events are, under the owner
    // the press went down with, so they reach the controls' queue in order.
    {
        input::TrainingControls queue;
        for (const auto kind : {input::TrainingPadEvent::Kind::Record, input::TrainingPadEvent::Kind::Play}) {
            input::TrainingPadEvent event; event.kind = kind; event.generation = 1; event.epoch = queue.Epoch();
            CHECK(queue.Post(event));
        }
        const auto taken = queue.Take();
        CHECK(taken.size() == 2 && taken[0].kind == input::TrainingPadEvent::Kind::Record && taken[1].kind == input::TrainingPadEvent::Kind::Play);
    }
    std::puts("Training pad standby checks passed.");
    return 0;
}
