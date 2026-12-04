#include "TrainingCallHud.hxx"
#include "GameMenu.hxx"
#include "Lineup.hxx"
#include "MenuGlyphs.hxx"
#include "Theme.hxx"
#include "V2.hxx"
#include "../common/Localization.hxx"
#include "../common/ProductIdentity.hxx"
#include "../session/RoomQueries.hxx"
#include <imgui.h>
#include <algorithm>
#include <cfloat>
#include <string>

// The line and the band as SFV Ember 0.2.0 drew them over SFV's Training
// (SfvHud.cxx), where SFxT Ember copied them from: now one piece for both.
namespace sf4e { namespace ui {
namespace {
// Where a member waiting in Training stands in their room: one muted line on
// a band of the theme's ink, the two players' names shortened to fit as SF4's
// line fits them (TrainingRoomLine), within two fifths of the screen.
void DrawRoomLine(const TrainingRoomStatus& status, float top) {
    if (status.Empty()) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();
    const float s = Scale(), size = ImGui::GetFontSize() * .9f;
    const auto width = [&](const std::string& text) { return font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x; };
    // The players' names give way, Ember's words keep their room: the two
    // names share what is left of two fifths of the screen.
    const bool hasRoom = !status.room.empty(), hasOpponent = !status.opponent.empty();
    const std::string mark = "W";
    const float fixed = width(TrainingRoomLine(status, hasRoom ? mark : std::string(), mark)) - (hasRoom ? width(mark) : 0) -
        (hasOpponent ? width(mark) : 0);
    const float spare = (std::max)(0.f, vp->Size.x * .4f - fixed), least = width("W...");
    const float roomWidth = hasRoom ? width(status.room) : 0, opponentWidth = hasOpponent ? width(status.opponent) : 0;
    const float half = hasRoom && hasOpponent ? spare / 2 : spare;
    const float roomFits = (std::min)(roomWidth, (std::max)(half, spare - (std::min)(opponentWidth, half)));
    const float opponentFits = (std::min)(opponentWidth, spare - roomFits);
    const auto fit = [&](const std::string& text, float room) {
        if (width(text) <= room) return text;
        std::string cut = text;
        while (!cut.empty() && width(cut + "...") > room) {
            do cut.pop_back(); while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80);
            if (!cut.empty() && static_cast<unsigned char>(cut.back()) >= 0xC0) cut.pop_back();
        }
        return cut + "...";
    };
    const std::string line = TrainingRoomLine(status, hasRoom ? fit(status.room, (std::max)(least, roomFits)) : std::string(),
        hasOpponent ? fit(status.opponent, (std::max)(least, opponentFits)) : std::string());
    NoteUserText(line);
    const float lineWidth = width(line), padX = 10 * s, padY = 4 * s;
    const ImVec2 at(vp->Pos.x + (vp->Size.x - lineWidth) / 2, vp->Pos.y + vp->Size.y * top);
    const auto& colors = v2::Colors();
    draw->AddRectFilled(ImVec2(at.x - padX, at.y - padY), ImVec2(at.x + lineWidth + padX, at.y + size + padY), v2::color::Alpha(colors.ink, .72f));
    draw->AddText(font, size, at, colors.muted, line.c_str());
}

// The call back from Training: the words across the middle of the screen on a
// band of ink closed by the theme's hairlines, in the accent and still rather
// than flashing. Under them, smaller: who sat down and their pick (`picked`:
// the lineup's name, "Ryu & Ken"; empty while they have shared none), and go
// now's prompt.
void DrawChallengerBand(const ChallengerCall& call, const std::string& picked, float top) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();
    const auto& colors = v2::Colors();
    const ImU32 rule = palette::Rgb(ember::ProductTheme().rule);
    const std::string text = v2::Capitals(loc::T("training.challenger"));
    // A long translation in a narrow window shrinks to nine tenths of its width.
    const float tall = vp->Size.y * .065f, wide = font->CalcTextSizeA(tall, FLT_MAX, 0, text.c_str()).x;
    const float size = wide > vp->Size.x * .9f ? tall * vp->Size.x * .9f / wide : tall;
    const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str());
    const float small = size * .42f, glyph = small * 1.4f, gap = small * 1.5f;
    const std::string goLabel = call.goNowGlyph ? PromptLabel(call.goNowGlyph, loc::T("training.go_now"), MenuPromptBrand()) : std::string();
    const float goWidth = call.goNowGlyph ? glyph + small * .35f + font->CalcTextSizeA(small, FLT_MAX, 0, goLabel.c_str()).x : 0;
    std::string who = call.opponent;
    if (!who.empty() && !picked.empty()) who += "  \xC2\xB7  " + picked;
    // Only the name gives way, so go now is never pushed off the screen.
    const float whoRoom = vp->Size.x * .9f - goWidth - (call.goNowGlyph ? gap : 0);
    if (!who.empty() && font->CalcTextSizeA(small, FLT_MAX, 0, who.c_str()).x > whoRoom) {
        const char* end = nullptr;
        font->CalcTextSizeA(small, (std::max)(1.f, whoRoom - font->CalcTextSizeA(small, FLT_MAX, 0, "...").x), 0, who.c_str(), nullptr, &end);
        who = std::string(who.c_str(), end) + "...";
    }
    const float whoWidth = who.empty() ? 0 : font->CalcTextSizeA(small, FLT_MAX, 0, who.c_str()).x;
    const bool second = !who.empty() || call.goNowGlyph;
    const float y = vp->Pos.y + vp->Size.y * top, pad = size * .45f, below = second ? glyph + size * .3f : 0;
    const float bandTop = y - pad, bottom = y + extent.y + pad + below, hairline = (std::max)(1.f, Scale());
    draw->AddRectFilled(ImVec2(vp->Pos.x, bandTop), ImVec2(vp->Pos.x + vp->Size.x, bottom), v2::color::Alpha(colors.ink, .86f));
    draw->AddRectFilled(ImVec2(vp->Pos.x, bandTop), ImVec2(vp->Pos.x + vp->Size.x, bandTop + hairline), rule);
    draw->AddRectFilled(ImVec2(vp->Pos.x, bottom - hairline), ImVec2(vp->Pos.x + vp->Size.x, bottom), rule);
    draw->AddText(font, size, ImVec2(vp->Pos.x + (vp->Size.x - extent.x) / 2, y), colors.accent, text.c_str());
    if (!second) return;
    const float lineY = y + extent.y + size * .25f;
    float x = vp->Pos.x + (vp->Size.x - whoWidth - goWidth - (whoWidth && goWidth ? gap : 0)) / 2;
    if (!who.empty()) {
        NoteUserText(call.opponent);
        draw->AddText(font, small, ImVec2(x, lineY + (glyph - small) / 2), colors.text, who.c_str());
        x += whoWidth + gap;
    }
    if (call.goNowGlyph) {
        DrawPromptGlyph(draw, call.goNowGlyph, ImVec2(x, lineY), glyph, MenuArt(), glyph / 32);
        draw->AddText(font, small, ImVec2(x + glyph + small * .35f, lineY + (glyph - small) / 2), colors.text, goLabel.c_str());
    }
}
} // namespace

