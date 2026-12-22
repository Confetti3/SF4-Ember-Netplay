#include "CameraPanelParts.hxx"
#include "GameMenu.hxx"
#include "ReplayBarDraw.hxx"
#include "MenuProbes.hxx"
#include "Theme.hxx"
#include "V2.hxx"
#include "../common/Localization.hxx"
#include <imgui.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

// The video editor's timeline under a replay: the replay bar at the left of its first row (ReplayBarInput.hxx), the
// place in the round, the shot's buttons at the right; the rounds; the round's bar with the shot keys and the
// playhead; the keys' prompts. And the editor's keys (EditorInput). The editor takes the mouse and the keyboard; the
// pad plays the replay's own controls, which stand down while the editor is open (ReplayTransport.hxx: PadModeOf).
namespace sf4e { namespace ui { namespace camerapanel {
namespace {
// What a button or key of the editor asks for: the bar's seven, in the order it draws them, then the rest.
enum class Action { Start, PrevMark, StepBack, PlayPause, StepForward, NextMark, End, ToggleBar, AddKey, DeleteKey, FreeCamera };
// H hid the editor, and since when.
bool s_hidden = false;
double s_hiddenAt = 0;

// One of the bar's seven: what it does, its icon, its key's name and its name for the tooltip.
struct BarControl { Action action; replaybar::Icon icon; const char* key; const char* name; };
const BarControl BarControls[] = {{Action::Start, replaybar::Icon::Start, "Home", "camera.bar.start"},
    {Action::PrevMark, replaybar::Icon::Previous, "[", "camera.bar.previous"}, {Action::StepBack, replaybar::Icon::Back, ",", "camera.bar.back"},
    {Action::PlayPause, replaybar::Icon::PlayPause, "Space", "replays.controls.play"}, {Action::StepForward, replaybar::Icon::Forward, "F2", "camera.bar.forward"},
    {Action::NextMark, replaybar::Icon::Next, "]", "camera.bar.next"}, {Action::End, replaybar::Icon::End, "End", "camera.bar.end"}};
// The bar's buttons, in design pixels: each an icon beside its key.
constexpr float BarButtonWidth = 60, BarButtonHeight = 34, PromptSize = 22;
// The rounds over the bar, the bar, how far the playhead's line reaches past it, and the prompts' line.
constexpr float RoundsHeight = 12, BarHeight = 44, PlayheadReach = 4, LegendHeight = 22;

const char* BarName(const BarControl& control, bool paused) {
    if (control.action == Action::PlayPause) return loc::T(paused ? "replays.controls.play" : "replays.controls.pause");
    return loc::T(control.name);
}
// What the bar's buttons take across, `gap` apart.
float BarWidth(float unit, float gap) { const float n = static_cast<float>(std::size(BarControls)); return n * BarButtonWidth * unit + (n - 1) * gap; }

// A jump that lands on a key picks it (or leaves one), so Delete deletes what the playhead is on.
void Pick(int key) { Order({{"selectKey", key >= 0 ? nlohmann::json(key) : nlohmann::json()}}); }
std::vector<int> KeyFrames(const camera::Settings& s) {
    std::vector<int> frames;
    for (const auto& k : s.keys) frames.push_back(k.frame);
    return frames;
}
// Does what the bar or a key asks for.
void Act(Action action, const camera::Settings& s, const ReplayBar& bar) {
    camera::Control& phone = camera::Phone();
    int round = 0, goal = 0;
    // From where a jump is already going, so quick presses add up.
    const int from = phone.Goal(round, goal) ? goal : (std::max)(phone.Frame(), 0);
    const int total = phone.Total(), floor = phone.Floor();
    const auto keys = KeyFrames(s);
    const auto mark = [&](int to) { Jump(bar, to); Pick(replaybar::KeyAt(to, keys)); };
    switch (action) {
    case Action::Start: mark(floor); break;
    case Action::PrevMark: mark(replaybar::PrevMark(from, keys, floor, total)); break;
    case Action::StepBack: StepBack(bar, 1); break;
    case Action::PlayPause: if (bar.send) bar.send(replaytransport::Command::TogglePause); break;
    case Action::StepForward: if (bar.send) bar.send(replaytransport::Command::Step); break;
    case Action::NextMark: mark(replaybar::NextMark(from, keys, floor, total)); break;
    case Action::End: mark((std::max)(total - 1, 0)); break;
    case Action::ToggleBar: s_hidden = !s_hidden; s_hiddenAt = ImGui::GetTime(); break;
    case Action::AddKey: Order({{"addKey", {{"at", camera::OffsetsJson(s.live)}, {"ease", 1}}}}); break;
    case Action::DeleteKey: RemoveKey(s); break;
    case Action::FreeCamera: Order({{"free", !s.free}}); break;
    }
}

// The bar's seven buttons, an icon and its key each; the pointer presses them.
void DrawBarButtons(const camera::Settings& s, const ReplayBar& bar, float unit) {
    const auto& c = v2::Colors();
    auto* d = ImGui::GetWindowDrawList();
    for (std::size_t i = 0; i < std::size(BarControls); ++i) {
        const auto& b = BarControls[i];
        if (i) ImGui::SameLine();
        ImGui::PushID(static_cast<int>(i));
        const bool pressed = ImGui::InvisibleButton("##bar", ImVec2(BarButtonWidth * unit, BarButtonHeight * unit));
        ImGui::PopID();
        const ImVec2 a = ImGui::GetItemRectMin(), z = ImGui::GetItemRectMax();
        const bool lit = b.action == Action::PlayPause && !bar.paused;
        d->AddRectFilled(a, z, ImGui::IsItemActive() ? c.accent : ImGui::IsItemHovered() ? c.hover : lit ? c.header : c.button, 3 * unit);
        replaybar::DrawIcon(d, b.icon, ImVec2(a.x + 18 * unit, (a.y + z.y) * .5f), 8 * unit, bar.paused, c.text);
        replaybar::DrawKeyCap(d, b.key, ImVec2(a.x + 32 * unit, (a.y + z.y - PromptSize * unit) * .5f), PromptSize * unit, c.muted);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", BarName(b, bar.paused));
        if (pressed) Act(b.action, s, bar);
    }
}
// The rounds of the replay as a strip of their lengths, the one playing in the accent, each named.
void DrawRounds(const ReplayBar& bar, float unit) {
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = RoundsHeight * unit;
    ImGui::Dummy(ImVec2(w, h));
    replaybar::DrawRounds(ImGui::GetWindowDrawList(), p0, w, h, bar.roundFrames, replaytransport::kRounds, bar.round, -1, unit);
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
// The prompts under the bar for what the keys do besides the bar: add, delete (or bring back) a key, the free
// camera, hide.
void DrawLegend(const camera::Settings& s, float unit) {
    struct Prompt { const char* key; const char* label; };
    const bool picked = s.selected >= 0 && s.selected < static_cast<int>(s.keys.size());
    std::vector<Prompt> prompts{{"K", "camera.pad.add_key"}};
    if (picked) prompts.push_back({"Del", "camera.pad.delete_key"});
    else if (s.undoable) prompts.push_back({"Ctrl+Z", "camera.pad.undo_delete"});
    prompts.push_back({"Ins", "camera.pad.free_camera"});
    prompts.push_back({"H", "camera.bar.hide"});
    const auto& c = v2::Colors();
    auto* d = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float h = LegendHeight * unit, size = h * .9f, font = h * .7f, room = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(room, h));
    float x = p0.x;
    for (const auto& p : prompts) {
        x += replaybar::DrawKeyCap(d, p.key, ImVec2(x, p0.y + (h - size) * .5f), size, c.muted) + 4 * unit;
        const char* label = loc::T(p.label);
        d->AddText(ImGui::GetFont(), font, ImVec2(x, p0.y + (h - font) * .5f), c.muted, label);
        x += ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0, label).x + 16 * unit;
    }
    if (MenuProbesActive()) ReportMenuText("camera-timeline/prompts", 0, 0, x - p0.x, room);
}
std::string PlaceAt(int round, int frame, int total) {
    char text[64]; std::snprintf(text, sizeof text, "  f %d / %d  %.1f s", frame, total, frame / 60.f);
    return "  " + loc::Tf("replays.controls.round", round + 1) + text;
}
std::string PlaceGoing(int goal) { char text[48]; std::snprintf(text, sizeof text, "   Playing to frame %d", goal); return text; }
}  // namespace

bool EditorHidden() { return s_hidden; }
void EditorOpened() { s_hidden = false; }

void EditorInput(const camera::Settings& s, const ReplayBar& bar, bool keys) {
    const auto& io = ImGui::GetIO();
    if (!keys || io.WantTextInput) return;
    std::vector<Action> asked;
    struct KeyAction { ImGuiKey key; Action action; };
    static const KeyAction KeyActions[] = {{ImGuiKey_Home, Action::Start}, {ImGuiKey_LeftBracket, Action::PrevMark}, {ImGuiKey_Space, Action::PlayPause},
        {ImGuiKey_RightBracket, Action::NextMark}, {ImGuiKey_End, Action::End}, {ImGuiKey_H, Action::ToggleBar}, {ImGuiKey_K, Action::AddKey}, {ImGuiKey_Delete, Action::DeleteKey}};
    // Home or End is the panel's when the player made it the panel's key (Settings > Accessibility > Help).
    for (const auto& k : KeyActions) if (k.key != PanelImGuiKey() && ImGui::IsKeyPressed(k.key, false) && !io.KeyCtrl) asked.push_back(k.action);
    // Held, the comma and Left step back again after 300 ms, ten times a second, and Right steps on (F2 is the
    // replay controls' own step); the wheel over the timeline scrubs too.
    for (ImGuiKey back : {ImGuiKey_Comma, ImGuiKey_LeftArrow})
        for (int steps = ImGui::GetKeyPressedAmount(back, .3f, .1f); steps > 0; --steps) asked.push_back(Action::StepBack);
    for (int steps = ImGui::GetKeyPressedAmount(ImGuiKey_RightArrow, .3f, .1f); steps > 0; --steps) asked.push_back(Action::StepForward);
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false) && s.undoable) Order({{"undoKey", true}});
    // The editor hidden, only the bar's own controls and H act.
    for (const Action action : asked) {
        if (s_hidden && action != Action::ToggleBar && action > Action::End) continue;
        Act(action, s, bar);
    }
}

