#include "CameraPanel.hxx"
#include "MenuDialogs.hxx"
#include "MenuProbes.hxx"
#include "V2.hxx"
#include "../common/Localization.hxx"
#include "OverlayPresentation.hxx"
#include "ReplayPlaybackHud.hxx"
#include "TrainingPanel.hxx"
#include "../netplay/PanelKeyPreference.hxx"
#include "../training/CameraControl.hxx"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace sf4e { namespace ui {
namespace camera = sf4e::training::camera;
namespace {
bool s_open = false, s_fileSet = false;
// The mouse jog: while on, the mouse over the picture moves the camera. Holding Ctrl does the same without it.
bool s_mouse = false;
// The panel and the timeline can each shrink to their header row.
bool s_panelMin = false, s_barMin = false;
// How solid the panel and the timeline are; low, the picture shows through them.
float s_opacity = 0.9f;
float s_reserve = 0;
// The views this frame offers and the one the player is on (PanelViews.hxx). Over a replay the camera is either the
// video editor (timeline, shot keys, the replay controls inside) or just the camera beside the plain replay controls'
// strip.
PanelViews s_offered;
// The view last chosen is kept apart from the one shown, so a place that
// offers only the music section (the menus) leaves Training's camera chosen.
PanelView s_view = PanelView::Camera, s_chosen = PanelView::Camera;
// Ember's menu, and whether Music settings' own window was opened from it,
// which gives it back as it closes. The keyboard is the game window's this
// frame; the Training lab runs.
OverlayPresentation* s_shell = nullptr;
int s_panelKey = netplay::DefaultPanelKey;
// The key that opens and closes the panel, as the preferences name it (PanelKeyName order).
ImGuiKey PanelImGuiKey() {
    switch (s_panelKey) {
    case 1: return ImGuiKey_End;
    case 2: return ImGuiKey_Pause;
    case 3: return ImGuiKey_F12;
    default: return ImGuiKey_Home;
    }
}
bool s_settings = false, s_backToShell = false, s_focused = false, s_training = false;
// However Music settings' window shuts (its Back, Training starting, the music
// player no longer offered), it opens again on its first page.
void ShutSettings() {
    s_settings = false;
    MusicNavigation().Home();
    if (std::exchange(s_backToShell, false) && s_shell) s_shell->Open("the music settings closed");
}
bool Editing() { return s_view == PanelView::Editor; }
// The one way the view changes: the camera's Video editor and Replay controls buttons.
void Show(PanelView view) { if (Offers(s_offered, view)) s_view = s_chosen = view; }
// The panel's sizes are design pixels: times the panel's unit they are the screen's. The unit is the replay
// controls' (ReplayPlaybackHud.hxx: the game's picture's, not the menu's scale) times the player's Interface size,
// and the panel's windows draw their text at it too (BeginPanelWindow), so a label and its button are one size
// whatever the display's scale. `need` is a width measured outside those windows, where text is the menu's size
// (Theme.hxx: Scale()): where the screen is narrower than that width comes to at the unit, the unit is the one it
// fits at.
constexpr float PanelWidth = 336, PanelMargin = 24, PanelTop = 80, ItemGap = 8, RowGap = 6;
float FitUnit(float need) { return (std::min)(ReplayHudScale() * InterfaceScale(), Scale() * ImGui::GetMainViewport()->Size.x / need); }
// One of the panel's windows: how solid its backdrop is, its corners and its padding.
struct PanelLook { float backdrop, rounding; ImVec2 padding; };
constexpr PanelLook SideLook{0.94f, 4, ImVec2(14, 12)}, TimelineLook{0.96f, 0, ImVec2(24, 10)};
constexpr ImGuiWindowFlags PanelFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
constexpr int PanelColors = 12, PanelVars = 9;
// Begins a window of the panel at `unit`: the panel's colours and spacing, and the theme's text and frames, which
// are the menu's size, brought to the unit. EndPanelWindow ends it whatever this returns.
bool BeginPanelWindow(const char* name, const PanelLook& look, ImGuiWindowFlags flags, float unit) {
    const auto& c = v2::Colors();
    const ImGuiStyle& theme = ImGui::GetStyle();   // each size is read before its own push
    const float fromTheme = unit / Scale();
    ImGui::PushStyleColor(ImGuiCol_WindowBg, v2::color::Alpha(c.panel, look.backdrop));
    ImGui::PushStyleColor(ImGuiCol_Border, c.border);
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, c.text); ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, c.accentLight);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, c.button); ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, c.hover);
    ImGui::PushStyleColor(ImGuiCol_Button, c.button); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, c.hover);
    ImGui::PushStyleColor(ImGuiCol_Text, c.text);
    ImGui::PushStyleColor(ImGuiCol_Header, c.button); ImGui::PushStyleColor(ImGuiCol_HeaderHovered, c.hover); ImGui::PushStyleColor(ImGuiCol_HeaderActive, c.hover);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, s_opacity);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, look.rounding * unit); ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3 * unit);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(look.padding.x * unit, look.padding.y * unit));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ItemGap * unit, RowGap * unit));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(theme.FramePadding.x * fromTheme, theme.FramePadding.y * fromTheme));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(theme.ItemInnerSpacing.x * fromTheme, theme.ItemInnerSpacing.y * fromTheme));
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, theme.GrabMinSize * fromTheme); ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, theme.ScrollbarSize * fromTheme);
    const bool open = ImGui::Begin(name, nullptr, PanelFlags | flags);
    ImGui::SetWindowFontScale(fromTheme);
    const ImVec2 at = ImGui::GetWindowPos();
    if (open) ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + ImGui::GetWindowWidth(), at.y + 3 * unit), c.accent);
    return open;
}
void EndPanelWindow() { ImGui::End(); ImGui::PopStyleVar(PanelVars); ImGui::PopStyleColor(PanelColors); }
// Numpad and number-row keys: the arrows and letters are what keyboard players fight with.
const ImGuiKey ViewKeys[camera::ViewSlots] = {ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4};
struct EffectKey { ImGuiKey key; const char* id; const char* label; };
const EffectKey Effects[] = {{ImGuiKey_5, "push", "Push in"}, {ImGuiKey_6, "pull", "Pull out"}, {ImGuiKey_7, "orbit", "Orbit 360"},
    {ImGuiKey_8, "crash", "Crash zoom"}, {ImGuiKey_9, "vertigo", "Vertigo"}, {ImGuiKey_0, "dutch", "Dutch tilt"}};