TrainingCallHud DescribeTrainingCall(const TrainingCallFrame& frame) {
    TrainingCallHud hud;
    if (!frame.battle.available) return hud;
    if (frame.room) hud.room = DescribeTrainingRoom(*frame.room, frame.unread);
    // As SF4 Ember's overlay decides it: called only while the room's call
    // stands for this battle and its count runs.
    hud.called = frame.battle.leavingIn > 0 && frame.call.Live() && frame.call.generation == frame.battle.generation &&
        frame.battle.leavingCall == frame.call.serial;
    return hud;
}

void DrawTrainingCall(const TrainingCallFrame& frame, const TrainingCallHud& hud, const TrainingCallPlace& place) {
    if (!frame.battle.available) return;
    // The line only with nothing over the battle; the band over the shell and
    // the game's pause menu too (its count waits for the battle to step), with
    // go now only where it can be pressed.
    const bool over = !frame.shellShown && !frame.battle.paused;
    if (!hud.called) {
        if (over) DrawRoomLine(hud.room, place.roomLineTop);
        return;
    }
    ChallengerCall challenger;
    std::string picked;
    if (frame.room) {
        challenger = DescribeChallenger(*frame.room, frame.call);
        if (const room::Member* opponent = room::FindMember(*frame.room, frame.call.opponent))
            if (const SeatLook look = SharedLook(*opponent); look.picked) picked = LineupName(look.lineup);
    }
    challenger.called = true;
    // Behind another window only the pad's View can go now, so the band offers
    // that one there; Enter needs the focus.
    const bool padBehind = !frame.focused && frame.device.connected && frame.device.type == input::PadXInput;
    if (over && (frame.focused || padBehind)) challenger.goNowGlyph = GoNowGlyph(frame.focused ? MenuPromptDevice() : input::PadXInput);
    DrawChallengerBand(challenger, picked, place.bandTop);
}

} }