TimelineRow RowOf(const camera::Settings& s, const ReplayBar& bar) {
    camera::Control& phone = camera::Phone();
    TimelineRow row;
    row.total = (std::max)(phone.Total(), 1);
    const int frame = (std::max)(phone.Frame(), 0);
    row.shot = {Toggle(s.loop, "Loop: on", "Loop: off", [&s] { Order({{"loop", !s.loop}}); }),
        Toggle(s.dolly, "Follow: on", "Follow: off", [&s] { Order({{"dolly", !s.dolly}}); }),
        {"Add key  (K)", nullptr, [&s] { Order({{"addKey", {{"at", camera::OffsetsJson(s.live)}, {"ease", 1}}}}); }},
        Toggle(barMin, "^##bmin", "v##bmin", [] { barMin = !barMin; })};
    int round = 0, goal = 0;
    row.going = phone.GetSeek() != camera::Seek::None;
    if (row.going) phone.Goal(round, goal);
    row.place = row.going ? PlaceGoing(goal) : PlaceAt(bar.round, frame, row.total);
    return row;
}
// The place is measured at the menu's size with each digit an 8 and one 8 spare: drawn smaller, each glyph's width is
// rounded at that size, and the text came out a few pixels wider than its share (640x720 at 150%).
float RowNeed(const TimelineRow& row, float unit) {
    const auto widest = [](std::string text) { for (char& ch : text) if (ch >= '0' && ch <= '9') ch = '8'; text += '8'; return ImGui::CalcTextSize(text.c_str()).x; };
    const float gap = ItemGap * unit, place = (std::max)(widest(PlaceAt(8, row.total, row.total)), widest(PlaceGoing(row.total)));
    return 2 * TimelineLook.padding.x * unit + BarWidth(unit, gap) + gap + place + gap + RunWidth(row.shot, gap);
}
float TimelineHeight(float unit) {
    const float row = (std::max)(ImGui::GetFrameHeight() * unit / Scale(), BarButtonHeight * unit);
    return 2 * TimelineLook.padding.y * unit + row + (barMin ? 0 : (RowGap + RoundsHeight + RowGap + BarHeight + RowGap + LegendHeight) * unit);
}
void DrawTimeline(const camera::Settings& s, const ReplayBar& bar, const TimelineRow& row, float unit, float height) {
    const auto* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x, vp->Pos.y + vp->Size.y - height));
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x, height));
    if (BeginPanelWindow("##cameratimeline", TimelineLook, ImGuiWindowFlags_NoScrollbar, unit)) {
        const float shot = RowEnd() - RunWidth(row.shot, ImGui::GetStyle().ItemSpacing.x);
        DrawBarButtons(s, bar, unit);
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, row.going ? v2::Colors().accent : v2::Colors().text);
        ImGui::TextUnformatted(row.place.c_str());
        ImGui::PopStyleColor();
        // The place ends where the shot's buttons begin, at the latest.
        if (MenuProbesActive()) ReportMenuText("camera-timeline/place", 0, 0, ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x, shot);
        ImGui::SameLine(shot);
        DrawRun(row.shot);
        if (!barMin) {
            DrawRounds(bar, unit);
            DrawBar(s, bar, row.total, unit);
            DrawLegend(s, unit);
        }
    }
    EndPanelWindow();
}
void DrawHiddenHint(float unit) {
    const float since = static_cast<float>(ImGui::GetTime() - s_hiddenAt);
    if (since < 0 || since > 3) return;
    const auto* vp = ImGui::GetMainViewport();
    const float h = LegendHeight * unit, size = h * .9f, font = h * .7f;
    const char* label = loc::T("camera.bar.show");
    const float w = size + 4 * unit + ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0, label).x + 16 * unit;
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * .5f, vp->Pos.y + vp->Size.y - h - 24 * unit), ImGuiCond_Always, ImVec2(.5f, 0));
    ImGui::SetNextWindowSize(ImVec2(w, h + 8 * unit));
    ImGui::SetNextWindowBgAlpha(.8f * (std::min)(1.f, 3 - since));
    constexpr ImGuiWindowFlags passive = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##cameraeditorhidden", nullptr, passive)) {
        auto* d = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos();
        const float x = p.x + 8 * unit + replaybar::DrawKeyCap(d, "H", ImVec2(p.x + 8 * unit, p.y + 4 * unit + (h - size) * .5f), size, v2::Colors().text) + 4 * unit;
        d->AddText(ImGui::GetFont(), font, ImVec2(x, p.y + 4 * unit + (h - font) * .5f), v2::Colors().text, label);
    }
    ImGui::End();
}
} } }