void Order(const nlohmann::json& body) { std::string error; camera::Phone().Order(body, error); }
// A button of the panel or the timeline. `widest` is the widest label it shows over its states, where it has more
// than one (Widest): the button is that wide in each, so its row keeps its place as it is used. `lit` draws it in
// the accent (the choice in effect); `off` greys it, and it presses nothing.
struct Button { const char* label; const char* widest; std::function<void()> press; bool lit = false, off = false; };
const char* Widest(std::initializer_list<const char*> labels) {
    return *std::max_element(labels.begin(), labels.end(), [](const char* a, const char* b) { return ImGui::CalcTextSize(a, nullptr, true).x < ImGui::CalcTextSize(b, nullptr, true).x; });
}
// A button that says which of its two states it is in.
Button Toggle(bool on, const char* onLabel, const char* offLabel, std::function<void()> press) { return {on ? onLabel : offLabel, Widest({onLabel, offLabel}), std::move(press)}; }
// The width a label's button takes at the font and the frame padding in use.
float ButtonWidth(const char* label) { return ImGui::CalcTextSize(label, nullptr, true).x + 2 * ImGui::GetStyle().FramePadding.x; }
float ButtonWidth(const Button& button) { return ButtonWidth(button.widest ? button.widest : button.label); }
// Draws the button `width` wide and presses it. The render harness hears whether its label fits inside it with
// its padding (MenuProbes.hxx).
void Draw(const Button& button, float width) {
    if (button.lit) ImGui::PushStyleColor(ImGuiCol_Button, v2::Colors().accent);
    ImGui::BeginDisabled(button.off);
    const bool pressed = ImGui::Button(button.label, ImVec2(width, 0));
    ImGui::EndDisabled();
    if (button.lit) ImGui::PopStyleColor();
    if (MenuProbesActive()) ReportMenuText((std::string("camera-panel/") + button.label).c_str(), 0, 0, ButtonWidth(button.label), width);
    if (pressed) button.press();
}
// What a run of buttons takes, each as wide as its label needs, with `gap` between them.
float RunWidth(const std::vector<Button>& run, float gap) {
    float width = run.empty() ? 0 : gap * static_cast<float>(run.size() - 1);
    for (const auto& button : run) width += ButtonWidth(button);
    return width;
}
void DrawRun(const std::vector<Button>& run) {
    for (std::size_t i = 0; i < run.size(); ++i) {
        if (i) ImGui::SameLine();
        Draw(run[i], ButtonWidth(run[i]));
    }
}
// The run over as many lines as it takes for every label to fit, each line's buttons sharing what is left of it.
void DrawFlow(const std::vector<Button>& run) {
    const float gap = ImGui::GetStyle().ItemSpacing.x, room = ImGui::GetContentRegionAvail().x;
    for (std::size_t first = 0, end = 0; first < run.size(); first = end) {
        float used = 0;
        for (; end < run.size() && (end == first || used + gap + ButtonWidth(run[end]) <= room); ++end) used += (end > first ? gap : 0) + ButtonWidth(run[end]);
        const float spare = (room - used) / static_cast<float>(end - first);
        for (std::size_t i = first; i < end; ++i) {
            if (i > first) ImGui::SameLine();
            Draw(run[i], ButtonWidth(run[i]) + spare);
        }
    }
}
// Where a row ends, for what is set against its right edge. Asked at the row's start.
float RowEnd() { return ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x; }
// A section's header: true while the section is open. The harness hears whether its label fits beside the arrow.
bool Header(const char* label, ImGuiTreeNodeFlags flags = 0) {
    const bool open = ImGui::CollapsingHeader(label, flags);
    if (MenuProbesActive()) ReportMenuText((std::string("camera-panel/") + label).c_str(), 0, 0, ImGui::CalcTextSize(label, nullptr, true).x,
        ImGui::GetItemRectSize().x - ImGui::GetFontSize() - 4 * ImGui::GetStyle().FramePadding.x);
    return open;
}
// Carries a control to the replay's playback, where it is listening.
std::function<void()> Send(const ReplayBar& bar, replaytransport::Command command) { return [&bar, command] { if (bar.send) bar.send(command); }; }
// Held keys move the camera by the frame's time, so the speed does not depend on the frame rate.
void HeldKeys(float dt) {
    const bool shift = ImGui::IsKeyDown(ImGuiMod_Shift), slow = ImGui::IsKeyDown(ImGuiMod_Alt);
    const float speed = slow ? 0.25f : 1.f;
    const auto held = [](ImGuiKey key) { return ImGui::IsKeyDown(key) ? 1.f : 0.f; };
    const float zoom = held(ImGuiKey_KeypadSubtract) - held(ImGuiKey_KeypadAdd) + held(ImGuiKey_PageDown) - held(ImGuiKey_PageUp);
    const float roll = held(ImGuiKey_Keypad9) - held(ImGuiKey_Keypad7);
    // The right stick, as ImGui's backend reads it from the pad (dead zone already taken off); squared, so small pushes are fine moves.
    const auto stick = [](ImGuiKey key) { return ImGui::GetKeyData(key)->AnalogValue; };
    float padSide = stick(ImGuiKey_GamepadRStickRight) - stick(ImGuiKey_GamepadRStickLeft), padUp = stick(ImGuiKey_GamepadRStickUp) - stick(ImGuiKey_GamepadRStickDown);
    padSide *= std::abs(padSide); padUp *= std::abs(padUp);
    const float side = std::clamp(held(ImGuiKey_Keypad6) - held(ImGuiKey_Keypad4) + padSide, -1.f, 1.f), up = std::clamp(held(ImGuiKey_Keypad8) - held(ImGuiKey_Keypad2) + padUp, -1.f, 1.f);
    if (!side && !up && !zoom && !roll) return;
    camera::Offsets by; by.zoom = std::exp(zoom * dt * speed);
    if (shift) { by.panX = side * 2.5f * dt * speed; by.panY = up * 2.5f * dt * speed; }
    else { by.yaw = side * 1.5f * dt * speed; by.pitch = up * 1.0f * dt * speed; }
    by.roll = roll * 0.8f * dt * speed;
    camera::Phone().Nudge(by);
}
// CAD-style mouse over the picture (not over any window), when the jog is on or Ctrl is held: left drag orbits, middle / right / Shift drag pans, wheel zooms.
// A drag that began on a window (a slider) is left to that window.
void Mouse() {
    const auto& io = ImGui::GetIO();
    static bool grab = false;
    const bool over = ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow);
    const bool on = s_mouse || io.KeyCtrl;
    if (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1) || ImGui::IsMouseClicked(2)) grab = on && !over;
    camera::Offsets by;
    if (io.MouseWheel != 0 && on && !over) by.zoom = std::exp(-io.MouseWheel * 0.1f);
    const bool pan = ImGui::IsMouseDown(1) || ImGui::IsMouseDown(2) || (io.KeyShift && ImGui::IsMouseDown(0));
    if (grab && (pan || ImGui::IsMouseDown(0))) {
        if (pan) { by.panX = -io.MouseDelta.x * 0.01f; by.panY = io.MouseDelta.y * 0.01f; }
        else { by.yaw = -io.MouseDelta.x * 0.008f; by.pitch = io.MouseDelta.y * 0.008f; }
    }
    if (!by.Identity()) camera::Phone().Nudge(by);
}
// A scrub by frames from where the replay is, or from where a jump is already going so quick steps add up.
// Scrubbing pauses the replay first, as an editor does; the pause and the jump reach the playback together.
// One toggle at a time: the playback's view of "paused" lags a frame or two, and a second toggle would play it again.
void Pause(const ReplayBar& bar) {
    static int last = -100;
    // A frame count that started again (a device reset recreates ImGui) holds nothing back.
    const int now = ImGui::GetFrameCount();
    if (bar.paused || !bar.send || (now >= last && now - last < 6)) return;
    last = now; bar.send(replaytransport::Command::TogglePause);
}
void Jump(const ReplayBar& bar, int frame) { Pause(bar); camera::Phone().AskSeek(frame); }
void StepBack(const ReplayBar& bar, int frames) {
    camera::Control& phone = camera::Phone();
    int round = 0, goal = 0;
    const int from = phone.Goal(round, goal) ? goal : (std::max)(phone.Frame(), 0);
    Jump(bar, (std::max)(phone.Floor(), (std::min)(from - frames, (std::max)(phone.Total() - 1, 0))));
}
void Keys(const camera::Settings& now, const ReplayBar& bar) {
    const auto& io = ImGui::GetIO();
    if (io.WantTextInput) return;
    HeldKeys(io.DeltaTime);
    Mouse();
    const bool ctrl = io.KeyCtrl;
    for (int i = 0; i < camera::ViewSlots; ++i)
        if (ImGui::IsKeyPressed(ViewKeys[i], false)) Order(ctrl ? nlohmann::json{{"saveView", i}} : nlohmann::json{{"goView", i}});
    if (!ctrl)
        for (const auto& e : Effects) if (ImGui::IsKeyPressed(e.key, false)) Order({{"effect", e.id}});
    if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) Order({{"reset", true}});
    if (ImGui::IsKeyPressed(ImGuiKey_Insert, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadR3, false)) Order({{"free", !now.free}});
    if (ImGui::IsKeyPressed(ImGuiKey_M, false)) s_mouse = !s_mouse;
    if (bar.on && Editing()) {
        // Held, the comma steps back again after 300 ms, ten times a second; the wheel over the timeline scrubs too.
        for (int steps = ImGui::GetKeyPressedAmount(ImGuiKey_Comma, .3f, .1f); steps > 0; --steps) StepBack(bar, 1);
        if (ImGui::IsKeyPressed(ImGuiKey_K, false)) Order({{"addKey", {{"at", camera::OffsetsJson(now.live)}, {"ease", 1}}}});
        const int frame = camera::Phone().Frame();
        for (const auto& k : now.keys) {
            if (ImGui::IsKeyPressed(ImGuiKey_RightBracket, false) && k.frame > frame + 1) { Jump(bar, k.frame); break; }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket, false))
            for (auto k = now.keys.rbegin(); k != now.keys.rend(); ++k) if (k->frame < frame - 1) { Jump(bar, k->frame); break; }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_T, false)) Order({{"tour", true}});
    if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) Order({{"stopGlide", true}});
}
// One of the camera's offsets as a slider, in the unit the player reads: `perUnit` of them to one of the offset's
// own (degrees to a radian, or 1).
struct OffsetSlider { const char* label; const char* id; float camera::Offsets::* offset; float perUnit, low, high; const char* format; };
constexpr float Degrees = 57.2958f;
const OffsetSlider OffsetSliders[] = {
    {"Orbit", "##yaw", &camera::Offsets::yaw, Degrees, -180, 180, "%.0f deg"}, {"Tilt", "##pitch", &camera::Offsets::pitch, Degrees, -80, 80, "%.0f deg"},
    {"Zoom", "##zoom", &camera::Offsets::zoom, 1, camera::MinZoom, camera::MaxZoom, "%.2fx"},
    {"Pan side", "##panx", &camera::Offsets::panX, 1, -camera::MaxPan, camera::MaxPan, "%.1f"}, {"Pan up", "##pany", &camera::Offsets::panY, 1, -camera::MaxPan, camera::MaxPan, "%.1f"},
    {"Roll", "##roll", &camera::Offsets::roll, Degrees, -180, 180, "%.0f deg"}, {"Lens", "##fov", &camera::Offsets::fov, Degrees, -30, 45, "%.0f deg"}};
