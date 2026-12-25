#include "CameraPanelParts.hxx"
#include "ReplayPlaybackHud.hxx"
#include "TrainingPanel.hxx"
#include "V2.hxx"
#include "../common/Localization.hxx"
#include <imgui.h>
#include <algorithm>
#include <initializer_list>
#include <string>
#include <vector>

// The panel's Replay tab (CameraPanelParts.hxx: ReplayTab): the replay's options as a list, driven by the pad, the
// arrow keys and the mouse. Each change is the transport's command (ReplayTransport.hxx: OptionCommands), the one the
// strip's buttons and keys sent before, so the playback keeps the only state. The one exception is the Takeover
// countdown, the player's own choice kept in training.json (TrainingPanel.hxx: TakeoverCountdown).
namespace sf4e { namespace ui { namespace camerapanel {
namespace {
using replaytransport::ReplayOption;
// The row the pad and the arrow keys are on.
int s_row = 0;
// A row: what it sets, its value now and every value it can show (its button is as wide as the widest of them).
struct OptionRow {
    ReplayOption option;
    const char* label;
    std::string value;
    std::vector<std::string> values;
    bool off = false;
};
const char* SpeedWord(int divisor) {
    return loc::T(divisor == 4 ? "replays.controls.speed_quarter" : divisor == 2 ? "replays.controls.speed_half" : "replays.controls.speed_full");
}
const char* OtherWord(takeover::Other other) {
    switch (other) {
    case takeover::Other::Stand: return loc::T("replays.options.stand");
    case takeover::Other::Block: return loc::T("replays.options.block");
    case takeover::Other::LowBlock: return loc::T("replays.options.low");
    case takeover::Other::FollowReplay: break;
    }
    return loc::T("replays.options.follow");
}
std::string CountdownWord(int seconds) {
    return seconds == 0 ? std::string(loc::T("common.off")) : loc::Tf("replays.options.seconds", seconds);
}
std::vector<OptionRow> RowsOf(const ReplayBar& bar) {
    const std::string on = loc::T("common.on"), off = loc::T("common.off");
    std::vector<OptionRow> rows;
    rows.push_back({ReplayOption::Speed, loc::T("replays.controls.speed"), SpeedWord(bar.divisor), {SpeedWord(1), SpeedWord(2), SpeedWord(4)}});
    // The lanes need the replay's inputs, read as it starts.
    rows.push_back({ReplayOption::Lanes, loc::T("replays.options.lanes"), bar.lanes ? on : off, {on, off}, !bar.lanesKnown});
    rows.push_back({ReplayOption::Meter, loc::T("replays.options.meter"), bar.meter ? on : off, {on, off}});
    std::vector<std::string> others;
    for (int o = 0; o < takeover::OtherCount; ++o) others.push_back(OtherWord(static_cast<takeover::Other>(o)));
    rows.push_back({ReplayOption::Other, loc::T("replays.options.other"), OtherWord(bar.other), others});
    std::vector<std::string> lengths;
    for (const int seconds : takeover::kCountInChoices) lengths.push_back(CountdownWord(seconds));
    rows.push_back({ReplayOption::Countdown, loc::T("replays.options.countdown"), CountdownWord(TakeoverCountdown()), lengths});
    const std::string shown = loc::T("replays.options.shown"), hidden = loc::T("replays.options.hidden");
    rows.push_back({ReplayOption::Bar, loc::T("replays.options.bar"), bar.barHidden ? hidden : shown, {shown, hidden}});
    return rows;
}
void Change(const ReplayBar& bar, ReplayOption option, int step) {
    if (option == ReplayOption::Countdown) { SetTakeoverCountdown(takeover::StepCountIn(TakeoverCountdown(), step)); return; }
    if (!bar.send) return;
    for (const auto command : replaytransport::OptionCommands(option, step)) bar.send(command);
}
bool Pressed(std::initializer_list<ImGuiKey> keys) {
    for (const ImGuiKey key : keys) if (ImGui::IsKeyPressed(key, true)) return true;
    return false;
}
}  // namespace

void ReplayTabOpened() { s_row = 0; }

bool ReplayTab(const ReplayBar& bar, bool keys) {
    const auto& c = v2::Colors();
    const std::vector<OptionRow> rows = RowsOf(bar);
    s_row = std::clamp(s_row, 0, static_cast<int>(rows.size()) - 1);
    // A takeover's fighter has the pad and the keys: then the tab takes the mouse only.
    const bool takes = keys && bar.takeover == takeover::Phase::Off && !ImGui::GetIO().WantTextInput;
    bool close = false;
    if (takes) {
        if (Pressed({ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow})) s_row = (s_row + static_cast<int>(rows.size()) - 1) % static_cast<int>(rows.size());
        if (Pressed({ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow})) s_row = (s_row + 1) % static_cast<int>(rows.size());
        const OptionRow& row = rows[s_row];
        if (!row.off) {
            if (Pressed({ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft, ImGuiKey_LeftArrow})) Change(bar, row.option, -1);
            if (Pressed({ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight, ImGuiKey_RightArrow})) Change(bar, row.option, 1);
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false)) Change(bar, row.option, 0);
        }
        close = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
    }
    const float gap = ImGui::GetStyle().ItemSpacing.x, left = ImGui::GetCursorScreenPos().x;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const OptionRow& row = rows[i];
        ImGui::PushID(i);
        const float top = ImGui::GetCursorScreenPos().y;
        float widest = 0;
        for (const auto& value : row.values) widest = (std::max)(widest, ButtonWidth(value.c_str()));
        const ReplayOption option = row.option;
        const std::vector<Button> run{{"<", nullptr, [&bar, option, i] { s_row = i; Change(bar, option, -1); }, false, row.off},
            {row.value.c_str(), nullptr, [&bar, option, i] { s_row = i; Change(bar, option, 0); }, i == s_row && takes, row.off},
            {">", nullptr, [&bar, option, i] { s_row = i; Change(bar, option, 1); }, false, row.off}};
        const float runWidth = ButtonWidth("<") + widest + ButtonWidth(">") + 2 * gap, end = RowEnd();
        // A label too long for its row puts the value under it, at the row's end.
        const bool fits = ImGui::GetCursorPosX() + ImGui::CalcTextSize(row.label).x + gap + runWidth <= end;
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, row.off ? c.muted : i == s_row ? c.accent : c.text);
        ImGui::TextUnformatted(row.label);
        ImGui::PopStyleColor();
        if (fits) ImGui::SameLine(end - runWidth);
        else ImGui::SetCursorPosX(end - runWidth);
        Draw(run[0], ButtonWidth("<")); ImGui::SameLine();
        Draw(run[1], widest); ImGui::SameLine();
        Draw(run[2], ButtonWidth(">"));
        // The row the pad is on: a mark in the padding at its left.
        if (i == s_row) {
            const float bottom = ImGui::GetItemRectMax().y;
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(left - 9 * ImGui::GetStyle().ItemSpacing.x / ItemGap, top),
                ImVec2(left - 6 * ImGui::GetStyle().ItemSpacing.x / ItemGap, bottom), c.accent);
        }
        ImGui::PopID();
    }
    ImGui::Separator();
    ImGui::PushStyleColor(ImGuiCol_Text, c.muted);
    if (bar.takeover != takeover::Phase::Off) ImGui::TextWrapped("%s", loc::T("replays.options.takeover"));
    else {
        const std::string adjust = std::string(loc::T("pad_setup.step.left")) + " " + loc::T("pad_setup.step.right");
        ImGui::TextWrapped("%s", loc::Tf("replays.options.keys", PadButtonNames({"A"}), adjust, PadButtonNames({"B"})).c_str());
    }
    ImGui::PopStyleColor();
    return close;
}
} } }
