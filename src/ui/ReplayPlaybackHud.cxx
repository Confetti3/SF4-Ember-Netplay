#include "ReplayPlaybackHud.hxx"
#include "CameraPanel.hxx"
#include "GameMenu.hxx"
#include "ReplaysView.hxx"
#include "MenuGlyphs.hxx"
#include "Theme.hxx"
#include "TrainingPanel.hxx"
#include "V2.hxx"
#include "../common/Localization.hxx"
#include "../common/ReplayTransport.hxx"
#include <imgui.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <initializer_list>
#include <string>
#include <vector>

// The replay controls' strip and input lanes (ReplayPlaybackHud.hxx).
namespace sf4e { namespace ui {
void ReplayHudFeed::Fill(ReplayHudView& view, const ReplaysView& replays, bool keys, double now) {
    const auto& playback = replays.playback;
    if (!keys) { takenAt_ = refusedAt_ = -1; }
    else {
        if (playback.taken != takenSeen_) takenAt_ = now;
        if (playback.refused != refusedSeen_) refusedAt_ = now;
    }
    takenSeen_ = playback.taken; refusedSeen_ = playback.refused;
    view.shown = keys;
    view.meter = replays.meterShown;
    view.armed = playback.armed; view.paused = playback.paused; view.divisor = playback.divisor;
    view.takeover = playback.takeover; view.plan = playback.plan;
    view.countInLeft = playback.countInLeft; view.countInTotal = playback.countInTotal;
    view.picker = playback.picker; view.pickerSide = playback.pickerSide;
    view.round = playback.round; view.cursor = playback.cursor;
    for (int r = 0; r < replaytransport::kRounds; ++r) view.roundFrames[r] = static_cast<int>(playback.roundFrames[r]);
    view.pad = playback.device == replaytransport::Device::Pad;
    view.inputsKnown = replays.lanes != nullptr;
    // A takeover's round that is over waits on the strip's Retry, so it stays.
    const bool held = playback.paused || playback.takeover == takeover::Phase::RoundOver;
    // RS hid the bar while the replay plays; a takeover's own controls show whatever it says.
    const bool hidden = CameraEditorShown() || (playback.barHidden && playback.takeover == takeover::Phase::Off);
    view.stripAlpha = hidden ? 0.f : replaytransport::StripAlpha(held, playback.divisor, takenAt_ < 0 ? -1 : now - takenAt_);
    view.unavailable = refusedAt_ >= 0 && now - refusedAt_ < replaytransport::kChipSeconds;
    view.lanes = keys && playback.lanes && replays.lanes && playback.FileInputs();
    std::uint32_t played = 0;
    if (view.lanes && replaylane::PlayedFrame(playback.cursor, played))
        for (int side = 0; side < 2; ++side)
            view.rowCount[side] = replaylane::Rows(*replays.lanes, side, playback.round, played, view.rows[side]);
}
namespace {
constexpr ImGuiWindowFlags Passive = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus;
// The strip's height (while the replay plays, with the rounds over the bar
// and the hint line under it; while the player has a fighter), and how far its
// bottom edge sits above the screen's (the Playback board), in pixels at
// ReplayHudScale 1. The hint line fits in the height the strip had without it,
// so the chip under it still has room in a 720p window.
constexpr float StripHeight = 82, TakeoverStripHeight = 68, StripLift = 64;
// The takeover count-in circle's radius at ReplayHudScale 1.
constexpr float CountInRadius = 40;
// The bar's rounds and the gap under them, its buttons and the prompt on each; the hint line's text and the room it takes.
constexpr float RoundsHeight = 12, RoundsGap = 4, BarButtonWidth = 62, BarPrompt = 22, HintText = 12, HintHeight = 18, HintGlyph = 15, ControlGlyph = 16;
float HeightOf(const ReplayHudView& view) { return view.takeover == takeover::Phase::Off ? StripHeight : TakeoverStripHeight; }
ImU32 Faded(ImU32 color, float alpha) {
    const float a = static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) * alpha;
    return (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a) << IM_COL32_A_SHIFT);
}
float TextWidth(float size, const std::string& text) { return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x; }
// A button of the passive strip or picker under the pointer: the pointer is the
// overlay's there, and a left click on it is a press. The windows take no input
// themselves, so they never take the keyboard or the pad from the game.
bool Pressed(ImVec2 from, ImVec2 to, ReplayHudInput& input) {
    if (!ImGui::IsMouseHoveringRect(from, to, false)) return false;
    input.pointer = true;
    return ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}
// An arrow for the held direction, screen-relative as the replay records it;
// a dot when no direction is held.
void DrawDirection(ImDrawList* d, ImVec2 c, float r, unsigned held, ImU32 color, ImU32 idle) {
    float dx = static_cast<float>(((held & replayinputs::Right) ? 1 : 0) - ((held & replayinputs::Left) ? 1 : 0));
    float dy = static_cast<float>(((held & replayinputs::Down) ? 1 : 0) - ((held & replayinputs::Up) ? 1 : 0));
    if (!dx && !dy) { d->AddCircleFilled(c, r * .22f, idle); return; }
    const float length = std::sqrt(dx * dx + dy * dy); dx /= length; dy /= length;
    const ImVec2 tip(c.x + dx * r * .85f, c.y + dy * r * .85f), tail(c.x - dx * r * .7f, c.y - dy * r * .7f);
    const ImVec2 base(tip.x - dx * r * .6f, tip.y - dy * r * .6f);
    d->AddLine(tail, base, color, (std::max)(1.5f, r * .24f));
    d->AddTriangleFilled(tip, ImVec2(base.x - dy * r * .5f, base.y + dx * r * .5f), ImVec2(base.x + dy * r * .5f, base.y - dx * r * .5f), color);
}
std::string SpeedWord(int divisor) {
    return loc::T(divisor == 4 ? "replays.controls.speed_quarter" : divisor == 2 ? "replays.controls.speed_half" : "replays.controls.speed_full");
}
const char* OtherWord(takeover::Other other) {
    switch (other) {
    case takeover::Other::Stand: return "replays.takeover.other_stand";
    case takeover::Other::Block: return "replays.takeover.other_block";
    case takeover::Other::LowBlock: return "replays.takeover.other_low";
    case takeover::Other::FollowReplay: break;
    }
    return "replays.takeover.other_follow";
}
// The strip's other control while the replay plays: Hide. RS hides the bar; the keyboard has no key for it (the
// Replay tab has it), so it shows after a pad press only.
std::vector<StripControl> PlaybackControls(const ReplayHudView& view) {
    if (!view.pad) return {};
    return {{std::string(), loc::T("camera.bar.hide"), false, false, replaytransport::Command::HideBar, "RS"}};
}
// The strip's controls while the player has a fighter: every pad button but
// Back is the fighter's (ReplayTransport.hxx: ReplayPad in PadMode::Takeover).
std::vector<StripControl> TakeoverControls(const ReplayHudView& view) {
    using replaytransport::Command;
    // With the pad, Select's glyph (tap: Retry; hold: back to the replay); with the keyboard, its keys.
    std::string hold = loc::Tf("replays.takeover.hold", "");
    while (!hold.empty() && hold.back() == ' ') hold.pop_back();
    return {
        {view.pad ? std::string() : std::string("F6"), loc::T("replays.takeover.retry"), view.takeover == takeover::Phase::RoundOver, false, Command::TakeoverPrimary, view.pad ? "View" : nullptr},
        {view.pad ? hold : std::string("F7"), loc::T("replays.takeover.back"), false, false, Command::TakeoverSecondary, view.pad ? "View" : nullptr},
        // A click; the Replay tab has it too.
        {{}, loc::T(OtherWord(view.plan.other)), view.plan.other != takeover::Other::FollowReplay, false, Command::TakeoverOther}};
}
// The strip (the Playback board), centred with its top at `top`. While the
// replay plays: the rounds with the playhead over the bar's seven (an icon and
// its prompt each, its name on hover), then Hide, its keys over what it does,
// then the place in the round, and the hint line under them, each item's key
// then what it does. While the player has a fighter: the takeover's buttons
// and the place. A strip fading out takes no clicks.
// Returns its width.
float DrawStrip(const ReplayHudView& view, float alpha, const std::string& place, float top, ReplayHudInput& input) {
    const auto* vp = ImGui::GetMainViewport();
    const auto& c = v2::Colors();
    const std::vector<StripControl> controls = StripControls(view);
    const std::vector<BarControl> bar = BarControls(view);
    const std::vector<StripHint> hints = StripHints(view);
    // An item's key, then what it does; the speed has no key on the keyboard.
    const auto keyWidth = [](const StripHint& hint, float k) {
        return (hint.glyph ? (HintGlyph + 4) * k : 0.f) + (hint.keys.empty() ? 0.f : TextWidth(HintText * k, hint.keys) + 6 * k);
    };
    const auto hintWidth = [&keyWidth](const StripHint& hint, float k) { return keyWidth(hint, k) + TextWidth(HintText * k, hint.label); };
    // The place changes every frame; the strip is measured on it with every digit as the widest, or it would
    // breathe in width (and shift, being centred) as the clock ticks.
    std::string stable = place;
    for (char& ch : stable) if (ch >= '0' && ch <= '9') ch = '8';
    // A control's keys line: its pad glyph, then its keys.
    const auto keysWidth = [](const StripControl& control, float k) {
        return (control.glyph ? (ControlGlyph + (control.keys.empty() ? 0 : 4)) * k : 0.f) + TextWidth(11 * k, control.keys);
    };
    const auto controlWidth = [&keysWidth](const StripControl& control, float k) {
        return (std::max)(92 * k, (std::max)(keysWidth(control, k), TextWidth(16 * k, control.label)) + 20 * k);
    };
    // The board's sizes, shrunk to fit a narrow window.
    float s = ReplayHudScale();
    const auto measure = [&](float k) {
        float w = 16 * k + 20 * k + TextWidth(14 * k, stable);
        if (!bar.empty()) w += static_cast<float>(bar.size()) * (BarButtonWidth + 4) * k + 8 * k;
        for (const auto& control : controls) w += controlWidth(control, k) + 6 * k;
        float line = 32 * k;
        for (const auto& hint : hints) line += hintWidth(hint, k) + 24 * k;
        return (std::max)(w, hints.empty() ? 0.f : line);
    };
    const float room = vp->Size.x - 32 * s;
    if (measure(s) > room) s *= room / measure(s);
    const float width = measure(s), height = HeightOf(view) * s;
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * .5f, top), ImGuiCond_Always, ImVec2(.5f, 0));
    ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, 0);
    if (ImGui::Begin("###Replay strip", nullptr, Passive)) {
        auto* d = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos();
        d->AddRectFilled(p, ImVec2(p.x + width, p.y + height), Faded(v2::color::Alpha(c.ink, .92f), alpha), 4 * s);
        d->AddRect(p, ImVec2(p.x + width, p.y + height), Faded(v2::color::Alpha(c.accent, .45f), alpha), 4 * s, 0, s);
        float x = p.x + 8 * s;
        float rowTop = p.y + 8 * s;
        const float bottom = p.y + height - (hints.empty() ? 8 : 4 + HintHeight) * s;
        if (!bar.empty()) {
            replaybar::DrawRounds(d, ImVec2(p.x + 8 * s, rowTop), width - 16 * s, RoundsHeight * s, view.roundFrames, replaytransport::kRounds,
                view.round, static_cast<int>(view.cursor), s);
            rowTop += (RoundsHeight + (hints.empty() ? 6 : RoundsGap)) * s;
            for (const auto& b : bar) {
                const ImVec2 from(x, rowTop), to(x + BarButtonWidth * s, bottom);
                const bool hovered = alpha >= .5f && ImGui::IsMouseHoveringRect(from, to, false);
                if (alpha >= .5f && Pressed(from, to, input)) input.clicked = b.command;
                const bool lit = b.icon == replaybar::Icon::PlayPause && !view.paused;
                d->AddRectFilled(from, to, Faded(lit ? c.header : hovered ? c.hover : c.button, alpha), 3 * s);
                const float cy = (from.y + to.y) * .5f;
                const bool prompt = view.pad || !b.key.empty();
                replaybar::DrawIcon(d, b.icon, ImVec2(x + (prompt ? 18 : BarButtonWidth * .5f) * s, cy), 8 * s, view.paused, Faded(c.text, alpha));
                if (prompt) replaybar::DrawPrompt(d, view.pad, b.glyph, b.key.c_str(), ImVec2(x + 32 * s, cy - BarPrompt * s * .5f), BarPrompt * s, Faded(c.muted, alpha));
                if (hovered) ImGui::SetTooltip("%s", b.label.c_str());
                x += (BarButtonWidth + 4) * s;
            }
            x += 8 * s;
        }
        for (const auto& control : controls) {
            const float w = controlWidth(control, s);
            const bool hovered = alpha >= .5f && ImGui::IsMouseHoveringRect(ImVec2(x, rowTop), ImVec2(x + w, bottom), false);
            if (alpha >= .5f && Pressed(ImVec2(x, rowTop), ImVec2(x + w, bottom), input)) input.clicked = control.command;
            d->AddRectFilled(ImVec2(x, rowTop), ImVec2(x + w, bottom), Faded(control.lit ? c.header : hovered ? c.hover : c.button, alpha), 4 * s);
            d->AddRect(ImVec2(x, rowTop), ImVec2(x + w, bottom), Faded(control.lit || hovered ? c.accent : c.border, alpha), 4 * s, 0, (control.lit ? 2 : 1) * s);
            const float mid = x + w * .5f, cy = (rowTop + bottom) * .5f;
            float kx = mid - keysWidth(control, s) * .5f;
            if (control.glyph) {
                DrawPromptGlyph(d, control.glyph, ImVec2(kx, cy - 17 * s), ControlGlyph * s, MenuArt(), ControlGlyph * s / 32, 0, MenuPromptBrand(), alpha);
                kx += (ControlGlyph + 4) * s;
            }
            d->AddText(ImGui::GetFont(), 11 * s, ImVec2(kx, cy - 13 * s), Faded(c.muted, alpha), control.keys.c_str());
            d->AddText(ImGui::GetFont(), 16 * s, ImVec2(mid - TextWidth(16 * s, control.label) * .5f, cy - 1 * s), Faded(control.dimmed ? c.muted : c.text, alpha), control.label.c_str());
            x += w + 6 * s;
        }
        d->AddText(ImGui::GetFont(), 14 * s, ImVec2(x + 10 * s, (rowTop + bottom - 14 * s) * .5f), Faded(c.muted, alpha), place.c_str());
        if (!hints.empty()) {
            float line = -24 * s;
            for (const auto& hint : hints) line += hintWidth(hint, s) + 24 * s;
            float hx = p.x + (width - line) * .5f;
            const float hy = bottom + (HintHeight - HintText) * .5f * s;
            for (const auto& hint : hints) {
                const float w = hintWidth(hint, s);
                const ImVec2 from(hx - 6 * s, bottom + 2 * s), to(hx + w + 6 * s, bottom + HintHeight * s);
                const bool hovered = alpha >= .5f && ImGui::IsMouseHoveringRect(from, to, false);
                if (alpha >= .5f && Pressed(from, to, input)) { if (hint.command) input.clicked = hint.command; else input.options = true; }
                if (hovered || hint.lit) d->AddRectFilled(from, to, Faded(hint.lit ? c.header : c.hover, alpha), 3 * s);
                float kx = hx;
                if (hint.glyph) {
                    DrawPromptGlyph(d, hint.glyph, ImVec2(kx, hy - (HintGlyph - HintText) * .5f * s), HintGlyph * s, MenuArt(), HintGlyph * s / 32, 0, MenuPromptBrand(), hint.dimmed ? alpha * .6f : alpha);
                    kx += (HintGlyph + 4) * s;
                }
                d->AddText(ImGui::GetFont(), HintText * s, ImVec2(kx, hy), Faded(hint.dimmed ? c.muted : c.text, alpha), hint.keys.c_str());
                d->AddText(ImGui::GetFont(), HintText * s, ImVec2(hx + keyWidth(hint, s), hy), Faded(c.muted, alpha), hint.label.c_str());
                hx += w + 24 * s;
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(4);
    return width;
}
// The "works during the fight" chip, after a control pressed outside the fight: under the strip's place (the strip may
// be faded out), so it meets neither the strip nor the frame meter above it. Where the screen ends first, beside the
// strip (`stripWidth` wide, centred; 0 while it is faded out), level with its bottom.
void DrawUnavailable(float stripTop, float height, float stripWidth, float s) {
    const auto* vp = ImGui::GetMainViewport();
    const char* text = loc::T("replays.controls.unavailable");
    const float fontScale = .8f * s / Scale();
    const ImVec2 size(ImGui::CalcTextSize(text).x * fontScale + 16 * s, ImGui::GetFontSize() * fontScale + 8 * s + 2);
    const float right = vp->Pos.x + vp->Size.x, bottom = vp->Pos.y + vp->Size.y, centre = vp->Pos.x + vp->Size.x * .5f;
    ImVec2 at(centre, stripTop + height + 4 * s), pivot(.5f, 0);
    if (at.y + size.y > bottom) {
        // Its bottom level with the strip's, at the strip's right, or at its left where the right has no room.
        at.y = stripTop + height; pivot.y = 1;
        if (stripWidth > 0) {
            const bool onRight = centre + stripWidth * .5f + 8 * s + size.x <= right;
            at.x = onRight ? centre + stripWidth * .5f + 8 * s : centre - stripWidth * .5f - 8 * s; pivot.x = onRight ? 0.f : 1.f;
        }
    }
    ImGui::SetNextWindowPos(at, ImGuiCond_Always, pivot);
    ImGui::SetNextWindowBgAlpha(.9f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8 * s, 4 * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6 * s);
    if (ImGui::Begin("###Replay notice", nullptr, Passive | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::SetWindowFontScale(fontScale);
        ImGui::PushStyleColor(ImGuiCol_Text, palette::Ivory);
        ImGui::TextUnformatted(text);
        ImGui::PopStyleColor();
        ImGui::SetWindowFontScale(1.f);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}
// One piece of a prompt line: a pad glyph (its id) or text.
struct PickerPart { const char* glyph; std::string text; };
float PartsWidth(float font, const std::vector<PickerPart>& line) {
    float width = 0;
    for (const auto& part : line) width += part.glyph ? font * 1.4f + 4 : TextWidth(font, part.text);
    return width;
}
void DrawParts(ImDrawList* d, const std::vector<PickerPart>& line, ImVec2 at, float font, ImU32 color) {
    const float glyph = font * 1.4f;
    for (const auto& part : line) {
        if (part.glyph) { DrawPromptGlyph(d, part.glyph, ImVec2(at.x, at.y - (glyph - font) * .5f), glyph, MenuArt(), glyph / 32, 0, MenuPromptBrand(), 1); at.x += glyph + 4; }
        else { d->AddText(ImGui::GetFont(), font, at, color, part.text.c_str()); at.x += TextWidth(font, part.text); }
    }
}
// The side picker (ReplayTransport.hxx: Picker), centred with its bottom at
// `bottom`: a card per side, the chosen one lit, its name over its keys, and
// the picker's keys below them. A click on a card takes that side, as F6 and F7 do.
void DrawPicker(const ReplayHudView& view, float bottom, ReplayHudInput& input) {
    using replaytransport::Command;
    const auto* vp = ImGui::GetMainViewport();
    const auto& c = v2::Colors();
    const std::string title = loc::T("replays.takeover.take");
    const std::string sides[2] = {loc::T("replays.side.one"), loc::T("replays.side.two")};
    // The pad's glyphs, or the keyboard's keys: LS and RS (or F6 and F7) over each card, A and B in the footer.
    const std::vector<PickerPart> keys[2] = {view.pad ? std::vector<PickerPart>{{"LS", {}}} : std::vector<PickerPart>{{nullptr, "F6"}},
                                             view.pad ? std::vector<PickerPart>{{"RS", {}}} : std::vector<PickerPart>{{nullptr, "F7"}}};
    const std::vector<PickerPart> footer = view.pad ? std::vector<PickerPart>{{"A", {}}, {nullptr, title}, {nullptr, "   "}, {"B", {}}, {nullptr, loc::T("common.close")}} : std::vector<PickerPart>{};
    float s = ReplayHudScale();
    const auto measure = [&](float k) {
        float card = 180 * k;
        for (int side = 0; side < 2; ++side) card = (std::max)(card, (std::max)(TextWidth(18 * k, sides[side]), PartsWidth(11 * k, keys[side])) + 28 * k);
        return (std::max)(2 * card + 12 * k, PartsWidth(11 * k, footer)) + 28 * k;
    };
    const float room = vp->Size.x - 32 * s;
    if (measure(s) > room) s *= room / measure(s);
    const float width = measure(s), pad = 14 * s, cardHeight = 64 * s;
    const float height = pad + 16 * s + 8 * s + cardHeight + 8 * s + 11 * s + pad;
    const float card = (width - 2 * pad - 12 * s) * .5f;
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * .5f, (std::max)(vp->Pos.y, bottom - height)), ImGuiCond_Always, ImVec2(.5f, 0));
    ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, 0);
    if (ImGui::Begin("###Replay picker", nullptr, Passive)) {
        auto* d = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos();
        d->AddRectFilled(p, ImVec2(p.x + width, p.y + height), v2::color::Alpha(c.ink, .95f), 4 * s);
        d->AddRect(p, ImVec2(p.x + width, p.y + height), v2::color::Alpha(c.accent, .6f), 4 * s, 0, s);
        d->AddText(ImGui::GetFont(), 16 * s, ImVec2(p.x + (width - TextWidth(16 * s, title)) * .5f, p.y + pad), c.text, title.c_str());
        const float top = p.y + pad + 24 * s;
        for (int side = 0; side < 2; ++side) {
            const ImVec2 from(p.x + pad + side * (card + 12 * s), top), to(from.x + card, top + cardHeight);
            const bool chosen = view.pickerSide == side, hovered = ImGui::IsMouseHoveringRect(from, to, false);
            if (Pressed(from, to, input)) input.clicked = side ? Command::TakeoverSecondary : Command::TakeoverPrimary;
            d->AddRectFilled(from, to, chosen ? c.header : hovered ? c.hover : c.button, 4 * s);
            d->AddRect(from, to, chosen || hovered ? c.accent : c.border, 4 * s, 0, (chosen ? 2 : 1) * s);
            const float mid = from.x + card * .5f;
            d->AddText(ImGui::GetFont(), 18 * s, ImVec2(mid - TextWidth(18 * s, sides[side]) * .5f, top + 12 * s), c.text, sides[side].c_str());
            DrawParts(d, keys[side], ImVec2(mid - PartsWidth(11 * s, keys[side]) * .5f, top + 38 * s), 11 * s, c.muted);
        }
        DrawParts(d, footer, ImVec2(p.x + (width - PartsWidth(11 * s, footer)) * .5f, top + cardHeight + 8 * s), 11 * s, c.muted);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}
}

std::string PadButtonNames(std::initializer_list<const char*> ids) {
    std::string keys;
    for (const char* id : ids) {
        const auto glyph = BrandGlyph(id, MenuPromptBrand(), MenuPromptNames());
        keys += std::string(keys.empty() ? "" : " ") + (*glyph.name ? glyph.name : id);
    }
    return keys;
}

float ReplayHudScale() { return (std::max)(1.f, (std::min)(1.5f, ImGui::GetMainViewport()->Size.y / 900.f)); }

std::vector<BarControl> BarControls(const ReplayHudView& view) {
    if (view.takeover != takeover::Phase::Off) return {};
    using replaytransport::Command;
    // The keyboard's keys (ReplayTransport.hxx): the others take a click.
    const auto key = [](Command command) -> std::string {
        switch (command) {
        case Command::TogglePause: return "F1";
        case Command::Step: return "F2";
        case Command::StepBack: return "Shift+F2";
        default: return {};
        }
    };
    const auto label = [&view](Command command) -> std::string {
        switch (command) {
        case Command::ToStart: return loc::T("camera.bar.start");
        case Command::PreviousRound: return loc::T("replays.controls.previous_round");
        case Command::StepBack: return loc::T("camera.bar.back");
        case Command::TogglePause: return loc::T(view.paused ? "replays.controls.play" : "replays.controls.pause");
        case Command::Step: return loc::T("camera.bar.forward");
        case Command::NextRound: return loc::T("replays.controls.next_round");
        case Command::ToEnd: return loc::T("camera.bar.end");
        default: return {};
        }
    };
    std::vector<BarControl> bar;
    int at = 0;
    for (const auto& b : replaytransport::kBarButtons)
        bar.push_back({static_cast<replaybar::Icon>(at++), b.glyph, key(b.command), label(b.command), b.command});
    return bar;
}

std::vector<StripControl> StripControls(const ReplayHudView& view) {
    return view.takeover == takeover::Phase::Off ? PlaybackControls(view) : TakeoverControls(view);
}

std::vector<StripHint> StripHints(const ReplayHudView& view) {
    if (view.takeover != takeover::Phase::Off) return {};
    using replaytransport::Command;
    // Select opens the side picker (lit while it is open); F6 and F7 take a side at once. Take and the speed are
    // dimmed where the game's own pace runs (the knockout, the round's end).
    // With the pad, Select and Y are its glyphs (StripHint::glyph); the keyboard names its keys.
    std::vector<StripHint> hints{{view.pad ? std::string() : std::string("F6 F7"), loc::T("replays.hint.take"), view.picker, !view.armed, Command::Select, view.pad ? "View" : nullptr},
        {netplay::PanelKeyName(view.panelKey), loc::T("replays.hint.options"), false, false, std::nullopt}};
    const std::string speed = loc::T("replays.controls.speed") + std::string(" ") + SpeedWord(view.divisor);
    hints.push_back({std::string(), speed, view.divisor != 1, !view.armed, Command::CycleSpeed, view.pad ? "Y" : nullptr});
    return hints;
}

ReplayHudInput DrawReplayStrip(const ReplayHudView& view) {
    ReplayHudInput input;
    const auto* vp = ImGui::GetMainViewport();
    const float s = ReplayHudScale(), height = HeightOf(view) * s, bottom = vp->Pos.y + vp->Size.y;
    // At the bottom centre, as the board has it, unless the frame meter
    // reaches lower (a 720p window, or a meter the player moved down): then
    // just under the meter, but never past the screen's edge.
    const float meterBottom = vp->Pos.y + vp->Size.y * TrainingMeterBottom();
    const float stripTop = (std::min)((std::max)(bottom - StripLift * s - height, meterBottom + 4 * s), bottom - height);
    // Over the strip's place, whether the strip shows or not.
    if (view.picker && view.takeover == takeover::Phase::Off) DrawPicker(view, stripTop - 8 * s, input);
    if (view.stripAlpha <= 0) {
        if (view.unavailable) DrawUnavailable(stripTop, height, 0, s);
        return input;
    }
    const float alpha = (std::min)(1.f, view.stripAlpha);
    char clock[16]; replaytransport::FormatClock(view.cursor, clock);
    // Paused, the frame takes the clock's place: a step moves it by one. A
    // takeover names the player's fighter first, and its round's end.
    const std::string sep = " \xC2\xB7 ";
    std::string place = loc::Tf("replays.controls.round", view.round + 1) + sep +
        (view.takeover == takeover::Phase::RoundOver ? std::string(loc::T("replays.takeover.round_over")) :
         view.paused ? loc::Tf("replays.controls.frame", view.cursor) : std::string(clock));
    if (view.takeover != takeover::Phase::Off) place = loc::Tf("replays.takeover.yours", view.plan.side + 1) + sep + place;
    const float width = DrawStrip(view, alpha, place, stripTop, input);
    if (view.unavailable) DrawUnavailable(stripTop, height, width, s);
    return input;
}

void DrawTakeoverCountIn(const ReplayHudView& view) {
    if (view.countInLeft <= 0 || view.takeover == takeover::Phase::Off) return;
    const auto* vp = ImGui::GetMainViewport();
    const auto& c = v2::Colors();
    const float s = ReplayHudScale(), radius = CountInRadius * s, side = 2 * (radius + 4 * s);
    // Over the fight, a little above the fighters' heads, where the eyes already are.
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * .5f, vp->Pos.y + vp->Size.y * .38f), ImGuiCond_Always, ImVec2(.5f, .5f));
    ImGui::SetNextWindowSize(ImVec2(side, side), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, 0);
    if (ImGui::Begin("###Takeover count-in", nullptr, Passive)) {
        auto* d = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos(), centre(p.x + side * .5f, p.y + side * .5f);
        // An ink disc with an ivory ring, which the accent fills clockwise from the top as the seconds run.
        d->AddCircleFilled(centre, radius, v2::color::Alpha(c.ink, .72f), 48);
        d->AddCircle(centre, radius - 3 * s, v2::color::Alpha(c.text, .9f), 48, 2 * s);
        const float filled = takeover::CountInFilled(view.countInLeft, view.countInTotal);
        if (filled > 0) {
            constexpr float top = -1.5707964f, turn = 6.2831855f;
            d->PathArcTo(centre, radius - 3 * s, top, top + turn * filled, 48);
            d->PathStroke(c.accent, 0, 5 * s);
        }
        const std::string seconds = std::to_string(takeover::SecondsLeft(view.countInLeft));
        const float size = radius * .95f;
        d->AddText(ImGui::GetFont(), size, ImVec2(centre.x - TextWidth(size, seconds) * .5f, centre.y - size * .5f), c.text, seconds.c_str());
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}
void DrawReplayLanes(const ReplayHudView& view) {
    const auto* vp = ImGui::GetMainViewport();
    // The game's HUD on the window, as the match HUD measures it.
    const auto game = GameHudFrameOf(vp->Pos, vp->Size);
    const float gx0 = game.x0, gy0 = game.y0;
    // Sized with the picture, but kept readable in a small window.
    const float ls = (std::max)(game.scale, .75f);
    // The Playback board's lanes: a card per run, the direction, the buttons
    // in the accent (brighter on the frame they went down) and the run's frames.
    const auto& c = v2::Colors();
    const float row = 30 * ls, gap = 4 * ls, font = 14 * ls, small = 12 * ls, width = 136 * ls, top = gy0 + 180 * game.sy;
    for (int side = 0; side < 2; side++) {
        const int rows = (std::min)(view.rowCount[side], 8);
        if (rows <= 0) continue;
        const float x0 = side ? gx0 + 1256 * game.sx - width : gx0 + 24 * game.sx;
        ImGui::SetNextWindowPos(ImVec2(x0, top), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(width, rows * (row + gap)), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, 0);
        if (ImGui::Begin(side ? "###Replay inputs 2" : "###Replay inputs 1", nullptr, Passive)) {
            auto* d = ImGui::GetWindowDrawList();
            const ImVec2 p = ImGui::GetWindowPos();
            for (int i = 0; i < rows; i++) {
                const auto& r = view.rows[side][i];
                const float y = p.y + i * (row + gap), cy = y + row * .5f;
                d->AddRectFilled(ImVec2(p.x, y), ImVec2(p.x + width, y + row), v2::color::Alpha(c.ink, .85f), 3 * ls);
                DrawDirection(d, ImVec2(p.x + 17 * ls, cy), 8 * ls, r.held, c.text, c.muted);
                float x = p.x + 32 * ls;
                for (int b = 0; b < 6; b++) {
                    if (!(r.held & replayinputs::Buttons[b])) continue;
                    d->AddText(ImGui::GetFont(), font, ImVec2(x, cy - font * .5f), (r.pressed & replayinputs::Buttons[b]) ? c.accent : c.accentLight, replayinputs::ButtonNames[b]);
                    x += TextWidth(font, replayinputs::ButtonNames[b]) + 4 * ls;
                }
                const std::string frames = r.frames > 999 ? std::string("999+") : std::to_string(r.frames);
                d->AddText(ImGui::GetFont(), small, ImVec2(p.x + width - 8 * ls - TextWidth(small, frames), cy - small * .5f), c.muted, frames.c_str());
            }
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
    }
}
} }
