#include "CameraPanelParts.hxx"
#include "GameMenu.hxx"
#include "MenuGlyphs.hxx"
#include "MenuProbes.hxx"
#include "Theme.hxx"
#include "V2.hxx"
#include "../common/Localization.hxx"
#include "../common/PadKind.hxx"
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
// playhead; the prompts. And the editor's pad and keys (EditorInput).
namespace sf4e { namespace ui { namespace camerapanel {
namespace {
using replaybar::Action;
// What the pad moves, the editor hidden (RS, H) and since when, and the pad's reader.
replaybar::Focus s_focus = replaybar::Focus::Timeline;
bool s_hidden = false;
double s_hiddenAt = 0;
replaybar::BarPad s_pad;
// The prompts are the pad's after a pad press, the keyboard's after one of the editor's keys.
bool s_padPrompts = false;
bool PadPrompts() { return s_padPrompts; }

// One of the bar's seven: what it does, its keyboard key's name (the pad's glyph is in replaybar::Transport) and
// its name for the tooltip.
struct BarControl { Action action; const char* key; const char* name; };
const BarControl BarControls[] = {{Action::Start, "Home", "camera.bar.start"}, {Action::PrevMark, "[", "camera.bar.previous"},
    {Action::StepBack, ",", "camera.bar.back"}, {Action::PlayPause, "Space", "replays.controls.play"}, {Action::StepForward, "F2", "camera.bar.forward"},
    {Action::NextMark, "]", "camera.bar.next"}, {Action::End, "End", "camera.bar.end"}};
// The bar's buttons, in design pixels: each an icon beside its prompt.
constexpr float BarButtonWidth = 60, BarButtonHeight = 34, PromptSize = 22;
// The rounds over the bar, the bar, how far the playhead's line reaches past it, and the prompts' line.
constexpr float RoundsHeight = 12, BarHeight = 44, PlayheadReach = 4, LegendHeight = 22;

const char* BarName(Action action, bool paused) {
    if (action == Action::PlayPause) return loc::T(paused ? "replays.controls.play" : "replays.controls.pause");
    for (const auto& c : BarControls) if (c.action == action) return loc::T(c.name);
    return "";
}
const char* BarKey(Action action) {
    for (const auto& c : BarControls) if (c.action == action) return c.key;
    return "";
}
// A key's name on a small cap, `size` high, its left at `at`; its width.
float DrawKeyCap(ImDrawList* d, const char* key, ImVec2 at, float size, ImU32 color) {
    const float font = size * .55f, w = (std::max)(size, ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0, key).x + size * .5f);
    d->AddRect(at, ImVec2(at.x + w, at.y + size), color, size * .2f, 0, (std::max)(1.f, size / 16));
    const ImVec2 text = ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0, key);
    d->AddText(ImGui::GetFont(), font, ImVec2(at.x + (w - text.x) * .5f, at.y + (size - text.y) * .5f), color, key);
    return w;
}
// The prompt for a control: the pad's own glyph (MenuGlyphs.hxx), or the keyboard's key; its width.
float DrawPrompt(ImDrawList* d, const char* glyph, const char* key, ImVec2 at, float size, ImU32 color) {
    if (PadPrompts() && glyph) { DrawPromptGlyph(d, glyph, at, size, MenuArt(), size / 32); return size; }
    return DrawKeyCap(d, key, at, size, color);
}
// The bar's icons, drawn in a square `r` from its centre: bars and triangles, as a player's transport draws them.
void Triangle(ImDrawList* d, ImVec2 c, float r, bool right, ImU32 color) {
    const float x = right ? r : -r;
    d->AddTriangleFilled(ImVec2(c.x - x * .5f, c.y - r * .6f), ImVec2(c.x + x * .5f, c.y), ImVec2(c.x - x * .5f, c.y + r * .6f), color);
}
void Stroke(ImDrawList* d, ImVec2 c, float dx, float r, ImU32 color) { d->AddRectFilled(ImVec2(c.x + dx - r * .1f, c.y - r * .6f), ImVec2(c.x + dx + r * .1f, c.y + r * .6f), color); }
void DrawIcon(ImDrawList* d, Action action, ImVec2 c, float r, bool paused, ImU32 color) {
    switch (action) {
    case Action::Start: Stroke(d, c, -r * .75f, r, color); Triangle(d, ImVec2(c.x - r * .15f, c.y), r, false, color); Triangle(d, ImVec2(c.x + r * .45f, c.y), r, false, color); break;
    case Action::PrevMark: Triangle(d, ImVec2(c.x - r * .3f, c.y), r, false, color); Triangle(d, ImVec2(c.x + r * .3f, c.y), r, false, color); break;
    case Action::StepBack: Triangle(d, ImVec2(c.x - r * .1f, c.y), r, false, color); Stroke(d, c, r * .5f, r, color); break;
    case Action::PlayPause:
        if (paused) Triangle(d, ImVec2(c.x + r * .1f, c.y), r * 1.2f, true, color);
        else { Stroke(d, c, -r * .3f, r * 1.2f, color); Stroke(d, c, r * .3f, r * 1.2f, color); }
        break;
    case Action::StepForward: Stroke(d, c, -r * .5f, r, color); Triangle(d, ImVec2(c.x + r * .1f, c.y), r, true, color); break;
    case Action::NextMark: Triangle(d, ImVec2(c.x - r * .3f, c.y), r, true, color); Triangle(d, ImVec2(c.x + r * .3f, c.y), r, true, color); break;
    case Action::End: Triangle(d, ImVec2(c.x - r * .45f, c.y), r, true, color); Triangle(d, ImVec2(c.x + r * .15f, c.y), r, true, color); Stroke(d, c, r * .75f, r, color); break;
    default: break;
    }
}
// What the bar's buttons take across, `gap` apart.
float BarWidth(float unit, float gap) { const float n = static_cast<float>(std::size(replaybar::Transport)); return n * BarButtonWidth * unit + (n - 1) * gap; }

// The pad's light lands on a key (or leaves one) as a jump lands on a mark, so Y deletes what the playhead is on.
void Pick(int key) { Order({{"selectKey", key >= 0 ? nlohmann::json(key) : nlohmann::json()}}); }
std::vector<int> KeyFrames(const camera::Settings& s) {
    std::vector<int> frames;
    for (const auto& k : s.keys) frames.push_back(k.frame);
    return frames;
}
// Does what the bar, a key or a pad button asks for.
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
    case Action::Panel: s_focus = replaybar::Focus::Panel; break;
    case Action::Timeline: s_focus = replaybar::Focus::Timeline; break;
    case Action::RowUp: PadRows().Move(-1); break;
    case Action::RowDown: PadRows().Move(1); break;
    case Action::RowLeft: --PadRowInput().adjust; break;
    case Action::RowRight: ++PadRowInput().adjust; break;
    case Action::RowPress: PadRowInput().press = true; break;
    }
}