const char* const GlideLabel = "Glide";
// Where the panel's sliders begin: past the widest of their labels.
float SliderColumn() {
    float widest = ImGui::CalcTextSize(GlideLabel).x;
    for (const auto& slider : OffsetSliders) widest = (std::max)(widest, ImGui::CalcTextSize(slider.label).x);
    return ImGui::GetStyle().WindowPadding.x + widest + ImGui::GetStyle().ItemSpacing.x;
}
// A slider's row: its label, then the slider to the row's end. True as the player moves it.
bool SliderRow(const char* label, const char* id, float& shown, float low, float high, const char* format) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label); ImGui::SameLine(SliderColumn());
    ImGui::SetNextItemWidth(-1);
    return ImGui::SliderFloat(id, &shown, low, high, format);
}
// The selected key of the timeline and the shot: its ease, update, delete, and the render.
void KeyRows(const camera::Settings& s) {
    const auto& c = v2::Colors();
    ImGui::Separator();
    const bool picked = s.selected >= 0 && s.selected < static_cast<int>(s.keys.size());
    ImGui::PushStyleColor(ImGuiCol_Text, c.muted);
    if (picked) ImGui::Text("SHOT KEY %d  (frame %d)", s.selected + 1, s.keys[s.selected].frame); else ImGui::TextWrapped("SHOT KEYS  click a diamond to pick one");
    ImGui::PopStyleColor();
    if (picked) {
        static const char* names[] = {"Linear", "Smooth", "Hold"};
        std::vector<Button> eases;
        for (int e = 0; e < 3; ++e) eases.push_back({names[e], nullptr, [&s, e] { Order({{"easeKey", {{"key", s.selected}, {"ease", e}}}}); }, static_cast<int>(s.keys[s.selected].ease) == e});
        DrawFlow(eases);
        DrawFlow({{"Update key from sliders", nullptr, [&s] { Order({{"updateKey", s.selected}}); }}, {"Delete key", nullptr, [&s] { Order({{"delKey", s.selected}}); }}});
    }
    // The shot renders from a replay out of Ember's Replays, with two keys or more; a render that ended can run again.
    const auto render = camera::Phone().GetRender();
    const bool ready = render == camera::Render::Ready && s.keys.size() >= 2, again = render == camera::Render::Done || render == camera::Render::Failed;
    const char* label = render == camera::Render::Ready && !ready ? "Render shot (needs two keys)" : render == camera::Render::Done ? "Shot saved. Render again" :
        render == camera::Render::Failed ? "Render failed. Try again" : camera::Rendering(render) ? "Rendering the shot..." : "Render shot to MP4";
    DrawFlow({{label, nullptr, [] { Order({{"render", true}}); }, false, !ready && !again}});
    if (render == camera::Render::Unavailable) {
        ImGui::PushStyleColor(ImGuiCol_Text, c.muted);
        ImGui::TextWrapped("Render needs a replay from Ember's Replays");
        ImGui::PopStyleColor();
    }
}
// The timeline's first row: the transport at its left, then where the replay is or where a jump is going, and the
// shot's buttons at its right end.
struct TimelineRow {
    std::vector<Button> transport, shot;
    std::string place;
    bool going = false;
    int total = 1;
};
std::string PlaceAt(int frame, int total) { char text[64]; std::snprintf(text, sizeof text, "  f %d / %d  %.1f s", frame, total, frame / 60.f); return text; }
std::string PlaceGoing(int goal) { char text[48]; std::snprintf(text, sizeof text, "   Playing to frame %d", goal); return text; }
// The row this frame. Its buttons act on `s` and `bar`, which outlive it.
TimelineRow RowOf(const camera::Settings& s, const ReplayBar& bar) {
    camera::Control& phone = camera::Phone();
    TimelineRow row;
    row.total = (std::max)(phone.Total(), 1);
    const int frame = (std::max)(phone.Frame(), 0);
    int prevKey = -1, nextKey = -1;
    for (const auto& k : s.keys) { if (k.frame < frame - 1) prevKey = k.frame; if (k.frame > frame + 1 && nextKey < 0) nextKey = k.frame; }
    const auto jump = [&bar](int to) { return [&bar, to] { if (to >= 0) Jump(bar, to); }; };
    row.transport = {{"|<", nullptr, jump(0)}, {"< key", nullptr, jump(prevKey)},
        Toggle(bar.paused, "Play  F1", "Pause  F1", Send(bar, replaytransport::Command::TogglePause)),
        {"key >", nullptr, jump(nextKey)}, {"Step  F2", nullptr, Send(bar, replaytransport::Command::Step)}, {"Back 1  ,", nullptr, [&bar] { StepBack(bar, 1); }}};
    row.shot = {Toggle(s.loop, "Loop: on", "Loop: off", [&s] { Order({{"loop", !s.loop}}); }),
        Toggle(s.dolly, "Follow: on", "Follow: off", [&s] { Order({{"dolly", !s.dolly}}); }),
        {"Add key  (K)", nullptr, [&s] { Order({{"addKey", {{"at", camera::OffsetsJson(s.live)}, {"ease", 1}}}}); }},
        Toggle(s_barMin, "^##bmin", "v##bmin", [] { s_barMin = !s_barMin; })};
    int round = 0, goal = 0;
    row.going = phone.GetSeek() != camera::Seek::None;
    if (row.going) phone.Goal(round, goal);
    row.place = row.going ? PlaceGoing(goal) : PlaceAt(frame, row.total);
    return row;
}
// The width the row needs at the font and the frame padding in use, its gaps and the window's padding at `unit`:
// every button, and the place with its widest digits, so the row does not ask for more as the replay plays.
// DrawCameraPanel measures it before the panel's windows begin, where both are the menu's.
float RowNeed(const TimelineRow& row, float unit) {
    const auto widest = [](std::string text) { for (char& ch : text) if (ch >= '0' && ch <= '9') ch = '8'; return ImGui::CalcTextSize(text.c_str()).x; };
    const float gap = ItemGap * unit, place = (std::max)(widest(PlaceAt(row.total, row.total)), widest(PlaceGoing(row.total)));
    return 2 * TimelineLook.padding.x * unit + RunWidth(row.transport, gap) + gap + place + gap + RunWidth(row.shot, gap);
}
// The bar under the row, and how far the playhead's line reaches past it.
constexpr float BarHeight = 44, PlayheadReach = 4;
// The timeline's height at `unit`: its padding, the row and, unless it is shrunk to the row, the bar. Measured
// like RowNeed, outside the panel's windows, where a frame's height is the menu's.
float TimelineHeight(float unit) {
    const float row = ImGui::GetFrameHeight() * unit / Scale();
    return 2 * TimelineLook.padding.y * unit + row + (s_barMin ? 0 : (RowGap + BarHeight + PlayheadReach) * unit);
}
// The bar: a click or drag on empty bar jumps there (once, on release); a diamond is picked and dragged to move it.
void DrawBar(const camera::Settings& s, const ReplayBar& bar, int total, float unit) {
    auto* draw = ImGui::GetWindowDrawList();
    const auto& c = v2::Colors();
    camera::Control& phone = camera::Phone();
    const int frame = (std::max)(phone.Frame(), 0);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = BarHeight * unit;
    ImGui::InvisibleButton("##bar", ImVec2(w, h));
    const auto frameAt = [&](float x) { return std::clamp(static_cast<int>(std::lround((x - p0.x) / w * (total - 1))), 0, total - 1); };
    const auto xOf = [&](int f) { return p0.x + static_cast<float>(f) / static_cast<float>((std::max)(total - 1, 1)) * w; };
    static int dragKey = -1, dragFrame = 0, scrubFrame = 0; static bool scrub = false;
    const float mouseX = ImGui::GetIO().MousePos.x;
    if (ImGui::IsItemActivated()) {
        int hit = -1; float best = 10 * unit;
        for (std::size_t i = 0; i < s.keys.size(); ++i) { const float d = std::fabs(mouseX - xOf(s.keys[i].frame)); if (d <= best) { best = d; hit = static_cast<int>(i); } }
        if (hit >= 0) {
            dragKey = hit; dragFrame = s.keys[hit].frame;
            // Picking a key puts its camera on the sliders to be tuned, and shows the sliders' camera.
            Order({{"selectKey", hit}, {"live", camera::OffsetsJson(s.keys[hit].at)}, {"dolly", false}});
        } else { scrub = true; scrubFrame = frameAt(mouseX); Pause(bar); }
    }
    if (ImGui::IsItemActive()) { if (dragKey >= 0) dragFrame = frameAt(mouseX); else if (scrub) scrubFrame = frameAt(mouseX); }
    if (ImGui::IsItemDeactivated()) {
        if (dragKey >= 0 && dragKey < static_cast<int>(s.keys.size()) && dragFrame != s.keys[dragKey].frame) Order({{"moveKey", {{"key", dragKey}, {"frame", dragFrame}}}});
        else if (scrub) Jump(bar, scrubFrame);
        dragKey = -1; scrub = false;
    }
    // The wheel over the bar scrubs a frame at a time (Shift: ten), up going back.
    if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0) StepBack(bar, static_cast<int>(std::lround(ImGui::GetIO().MouseWheel)) * (ImGui::GetIO().KeyShift ? 10 : 1));
    draw->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + h), c.button);
    // Before the floor (the frame the video editor opened at) no snapshot was taken: no jump goes back there.
    if (phone.Floor() > 0) draw->AddRectFilled(p0, ImVec2(xOf(phone.Floor()), p0.y + h), v2::color::Alpha(c.border, 0.6f));
    draw->AddRect(p0, ImVec2(p0.x + w, p0.y + h), c.border);
    for (int f = 0; f < total; f += 60) {
        const bool five = f % 300 == 0;
        draw->AddLine(ImVec2(xOf(f), p0.y + h), ImVec2(xOf(f), p0.y + h - (five ? 14 : 7) * unit), c.border);
        if (five) { char t[16]; std::snprintf(t, sizeof t, "%ds", f / 60); draw->AddText(ImVec2(xOf(f) + 3, p0.y + h - 16 * unit), c.muted, t); }
    }
    const float mid = p0.y + 20 * unit;
    draw->AddLine(ImVec2(p0.x, mid), ImVec2(p0.x + w, mid), c.border, 2);
    for (std::size_t i = 0; i < s.keys.size(); ++i) {
        const int f = static_cast<int>(i) == dragKey ? dragFrame : s.keys[i].frame;
        const float x = xOf(f), r = 8 * unit;
        const ImU32 fill = static_cast<int>(i) == s.selected ? c.accent : c.button;
        draw->AddQuadFilled(ImVec2(x, mid - r), ImVec2(x + r, mid), ImVec2(x, mid + r), ImVec2(x - r, mid), fill);
        draw->AddQuad(ImVec2(x, mid - r), ImVec2(x + r, mid), ImVec2(x, mid + r), ImVec2(x - r, mid), c.accent, 2);
        char n[8]; std::snprintf(n, sizeof n, "%d", static_cast<int>(i) + 1);
        draw->AddText(ImVec2(x - 3 * unit, mid + r + 1), c.muted, n);
    }
    if (scrub) draw->AddLine(ImVec2(xOf(scrubFrame), p0.y), ImVec2(xOf(scrubFrame), p0.y + h), c.muted, 2);
    int goalRound = 0, goalFrame = 0;
    if (phone.Goal(goalRound, goalFrame)) draw->AddLine(ImVec2(xOf(goalFrame), p0.y), ImVec2(xOf(goalFrame), p0.y + h), c.accent, 2);
    draw->AddLine(ImVec2(xOf(frame), p0.y - PlayheadReach * unit), ImVec2(xOf(frame), p0.y + h + PlayheadReach * unit), c.text, 2);
}
// The timeline under a replay: the transport, a bar for the round with the shot keys on it, and the jump.
void DrawTimeline(const camera::Settings& s, const ReplayBar& bar, const TimelineRow& row, float unit, float height) {
    const auto* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x, vp->Pos.y + vp->Size.y - height));
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x, height));
    if (BeginPanelWindow("##cameratimeline", TimelineLook, ImGuiWindowFlags_NoScrollbar, unit)) {
        const float shot = RowEnd() - RunWidth(row.shot, ImGui::GetStyle().ItemSpacing.x);
        DrawRun(row.transport);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, row.going ? v2::Colors().accent : v2::Colors().text);
        ImGui::TextUnformatted(row.place.c_str());
        ImGui::PopStyleColor();
        // The place ends where the shot's buttons begin, at the latest.
        if (MenuProbesActive()) ReportMenuText("camera-timeline/place", 0, 0, ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x, shot);
        ImGui::SameLine(shot);
        DrawRun(row.shot);
        if (!s_barMin) DrawBar(s, bar, row.total, unit);
    }
    EndPanelWindow();
}
// Begins the panel's window at the top right, over the timeline (`timeline` high, 0 without it): a taller panel
// scrolls. It goes in front of Ember's menu, which a click brings to the front (else its key opens it out of sight
// after the first time).
bool BeginSideWindow(const char* name, float unit, float timeline) {
    const auto* vp = ImGui::GetMainViewport();
    const float width = PanelWidth * unit, room = vp->Size.y - PanelTop * unit - timeline - 2 * ItemGap * unit;
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x - width - PanelMargin * unit, vp->Pos.y + PanelTop * unit));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0), ImVec2(width, (std::max)(room, 120 * unit)));
    ImGui::SetNextWindowSize(ImVec2(width, 0));
    const bool open = BeginPanelWindow(name, SideLook, ImGuiWindowFlags_AlwaysAutoResize, unit);
    if (open) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    return open;
}
// The music section, and Music settings when its button is pressed.
void MusicSection(const PanelMusic& music) {
    if (Offers(s_offered, PanelView::Music) && DrawMusicSection(music)) ShowMusicSettings("Music settings");
}
// Where the camera is not offered (the menus, rooms): the music section alone.
void DrawMusicWindow(const PanelMusic& music, float unit) {
    if (BeginSideWindow("##musicpanel", unit, 0)) MusicSection(music);
    EndPanelWindow();
}
// The panel's first row: what the camera is doing, the see-through slider and, at the row's end, the button that
// shrinks the panel to this row. True while the panel shows its sections.
bool TitleRow(const camera::Settings& s, float unit) {
    const auto& c = v2::Colors();
    const float gap = ImGui::GetStyle().ItemSpacing.x, opacity = 84 * unit;
    const char* shrink = s_panelMin ? "+##pmin" : "-##pmin";
    const float shrinkAt = RowEnd() - ButtonWidth(shrink);
    ImGui::PushStyleColor(ImGuiCol_Text, c.accent); ImGui::TextUnformatted("CAMERA"); ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, c.muted);
    ImGui::TextUnformatted(s.gliding ? "GLIDE" : s.free ? "FREE" : "LIVE");
    ImGui::PopStyleColor();
    // See-through: the whole panel and the timeline fade, so the picture shows behind them.
    ImGui::SameLine(shrinkAt - gap - opacity);
    ImGui::SetNextItemWidth(opacity);
    int solid = static_cast<int>(std::lround(s_opacity * 100));
    if (ImGui::SliderInt("##opacity", &solid, 25, 100, "%d%%")) s_opacity = solid / 100.f;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("See-through: how solid the panel and the timeline are");
    ImGui::SameLine(shrinkAt);
    if (ImGui::SmallButton(shrink)) s_panelMin = !s_panelMin;
    return !s_panelMin;
}
// Over a replay: the video editor (timeline, keys, the replay controls inside) or the plain replay controls, the
// accent on the one this frame began on. Inside the editor, the replay controls: what the strip has, with the same keys.
void ReplaySection(const ReplayBar& bar) {
    const bool editor = Editing();
    DrawFlow({{"Video editor", nullptr, [] { Show(PanelView::Editor); }, editor}, {"Replay controls", nullptr, [] { Show(PanelView::Camera); }, !editor}});
    if (!Editing() || !Header("Playback", ImGuiTreeNodeFlags_DefaultOpen)) return;
    static const char* const speeds[] = {"Speed 1x  F3 F4", "Speed 1/2  F3 F4", "Speed 1/4  F3 F4"};
    Button inputs = Toggle(bar.lanes, "Inputs on  F9", "Inputs off  F9", Send(bar, replaytransport::Command::Inputs));
    inputs.off = !bar.lanesKnown;
    DrawFlow({{speeds[bar.divisor == 4 ? 2 : bar.divisor == 2 ? 1 : 0], Widest({speeds[0], speeds[1], speeds[2]}), Send(bar, replaytransport::Command::CycleSpeed)}, inputs,
        Toggle(bar.meter, "Meter on  F5", "Meter off  F5", Send(bar, replaytransport::Command::Meter))});
}
// The camera's offsets as sliders (a drag is a hand on the camera), and its switches.
void CameraSection(const camera::Settings& s) {
    camera::Offsets o = s.live; bool moved = false;
    for (const auto& slider : OffsetSliders) {
        float shown = o.*slider.offset * slider.perUnit;
        if (SliderRow(slider.label, slider.id, shown, slider.low, slider.high, slider.format)) { o.*slider.offset = shown / slider.perUnit; moved = true; }
    }
    if (moved) Order({{"live", camera::OffsetsJson(o)}});
    ImGui::Spacing();
    DrawFlow({{"Reset camera  (Backspace)", nullptr, [] { Order({{"reset", true}}); }},
        Toggle(s.free, "Free camera: on  (Ins)", "Free camera: off  (Ins)", [&s] { Order({{"free", !s.free}}); }),
        Toggle(s_mouse, "Mouse jog: on  (M)", "Mouse jog: off  (M)", [] { s_mouse = !s_mouse; })});
}
// The saved views, each with its Go and Save at the row's end, the glide between them and the tour of them.
void ViewsSection(const camera::Settings& s, float unit) {
    const auto& c = v2::Colors();
    const float gap = ImGui::GetStyle().ItemSpacing.x, name = 22 * unit;
    ImGui::PushStyleColor(ImGuiCol_Text, c.muted); ImGui::TextWrapped("1-4 go to a view, Ctrl+1-4 save it"); ImGui::PopStyleColor();
    int used = 0;
    for (int i = 0; i < camera::ViewSlots; ++i) {
        const auto& v = s.views[i];
        used += v.used;
        const std::vector<Button> actions{{"Go", nullptr, [i] { Order({{"goView", i}}); }, false, !v.used}, {"Save", nullptr, [i] { Order({{"saveView", i}}); }}};
        const float actionsAt = RowEnd() - RunWidth(actions, gap);
        ImGui::PushID(i);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d", i + 1); ImGui::SameLine(name);
        ImGui::PushStyleColor(ImGuiCol_Text, v.used ? c.text : c.muted);
        ImGui::TextUnformatted(v.used ? FitLabel(v.name, actionsAt - gap - name).c_str() : "empty"); ImGui::PopStyleColor();
        ImGui::SameLine(actionsAt);
        DrawRun(actions);
        ImGui::PopID();
    }
    float glide = s.glideMs / 1000.f;
    if (SliderRow(GlideLabel, "##glide", glide, 0.3f, 10.f, "%.1f s")) Order({{"glideMs", static_cast<int>(std::lround(glide * 1000))}});
    DrawFlow({{"Tour  (T)", nullptr, [] { Order({{"tour", true}}); }, false, used < 2}, {"Stop move  (Bksp)", nullptr, [] { Order({{"stopGlide", true}}); }, false, !s.gliding}});
}
void EffectsSection() {
    std::vector<Button> effects;
    for (const auto& e : Effects) effects.push_back({e.label, nullptr, [&e] { Order({{"effect", e.id}}); }});
    DrawFlow(effects);
}
void HelpSection() {
    ImGui::PushStyleColor(ImGuiCol_Text, v2::Colors().muted);
    ImGui::TextWrapped("%s closes this panel. The slider at the top makes the panel and the timeline see-through.\n\nTimeline: scrubbing pauses the replay. Drag the bar to jump (back to where you have played from the fight's start). Click a diamond to pick it, drag to move it. Wheel over the bar scrubs (Shift: 10), comma steps back, K adds a key, [ and ] jump between keys.\n\nMouse (jog on, or hold Ctrl) on the picture: drag orbits, middle/right/Shift drag pans, wheel zooms. Right stick (or keypad 4/6/8/2) orbit and tilt, Shift pans, +/- or PgUp/PgDn zoom, 7/9 roll, Alt slower. Press the right stick: free camera.", netplay::PanelKeyName(s_panelKey));
    ImGui::PopStyleColor();
}
void DrawWindow(const camera::Settings& s, const ReplayBar& bar, float unit, float timeline, const PanelMusic& music) {
    if (BeginSideWindow("##camerapanel", unit, timeline) && TitleRow(s, unit)) {
        ImGui::Spacing();
        MusicSection(music);
        ImGui::Separator();
        if (bar.on) ReplaySection(bar);
        if (Header("Camera", ImGuiTreeNodeFlags_DefaultOpen)) CameraSection(s);
        if (bar.on && Editing() && Header("Shot keys", ImGuiTreeNodeFlags_DefaultOpen)) KeyRows(s);
        if (Header("Saved views  (1-4)###views")) ViewsSection(s, unit);
        if (Header("Effects  (5-0)###effects")) EffectsSection();
        if (Header("Help")) HelpSection();
    }
    EndPanelWindow();
}
}  // namespace

