#include "ButtonLayoutScreen.hxx"
#include "ButtonLayoutProfiles.hxx"
#include "GameMenu.hxx"
#include "TextPill.hxx"

namespace sf4e { namespace ui {
using namespace gamepads;
std::string LayoutName(const std::optional<LayoutProfile>& layout) {
    const auto* preset = layout ? PresetOf(layout->buttons) : nullptr;
    return loc::T(!layout ? "button_layout.game_layout" : preset ? preset->key : "button_layout.custom");
}
std::string AttackLongName(std::uint32_t mask) {
    for (const auto& function : LayoutFunctions) if (mask == function.mask) return loc::T(function.key);
    return FightName(mask);
}
namespace {
// The wizard's name for a bound input. A hat mask of more than one direction has none.
std::optional<RawInput> BoundInput(const SdlInput& input) {
    if (input.type == SdlBindType::Button) return RawInput{RawKind::Button, input.index};
    if (input.type == SdlBindType::Hat) {
        for (unsigned bit = 0; bit < 4; ++bit) if (input.hatMask == 1 << bit) return RawInput{static_cast<RawKind>(bit + 1), input.index};
        return {};
    }
    const int half = AxisHalf(input.min, input.max);
    return RawInput{!half ? RawKind::Trigger : half > 0 ? RawKind::AxisPlus : RawKind::AxisMinus, input.index};
}
}
FightNames LayoutButtonNames(const PadView& pad, ButtonPrompts prompts) {
    const auto brand = ResolvePrompts(prompts, input::PadXInput, pad.brand).brand;
    if (brand == Brand::PlayStation) return {"Cross", "Circle", "Square", "Triangle", "L1", "R1", "L2", "R2", "L3", "R3"};
    if (brand == Brand::Nintendo) return {"B", "A", "Y", "X", "L", "R", "ZL", "ZR", "LS", "RS"};
    FightNames names = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS"};
    if (brand != Brand::Stick) return names;
    constexpr std::array<const char*, 10> targets = {"a", "b", "x", "y", "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger", "leftstick", "rightstick"};
    for (const auto& binding : pad.bindings)
        for (unsigned i = 0; i < targets.size(); ++i) if (SameTarget(binding.output, SdlTarget(targets[i])))
            if (auto raw = BoundInput(binding.input)) { raw->numberedHat = pad.numberedHats; names[i] = RawInputName(*raw); }
    return names;
}
std::string ExtraButtonName(const PadView& pad, unsigned extra) {
    const auto brand = pad.brand.brand;
    switch (static_cast<Extra>(extra)) {
    case Extra::Touchpad: return loc::T("button_layout.extra.touchpad");
    case Extra::Home:
        if (brand == Brand::PlayStation) return "PS";
        if (brand == Brand::Xbox) return "Xbox";
        return loc::T("button_layout.extra.home");
    case Extra::Share:
        // SDL's misc1: Share on Xbox Series pads, the microphone button on a DualSense, Capture on Nintendo pads.
        if (brand == Brand::Xbox) return "Share";
        if (brand == Brand::PlayStation) return loc::T("button_layout.extra.mute");
        if (brand == Brand::Nintendo) return "Capture";
        return loc::T("button_layout.extra.misc");
    case Extra::RightPaddle1: return loc::Tf("button_layout.extra.right_paddle", "1");
    case Extra::LeftPaddle1: return loc::Tf("button_layout.extra.left_paddle", "1");
    case Extra::RightPaddle2: return loc::Tf("button_layout.extra.right_paddle", "2");
    case Extra::LeftPaddle2: return loc::Tf("button_layout.extra.left_paddle", "2");
    default: return ExtraIds[extra];
    }
}
std::string CopyTargetName(const PadView& pad, int copy) {
    const auto names = ButtonPositionNames(input::PadXInput, pad.brand);
    return copy == CopiesView ? names.view : copy == CopiesStart ? names.start : pad.buttonNames[copy];
}
namespace {
void Mark(std::vector<MenuEntry>& rows, const LayoutRowMarks& marks) {
    for (auto& row : rows) {
        if (!marks.waiting.empty()) {
            if (row.id == marks.waiting) { row.value = loc::T("button_layout.waiting"); row.valueHighlighted = true; }
            else { row.enabled = false; row.quiet = true; }
        }
        if (row.id == marks.flash) row.valueHighlighted = true;
    }
}
// An extra button's row: Off or what it copies, chosen from the buttons the
// pad has, View and Start, as Steam Input binds a touchpad or paddle.
MenuEntry ExtraButtonRow(const PadView& pad, unsigned extra, bool enabled, const std::string& unavailable) {
    const auto name = ExtraButtonName(pad, extra);
    auto row = Row(ExtraRowId(extra), name, enabled ? loc::Tf("button_layout.extra_detail", name) : unavailable, enabled);
    const auto copy = CopiedButton(CurrentLayout(pad).extras, extra, pad.has);
    row.value = copy ? loc::Tf("button_layout.extra_copy", CopyTargetName(pad, static_cast<int>(*copy))) : std::string(loc::T("common.off"));
    row.chosen = copy ? CopyTargetGlyph(static_cast<int>(*copy)) : "off";
    row.choices.push_back({"off", loc::T("common.off"), ""});
    for (int target = 0; target < CopyTargetCount; ++target) {
        if (target < static_cast<int>(pad.has.size()) && !pad.has[target]) continue;
        const auto fight = target < static_cast<int>(pad.table.size()) ? FightName(pad.table[target]) : std::string();
        row.choices.push_back({CopyTargetGlyph(target), loc::Tf("button_layout.extra_copy", CopyTargetName(pad, target)),
            target >= CopiesView ? std::string(loc::T(target == CopiesView ? "button_layout.copy_view_detail" : "button_layout.copy_start_detail")) :
            loc::Tf("button_layout.button_does", fight.empty() ? std::string(loc::T("button_layout.nothing")) : fight)});
    }
    row.valueHighlighted = std::find(pad.held.begin(), pad.held.end(), ExtraIds[extra]) != pad.held.end();
    row.detailText = DetailText::Name; row.quiet = !row.enabled;
    return row;
}
}
std::vector<MenuEntry> ButtonLayoutRows(const PadView& pad, const LayoutProfiles& profiles, bool editable, const std::string& refused, const LayoutRowMarks& marks) {
    std::vector<MenuEntry> rows;
    const bool absent = pad.state == RowState::Absent;
    const bool setup = pad.state == RowState::GameRead || pad.state == RowState::Unmapped;
    if (setup) {
        auto first = InfoRow("layout-setup-first", loc::T("button_layout.setup_first"), "", loc::Tf("button_layout.setup_first_detail", pad.name));
        first.detailText = DetailText::Name;
        return {std::move(first), Row("setup", loc::T("controllers.choice_setup"), (editable ? std::string(loc::T("controllers.choice_setup_detail")) : refused), editable),
            InfoRow("layout-game-buttons", loc::T("button_layout.system_game_screen"), "", loc::T("button_layout.system_game_screen_detail"))};
    }
    const auto unavailable = absent ? loc::Tf("button_layout.absent_detail", pad.name) : refused;
    auto first = InfoRow(absent ? "layout-absent" : "test", loc::T(absent ? "button_layout.absent" : "button_layout.test"), "",
        absent ? unavailable : loc::Tf("button_layout.test_detail", pad.name));
    first.detailText = DetailText::Name; rows.push_back(std::move(first));
    const auto layout = CurrentLayout(pad);
    const auto missing = MissingAttacks(pad.table, pad.has, layout.system);
    for (const auto& function : LayoutFunctions) {
        auto detail = editable && !absent ? loc::Tf("button_layout.row_detail", loc::T(function.key)) : unavailable;
        if (editable && std::find(missing.begin(), missing.end(), function.mask) != missing.end()) detail += "\n\n" + std::string(loc::T("button_layout.row_missing"));
        auto row = Row(std::string("fn-") + function.id, loc::T(function.key), detail, editable && !absent);
        for (unsigned i = 0; i < pad.has.size(); ++i) if (pad.has[i] && pad.table[i] == function.mask) {
            if (!row.value.empty()) row.value += ", ";
            row.value += pad.buttonNames[i];
        }
        for (unsigned button = 0; button < SystemButtonCount; ++button)
            if (layout.system[button] == function.mask) row.value += (row.value.empty() ? "" : ", ") + CopyTargetName(pad, SystemButtons[button].target);
        if (row.value.empty()) row.value = loc::T("button_layout.no_button");
        row.detailText = DetailText::Name; row.quiet = !row.enabled; rows.push_back(std::move(row));
    }
    // View and Start take an attack from an attack row's capture; until then each is the game's, in fights too.
    for (const auto button : {ViewButton, StartButton}) {
        const bool start = button == StartButton;
        const auto name = CopyTargetName(pad, SystemButtons[button].target);
        const auto& fight = layout.system[button];
        auto row = InfoRow(start ? "start-fight" : "view-fight", loc::Tf("button_layout.view_fight", name),
            !fight ? std::string(loc::T("button_layout.view_game")) : *fight ? AttackLongName(*fight) : std::string(loc::T("button_layout.nothing")),
            !editable || absent ? unavailable : start ? loc::Tf("button_layout.start_fight_detail", name, CopyTargetName(pad, CopiesView)) : loc::Tf("button_layout.view_fight_detail", name));
        row.enabled = editable && !absent; row.detailText = DetailText::Name; row.quiet = !row.enabled; rows.push_back(std::move(row));
        if (editable && !absent && fight)
            rows.push_back(ConfirmRow(start ? "start-game" : "view-game", loc::Tf("button_layout.view_give_back", name), loc::Tf("button_layout.view_give_back_detail", name)));
    }
    // Ember's menu buttons and Training's record, play, reset, save and controls, each set by a press.
    for (unsigned action = 0; action < BoundActionCount; ++action) {
        const auto& bound = BoundActionRows[action];
        auto row = Row(bound.id, loc::T(bound.label), editable && !absent ? std::string(loc::T(bound.detail)) : unavailable, editable && !absent);
        row.value = BoundButtonValue(pad, static_cast<BoundAction>(action));
        row.detailText = DetailText::Name; row.quiet = !row.enabled; rows.push_back(std::move(row));
    }
    bool trainingBound = false;
    for (unsigned action = 0; action < BoundActionCount; ++action) trainingBound |= TrainingClears(action) && layout.bound[action] >= 0;
    if (editable && !absent && trainingBound)
        rows.push_back(ConfirmRow("training-clear", loc::T("button_layout.training_clear"), loc::T("button_layout.training_clear_detail")));
    // One way each direction: off from automatic or a chosen button, automatic from off.
    if (editable && !absent && layout.bound[TrainingControlsButton] != -1)
        rows.push_back(ConfirmRow("training-controls-off", loc::T("button_layout.training_controls_off"), loc::T("button_layout.training_controls_off_detail")));
    if (editable && !absent && layout.bound[TrainingControlsButton] == -1)
        rows.push_back(ConfirmRow("training-controls-auto", loc::T("button_layout.training_controls_auto"), loc::T("button_layout.training_controls_auto_detail")));
    for (unsigned extra = 0; extra < ExtraCount; ++extra)
        if (pad.hasExtras[extra]) rows.push_back(ExtraButtonRow(pad, extra, editable && !absent, unavailable));
    rows.push_back(Row("edit-button", loc::T("button_layout.edit_button"), editable && !absent ? loc::T("button_layout.edit_button_detail") : unavailable, editable && !absent));
    rows.push_back(LayoutRow(pad, profiles, editable && !absent, unavailable));
    rows.push_back(SaveProfileRow(pad, profiles, editable && !absent, unavailable));
    if (editable && !absent && pad.stored) rows.push_back(ConfirmRow("remove", loc::T("button_layout.remove"), loc::T("button_layout.remove_detail")));
    Mark(rows, marks);
    return rows;
}
std::vector<MenuEntry> ButtonEditorRows(const PadView& pad, unsigned button, bool editable) {
    std::vector<MenuEntry> rows;
    for (unsigned i = 0; i < 6; ++i) {
        const auto& function = LayoutFunctions[i];
        rows.push_back(Value(std::string("bit-") + function.id, loc::T(function.key), loc::T(pad.table[button] & function.mask ? "common.on" : "common.off"),
            loc::Tf("button_layout.bit_detail", loc::T(function.key)), editable));
    }
    rows.push_back(Row("clear", loc::T("button_layout.clear"), loc::T("button_layout.clear_detail"), editable && pad.table[button] != 0));
    return rows;
}
namespace {
bool Held(const PadView& pad, const char* glyph) { return std::find(pad.held.begin(), pad.held.end(), glyph) != pad.held.end(); }
void PictureName(const PadView& pad) {
    const float size = 64 * Scale(); const auto at = ImGui::GetCursorScreenPos();
    const auto picture = MenuArt() ? MenuArt()->InputPrompt(pad.picture) : SelectionImage{};
    if (picture.texture) ImGui::GetWindowDrawList()->AddImage(picture.texture, at, ImVec2(at.x + size, at.y + size), picture.uvMin, picture.uvMax);
    ImGui::Dummy(ImVec2(size, size)); ImGui::SameLine();
    NoteUserText(pad.name.c_str()); ImGui::TextWrapped("%s", pad.name.c_str());
}
void LayoutMap(const PadView& pad, PromptBrand brand) {
    const float s = Scale(), size = 40 * s;
    const auto names = NamesOf(pad.table);
    const std::vector<std::vector<unsigned>> lines = {{2, 3, 5, 4}, {0, 1, 7, 6}, {8, 9}};
    auto* draw = ImGui::GetWindowDrawList();
    for (const auto& line : lines) {
        auto at = ImGui::GetCursorScreenPos(); unsigned count = 0; float labelHeight = 0;
        for (auto i : line) if (pad.has[i]) {
            const bool held = Held(pad, LayoutGlyphs[i]);
            DrawPromptGlyph(draw, LayoutGlyphs[i], at, size, MenuArt(), s, 0, brand, held ? 1.f : .35f, &names);
            if (held) draw->AddRectFilled(ImVec2(at.x, at.y + size + 2 * s), ImVec2(at.x + size, at.y + size + 4 * s), palette::Ember);
            const auto label = names[i].empty() ? std::string(loc::T("button_layout.nothing")) : names[i];
            const auto measured = ImGui::GetFont()->CalcTextSizeA(12 * s, FLT_MAX, size, label.c_str());
            labelHeight = (std::max)(labelHeight, measured.y);
            draw->AddText(ImGui::GetFont(), 12 * s, ImVec2(at.x, at.y + size + 6 * s), palette::Muted, label.c_str(), nullptr, size);
            at.x += size + 16 * s; ++count;
        }
        if (count) ImGui::Dummy(ImVec2(0, size + labelHeight + 12 * s));
    }
}
void Attacks(const PadView& pad) {
    ImGui::TextUnformatted(loc::T("button_layout.attacks"));
    std::uint32_t active = 0;
    // pad.held already holds what each held extra button copies (ControllerInventory).
    for (unsigned i = 0; i < pad.has.size(); ++i) if (pad.has[i] && Held(pad, LayoutGlyphs[i])) active |= pad.table[i];
    const float s = Scale(), height = ImGui::GetTextLineHeight(), gap = 6 * s;
    auto at = ImGui::GetCursorScreenPos(); auto* draw = ImGui::GetWindowDrawList();
    for (unsigned i = 0; i < AttackMasks.size(); ++i) {
        const bool held = (active & AttackMasks[i]) != 0;
        const float width = ImGui::CalcTextSize(AttackNames[i]).x + 12 * s;
        DrawButtonPill(draw, AttackNames[i], at, width, height, s, held ? 1.f : .35f, held);
        at.x += width + gap;
    }
    ImGui::Dummy(ImVec2(0, height));
}
}
void DrawButtonLayoutDetail(const PadView& pad, ButtonPrompts prompts, bool capture) {
    PictureName(pad);
    if (pad.state == RowState::GameRead || pad.state == RowState::Unmapped) return;
    LayoutMap(pad, ResolvePrompts(prompts, input::PadXInput, pad.brand));
    if (!capture) Attacks(pad);
}
CaptureCard LayoutCaptureCard(const PadView& pad, const std::optional<std::uint32_t>& mask, double left) {
    return {mask ? loc::Tf("button_layout.press_for", AttackLongName(*mask)) : std::string(loc::T("button_layout.press_to_change")), pad.name, left};
}
CaptureCard BoundCaptureCard(const PadView& pad, BoundAction action, double left) {
    return {loc::Tf("button_layout.press_for", loc::T(BoundActionRows[action].label)), pad.name, left};
}
std::string MenuButtonName(const PadView& pad, std::uint32_t mask, const char* glyph) {
    for (unsigned i = 0; i < LayoutBits.size(); ++i) if (mask == std::uint32_t(1) << LayoutBits[i] && !pad.buttonNames[i].empty()) return pad.buttonNames[i];
    return glyph;
}
std::uint32_t BoundButtonNow(const PadView& pad, BoundAction action) {
    switch (action) {
    case MenuConfirmButton: return pad.menuButtons.confirm;
    case MenuBackButton: return pad.menuButtons.back;
    default: return LayoutButtonMask(ResolveBound(CurrentLayout(pad).bound, pad.table)[action], pad.has);
    }
}
std::string BoundButtonValue(const PadView& pad, BoundAction action) {
    switch (action) {
    case MenuConfirmButton: return MenuButtonName(pad, pad.menuButtons.confirm, pad.menuButtons.confirmGlyph);
    case MenuBackButton: return MenuButtonName(pad, pad.menuButtons.back, pad.menuButtons.backGlyph);
    default: {
        const auto bound = CurrentLayout(pad).bound;
        const auto resolved = ResolveBound(bound, pad.table)[action];
        if (bound[action] == BoundAuto)
            return resolved < 0 ? loc::Tf("button_layout.auto_off", pad.buttonNames[AutoControlsButton]) : loc::Tf("button_layout.auto_on", pad.buttonNames[resolved]);
        return resolved < 0 ? std::string(loc::T("common.off")) : pad.buttonNames[resolved];
    }
    }
}
std::optional<BoundAction> BoundActionTaking(const PadView& pad, BoundAction action, std::uint32_t mask) {
    // Automatic gives way to a button chosen: it is never the one that refuses.
    const auto bound = CurrentLayout(pad).bound;
    for (unsigned other = 0; other < BoundActionCount; ++other)
        if (other != action && BoundActions[other].group == BoundActions[action].group && bound[other] != BoundAuto &&
            BoundButtonNow(pad, static_cast<BoundAction>(other)) == mask)
            return static_cast<BoundAction>(other);
    return {};
}
namespace {
// The prompt at 1.4x the body font, as the wizard's capture draws it (5.2).
float PromptFont() { return 1.4f * ImGui::GetFontSize(); }
float BarHeight() { return 4 * Scale(); }
}
float CaptureCardHeight(const CaptureCard& card, float width) {
    const float gap = 10 * Scale();
    return ImGui::GetFont()->CalcTextSizeA(PromptFont(), FLT_MAX, width, card.prompt.c_str()).y + gap +
        ImGui::CalcTextSize(card.pad.c_str(), nullptr, false, width).y + gap + BarHeight() + gap +
        ImGui::CalcTextSize(loc::T("button_layout.press_cancel"), nullptr, false, width).y;
}
void DrawCaptureCard(const CaptureCard& card) {
    const float s = Scale(), gap = 10 * s, width = ImGui::GetContentRegionAvail().x;
    auto* draw = ImGui::GetWindowDrawList();
    auto at = ImGui::GetCursorScreenPos();
    const auto prompt = ImGui::GetFont()->CalcTextSizeA(PromptFont(), FLT_MAX, width, card.prompt.c_str());
    draw->AddText(ImGui::GetFont(), PromptFont(), at, palette::Ivory, card.prompt.c_str(), nullptr, width);
    ImGui::Dummy(ImVec2(0, prompt.y + gap - ImGui::GetStyle().ItemSpacing.y));
    NoteUserText(card.pad);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette::Muted));
    ImGui::TextWrapped("%s", card.pad.c_str());
    ImGui::PopStyleColor();
    at = ImGui::GetCursorScreenPos(); at.y += gap - ImGui::GetStyle().ItemSpacing.y;
    draw->AddRectFilled(at, ImVec2(at.x + width, at.y + BarHeight()), IM_COL32(255, 135, 56, 60));
    draw->AddRectFilled(at, ImVec2(at.x + width * static_cast<float>(card.left), at.y + BarHeight()), palette::Ember);
    ImGui::Dummy(ImVec2(0, 2 * gap + BarHeight() - 2 * ImGui::GetStyle().ItemSpacing.y));
    ImGui::TextWrapped("%s", loc::T("button_layout.press_cancel"));
}
void DrawButtonEditorDetail(const PadView& pad, ButtonPrompts prompts, unsigned button) {
    const float size = 64 * Scale(); const auto at = ImGui::GetCursorScreenPos(); const auto names = NamesOf(pad.table);
    DrawPromptGlyph(ImGui::GetWindowDrawList(), LayoutGlyphs[button], at, size, MenuArt(), Scale(), 0,
        ResolvePrompts(prompts, input::PadXInput, pad.brand), 1, &names);
    ImGui::Dummy(ImVec2(size, size));
    ImGui::TextUnformatted(pad.buttonNames[button].c_str());
    const auto name = FightName(pad.table[button]);
    ImGui::TextWrapped("%s", loc::Tf("button_layout.button_does", name.empty() ? loc::T("button_layout.nothing") : name).c_str());
    Attacks(pad);
}
} }