// The bar's seven buttons, an icon and its prompt each; the pointer presses them too.
void DrawBarButtons(const camera::Settings& s, const ReplayBar& bar, float unit) {
    const auto& c = v2::Colors();
    auto* d = ImGui::GetWindowDrawList();
    for (std::size_t i = 0; i < std::size(replaybar::Transport); ++i) {
        const auto& b = replaybar::Transport[i];
        if (i) ImGui::SameLine();
        ImGui::PushID(static_cast<int>(i));
        const bool pressed = ImGui::InvisibleButton("##bar", ImVec2(BarButtonWidth * unit, BarButtonHeight * unit));
        ImGui::PopID();
        const ImVec2 a = ImGui::GetItemRectMin(), z = ImGui::GetItemRectMax();
        const bool lit = b.action == Action::PlayPause && !bar.paused;
        d->AddRectFilled(a, z, ImGui::IsItemActive() ? c.accent : ImGui::IsItemHovered() ? c.hover : lit ? c.header : c.button, 3 * unit);
        DrawIcon(d, b.action, ImVec2(a.x + 18 * unit, (a.y + z.y) * .5f), 8 * unit, bar.paused, c.text);
        DrawPrompt(d, b.glyph, BarKey(b.action), ImVec2(a.x + 32 * unit, (a.y + z.y - PromptSize * unit) * .5f), PromptSize * unit, c.muted);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", BarName(b.action, bar.paused));
        if (pressed) Act(b.action, s, bar);
    }
}
// The rounds of the replay as a strip of their lengths, the one playing in the accent, each named.
void DrawRounds(const ReplayBar& bar, float unit) {
    const auto& c = v2::Colors();
    auto* d = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = RoundsHeight * unit, gap = 4 * unit;
    ImGui::Dummy(ImVec2(w, h));
    int count = 0, sum = 0;
    for (int f : bar.roundFrames) { if (f <= 0) break; ++count; sum += f; }
    if (count == 0 || sum <= 0) return;
    const float room = w - gap * static_cast<float>(count - 1);
    float x = p0.x;
    for (int r = 0; r < count; ++r) {
        const float rw = room * static_cast<float>(bar.roundFrames[r]) / static_cast<float>(sum);
        const bool now = r == bar.round;
        d->AddRectFilled(ImVec2(x, p0.y + h * .35f), ImVec2(x + rw, p0.y + h), now ? c.accent : v2::color::Alpha(c.border, .8f), 2 * unit);
        const std::string name = loc::Tf("replays.controls.round", r + 1);
        const float font = h * .9f, text = ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0, name.c_str()).x;
        if (text + 4 * unit < rw) d->AddText(ImGui::GetFont(), font, ImVec2(x + 3 * unit, p0.y - h * .25f), now ? c.text : c.muted, name.c_str());
        x += rw + gap;
    }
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
// The prompts under the bar for what the pad (or the keys) does besides the bar: on the timeline add, delete (or
// bring back) a key, the panel, hide; on the panel's rows move, press, back to the timeline.
void DrawLegend(const camera::Settings& s, float unit) {
    struct Prompt { Action action; const char* key; const char* label; };
    const bool picked = s.selected >= 0 && s.selected < static_cast<int>(s.keys.size());
    const char* removal = picked ? "camera.pad.delete_key" : s.undoable ? "camera.pad.undo_delete" : nullptr;
    std::vector<Prompt> prompts;
    if (s_focus == replaybar::Focus::Timeline) {
        prompts.push_back({Action::AddKey, "K", "camera.pad.add_key"});
        if (removal) prompts.push_back({Action::DeleteKey, picked ? "Del" : "Ctrl+Z", removal});
        if (PadPrompts()) prompts.push_back({Action::Panel, "", "camera.pad.panel"});
    } else {
        prompts.push_back({Action::RowDown, "", "camera.pad.move"});
        prompts.push_back({Action::RowPress, "", "camera.pad.press"});
        prompts.push_back({Action::Timeline, "", "camera.pad.timeline"});
    }
    prompts.push_back({Action::FreeCamera, "Ins", "camera.pad.free_camera"});
    prompts.push_back({Action::ToggleBar, "H", "camera.bar.hide"});
    const auto& c = v2::Colors();
    auto* d = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float h = LegendHeight * unit, size = h * .9f, font = h * .7f, room = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(room, h));
    float x = p0.x;
    for (const auto& p : prompts) {
        const char* glyph = replaybar::GlyphOf(p.action, s_focus);
        if (!PadPrompts() && !*p.key) continue;
        x += DrawPrompt(d, glyph, p.key, ImVec2(x, p0.y + (h - size) * .5f), size, c.muted) + 4 * unit;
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

replaybar::Focus PadFocus() { return s_focus; }
bool EditorHidden() { return s_hidden; }
void EditorOpened(const ReplayBar& bar) {
    s_focus = replaybar::Focus::Timeline; s_hidden = false;
    s_pad.Reset(bar.padHeld); PadRows().Reset();
    if (MenuPromptDevice() != input::PadKeyboard) s_padPrompts = true;
}

void EditorInput(const camera::Settings& s, const ReplayBar& bar, bool pad) {
    std::vector<Action> asked;
    if (pad) {
        asked = s_pad.Read(bar.padHeld, ImGui::GetTime(), s_hidden ? replaybar::Focus::Timeline : s_focus);
        if (bar.padHeld) s_padPrompts = true;
    } else s_pad.Reset(bar.padHeld);
    const auto& io = ImGui::GetIO();
    if (pad && !io.WantTextInput) {
        const std::size_t padAsked = asked.size();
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
        if (asked.size() > padAsked || (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false))) s_padPrompts = false;
    }
    // The editor hidden, only the bar's own controls and RS (or H) act.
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
        const float x = p.x + 8 * unit + DrawPrompt(d, "RS", "H", ImVec2(p.x + 8 * unit, p.y + 4 * unit + (h - size) * .5f), size, v2::Colors().text) + 4 * unit;
        d->AddText(ImGui::GetFont(), font, ImVec2(x, p.y + 4 * unit + (h - font) * .5f), v2::Colors().text, label);
    }
    ImGui::End();
}
} } }
