#include "ReplayPlaybackHud.hxx"
#include "GameMenu.hxx"
#include "MenuGlyphs.hxx"
#include "Theme.hxx"
#include "TrainingHudLayout.hxx"
#include "V2.hxx"
#include "../common/Localization.hxx"
#include "../common/ReplayTransport.hxx"
#include <imgui.h>
#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <initializer_list>
#include <string>
#include <vector>

// The replay controls' strip and input lanes (ReplayPlaybackHud.hxx).
namespace sf4e { namespace ui {
void ReplayHudFeed::Fill(ReplayHudView& view, ReplayHudSource replays, bool keys, bool covered, double now) {
    const auto& playback = replays.playback;
    if (!keys) { takenAt_ = refusedAt_ = -1; }
    else {
        // A playback new since the last frame shows the strip; what it refused is its own from then.
        const bool fresh = playback.session != sessionSeen_;
        if (fresh || playback.taken != takenSeen_) takenAt_ = now;
        if (!fresh && playback.refused != refusedSeen_) refusedAt_ = now;
    }
    sessionSeen_ = playback.session; takenSeen_ = playback.taken; refusedSeen_ = playback.refused;
    view.shown = keys;
    view.meter = replays.meterShown;
    view.armed = playback.armed; view.paused = playback.paused; view.divisor = playback.divisor;
    view.offer = playback.offer;
    view.takeover = playback.takeover; view.plan = playback.plan; view.seek = playback.seek;
    view.round = playback.round; view.cursor = playback.cursor;
    view.pad = playback.device == replaytransport::Device::Pad;
    view.inputsKnown = replays.lanes != nullptr;
    // A loop's marks are on the strip, and a takeover's round that is over waits on its Retry, so it stays.
    const bool looping = playback.seek.loop != replaytransport::LoopPhase::Off && playback.FileInputs();
    const bool held = playback.paused || looping || playback.takeover == takeover::Phase::RoundOver;
    view.stripAlpha = covered ? 0.f : replaytransport::StripAlpha(held, playback.divisor, takenAt_ < 0 ? -1 : now - takenAt_);
    view.unavailable = refusedAt_ >= 0 && now - refusedAt_ < replaytransport::kChipSeconds;
    view.lanes = keys && playback.lanes && replays.lanes && playback.FileInputs();
    std::uint32_t played = 0;
    if (view.lanes && replaylane::PlayedFrame(playback.cursor, played))
        for (int side = 0; side < 2; ++side)
            view.rowCount[side] = replaylane::Rows(*replays.lanes, side, replays.laneRound, played, view.rows[side], replaylane::kRows, replays.firstInput);
}
bool SendReplayKeys(const replaytransport::Offer& offer, const std::function<void(replaytransport::Command)>& send) {
    using replaytransport::Command;
    const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
    // Held, F2 and the comma ask again after 300 ms, ten times a second.
    const auto repeated = [&](ImGuiKey key, Command command) { for (int n = ImGui::GetKeyPressedAmount(key, .3f, .1f); n > 0; --n) send(command); };
    if (pressed(ImGuiKey_F1)) send(Command::TogglePause);
    repeated(ImGuiKey_F2, Command::Step);
    if (pressed(ImGuiKey_F3)) send(Command::Slower);
    if (pressed(ImGuiKey_F4)) send(Command::Faster);
    if (offer.inputs && pressed(ImGuiKey_F9)) send(Command::Inputs);
    if (offer.meter && pressed(ImGuiKey_F5)) send(Command::Meter);
    if (offer.takeover) {
        if (pressed(ImGuiKey_F6)) send(Command::TakeoverPrimary);
        if (pressed(ImGuiKey_F7)) send(Command::TakeoverSecondary);
        if (pressed(ImGuiKey_F8)) send(Command::TakeoverOther);
    }
    if (offer.seek) {
        repeated(ImGuiKey_Comma, Command::StepBack);
        if (pressed(ImGuiKey_LeftArrow)) send(Command::JumpBack);
        if (pressed(ImGuiKey_RightArrow)) send(Command::JumpForward);
        if (pressed(ImGuiKey_Home)) send(Command::Restart);
        if (pressed(ImGuiKey_L)) send(Command::Loop);
    }
    return offer.stop && pressed(ImGuiKey_Escape);
}
namespace {
// The frame meter's place (SetReplayStripMeterBottom).
std::atomic<float (*)()> s_meterBottom{nullptr};
constexpr ImGuiWindowFlags Passive = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus;
// The strip's height, and how far its bottom edge sits above the screen's
// (the Playback board), in pixels at ReplayHudScale 1.
constexpr float StripHeight = 68, StripLift = 64;
// The timeline over the buttons of a game that seeks: its band, at ReplayHudScale 1.
constexpr float TimelineBand = 16;
// The seeks' part of the strip, the timeline and its chips: while the replay plays (a taken fighter stands them down).
bool SeeksShown(const ReplayHudView& view) { return view.offer.seek && view.takeover == takeover::Phase::Off; }
float StripHeightOf(const ReplayHudView& view) { return StripHeight + (SeeksShown(view) ? TimelineBand : 0); }
ImU32 Faded(ImU32 color, float alpha) {
    const float a = static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) * alpha;
    return (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a) << IM_COL32_A_SHIFT);
}
float TextWidth(float size, const std::string& text) { return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x; }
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
// The loop chip: its name and what the marks say.
std::string LoopLabel(const ReplayHudView& view) {
    const char* state = view.seek.loop == replaytransport::LoopPhase::Looping ? "A-B" : view.seek.loop == replaytransport::LoopPhase::MarkedA ? "A" : nullptr;
    return std::string(loc::T("replays.controls.loop")) + " " + (state ? std::string(state) : std::string(loc::T("common.off")));
}
// The timeline: the track, what no seek reaches dimmed, the played part, the
// loop's marks and span, and the position over the whole length beside it.
void DrawTimeline(ImDrawList* d, const ReplayHudView& view, float alpha, ImVec2 from, float width, float s) {
    const auto& k = view.seek;
    char at[16], total[16];
    replaytransport::FormatClock(k.position, at); replaytransport::FormatClock(k.total, total);
    const std::string text = std::string(at) + " / " + total;
    const float textWidth = TextWidth(11 * s, text), gap = 10 * s;
    const float x0 = from.x, x1 = from.x + (std::max)(8 * s, width - textWidth - gap), y = from.y, h = 6 * s;
    DrawReplayTrack(d, k, alpha, from, x1 - x0, s);
    d->AddText(ImGui::GetFont(), 11 * s, ImVec2(x1 + gap, y + h * .5f - 6 * s), Faded(v2::Colors().muted, alpha), text.c_str());
}
} // namespace

