#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

#include "../common/PadKind.hxx"
#include "MenuNavigation.hxx"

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
// shows its own; `repeats`: a direction that, held, acts again at the menus' pace (DirectionRepeat).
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
// Reads the pad's buttons once a frame into what they ask for.
class BarPad {
public:
    // The actions of the buttons held now (`held`, the physical word) at `now` seconds, in `focus`: the bar's in its
    // order, then the others.
    std::vector<Action> Read(std::uint32_t held, double now, Focus focus) {
        const std::uint32_t down = held & ~previous_;
        previous_ = held;
        std::uint32_t timed = 0;
        ForEach(focus, [&](const Binding& b) { if (b.repeats) timed |= b.button; });
        // A direction held across a change of what it does starts over: it acts again only when pressed again.
        if (focus != focus_) { repeat_.Hold(held & timed & ~down); focus_ = focus; }
        // The physical directions are the menus' (Up 1, Down 2, Left 4, Right 8), so they repeat by the menus' rule.
        const std::uint32_t step = repeat_.Step(held & timed, now);
        std::vector<Action> out;
        ForEach(focus, [&](const Binding& b) { if ((b.repeats ? step : down) & b.button) out.push_back(b.action); });
        return out;
    }
    // Starts over: what is held now counts as already pressed (the editor opening on a held button acts on nothing).
    void Reset(std::uint32_t held = 0) { previous_ = held; repeat_.Hold(held & Directions); }
private:
    static constexpr std::uint32_t Directions = pad::Up | pad::Down | pad::Left | pad::Right;
    static_assert(pad::Up == MenuInput::Up && pad::Down == MenuInput::Down && pad::Left == MenuInput::Left &&
        pad::Right == MenuInput::Right, "the physical directions are the menus'");
    // The bindings that act in `focus`: the bar's in its order, then the others.
    template <class Visit> static void ForEach(Focus focus, Visit visit) {
        for (const auto& b : Transport) if (focus == Focus::Timeline || !(b.button & PanelButtons)) visit(b);
        if (focus == Focus::Timeline) for (const auto& b : TimelineOthers) visit(b);
        else for (const auto& b : PanelOthers) visit(b);
    }
    std::uint32_t previous_ = 0;
    Focus focus_ = Focus::Timeline;
    DirectionRepeat repeat_;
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
