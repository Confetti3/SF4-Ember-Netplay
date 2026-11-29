#include "FightChatBox.hxx"
#include "Theme.hxx"
#include "V2.hxx"
#include <imgui.h>
#include <algorithm>

namespace sf4e { namespace ui {
FightChatBoxKeys DrawFightChatBox(const FightChatBoxView& view, ChatOutbox& outbox, double now, const MatchStripBox& strip) {
    const auto* vp = ImGui::GetMainViewport();
    const float s = Scale(), pad = 10 * s, gap = 4 * s, lineHeight = ImGui::GetTextLineHeight();
    // Wider than the feed on a small picture, where a third of it would not hold a sentence.
    const float width = (std::min)(vp->Size.x * .94f, (std::max)(vp->Size.x * .3f, 380 * s)), inner = width - 2 * pad;
    // Counted before the field takes this frame's typing, as the box's height is.
    const ChatCounter counter = ChatCounterOf(outbox.BytesLeft());
    const float noteHeight = (std::max)(lineHeight, ImGui::CalcTextSize(view.note.c_str(), nullptr, false, inner).y);
    // The conversation stands a little apart from the line over the field.
    const float apart = view.recent.empty() ? 0 : 6 * s;
    // The window is as tall as what it holds, known before it begins, so it never draws a frame at another size.
    float height = 2 * pad + apart + lineHeight + gap + ImGui::GetFrameHeight() + gap + noteHeight;
    for (const auto& entry : view.recent) height += FightChatLineSize(entry, inner).y + gap;
    const ImVec2 at = PlaceFightChat(strip, width, height);
    ImGui::SetNextWindowPos(at, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGui::SetNextWindowBgAlpha(0);
    // The box is the only thing of Ember's open over the fight, and its field keeps the keyboard.
    const bool takeKeyboard = !ImGui::IsAnyItemActive();
    if (takeKeyboard) ImGui::SetNextWindowFocus();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, gap));
    ImGui::Begin("Fight chat box", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
    auto* draw = ImGui::GetWindowDrawList();
    // The feed's ground, deeper since this one is read and written in, with the panels' edge.
    draw->AddRectFilled(at, ImVec2(at.x + width, at.y + height), FightChatGround(.88f), 4 * s);
    draw->AddRect(at, ImVec2(at.x + width, at.y + height), v2::color::Alpha(v2::Colors().border, .6f), 4 * s, 0, Hairline());
    for (const auto& entry : view.recent) {
        const ImVec2 size = DrawFightChatLine(draw, ImGui::GetCursorScreenPos(), inner, entry);
        ImGui::Dummy(ImVec2(inner, size.y));
    }
    // The line over the field: who is typing, and at its right the room left in the message.
    const ImVec2 over(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y + apart);
    const std::string typing = v2::Fit(view.typing, inner - counter.width - 12 * s, ImGui::GetFontSize(), nullptr, false);
    draw->AddText(over, palette::Muted, typing.c_str());
    draw->AddText(ImVec2(over.x + inner - counter.width, over.y), counter.color, counter.text.c_str());
    NoteUserText(view.typing);
    ImGui::Dummy(ImVec2(inner, apart + lineHeight));

    outbox.Field("##fight-draft", inner, takeKeyboard, true, now);
    FightChatBoxKeys keys;
    keys.send = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    keys.close = ImGui::IsKeyPressed(ImGuiKey_Escape, false);

    draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImGui::GetCursorScreenPos(), ImGui::ColorConvertFloat4ToU32(ToneColor(view.noteTone)),
        view.note.c_str(), nullptr, inner);
    ImGui::End();
    ImGui::PopStyleVar(3);
    return keys;
}
} }
