#include "TrainingPanel.hxx"
#include "Theme.hxx"
#include "GameMenu.hxx"
#include "MenuRows.hxx"
#include "TextPill.hxx"
#include "InputGlyphs.hxx"
#include "../common/ButtonLayoutTypes.hxx"
#include "../common/FighterCatalog.hxx"
#include "../common/Localization.hxx"
#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <string>
#include <vector>

// What the Training HUD says over the fight besides the meter: the call's
// banner, the room line and the keys of a fight Ember's menu opens over.
namespace sf4e { namespace ui {
// The match is ready: across the middle of the screen while the battle is
// about to be taken away, while the call stands. Under it, smaller: who sat
// down, and go now when it can be pressed.
void ChallengerBanner(const training::View& view, const ChallengerCall& call) {
    if (view.leavingIn <= 0 || !call.called) return;
    const auto* vp = ImGui::GetMainViewport();
    auto* draw = ImGui::GetForegroundDrawList();
    auto* font = ImGui::GetFont();
    const char* text = loc::T("training.challenger");
    // A long translation in a narrow window shrinks to nine tenths of its width.
    const float tall = vp->Size.y * .075f, wide = font->CalcTextSizeA(tall, FLT_MAX, 0, text).x;
    const float size = wide > vp->Size.x * .9f ? tall * vp->Size.x * .9f / wide : tall;
    const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0, text);
    const float small = size * .4f, glyph = small * 1.4f, gap = small * 1.5f;
    const auto goLabel = call.goNowGlyph ? PromptLabel(call.goNowGlyph, loc::T("training.go_now"), MenuPromptBrand()) : std::string();
    const char* goNow = call.goNowGlyph ? goLabel.c_str() : nullptr;
    const float goWidth = goNow ? glyph + small * .35f + font->CalcTextSizeA(small, FLT_MAX, 0, goNow).x : 0;
    if (goNow) ReportMenuText("challenger-go-now", small, glyph, goWidth, vp->Size.x * .9f);
    std::string who = call.opponent;
    if (const auto* fighter = who.empty() ? nullptr : selection::FindFighter(call.fighter)) who += "  \xC2\xB7  " + std::string(fighter->name);
    // Only the name gives way, so go now is never pushed off the screen.
    const float whoRoom = vp->Size.x * .9f - goWidth - (goNow ? gap : 0);
    if (!who.empty() && font->CalcTextSizeA(small, FLT_MAX, 0, who.c_str()).x > whoRoom) {
        const char* end = nullptr;
        font->CalcTextSizeA(small, (std::max)(1.f, whoRoom - font->CalcTextSizeA(small, FLT_MAX, 0, "...").x), 0, who.c_str(), nullptr, &end);
        who = std::string(who.c_str(), end) + "...";
    }
    const float whoWidth = who.empty() ? 0 : font->CalcTextSizeA(small, FLT_MAX, 0, who.c_str()).x;
    const bool second = !who.empty() || goNow;
    const float y = vp->Pos.y + vp->Size.y * .42f, band = size * 1.8f, below = second ? glyph + size * .3f : 0;
    draw->AddRectFilled(ImVec2(vp->Pos.x, y - (band - extent.y) / 2), ImVec2(vp->Pos.x + vp->Size.x, y + (band + extent.y) / 2 + below), IM_COL32(0, 0, 0, 170));
    const ImVec2 at(vp->Pos.x + (vp->Size.x - extent.x) / 2, y);
    // Lit and dim by turns, as the game's banner flashes.
    const ImU32 colour = (view.leavingIn / 8) % 2 ? IM_COL32(255, 214, 72, 255) : palette::Ember;
    for (const ImVec2 offset : {ImVec2(-2, 0), ImVec2(2, 0), ImVec2(0, -2), ImVec2(0, 2)})
        draw->AddText(font, size, ImVec2(at.x + offset.x, at.y + offset.y), IM_COL32(10, 10, 10, 255), text);
    draw->AddText(font, size, at, colour, text);
    if (!second) return;
    const float lineY = y + extent.y + size * .25f;
    float x = vp->Pos.x + (vp->Size.x - whoWidth - goWidth - (whoWidth && goWidth ? gap : 0)) / 2;
    if (!who.empty()) {
        NoteUserText(call.opponent);
        draw->AddText(font, small, ImVec2(x, lineY + (glyph - small) / 2), palette::Ivory, who.c_str());
        x += whoWidth + gap;
    }
    if (goNow) {
        DrawPromptGlyph(draw, call.goNowGlyph, ImVec2(x, lineY), glyph, MenuArt(), glyph / 32);
        draw->AddText(font, small, ImVec2(x + glyph + small * .35f, lineY + (glyph - small) / 2), palette::Ivory, goNow);
    }
}
// The seconds left before a recording starts (View::countdown, in simulated
// frames), large across the middle of the screen with the words under it.
void DrawTrainingCountdown(const training::View& view) {
    if (view.countdown <= 0) return;
    const auto* vp = ImGui::GetMainViewport();
    auto* draw = ImGui::GetForegroundDrawList();
    auto* font = ImGui::GetFont();
    const std::string number = std::to_string((view.countdown + 59) / 60);
    const char* words = loc::T("training.countdown");
    const float tall = vp->Size.y * .16f, small = vp->Size.y * .035f;
    const float wordsWidth = font->CalcTextSizeA(small, FLT_MAX, 0, words).x, shrink = wordsWidth > vp->Size.x * .9f ? vp->Size.x * .9f / wordsWidth : 1.f;
    const ImVec2 extent = font->CalcTextSizeA(tall, FLT_MAX, 0, number.c_str());
    const ImVec2 at(vp->Pos.x + (vp->Size.x - extent.x) / 2, vp->Pos.y + vp->Size.y * .3f);
    for (const ImVec2 offset : {ImVec2(-3, 0), ImVec2(3, 0), ImVec2(0, -3), ImVec2(0, 3)})
        draw->AddText(font, tall, ImVec2(at.x + offset.x, at.y + offset.y), IM_COL32(10, 10, 10, 255), number.c_str());
    draw->AddText(font, tall, at, IM_COL32(255, 214, 72, 255), number.c_str());
    const float line = small * shrink, lineWidth = wordsWidth * shrink;
    draw->AddText(font, line, ImVec2(vp->Pos.x + (vp->Size.x - lineWidth) / 2, at.y + extent.y + small * .4f), palette::Ivory, words);
}
void DrawTrainingRoomStatus(const TrainingRoomStatus& status) {
    if (status.Empty()) return;
    const auto* vp = ImGui::GetMainViewport();
    const float hudScale = TrainingHudScale();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x / 2, vp->Pos.y + vp->Size.y * TrainingRoomStatusTop), ImGuiCond_Always, ImVec2(.5f, 0));
    ImGui::SetNextWindowBgAlpha(TrainingHudBackground);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6 * hudScale, 3 * hudScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    if (ImGui::Begin("Training room status", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing)) {
        ImGui::SetWindowFontScale(.8f * hudScale / Scale());
        // The players' names give way so the line stays within two fifths of
        // the screen, clear of the gauges at the sides. Ember's own words keep
        // their room; the two names share what is left: half each, and either
        // takes what the other does not need. Each keeps at least a letter and
        // "...", so where Ember's words alone fill that room (a narrow screen,
        // a long translation) the line is those words and the two shortest
        // names; the render test holds every translation within nine tenths of
        // the screen.
        const auto width = [](const std::string& text) { return ImGui::CalcTextSize(text.c_str()).x; };
        const bool hasRoom = !status.room.empty(), hasOpponent = !status.opponent.empty();
        const std::string mark = "W";
        const float fixed = width(TrainingRoomLine(status, hasRoom ? mark : std::string(), mark)) - (hasRoom ? width(mark) : 0) - (hasOpponent ? width(mark) : 0);
        const float spare = (std::max)(0.f, vp->Size.x * .4f - fixed), least = width("W...");
        const float roomWidth = hasRoom ? width(status.room) : 0, opponentWidth = hasOpponent ? width(status.opponent) : 0;
        const float half = hasRoom && hasOpponent ? spare / 2 : spare;
        const float roomFits = (std::min)(roomWidth, (std::max)(half, spare - (std::min)(opponentWidth, half)));
        const float opponentFits = (std::min)(opponentWidth, spare - roomFits);
        const std::string line = TrainingRoomLine(status, hasRoom ? FitLabel(status.room, (std::max)(least, roomFits)) : std::string(),
            hasOpponent ? FitLabel(status.opponent, (std::max)(least, opponentFits)) : std::string());
        ReportMenuText("training-room-line", ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight(), width(line), vp->Size.x * .9f);
        NoteUserText(line);
        ImGui::TextDisabled("%s", line.c_str());
        ImGui::SetWindowFontScale(1.f);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}
void DrawMatchKeysNotice(std::initializer_list<const char*> keys) {
    const auto* vp=ImGui::GetMainViewport();
    const float hudScale=TrainingHudScale();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x+vp->Size.x/2,vp->Pos.y+vp->Size.y*TrainingMeterBottom()+4*hudScale),ImGuiCond_Always,ImVec2(.5f,0));
    ImGui::SetNextWindowBgAlpha(TrainingHudBackground);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(4*hudScale,3*hudScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0.f);
    if(ImGui::Begin(MatchKeysWindow,nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoSavedSettings|
        ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoFocusOnAppearing)) {
        ImGui::SetWindowFontScale(.8f*hudScale/Scale());
        // Ember's own words, so each line must fit the screen in every language.
        for(const char* key:keys){
            const char* line=loc::T(key);
            ReportMenuText(key,ImGui::GetTextLineHeight(),ImGui::GetTextLineHeight(),ImGui::CalcTextSize(line).x,vp->Size.x*.9f);
            ImGui::TextDisabled("%s",line);
        }
        ImGui::SetWindowFontScale(1.f);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}
} }