bool CameraPanelOpen() { return s_open; }
bool CameraEditorShown() { return s_reserve > 0; }

void SetPanelKey(int key) { s_panelKey = netplay::ValidPanelKey(key) ? key : netplay::DefaultPanelKey; }
PanelFrame CameraPanelFrame(const PanelViews& offered, bool training, bool focused, OverlayPresentation& shell, int labWidth) {
    s_offered = offered;
    s_shell = &shell;
    s_focused = focused;
    s_training = training;
    // The view shown going (Training or the replay ends) shuts the panel; the editor gives way to the camera.
    if (s_open && !Offers(offered, s_view) && !(s_view == PanelView::Editor && Offers(offered, PanelView::Camera))) s_open = false;
    s_view = Settled(s_chosen, offered);
    // Music settings' own window goes where the music player is not offered, or where F6 has it.
    if (s_settings && (training || !Offers(offered, PanelView::Music))) ShutSettings();
    // The camera is offered over Training and a replay Ember plays to watch; the phone's Camera tab follows (CameraControl.hxx: UseOf).
    camera::Phone().SetOffered(Offers(offered, PanelView::Camera));
    PanelFrame frame;
    frame.offered = offered;
    frame.labWidth = labWidth;
    frame.settings = s_settings && focused;
    if (s_open && focused && !offered.empty()) frame.shown = s_view;
    return frame;
}
void ShowMusicSettings(const char* why) {
    const bool fromShell = s_shell && s_shell->Visible();
    if (fromShell) s_shell->Close(why);
    // In Training it is the F6 panel's Music tab; the shell stays hidden as the lab's controls open.
    if (s_training) { AskTrainingMusic(); return; }
    s_settings = true;
    s_backToShell = s_backToShell || fromShell;
}

