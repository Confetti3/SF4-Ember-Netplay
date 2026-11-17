#pragma once
#include "ControllersScreen.hxx"
#include "../common/ButtonLayout.hxx"

namespace sf4e { namespace ui {
struct LayoutFunction { const char* id; const char* key; std::uint32_t mask; };
constexpr std::array<LayoutFunction, 11> LayoutFunctions = {{
    {"lp", "pad_setup.step.lp", 0x10}, {"mp", "pad_setup.step.mp", 0x20}, {"hp", "pad_setup.step.hp", 0x400},
    {"lk", "pad_setup.step.lk", 0x40}, {"mk", "pad_setup.step.mk", 0x80}, {"hk", "pad_setup.step.hk", 0x800},
    {"3p", "pad_setup.step.3p", 0x430}, {"3k", "pad_setup.step.3k", 0x8C0},
    {"throw", "button_layout.throw", 0x50}, {"focus", "button_layout.focus", 0xA0},
    {"red-focus", "button_layout.red_focus", 0xB0}
}};
std::string LayoutName(const std::optional<gamepads::LayoutProfile>& layout);
// Each bound action's row on the page, in gamepads::BoundAction order: its id
// and the locale keys of its label and detail.
struct BoundActionRow { const char* id; const char* label; const char* detail; };
constexpr std::array<BoundActionRow, gamepads::BoundActionCount> BoundActionRows = {{
    {"menu-confirm", "button_layout.menu_confirm", "button_layout.menu_confirm_detail"},
    {"menu-back", "button_layout.menu_back", "button_layout.menu_back_detail"},
    {"training-record", "button_layout.training_record", "button_layout.training_record_detail"},
    {"training-play", "button_layout.training_play", "button_layout.training_play_detail"},
    {"training-reset", "button_layout.training_reset", "button_layout.training_reset_detail"},
    {"training-save", "button_layout.training_save", "button_layout.training_save_detail"},
    {"training-controls", "button_layout.training_controls", "button_layout.training_controls_detail"}}};
// The Training buttons Clear Training buttons turns off: those off until bound.
// The controls' button, automatic until chosen, has its own Off and Automatic rows.
inline bool TrainingClears(unsigned action) {
    return gamepads::InGroup(action, gamepads::BoundGroup::Training) && gamepads::BoundActions[action].unset == -1;
}
inline std::optional<gamepads::BoundAction> BoundActionOfRow(const std::string& id) {
    for (unsigned action = 0; action < gamepads::BoundActionCount; ++action) if (id == BoundActionRows[action].id) return static_cast<gamepads::BoundAction>(action);
    return {};
}
// Each system button's rows, in gamepads::SystemButton order: its fight row,
// the row that gives it back to the game, and the locale key of the fight
// row's detail ({0} the button, {1} View's name).
struct SystemButtonRow { const char* fightRow; const char* gameRow; const char* detailKey; };
constexpr std::array<SystemButtonRow, gamepads::SystemButtonCount> SystemButtonRows = {{
    {"view-fight", "view-game", "button_layout.view_fight_detail"},
    {"start-fight", "start-game", "button_layout.start_fight_detail"}}};
inline std::optional<gamepads::SystemButton> SystemButtonOfGameRow(const std::string& id) {
    for (unsigned button = 0; button < gamepads::SystemButtonCount; ++button) if (id == SystemButtonRows[button].gameRow) return static_cast<gamepads::SystemButton>(button);
    return {};
}
// A capture is an index into LayoutFunctions, or a bound action numbered after them.
constexpr unsigned BoundActionCapture(gamepads::BoundAction action) { return static_cast<unsigned>(LayoutFunctions.size()) + action; }
inline std::optional<gamepads::BoundAction> BoundActionOfCapture(const std::optional<unsigned>& function) {
    if (!function || *function < LayoutFunctions.size()) return {};
    return static_cast<gamepads::BoundAction>(*function - LayoutFunctions.size());
}
// The row a capture belongs to: fn- and the function's id for an assign, the
// bound action's row, or edit-button for a pick.
inline std::string LayoutCaptureRow(const std::optional<unsigned>& function) {
    if (const auto action = BoundActionOfCapture(function)) return BoundActionRows[*action].id;
    return function ? std::string("fn-") + LayoutFunctions[*function].id : std::string("edit-button");
}
// The physical button an action acts on now: for a menu action its binding,
// else the game's own (PadView::menuButtons); for a Training action its
// binding, 0 for none.
std::uint32_t BoundButtonNow(const gamepads::PadView& pad, gamepads::BoundAction action);
// What a bound action's row shows: the menu button that acts now; a Training
// action's button, or Off.
std::string BoundButtonValue(const gamepads::PadView& pad, gamepads::BoundAction action);
// The action of the same group (gamepads::BoundGroup) that acts on physical
// button mask now, if any: the one that must refuse it for `action`.
std::optional<gamepads::BoundAction> BoundActionTaking(const gamepads::PadView& pad, gamepads::BoundAction action, std::uint32_t mask);
// The pad's name for a physical menu button (input::MenuButtons), or its glyph
// when it is none of the ten layout buttons.
std::string MenuButtonName(const gamepads::PadView& pad, std::uint32_t mask, const char* glyph);
std::string AttackLongName(std::uint32_t mask);
gamepads::FightNames LayoutButtonNames(const gamepads::PadView& pad, gamepads::ButtonPrompts prompts);
// The pad's name for an extra button (gamepads::Extra), by the pad's own brand.
std::string ExtraButtonName(const gamepads::PadView& pad, unsigned extra);
// The pad's name for what an extra button copies (gamepads::ExtraCopies): a layout button, View or Start.
std::string CopyTargetName(const gamepads::PadView& pad, int copy);
// An extra button held now that copies nothing, so a capture cannot take it.
inline std::optional<unsigned> UncopiedExtraHeld(const gamepads::PadView& pad) {
    for (unsigned extra = 0; extra < gamepads::ExtraCount; ++extra)
        if (!gamepads::CopiedButton(gamepads::CurrentLayout(pad).extras, extra, pad.has) && std::find(pad.held.begin(), pad.held.end(), gamepads::ExtraIds[extra]) != pad.held.end()) return extra;
    return {};
}
// The row id of an extra button's copy choice, and the extra button a row id names.
inline std::string ExtraRowId(unsigned extra) { return std::string("extra-") + gamepads::ExtraIds[extra]; }
inline std::optional<unsigned> ExtraOfRow(const std::string& id) {
    for (unsigned i = 0; i < gamepads::ExtraCount; ++i) if (id == ExtraRowId(i)) return i;
    return {};
}
// How a capture shows on the rows: the row waiting for a press reads
// button_layout.waiting in Ember and every other row dims; the row that just
// took a press shows its value in Ember for a moment. Empty ids mark nothing.
struct LayoutRowMarks { std::string waiting, flash; };
// refused says why a row the player cannot edit is locked (a game is running, away from the main menu, in a room).
std::vector<MenuEntry> ButtonLayoutRows(const gamepads::PadView& pad, const gamepads::LayoutProfiles& profiles, bool editable,
    const std::string& refused, const LayoutRowMarks& marks = {});
std::vector<MenuEntry> ButtonEditorRows(const gamepads::PadView& pad, unsigned button, bool editable);
void DrawButtonLayoutDetail(const gamepads::PadView& pad, gamepads::ButtonPrompts prompts, bool capture);
// The card over the list while a capture waits: what to press (press_for, or
// press_to_change for a pick), the controller's name, a bar that empties over
// the capture's timeout (left, 1 to 0) and how to cancel.
struct CaptureCard { std::string prompt, pad; double left = 1; };
CaptureCard LayoutCaptureCard(const gamepads::PadView& pad, const std::optional<std::uint32_t>& mask, double left);
// The same card for a bound action's row.
CaptureCard BoundCaptureCard(const gamepads::PadView& pad, gamepads::BoundAction action, double left);
float CaptureCardHeight(const CaptureCard& card, float width);
void DrawCaptureCard(const CaptureCard& card);
void DrawButtonEditorDetail(const gamepads::PadView& pad, gamepads::ButtonPrompts prompts, unsigned button);
} }
