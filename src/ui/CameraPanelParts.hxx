#pragma once
#include "CameraPanel.hxx"
#include "ReplayBarInput.hxx"
#include "../training/CameraControl.hxx"
#include <imgui.h>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

// The panel's own parts, shared by its files: CameraPanel.cxx (the side panel and the frame),
// CameraReplayTab.cxx (the Replay tab) and CameraTimeline.cxx (the video editor's replay bar, its timeline and
// the editor's keys). Nothing else includes this.
namespace sf4e { namespace ui { namespace camerapanel {
namespace camera = sf4e::training::camera;
// The panel's sizes are design pixels: times the panel's unit they are the screen's (CameraPanel.cxx: FitUnit).
constexpr float PanelWidth = 336, PanelMargin = 24, PanelTop = 80, ItemGap = 8, RowGap = 6;
// One of the panel's windows: how solid its backdrop is, its corners and its padding.
struct PanelLook { float backdrop, rounding; ImVec2 padding; };
constexpr PanelLook SideLook{0.94f, 4, ImVec2(14, 12)}, TimelineLook{0.96f, 0, ImVec2(24, 10)};
// Begins a window of the panel at `unit`; EndPanelWindow ends it whatever this returns.
bool BeginPanelWindow(const char* name, const PanelLook& look, ImGuiWindowFlags flags, float unit);
void EndPanelWindow();
void Order(const nlohmann::json& body);
// A button of the panel or the timeline. `widest` is the widest label it shows over its states, where it has more
// than one (Widest): the button is that wide in each, so its row keeps its place as it is used. `lit` draws it in
// the accent (the choice in effect); `off` greys it, and it presses nothing.
struct Button { const char* label; const char* widest; std::function<void()> press; bool lit = false, off = false; };
const char* Widest(std::initializer_list<const char*> labels);
// A button that says which of its two states it is in.
Button Toggle(bool on, const char* onLabel, const char* offLabel, std::function<void()> press);
float ButtonWidth(const char* label);
float ButtonWidth(const Button& button);
// Draws the button `width` wide and presses it by the pointer.
void Draw(const Button& button, float width);
float RunWidth(const std::vector<Button>& run, float gap);
void DrawRun(const std::vector<Button>& run);
// Where a row ends, for what is set against its right edge. Asked at the row's start.
float RowEnd();
// Carries a control to the replay's playback, where it is listening.
std::function<void()> Send(const ReplayBar& bar, replaytransport::Command command);
// Jumps and steps along the replay (CameraPanel.cxx says how each pauses first).
void Pause(const ReplayBar& bar);
void Jump(const ReplayBar& bar, int frame);
void StepBack(const ReplayBar& bar, int frames);
// Deletes the picked shot key, or with none picked brings the last deleted back (replaybar::DeleteOrUndo).
void RemoveKey(const camera::Settings& s);
// The key that opens and closes the panel, as the preferences name it (PanelKeyName order); the video
// editor leaves it to the panel.
ImGuiKey PanelImGuiKey();
// The Replay tab's rows: the speed, the input lanes, the frame meter, what the other fighter does in a takeover and
// the replay bar, each set by the mouse, and with `keys` (the game window has the keyboard) by the pad and the arrow
// keys: Up and Down choose a row, Left and Right adjust it, A changes it. True when B asks to close the panel.
bool ReplayTab(const ReplayBar& bar, bool keys);
// The panel opens on the Replay tab: its first row (the speed) is the pad's.
void ReplayTabOpened();
// The timeline shrunk to its first row.
extern bool barMin;

// The timeline under a replay (CameraTimeline.cxx): its first row (the replay bar, the place, the shot's buttons),
// the round's bar with the shot keys, the rounds over it and the keys' prompts under it.
struct TimelineRow {
    std::vector<Button> shot;
    std::string place;
    bool going = false;
    int total = 1;
};
TimelineRow RowOf(const camera::Settings& s, const ReplayBar& bar);
// The width the row needs at the font and the frame padding in use and at `unit`.
float RowNeed(const TimelineRow& row, float unit);
// The timeline's height at `unit`, measured outside the panel's windows.
float TimelineHeight(float unit);
void DrawTimeline(const camera::Settings& s, const ReplayBar& bar, const TimelineRow& row, float unit, float height);
// The editor's own keys this frame: the bar's controls and the shot keys'. `keys`: the editor reads the keyboard
// now (the game window has the focus).
void EditorInput(const camera::Settings& s, const ReplayBar& bar, bool keys);
// The editor starts over as it opens: nothing is hidden.
void EditorOpened();
// Whether H hid the editor.
bool EditorHidden();
// While hidden: a line at the bottom saying how to bring it back, for a few seconds.
void DrawHiddenHint(float unit);
} } }
