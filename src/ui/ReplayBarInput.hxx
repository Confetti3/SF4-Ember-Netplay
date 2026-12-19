#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

#include "../common/PadKind.hxx"

// The video editor's replay bar (CameraTimeline.cxx), laid out as fighting games lay out a replay bar, left to right:
// go to the start (LT), the previous mark (LB), a frame back (D-pad left), play or pause (X), a frame on (D-pad
// right), the next mark (RB), go to the end (RT); RS hides the editor and shows it again. The pad is the replay
// playback's physical XInput word (replaytransport::View::padHeld), which the game thread reads while a replay plays.
// What a press asks for, the marks a jump lands on and what Y does are here, with no ImGui, so ReplayBarInputTest
// covers them.
namespace sf4e { namespace ui { namespace replaybar {
enum class Action { Start, PrevMark, StepBack, PlayPause, StepForward, NextMark, End, ToggleBar, AddKey, DeleteKey, FreeCamera,
    Panel, Timeline, RowUp, RowDown, RowLeft, RowRight, RowPress };
// The pad's buttons, as the physical word holds them (PadKind.hxx), by their Xbox names.
namespace pad {
constexpr std::uint32_t LT = input::xinput::LT, LB = input::xinput::LB, RB = input::xinput::RB, RT = input::xinput::RT,
    LS = input::xinput::LS, RS = input::xinput::RS, A = input::xinput::A, B = input::xinput::B, X = input::xinput::X, Y = input::xinput::Y,
    Up = input::PhysicalUp, Down = input::PhysicalDown, Left = input::PhysicalLeft, Right = input::PhysicalRight;
}
// What the pad moves in the editor: the timeline, or the panel's rows (PanelPadFocus.hxx), which take the D-pad, A
// and B. The bar's shoulders, triggers, X and the stick clicks act in both.
enum class Focus { Timeline, Panel };
// A button and what it does there; `glyph` names it for the prompts (MenuGlyphs.hxx: BrandGlyph), so each pad
// shows its own; `repeats`: held, it acts again (RepeatDelay, RepeatEvery).
struct Binding { Action action; std::uint32_t button; const char* glyph; bool repeats = false; };
// The bar's seven, in the order it draws them.
constexpr Binding Transport[] = {{Action::Start, pad::LT, "LT"}, {Action::PrevMark, pad::LB, "LB"}, {Action::StepBack, pad::Left, "left", true},
    {Action::PlayPause, pad::X, "X"}, {Action::StepForward, pad::Right, "right", true}, {Action::NextMark, pad::RB, "RB"}, {Action::End, pad::RT, "RT"}};
// On the timeline the rest: RS hides the editor, LS frees the camera, A adds a key at the playhead, Y deletes the
// picked one (or brings the last deleted back, DeleteOrUndo), Up goes to the panel.
constexpr Binding TimelineOthers[] = {{Action::ToggleBar, pad::RS, "RS"}, {Action::FreeCamera, pad::LS, "LS"}, {Action::AddKey, pad::A, "A"},
    {Action::DeleteKey, pad::Y, "Y"}, {Action::Panel, pad::Up, "up"}};
// On the panel: the D-pad moves along its rows and changes the lit slider, A presses the lit row, B goes back to the timeline.
constexpr Binding PanelOthers[] = {{Action::ToggleBar, pad::RS, "RS"}, {Action::FreeCamera, pad::LS, "LS"}, {Action::RowUp, pad::Up, "up", true},
    {Action::RowDown, pad::Down, "down", true}, {Action::RowLeft, pad::Left, "left", true}, {Action::RowRight, pad::Right, "right", true},
    {Action::RowPress, pad::A, "A"}, {Action::Timeline, pad::B, "B"}};
// The bar's own buttons that the panel's rows take while they have the pad.
constexpr std::uint32_t PanelButtons = pad::Up | pad::Down | pad::Left | pad::Right | pad::A | pad::B | pad::Y;
// The glyph of an action's button in `focus`, or null.
inline const char* GlyphOf(Action action, Focus focus) {
    for (const auto& b : Transport) if (b.action == action && (focus == Focus::Timeline || !(b.button & PanelButtons))) return b.glyph;
    if (focus == Focus::Timeline) { for (const auto& b : TimelineOthers) if (b.action == action) return b.glyph; }
    else for (const auto& b : PanelOthers) if (b.action == action) return b.glyph;
    return nullptr;
}
// A held button that repeats acts again after RepeatDelay seconds, then every RepeatEvery.
constexpr double RepeatDelay = .3, RepeatEvery = .1;
// The most repeats one read asks for, so a long frame does not jump far.
constexpr int MostRepeats = 3;
// Reads the pad's buttons once a frame into what they ask for.
class BarPad {
public:
    // The actions of the buttons held now (`held`, the physical word) at `now` seconds, in `focus`: the bar's in its
    // order, then the others.
    std::vector<Action> Read(std::uint32_t held, double now, Focus focus) {
        const std::uint32_t down = held & ~previous_;
        previous_ = held;
        std::vector<Action> out;
        std::uint32_t timed = 0;
        const auto take = [&](const Binding& b) {
            if (!b.repeats) { if (down & b.button) out.push_back(b.action); return; }
            timed |= b.button;
            // A direction held across a change of what it does starts over: no repeat carries from one to the other.
            const int i = Direction(b.button);
            if (owner_[i] != b.action) { owner_[i] = b.action; due_[i] = -1; }
            Repeat(b.action, (held & b.button) != 0, (down & b.button) != 0, now, due_[i], out);
        };
        for (const auto& b : Transport) if (focus == Focus::Timeline || !(b.button & PanelButtons)) take(b);
        if (focus == Focus::Timeline) for (const auto& b : TimelineOthers) take(b);
        else for (const auto& b : PanelOthers) take(b);
        // A held direction that no longer repeats here (the focus moved) starts over.
        for (int i = 0; i < 4; ++i) if (!(timed & (1u << i))) due_[i] = -1;
        return out;
    }
    // Starts over: what is held now counts as already pressed (the editor opening on a held button acts on nothing).
    void Reset(std::uint32_t held = 0) { previous_ = held; for (double& due : due_) due = -1; }
private:
    // The directions are the word's first four bits; each has its own repeat, and the action it last repeated.
    static int Direction(std::uint32_t button) { int i = 0; while (i < 3 && !(button & (1u << i))) ++i; return i; }
    static void Repeat(Action action, bool held, bool down, double now, double& due, std::vector<Action>& out) {
        if (!held) { due = -1; return; }
        if (down) { out.push_back(action); due = now + RepeatDelay; return; }
        for (int n = 0; due >= 0 && now >= due && n < MostRepeats; ++n) { out.push_back(action); due += RepeatEvery; }
        if (due >= 0 && now >= due) due = now + RepeatEvery;
    }
    std::uint32_t previous_ = 0;
    double due_[4] = {-1, -1, -1, -1};
    Action owner_[4] = {Action::RowUp, Action::RowDown, Action::StepBack, Action::StepForward};
};
// The marks a jump lands on in a round of `total` frames: `floor`, the first frame a jump back reaches (the video
// editor's first snapshot), each shot key, and the round's last frame. A jump lands a frame or so from where it was
// asked, so the mark the playhead is on (within a frame) does not count. Keys before the floor cannot be reached.
inline int PrevMark(int frame, const std::vector<int>& keys, int floor, int total) {
    int best = floor;
    for (int k : keys) if (k >= floor && k < frame - 1 && k > best) best = k;
    return (std::min)(best, (std::max)(total - 1, 0));
}
inline int NextMark(int frame, const std::vector<int>& keys, int floor, int total) {
    const int last = (std::max)(total - 1, 0);
    int best = last;
    for (int k : keys) if (k >= floor && k > frame + 1 && k < best) best = k;
    return best;
}
// The shot key at a frame, or -1.
inline int KeyAt(int frame, const std::vector<int>& keys) {
    for (std::size_t i = 0; i < keys.size(); ++i) if (keys[i] == frame) return static_cast<int>(i);
    return -1;
}
// What Delete (Y, the Delete key) does: delete the picked key; with none picked, bring the last deleted one back.
enum class Removal { Delete, Undo, Nothing };
inline Removal DeleteOrUndo(int selected, int keyCount, bool undoable) {
    if (selected >= 0 && selected < keyCount) return Removal::Delete;
    return undoable ? Removal::Undo : Removal::Nothing;
}
} } }