const char* ReplaySpeed(int divisor) {
    return loc::T(divisor == 4 ? "replays.controls.speed_quarter" : divisor == 2 ? "replays.controls.speed_half" : "replays.controls.speed_full");
}

const char* ReplayOpponentKey(takeover::Other other) {
    switch (other) {
    case takeover::Other::Stand: return "replays.takeover.other_stand";
    case takeover::Other::Block: return "replays.takeover.other_block";
    case takeover::Other::LowBlock: return "replays.takeover.other_low";
    case takeover::Other::FollowReplay: break;
    }
    return "replays.takeover.other_follow";
}

void DrawReplayTrack(ImDrawList* d, const replaytransport::SeekView& k, float alpha, ImVec2 from, float width, float s) {
    const auto& c = v2::Colors();
    const float x0 = from.x, x1 = from.x + width, y = from.y, h = 6 * s;
    const float length = static_cast<float>((std::max)(k.total, 1u));
    const auto at01 = [&](std::uint32_t frame) { return x0 + (x1 - x0) * (std::min)(1.f, static_cast<float>(frame) / length); };
    d->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + h), Faded(c.button, alpha), 2 * s);
    // Before the earliest point, nothing can be reached.
    d->AddRectFilled(ImVec2(x0, y), ImVec2(at01(k.floor), y + h), Faded(c.border, alpha), 2 * s);
    d->AddRectFilled(ImVec2(at01(k.floor), y), ImVec2((std::max)(at01(k.floor), at01(k.position)), y + h), Faded(c.accent, alpha * (k.seeking ? .6f : 1.f)), 2 * s);
    if (k.loop == replaytransport::LoopPhase::Looping)
        d->AddRectFilled(ImVec2(at01(k.markA), y - 2 * s), ImVec2(at01(k.markB), y + h + 2 * s), Faded(v2::color::Alpha(c.accentLight, .35f), alpha), 2 * s);
    if (k.loop != replaytransport::LoopPhase::Off) {
        d->AddRectFilled(ImVec2(at01(k.markA) - s, y - 3 * s), ImVec2(at01(k.markA) + s, y + h + 3 * s), Faded(c.text, alpha));
        if (k.loop == replaytransport::LoopPhase::Looping) d->AddRectFilled(ImVec2(at01(k.markB) - s, y - 3 * s), ImVec2(at01(k.markB) + s, y + h + 3 * s), Faded(c.text, alpha));
    }
    d->AddCircleFilled(ImVec2(at01(k.position), y + h * .5f), 4 * s, Faded(c.text, alpha));
}