void DrawCameraPanel(const PanelFrame& frame, const std::filesystem::path& views, const ReplayBar& replay, const PanelMusic& music) {
    if (!s_fileSet) { camera::Phone().SetFile(views); s_fileSet = true; }
    s_reserve = 0;
    if (s_focused && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(PanelImGuiKey(), false) && !frame.offered.empty()) s_open = !s_open;
    // The video editor is drawn: the one fact the playback and this panel both read (Music settings takes the frame from it).
    const bool editor = replay.on && !frame.settings && frame.shown == PanelView::Editor;
    camera::Phone().SetEditing(editor);
    if (frame.settings) { if (DrawMusicSettings(music, frame.labWidth)) ShutSettings(); return; }
    if (!frame.shown) return;
    // What the panel's window takes of the screen's width, at the menu's unit as FitUnit asks.
    const float side = (PanelWidth + 2 * PanelMargin) * Scale();
    if (*frame.shown == PanelView::Music) { DrawMusicWindow(music, FitUnit(side)); return; }
    const auto settings = camera::Phone().Get();
    Keys(settings, replay);
    if (!editor) { DrawWindow(settings, replay, FitUnit(side), 0, music); return; }
    // The editor: the panel over the timeline, both at the unit the wider of the two fits the screen at. The row
    // and the timeline's height are measured here, before either window begins.
    const TimelineRow row = RowOf(settings, replay);
    const float unit = FitUnit((std::max)(side, RowNeed(row, Scale())));
    s_reserve = TimelineHeight(unit);
    DrawWindow(settings, replay, unit, s_reserve, music);
    DrawTimeline(settings, replay, row, unit, s_reserve);
}
void DrawCameraPanel(const PanelFrame& frame, const std::filesystem::path& directory, bool replayOn, const ReplaysView& replays,
                     std::function<void(replaytransport::Command)> send, const PanelMusic& music) {
    ReplayBar bar;
    bar.on = replayOn && replays.playback.armed;
    bar.paused = replays.playback.paused; bar.divisor = replays.playback.divisor; bar.lanes = replays.playback.lanes;
    bar.meter = replays.meterShown; bar.lanesKnown = replays.lanes != nullptr; bar.send = std::move(send);
    DrawCameraPanel(frame, directory / "camera-views.json", bar, music);
}
} }
