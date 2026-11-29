#include "ChatDraftField.hxx"
#include "Theme.hxx"
#include "../common/Localization.hxx"
#include <imgui_internal.h>

namespace sf4e { namespace ui {
namespace {
int CaretToEnd(ImGuiInputTextCallbackData* data) {
    bool* fresh = static_cast<bool*>(data->UserData);
    if (*fresh) { *fresh = false; data->CursorPos = data->BufTextLen; data->SelectionStart = data->SelectionEnd = data->CursorPos; }
    return 0;
}
}

ChatDraftField DrawChatDraftField(const char* id, char* buffer, std::size_t size, float width, bool takeKeyboard, bool changed) {
    const float s = Scale();
    if (changed)
        if (auto* state = ImGui::GetInputTextState(ImGui::GetID(id))) state->ReloadUserBufAndMoveToEnd();
    bool fresh = takeKeyboard;
    if (takeKeyboard) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(width);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4 * s);
    const bool edited = ImGui::InputTextWithHint(id, loc::T("chat.hint"), buffer, size, ImGuiInputTextFlags_CallbackAlways, CaretToEnd, &fresh);
    ImGui::PopStyleVar();
    ChatDraftField field;
    field.min = ImGui::GetItemRectMin(); field.max = ImGui::GetItemRectMax();
    if (ImGui::IsItemActive()) ImGui::GetWindowDrawList()->AddRect(field.min, field.max, palette::Ember, 4 * s, 0, 2 * s);
    field.edited = edited && !ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    return field;
}

ChatCounter ChatCounterOf(int bytesLeft) {
    ChatCounter counter;
    counter.text = loc::Tf("chat.remaining", bytesLeft);
    counter.width = ImGui::CalcTextSize(counter.text.c_str()).x;
    counter.color = bytesLeft <= 0 ? ImGui::ColorConvertFloat4ToU32(ToneColor(Tone::Error)) :
        bytesLeft <= 32 ? ImGui::ColorConvertFloat4ToU32(ToneColor(Tone::Pending)) : palette::Muted;
    return counter;
}
} }