namespace {
// Pad buttons' names for the keys line, then the separator before the keyboard's; none for none.
std::string PadKeys(const std::vector<const char*>& ids) {
    std::string keys;
    for (const char* id : ids) {
        const auto glyph = BrandGlyph(id, MenuPromptBrand(), MenuPromptNames());
        keys += std::string(keys.empty() ? "" : " ") + (*glyph.name ? glyph.name : id);
    }
    return keys.empty() ? keys : keys + " \xC2\xB7 ";
}
// The pad's buttons that ask for `commands` where the game offers what they
// do (replaytransport::kPadBindings), each name once.
std::string PadKeysFor(const replaytransport::Offer& offer, std::initializer_list<replaytransport::Command> commands) {
    std::vector<const char*> ids;
    for (const auto& binding : replaytransport::kPadBindings) {
        const bool asks = binding.Offered(offer) && std::find(commands.begin(), commands.end(), binding.command) != commands.end();
        const bool named = std::any_of(ids.begin(), ids.end(), [&](const char* id) { return std::string(id) == binding.legend; });
        if (asks && !named) ids.push_back(binding.legend);
    }
    return PadKeys(ids);
}
// The strip's controls while the replay plays: the transport's, then what the
// game offers of the rest (ReplayHudView::offer): the meter, the seek
// controls, takeover and Stop watching. Each names the pad's buttons as the
// pad binds them (PadKeysFor).
std::vector<StripControl> PlaybackControls(const ReplayHudView& view) {
    using replaytransport::Command;
    const auto& offer = view.offer;
    const auto onOff = [](bool on) { return std::string(" ") + loc::T(on ? "common.on" : "common.off"); };
    std::vector<StripControl> controls{
        {PadKeysFor(offer, {Command::TogglePause}) + "F1", loc::T(view.paused ? "replays.controls.play" : "replays.controls.pause"), !view.paused, false},
        {PadKeysFor(offer, {Command::Step}) + "F2", loc::T("replays.controls.step"), false, false},
        // The chosen speed, dimmed where the game's own pace runs (the knockout, the round's end).
        {PadKeysFor(offer, {Command::CycleSpeed}) + "F3 F4", loc::T("replays.controls.speed") + std::string(" ") + ReplaySpeed(view.divisor), view.divisor != 1, !view.armed}};
    if (offer.inputs && view.inputsKnown) controls.push_back({PadKeysFor(offer, {Command::Inputs}) + "F9", loc::T("replays.controls.inputs") + onOff(view.lanes), view.lanes, false});
    if (offer.meter) controls.push_back({PadKeysFor(offer, {Command::Meter}) + "F5", loc::T("replays.controls.meter") + onOff(view.meter), view.meter, false});
    if (offer.DirectSeek()) {
        // Dimmed outside the fight, like the speed: a seek needs the fight's frames.
        controls.push_back({PadKeysFor(offer, {Command::StepBack}) + ",", loc::T("replays.controls.step_back"), false, !view.armed});
        controls.push_back({PadKeysFor(offer, {Command::JumpBack, Command::JumpForward}) + "Left Right", loc::Tf("replays.controls.jump", 5), false, !view.armed});
        controls.push_back({PadKeysFor(offer, {Command::Restart}) + "Home", loc::T("replays.controls.restart"), false, !view.armed});
        controls.push_back({PadKeysFor(offer, {Command::Loop}) + "L", LoopLabel(view), view.seek.loop != replaytransport::LoopPhase::Off, !view.armed});
    }
    if (offer.takeover) {
        controls.push_back({PadKeysFor(offer, {Command::TakeoverPrimary, Command::TakeoverSecondary}) + "F6 F7", loc::T("replays.takeover.take"), false, !view.armed});
        controls.push_back({PadKeysFor(offer, {Command::TakeoverOther}) + "F8", loc::T(ReplayOpponentKey(view.plan.other)), view.plan.other != takeover::Other::FollowReplay, false});
    }
    if (offer.stop && offer.layout == replaytransport::Layout::Direct) controls.push_back({PadKeys({"View"}) + "Esc", loc::T("room.stop_watching"), false, false});
    return controls;
}
// The strip's controls while the player has a fighter: every pad button but
// Back is the fighter's (ReplayTransport.hxx: ReplayPad in PadMode::Takeover).
std::vector<StripControl> TakeoverControls(const ReplayHudView& view) {
    const auto back = BrandGlyph("View", MenuPromptBrand(), MenuPromptNames());
    const std::string backName = *back.name ? back.name : "View";
    return {
        {backName + " \xC2\xB7 F6", loc::T("replays.takeover.retry"), view.takeover == takeover::Phase::RoundOver, false},
        {loc::Tf("replays.takeover.hold", backName) + " \xC2\xB7 F7", loc::T("replays.takeover.back"), false, false},
        {"F8", loc::T(ReplayOpponentKey(view.plan.other)), view.plan.other != takeover::Other::FollowReplay, false}};
}
// The strip (the Playback board): a button per control, its pad and
// keyboard keys over what it does, lit while that is on, then the place in
// the round; centred, its top at `top`. The keys are the legend, so it has no hint bar.
void DrawStrip(const ReplayHudView& view, float alpha, const std::string& place, float top) {
    const auto* vp = ImGui::GetMainViewport();
    const auto& c = v2::Colors();
    const std::vector<StripControl> controls = StripControls(view);
    // The place changes every frame; the strip is measured on it with every digit as the widest, or it would
    // breathe in width (and shift, being centred) as the clock ticks.
    std::string stable = place;
    for (char& ch : stable) if (ch >= '0' && ch <= '9') ch = '8';
    // The board's sizes, shrunk to fit a narrow window.
    float s = ReplayHudScale();
    const auto measure = [&](float k) {
        float w = 16 * k + 20 * k + TextWidth(14 * k, stable);
        for (const auto& control : controls) w += (std::max)(92 * k, (std::max)(TextWidth(11 * k, control.keys), TextWidth(16 * k, control.label)) + 20 * k) + 6 * k;
        return w;
    };
    const float room = vp->Size.x - 32 * s;
    if (measure(s) > room) s *= room / measure(s);
    const float width = measure(s), height = StripHeightOf(view) * s;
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
        const float band = SeeksShown(view) ? TimelineBand * s : 0;
        const float keyTop = p.y + 8 * s + band, keyBottom = p.y + height - 8 * s;
        if (SeeksShown(view)) DrawTimeline(d, view, alpha, ImVec2(p.x + 10 * s, p.y + 10 * s), width - 20 * s, s);
        for (const auto& control : controls) {
            const float w = (std::max)(92 * s, (std::max)(TextWidth(11 * s, control.keys), TextWidth(16 * s, control.label)) + 20 * s);
            d->AddRectFilled(ImVec2(x, keyTop), ImVec2(x + w, keyBottom), Faded(control.lit ? c.header : c.button, alpha), 4 * s);
            d->AddRect(ImVec2(x, keyTop), ImVec2(x + w, keyBottom), Faded(control.lit ? c.accent : c.border, alpha), 4 * s, 0, (control.lit ? 2 : 1) * s);
            const float mid = x + w * .5f, cy = (keyTop + keyBottom) * .5f;
            d->AddText(ImGui::GetFont(), 11 * s, ImVec2(mid - TextWidth(11 * s, control.keys) * .5f, cy - 13 * s), Faded(c.muted, alpha), control.keys.c_str());
            d->AddText(ImGui::GetFont(), 16 * s, ImVec2(mid - TextWidth(16 * s, control.label) * .5f, cy - 1 * s), Faded(control.dimmed ? c.muted : c.text, alpha), control.label.c_str());
            x += w + 6 * s;
        }
        d->AddText(ImGui::GetFont(), 14 * s, ImVec2(x + 10 * s, p.y + (height - 14 * s) * .5f), Faded(c.muted, alpha), place.c_str());
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(4);
}
}

