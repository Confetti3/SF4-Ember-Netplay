#include "ButtonLayoutProfiles.hxx"
#include "GameMenu.hxx"

namespace sf4e { namespace ui {
using namespace gamepads;
namespace {
unsigned UsedSlots(const LayoutProfiles& profiles) {
    return static_cast<unsigned>(std::count_if(profiles.begin(), profiles.end(), [](const std::optional<LayoutProfile>& p) { return p.has_value(); }));
}
// A row's value: its state first (In use, Missing 2), then what it holds.
std::string ListValue(const std::string& state, const std::string& summary) { return state.empty() ? summary : state + " \xC2\xB7 " + summary; }
}
std::string ProfileName(unsigned slot) { return loc::Tf("button_layout.profile", std::to_string(slot + 1)); }
std::string ProfileRowId(unsigned slot) { return "profile-" + std::to_string(slot + 1); }
std::string JoinedParts(const std::vector<std::string>& parts) {
    std::string text;
    for (const auto& part : parts) text += (text.empty() ? "" : ", ") + part;
    return text;
}
LayoutListItem LayoutListItemOf(const std::string& id) {
    for (const auto& preset : LayoutPresets) if (id == std::string("layout-") + preset.id) return {&preset, {}};
    for (unsigned slot = 0; slot < ProfileSlots; ++slot) if (id == ProfileRowId(slot)) return {nullptr, slot};
    return {};
}
LayoutListItem LayoutInUse(const PadView& pad, const LayoutProfiles& profiles) {
    if (const auto slot = ProfileHolding(profiles, CurrentLayout(pad))) return {nullptr, slot};
    return {pad.stored ? PresetOf(CurrentLayout(pad).buttons) : nullptr, {}};
}
std::string LayoutInUseName(const PadView& pad, const LayoutProfiles& profiles) {
    const auto inUse = LayoutInUse(pad, profiles);
    return inUse.slot ? ProfileName(*inUse.slot) : LayoutName(pad.stored);
}
std::string LayoutInUseRowId(const PadView& pad, const LayoutProfiles& profiles) {
    const auto inUse = LayoutInUse(pad, profiles);
    return inUse.slot ? ProfileRowId(*inUse.slot) : std::string("layout-") + (inUse.preset ? inUse.preset : &LayoutPresets[0])->id;
}
std::string LayoutSummary(const PadView& pad, const ButtonLayout& buttons) {
    std::vector<std::string> parts;
    for (unsigned i = 0; i < buttons.size(); ++i)
        if (buttons[i] && std::find(AttackMasks.begin(), AttackMasks.end(), buttons[i]) == AttackMasks.end())
            parts.push_back(loc::Tf("button_layout.combined", AttackLongName(buttons[i]), pad.buttonNames[i]));
    return parts.empty() ? std::string(loc::T("button_layout.no_combined")) : JoinedParts(parts);
}
std::vector<std::string> MissingOnPad(const PadView& pad, const LayoutProfile& layout) {
    std::vector<std::string> parts;
    for (unsigned i = 0; i < layout.buttons.size(); ++i) {
        if (pad.has[i]) continue;
        if (layout.buttons[i]) parts.push_back(pad.buttonNames[i] + " (" + AttackLongName(layout.buttons[i]) + ")");
        for (unsigned action = 0; action < BoundActionCount; ++action)
            if (layout.bound[action] == static_cast<int>(i)) parts.push_back(pad.buttonNames[i] + " (" + loc::T(BoundActionRows[action].label) + ")");
    }
    for (unsigned extra = 0; extra < ExtraCount; ++extra)
        if (!pad.hasExtras[extra] && layout.extras[extra] >= 0) parts.push_back(ExtraButtonName(pad, extra) + " (" + CopyTargetName(pad, layout.extras[extra]) + ")");
    return parts;
}
MenuEntry LayoutRow(const PadView& pad, const LayoutProfiles& profiles, bool editable, const std::string& unavailable) {
    auto row = Row("layout", loc::T("button_layout.layout"), unavailable, editable);
    row.value = LayoutInUseName(pad, profiles);
    if (editable) {
        const auto layout = CurrentLayout(pad);
        const auto missing = MissingOnPad(pad, layout);
        row.detail = (missing.empty() ? LayoutSummary(pad, layout.buttons) : loc::Tf("button_layout.not_on_pad", JoinedParts(missing))) + "\n\n" + loc::T("button_layout.layout_detail");
    }
    row.quiet = !row.enabled;
    return row;
}
MenuEntry SaveProfileRow(const PadView& pad, const LayoutProfiles& profiles, bool editable, const std::string& unavailable) {
    const auto held = LayoutInUse(pad, profiles).slot;
    const auto free = FirstFreeProfile(profiles);
    auto row = Row("save-profile", loc::T("button_layout.save_profile"), unavailable, editable && !held);
    row.value = held ? ProfileName(*held) : free ? ProfileName(*free) : std::string(loc::T("button_layout.choose_slot"));
    if (editable) row.detail = held ? loc::Tf("button_layout.save_profile_saved", ProfileName(*held)) :
        free ? loc::Tf("button_layout.save_profile_detail", ProfileName(*free), LayoutSummary(pad, CurrentLayout(pad).buttons)) : std::string(loc::T("button_layout.save_profile_full"));
    row.quiet = !row.enabled;
    return row;
}
LayoutProfile LayoutShown(const PadView& pad, const LayoutProfiles& profiles, const LayoutListItem& item) {
    if (item.preset) { auto shown = CurrentLayout(pad); shown.buttons = item.preset->buttons; return shown; }
    if (item.slot && profiles[*item.slot]) return *profiles[*item.slot];
    return CurrentLayout(pad);
}
std::vector<MenuEntry> LayoutListRows(const PadView& pad, const LayoutProfiles& profiles) {
    std::vector<MenuEntry> rows;
    const auto inUse = LayoutInUse(pad, profiles);
    // A row in use says so; one that does not fit the pad says how many buttons it lacks, and the pane which.
    const auto missingState = [&](const LayoutProfile& layout, std::vector<std::string>& missing) {
        missing = MissingOnPad(pad, layout);
        return missing.empty() ? std::string() : loc::Tf("button_layout.missing_count", std::to_string(missing.size()));
    };
    const auto missingLine = [](const std::vector<std::string>& missing) { return missing.empty() ? std::string() : loc::Tf("button_layout.not_on_pad", JoinedParts(missing)) + "\n\n"; };
    for (const auto& preset : LayoutPresets) {
        const auto layout = LayoutShown(pad, profiles, {&preset, {}});
        std::vector<std::string> missing; const auto state = inUse.preset == &preset ? std::string(loc::T("button_layout.in_use")) : missingState(layout, missing);
        auto row = Row(std::string("layout-") + preset.id, loc::T(preset.key),
            std::string(loc::T(preset.detailKey)) + "\n\n" + missingLine(missing) + loc::T("button_layout.use_preset_detail"));
        row.value = ListValue(state, LayoutSummary(pad, preset.buttons));
        row.group = loc::T("button_layout.ready_made"); row.hint = loc::T("button_layout.use");
        rows.push_back(std::move(row));
    }
    const auto group = loc::Tf("button_layout.profiles", std::to_string(UsedSlots(profiles)), std::to_string(ProfileSlots));
    for (unsigned slot = 0; slot < ProfileSlots; ++slot) {
        const auto name = ProfileName(slot);
        // A slot takes the layout in use only while no other slot holds it.
        auto row = Row(ProfileRowId(slot), name, inUse.slot ? loc::Tf("button_layout.save_profile_saved", ProfileName(*inUse.slot)) :
            loc::Tf("button_layout.empty_detail", LayoutSummary(pad, pad.table)));
        row.value = loc::T("button_layout.empty"); if (!inUse.slot) row.hint = loc::T("button_layout.save_here");
        if (const auto& profile = profiles[slot]) {
            std::vector<std::string> missing; const auto state = inUse.slot == slot ? std::string(loc::T("button_layout.in_use")) : missingState(*profile, missing);
            row.value = ListValue(state, LayoutSummary(pad, profile->buttons));
            row.detail = missingLine(missing) + loc::Tf(inUse.slot == slot ? "button_layout.use_current_detail" : "button_layout.use_profile_detail", name);
            row.hint = loc::T("button_layout.use");
        }
        row.group = group; rows.push_back(std::move(row));
    }
    return rows;
}
std::vector<std::pair<std::string, std::string>> LayoutActionLines(const PadView& pad, const LayoutProfile& layout) {
    std::vector<std::pair<std::string, std::string>> lines;
    for (const auto& function : LayoutFunctions) {
        std::vector<std::string> buttons;
        for (unsigned i = 0; i < layout.buttons.size(); ++i) if (layout.buttons[i] == function.mask)
            buttons.push_back(pad.has[i] ? pad.buttonNames[i] : loc::Tf("button_layout.not_on_pad_short", pad.buttonNames[i]));
        for (unsigned button = 0; button < SystemButtonCount; ++button)
            if (layout.system[button] == function.mask) buttons.push_back(CopyTargetName(pad, SystemButtons[button].target));
        lines.push_back({loc::T(function.key), buttons.empty() ? std::string(loc::T("button_layout.no_button")) : JoinedParts(buttons)});
    }
    // The bound actions read as the Button layout rows read them, with the layout's bindings.
    auto shown = pad; shown.table = layout.buttons; shown.stored = layout;
    shown.menuButtons = LayerMenuButtons(layout.bound, pad.has);
    for (unsigned action = 0; action < BoundActionCount; ++action)
        lines.push_back({loc::T(BoundActionRows[action].label), BoundButtonValue(shown, static_cast<BoundAction>(action))});
    for (unsigned extra = 0; extra < ExtraCount; ++extra) if (pad.hasExtras[extra] || layout.extras[extra] >= 0) {
        const auto copy = layout.extras[extra];
        auto value = copy >= 0 ? loc::Tf("button_layout.extra_copy", CopyTargetName(pad, copy)) : std::string(loc::T("common.off"));
        lines.push_back({ExtraButtonName(pad, extra), pad.hasExtras[extra] ? value : loc::Tf("button_layout.not_on_pad_short", value)});
    }
    return lines;
}
void DrawLayoutListDetail(const PadView& pad, const LayoutProfiles& profiles, const std::string& id) {
    const auto item = LayoutListItemOf(id);
    if (!item.preset && !item.slot) return;
    const bool empty = item.slot && !profiles[*item.slot];
    const float s = Scale();
    ImGui::Dummy(ImVec2(0, 8 * s));
    v2::Paragraph(loc::T(empty ? "button_layout.saving_stores" : "button_layout.each_button"), 13 * s, v2::Colors().muted, HeadingFont());
    const float column = ImGui::GetContentRegionAvail().x * .5f;
    for (const auto& line : LayoutActionLines(pad, LayoutShown(pad, profiles, item))) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette::Muted));
        ImGui::TextUnformatted(line.first.c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine(column);
        ImGui::TextUnformatted(line.second.c_str());
    }
}
} }
