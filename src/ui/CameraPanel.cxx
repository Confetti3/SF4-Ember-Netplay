#include "CameraPanel.hxx"
#include "CameraPanelParts.hxx"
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
using namespace camerapanel;
namespace camerapanel { bool barMin = false; }
namespace {
bool s_open = false, s_fileSet = false;
// The mouse jog: while on, the mouse over the picture moves the camera. Holding Ctrl does the same without it.
bool s_mouse = false;
// The panel can shrink to its header row (and the timeline, camerapanel::barMin).
bool s_panelMin = false;
// How solid the panel and the timeline are; low, the picture shows through them.
float s_opacity = 0.9f;
float s_reserve = 0;
// The video editor is open over the replay this frame, shown or hidden by RS (camerapanel::EditorHidden).
bool s_editorOpen = false;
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
}  // namespace
ImGuiKey camerapanel::PanelImGuiKey() {
    switch (s_panelKey) {
    case 1: return ImGuiKey_End;
    case 2: return ImGuiKey_Pause;
    case 3: return ImGuiKey_F12;
    default: return ImGuiKey_Home;
    }
}
namespace {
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
}  // namespace
namespace camerapanel {
// The panel's sizes are design pixels: times the panel's unit they are the screen's. The unit is the replay
// controls' (ReplayPlaybackHud.hxx: the game's picture's, not the menu's scale) times the player's Interface size,
// and the panel's windows draw their text at it too (BeginPanelWindow), so a label and its button are one size
// whatever the display's scale. `need` is a width measured outside those windows, where text is the menu's size
// (Theme.hxx: Scale()): where the screen is narrower than that width comes to at the unit, the unit is the one it
// fits at.
float FitUnit(float need) { return (std::min)(ReplayHudScale() * InterfaceScale(), Scale() * ImGui::GetMainViewport()->Size.x / need); }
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
void Order(const nlohmann::json& body) { std::string error; camera::Phone().Order(body, error); }
PanelPadFocus& PadRows() { static PanelPadFocus rows; return rows; }
RowInput& PadRowInput() { static RowInput input; return input; }
bool NextRow() { return PadRows().Next(); }
void Light(bool lit) {
    if (!lit) return;
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), pad = ImGui::GetStyle().ItemInnerSpacing;
    ImGui::GetWindowDrawList()->AddRect(ImVec2(a.x - pad.x * .5f, a.y - pad.y * .5f), ImVec2(b.x + pad.x * .5f, b.y + pad.y * .5f), v2::Colors().accent,
        ImGui::GetStyle().FrameRounding, 0, (std::max)(2.f, ImGui::GetFontSize() / 9));
    if (PadRows().TakeMoved()) ImGui::SetScrollHereY(.5f);
}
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
    const bool row = NextRow();
    if (button.lit) ImGui::PushStyleColor(ImGuiCol_Button, v2::Colors().accent);
    ImGui::BeginDisabled(button.off);
    const bool pressed = ImGui::Button(button.label, ImVec2(width, 0));
    ImGui::EndDisabled();
    if (button.lit) ImGui::PopStyleColor();
    Light(row);
    if (MenuProbesActive()) ReportMenuText((std::string("camera-panel/") + button.label).c_str(), 0, 0, ButtonWidth(button.label), width);
    if (pressed || (row && !button.off && PadRowInput().press)) button.press();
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
float RowEnd() { return ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x; }
// Carries a control to the replay's playback, where it is listening.
std::function<void()> Send(const ReplayBar& bar, replaytransport::Command command) { return [&bar, command] { if (bar.send) bar.send(command); }; }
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
void RemoveKey(const camera::Settings& s) {
    switch (replaybar::DeleteOrUndo(s.selected, static_cast<int>(s.keys.size()), s.undoable)) {
    case replaybar::Removal::Delete: Order({{"delKey", s.selected}}); break;
    case replaybar::Removal::Undo: Order({{"undoKey", true}}); break;
    case replaybar::Removal::Nothing: break;
    }
}
}  // namespace camerapanel
namespace {
// Numpad and number-row keys: the arrows and letters are what keyboard players fight with.
const ImGuiKey ViewKeys[camera::ViewSlots] = {ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4};
struct EffectKey { ImGuiKey key; const char* id; const char* label; };
const EffectKey Effects[] = {{ImGuiKey_5, "push", "Push in"}, {ImGuiKey_6, "pull", "Pull out"}, {ImGuiKey_7, "orbit", "Orbit 360"},
    {ImGuiKey_8, "crash", "Crash zoom"}, {ImGuiKey_9, "vertigo", "Vertigo"}, {ImGuiKey_0, "dutch", "Dutch tilt"}};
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
// A section's header: true while the section is open; A on the pad's light opens or shuts it. The harness hears
// whether its label fits beside the arrow.
bool Header(const char* label, ImGuiTreeNodeFlags flags = 0) {
    const bool row = NextRow();
    if (row && PadRowInput().press)
        ImGui::SetNextItemOpen(ImGui::GetStateStorage()->GetInt(ImGui::GetID(label), (flags & ImGuiTreeNodeFlags_DefaultOpen) ? 1 : 0) == 0);
    const bool open = ImGui::CollapsingHeader(label, flags);
    Light(row);
    if (MenuProbesActive()) ReportMenuText((std::string("camera-panel/") + label).c_str(), 0, 0, ImGui::CalcTextSize(label, nullptr, true).x,
        ImGui::GetItemRectSize().x - ImGui::GetFontSize() - 4 * ImGui::GetStyle().FramePadding.x);
    return open;
}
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
// The camera's keys. The video editor's own (the replay bar, the shot keys) are CameraTimeline.cxx's EditorInput.
void Keys(const camera::Settings& now) {
    const auto& io = ImGui::GetIO();
    if (io.WantTextInput) return;
    HeldKeys(io.DeltaTime);
    Mouse();
    const bool ctrl = io.KeyCtrl;
    for (int i = 0; i < camera::ViewSlots; ++i)
        if (ImGui::IsKeyPressed(ViewKeys[i], false)) Order(ctrl ? nlohmann::json{{"saveView", i}} : nlohmann::json{{"goView", i}});
    if (!ctrl)
        for (const auto& e : Effects) if (ImGui::IsKeyPressed(e.key, false)) Order({{"effect", e.id}});
    // R resets: Home is the video editor's go to the start.
    if (ImGui::IsKeyPressed(ImGuiKey_R, false)) Order({{"reset", true}});
    if (ImGui::IsKeyPressed(ImGuiKey_Insert, false)) Order({{"free", !now.free}});
    if (ImGui::IsKeyPressed(ImGuiKey_M, false)) s_mouse = !s_mouse;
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
// Lit on the pad's rows, Left and Right move it a 72nd of its range at a time.
bool SliderRow(const char* label, const char* id, float& shown, float low, float high, const char* format) {
    const bool row = NextRow();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label); ImGui::SameLine(SliderColumn());
    ImGui::SetNextItemWidth(-1);
    bool moved = ImGui::SliderFloat(id, &shown, low, high, format);
    Light(row);
    if (row && PadRowInput().adjust) { shown = (std::max)(low, (std::min)(high, shown + PadRowInput().adjust * (high - low) / 72)); moved = true; }
    return moved;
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
        DrawFlow({{"Update key from sliders", nullptr, [&s] { Order({{"updateKey", s.selected}}); }}, {loc::T("camera.pad.delete_key"), nullptr, [&s] { RemoveKey(s); }}});
    }
    if (s.undoable) DrawFlow({{loc::T("camera.pad.undo_delete"), nullptr, [] { Order({{"undoKey", true}}); }}});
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
    const bool solidRow = NextRow(), shrinkRow = NextRow();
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
    Light(solidRow);
    if (solidRow && PadRowInput().adjust) s_opacity = (std::max)(25, (std::min)(100, solid + 5 * PadRowInput().adjust)) / 100.f;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("See-through: how solid the panel and the timeline are");
    ImGui::SameLine(shrinkAt);
    if (ImGui::SmallButton(shrink) || (shrinkRow && PadRowInput().press)) s_panelMin = !s_panelMin;
    Light(shrinkRow);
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
    DrawFlow({{"Reset camera  (R)", nullptr, [] { Order({{"reset", true}}); }},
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
    ImGui::TextWrapped("%s closes this panel. The slider at the top makes the panel and the timeline see-through.\n\nTimeline: scrubbing pauses the replay. Drag the bar to jump (back to where the video editor opened). Click a diamond to pick it, drag to move it. Wheel over the bar scrubs (Shift: 10). Home and End go to the start and the end (unless one is the key of this panel), [ and ] to the previous and next mark (a key, the start, the end), comma or Left steps back, Right steps on, Space plays or pauses, K adds a key, Delete deletes the picked key, Ctrl+Z brings it back, H hides the editor.\n\nPad: LT start, LB previous mark, D-pad left and right a frame, X play or pause, RB next mark, RT end, RS hide, A add key, Y delete key, Up the panel's rows (B back).\n\nMouse (jog on, or hold Ctrl) on the picture: drag orbits, middle/right/Shift drag pans, wheel zooms. Keypad 4/6/8/2 orbit and tilt, Shift pans, +/- or PgUp/PgDn zoom, 7/9 roll, Alt slower. R resets the camera, Insert frees it.", netplay::PanelKeyName(s_panelKey));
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
bool CameraEditorShown() { return s_editorOpen; }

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
    if (editor && !s_editorOpen) EditorOpened(replay);
    s_editorOpen = editor;
    PadRowInput() = {};
    if (frame.settings) { if (DrawMusicSettings(music, frame.labWidth)) ShutSettings(); return; }
    if (!frame.shown) return;
    // What the panel's window takes of the screen's width, at the menu's unit as FitUnit asks.
    const float side = (PanelWidth + 2 * PanelMargin) * Scale();
    if (*frame.shown == PanelView::Music) { DrawMusicWindow(music, FitUnit(side)); return; }
    const auto settings = camera::Phone().Get();
    Keys(settings);
    if (!editor) { PadRows().Begin(false); DrawWindow(settings, replay, FitUnit(side), 0, music); PadRows().End(); return; }
    // The editor's pad and keys first: the replay bar acts, and the pad's rows hear what to light and press.
    EditorInput(settings, replay, s_focused);
    // The editor: the panel over the timeline, both at the unit the wider of the two fits the screen at. The row
    // and the timeline's height are measured here, before either window begins.
    const TimelineRow row = RowOf(settings, replay);
    const float unit = FitUnit((std::max)(side, RowNeed(row, Scale())));
    if (EditorHidden()) { DrawHiddenHint(unit); return; }
    s_reserve = TimelineHeight(unit);
    // The pad lights the panel's rows (then the timeline's buttons) only while it is on them.
    PadRows().Begin(s_focused && PadFocus() == replaybar::Focus::Panel);
    DrawWindow(settings, replay, unit, s_reserve, music);
    DrawTimeline(settings, replay, row, unit, s_reserve);
    PadRows().End();
}
void DrawCameraPanel(const PanelFrame& frame, const std::filesystem::path& directory, bool replayOn, const ReplaysView& replays,
                     std::function<void(replaytransport::Command)> send, const PanelMusic& music) {
    ReplayBar bar;
    bar.on = replayOn && replays.playback.armed;
    bar.paused = replays.playback.paused; bar.divisor = replays.playback.divisor; bar.lanes = replays.playback.lanes;
    bar.meter = replays.meterShown; bar.lanesKnown = replays.lanes != nullptr; bar.send = std::move(send);
    bar.padHeld = replays.playback.padHeld; bar.round = replays.playback.round;
    for (int round = 0; round < replaytransport::kRounds; ++round) bar.roundFrames[round] = static_cast<int>(replays.playback.roundFrames[round]);
    DrawCameraPanel(frame, directory / "camera-views.json", bar, music);
}
} }