float ReplayHudScale() { return (std::max)(1.f, (std::min)(1.5f, ImGui::GetMainViewport()->Size.y / 900.f)); }

std::vector<StripControl> StripControls(const ReplayHudView& view) {
    return view.takeover == takeover::Phase::Off ? PlaybackControls(view) : TakeoverControls(view);
}

void DrawReplayStrip(const ReplayHudView& view) {
    const auto* vp = ImGui::GetMainViewport();
    const float s = ReplayHudScale(), height = StripHeightOf(view) * s, bottom = vp->Pos.y + vp->Size.y;
    // At the bottom centre, as the board has it, unless the frame meter
    // reaches lower (a 720p window, or a meter the player moved down): then
    // just under the meter, but never past the screen's edge.
    const auto meterFraction = s_meterBottom.load();
    const float meterBottom = vp->Pos.y + vp->Size.y * (meterFraction ? meterFraction() : TrainingHudBottom);
    const float stripTop = (std::min)((std::max)(bottom - (StripLift + StripHeightOf(view)) * s, meterBottom + 4 * s), bottom - height);
    if (view.unavailable) {
        // Under the strip's place (the strip may be faded out), so it meets
        // neither the strip nor the frame meter above it.
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * .5f, stripTop + height + 4 * s), ImGuiCond_Always, ImVec2(.5f, 0));
        ImGui::SetNextWindowBgAlpha(.9f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8 * s, 4 * s));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6 * s);
        if (ImGui::Begin("###Replay notice", nullptr, Passive | ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::SetWindowFontScale(.8f * s / Scale());
            ImGui::PushStyleColor(ImGuiCol_Text, palette::Ivory);
            ImGui::TextUnformatted(loc::T("replays.controls.unavailable"));
            ImGui::PopStyleColor();
            ImGui::SetWindowFontScale(1.f);
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }
    if (view.stripAlpha <= 0) return;
    const float alpha = (std::min)(1.f, view.stripAlpha);
    char clock[16]; replaytransport::FormatClock(view.cursor, clock);
    // Paused, the frame takes the clock's place: a step moves it by one. A
    // takeover names the player's fighter first, and its round's end.
    const std::string sep = " \xC2\xB7 ";
    std::string place = loc::Tf("replays.controls.round", view.round + 1) + sep +
        (view.takeover == takeover::Phase::RoundOver ? std::string(loc::T("replays.takeover.round_over")) :
         view.paused ? loc::Tf("replays.controls.frame", view.cursor) : std::string(clock));
    if (view.takeover != takeover::Phase::Off) place = loc::Tf("replays.takeover.yours", view.plan.side + 1) + sep + place;
    DrawStrip(view, alpha, place, stripTop);
}

void SetReplayStripMeterBottom(float (*meterBottom)()) { s_meterBottom = meterBottom; }

void DrawReplayLanes(const ReplayHudView& view) {
    const auto* vp = ImGui::GetMainViewport();
    // The game's 16:9 picture in its 720p units, as the match HUD measures it.
    const float gs = (std::min)(vp->Size.y / 720.f, vp->Size.x / 1280.f);
    const float gx0 = vp->Pos.x + (vp->Size.x - 1280 * gs) * .5f, gy0 = vp->Pos.y + (vp->Size.y - 720 * gs) * .5f;
    // Sized with the picture, but kept readable in a small window.
    const float ls = (std::max)(gs, .75f);
    // The Playback board's lanes: a card per run, the direction, the buttons
    // in the accent (brighter on the frame they went down) and the run's frames.
    const auto& c = v2::Colors();
    const float row = 30 * ls, gap = 4 * ls, font = 14 * ls, small = 12 * ls, width = 136 * ls, top = gy0 + 180 * gs;
    for (int side = 0; side < 2; side++) {
        const int rows = (std::min)(view.rowCount[side], 8);
        if (rows <= 0) continue;
        const float x0 = side ? gx0 + 1280 * gs - 24 * gs - width : gx0 + 24 * gs;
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
