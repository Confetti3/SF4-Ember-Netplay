#pragma once
#include "GamepadIdentity.hxx"
#include "ExtraButtons.hxx"
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace sf4e { namespace gamepads {
using ButtonLayout = std::array<std::uint32_t, 10>;
using ListedButtons = std::array<bool, 10>;
using FightNames = std::array<std::string, 10>;
constexpr ListedButtons AllLayoutButtons = {true, true, true, true, true, true, true, true, true, true};
constexpr std::array<const char*, 10> LayoutGlyphs = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS"};
constexpr std::array<unsigned, 10> LayoutBits = {18, 17, 19, 16, 20, 21, 22, 23, 24, 25};
constexpr std::array<std::uint32_t, 6> AttackMasks = {0x10, 0x20, 0x400, 0x40, 0x80, 0x800};
constexpr std::array<const char*, 6> AttackNames = {"LP", "MP", "HP", "LK", "MK", "HK"};
constexpr std::uint32_t FightMask = 0xCF0;
constexpr ButtonLayout DefaultLayout = {0x40, 0x80, 0x10, 0x20, 0x430, 0x400, 0x8C0, 0x800, 0, 0};
inline bool ValidExtraCopies(const ExtraCopies& copies) {
    return std::all_of(copies.begin(), copies.end(), [](int copy) { return copy >= -1 && copy < CopyTargetCount; });
}
// The glyph id of what an extra button copies (ExtraCopies), as held glyphs name it.
inline const char* CopyTargetGlyph(int copy) { return copy == CopiesView ? "View" : copy == CopiesStart ? "Start" : LayoutGlyphs[copy]; }
// The first button holding a bit outside the fight functions, which no stored layout may have; layout.size() when none does.
inline std::size_t ForeignButton(const ButtonLayout& layout) {
    for (std::size_t i = 0; i < layout.size(); ++i) if (layout[i] & ~FightMask) return i;
    return layout.size();
}
inline bool ValidLayout(const ButtonLayout& layout) { return ForeignButton(layout) == layout.size(); }
// Keeps the fight functions of a table, so a bit outside them cannot make a layout unsaveable (ValidLayout).
inline ButtonLayout FightFunctions(ButtonLayout layout) {
    for (auto& mask : layout) mask &= FightMask;
    return layout;
}
// What a slot holds for a layout: a button the layout gives no fight function
// keeps what the game's own table gives it outside them (the game's Training
// functions on a stick click, say). A fight function on the button replaces
// that: the slot then holds the layout's mask alone.
inline ButtonLayout WithGameFunctions(ButtonLayout layout, const ButtonLayout& game) {
    for (std::size_t i = 0; i < layout.size(); ++i) if (!layout[i]) layout[i] = game[i] & ~FightMask;
    return layout;
}
// Ember's own actions a player binds to a layout button by pressing it on the
// button layout page: confirm and go back in Ember's menus; record, play,
// reset and save the position, and the controls' own button in Training. The
// actions of one group never share a button. Start, View and the directions
// are never bound. Saved layouts name each action (BoundActionInfo::json), so
// the order here is only the page's.
enum BoundAction : unsigned { MenuConfirmButton, MenuBackButton, TrainingRecordButton, TrainingPlayButton,
    TrainingResetButton, TrainingSaveButton, TrainingControlsButton, BoundActionCount };
enum class BoundGroup : unsigned { Menu, Training, Count };
// Automatic, a binding only Training's controls button holds by default
// (BoundActionInfo::unset): it is R3 (the right stick click, as the controls
// always opened) while R3 has no function in the fight, the layout's or the
// game's own (WithGameFunctions), and no other Training action has it, else
// off (ResolveBound). A button or -1 (off) the player chooses is explicit and
// always wins.
constexpr int BoundAuto = -2, AutoControlsButton = 9;
// Each action's key in a saved layout, its group, and its binding when the
// layout holds none.
struct BoundActionInfo { const char* json; BoundGroup group; int unset; };
constexpr std::array<BoundActionInfo, BoundActionCount> BoundActions = {{
    {"menuConfirm", BoundGroup::Menu, -1}, {"menuBack", BoundGroup::Menu, -1}, {"trainingRecord", BoundGroup::Training, -1},
    {"trainingPlay", BoundGroup::Training, -1}, {"trainingReset", BoundGroup::Training, -1}, {"trainingSave", BoundGroup::Training, -1},
    {"trainingControls", BoundGroup::Training, BoundAuto}}};
// For each action, the layout button bound to it as an index into LayoutGlyphs;
// -1 for none (for a menu action: A and B, input::ResolveMenuButtons).
using BoundButtons = std::array<int, BoundActionCount>;
constexpr bool InGroup(unsigned action, BoundGroup group) { return BoundActions[action].group == group; }
constexpr BoundButtons DefaultBoundButtons = {-1, -1, -1, -1, -1, -1, BoundAuto};
inline bool BoundIndexInRange(std::int64_t index) { return index >= -1 && index < static_cast<std::int64_t>(LayoutGlyphs.size()); }
// Whether a binding is a layout button, off, or automatic for an action that defaults to it.
inline bool BoundValueAllowed(unsigned action, std::int64_t value) {
    return BoundIndexInRange(value) || (value == BoundAuto && BoundActions[action].unset == BoundAuto);
}
// Whether one group's bindings are in range and share no button.
inline bool ValidBoundGroup(const BoundButtons& bound, BoundGroup group) {
    for (unsigned action = 0; action < BoundActionCount; ++action) {
        if (!InGroup(action, group)) continue;
        if (!BoundValueAllowed(action, bound[action])) return false;
        for (unsigned other = action + 1; other < BoundActionCount; ++other)
            if (InGroup(other, group) && bound[action] >= 0 && bound[action] == bound[other]) return false;
    }
    return true;
}
inline bool ValidBoundButtons(const BoundButtons& bound) {
    for (unsigned group = 0; group < static_cast<unsigned>(BoundGroup::Count); ++group)
        if (!ValidBoundGroup(bound, static_cast<BoundGroup>(group))) return false;
    return true;
}
// The physical mask of a layout button, 0 for none or a button the pad lacks.
inline std::uint32_t LayoutButtonMask(int index, const ListedButtons& has = AllLayoutButtons) {
    return index >= 0 && index < static_cast<int>(LayoutBits.size()) && has[index] ? std::uint32_t(1) << LayoutBits[index] : 0;
}
// The bindings with automatic resolved against the table the slot holds
// (WithGameFunctions): R3 for the controls while R3 does nothing there and no
// other Training action is on it, else off. Everything else is as stored.
inline BoundButtons ResolveBound(BoundButtons bound, const ButtonLayout& table) {
    if (bound[TrainingControlsButton] == BoundAuto) {
        bool free = table[AutoControlsButton] == 0;
        for (unsigned action = 0; action < BoundActionCount; ++action)
            if (InGroup(action, BoundGroup::Training) && bound[action] == AutoControlsButton) free = false;
        bound[TrainingControlsButton] = free ? AutoControlsButton : -1;
    }
    return bound;
}
// The fight table offline Training plays with: Training's own buttons (each
// Training action, automatic resolved) do nothing in the fight there, so a
// press records, plays, resets, saves or opens the controls and never attacks
// too, and the game never takes it. Everywhere else they keep what the layout
// gives them. Automatic never takes an attack or a function of the game's
// away; a player who chose a Training button on one gets what they chose.
inline ButtonLayout TrainingTable(ButtonLayout table, const BoundButtons& stored) {
    const auto bound = ResolveBound(stored, table);
    for (unsigned action = 0; action < BoundActionCount; ++action)
        if (InGroup(action, BoundGroup::Training) && bound[action] >= 0 && bound[action] < static_cast<int>(table.size()))
            table[bound[action]] = 0;
    return table;
}
// The pad's own system buttons that can carry a fight function, as the game's
// button screen lets them: each with its key in a saved layout, its bit in
// the game's fight table, where the game keeps its own function for it
// (0x2000 for View, 0x1000 for Start), and the copy target that names it. The
// game's menus read the menu table, so they keep it.
enum SystemButton : unsigned { ViewButton, StartButton, SystemButtonCount };
struct SystemButtonInfo { const char* json; unsigned bit; int target; };
constexpr std::array<SystemButtonInfo, SystemButtonCount> SystemButtons = {{{"viewFight", 8, CopiesView}, {"startFight", 9, CopiesStart}}};
// The system button a copy target (CopiesView, CopiesStart) names, if any.
inline std::optional<SystemButton> SystemButtonOf(int target) {
    for (unsigned button = 0; button < SystemButtonCount; ++button) if (SystemButtons[button].target == target) return static_cast<SystemButton>(button);
    return {};
}
// Each system button's fight function; none keeps the game's own in fights.
using SystemFights = std::array<std::optional<std::uint32_t>, SystemButtonCount>;
inline bool ValidSystemFights(const SystemFights& system) {
    return std::all_of(system.begin(), system.end(), [](const std::optional<std::uint32_t>& mask) { return !mask || !(*mask & ~FightMask); });
}
// Whether the layout gives View an attack (input::TrainingButtons::viewFights).
// View set to do nothing in fights is no attack, so it still resets and saves.
inline bool ViewFights(const SystemFights& system) { return system[ViewButton].value_or(0) != 0; }
// Back is the fight's, never Training's reset, save or go now: Training's
// "View on the pad" (padBack) is off, or the layout gives View an attack.
inline bool BackFights(bool padBack, bool viewFights) { return !padBack || viewFights; }
// Whether Start carries an attack in fights, as Ember's layout sets it. A
// Start the game's own button screen gave an attack keeps the game's ways:
// it pauses, and opens Ember over a match, as before.
inline bool StartFights(const SystemFights& system) { return (system[StartButton].value_or(0) & FightMask) != 0; }
// A layout as the player saved it: the fight table, the bound buttons, the
// extra button copies and the system buttons' fight functions. A pad's layout
// (StoredLayout) and a profile slot of Button layout's Layout list each hold one.
struct LayoutProfile {
    ButtonLayout buttons = DefaultLayout;
    BoundButtons bound = DefaultBoundButtons;
    ExtraCopies extras = NoExtraCopies;
    SystemFights system{};
    bool operator==(const LayoutProfile& other) const {
        return buttons == other.buttons && bound == other.bound && extras == other.extras && system == other.system;
    }
    bool operator!=(const LayoutProfile& other) const { return !(*this == other); }
};
inline bool ValidProfile(const LayoutProfile& profile) {
    return ValidLayout(profile.buttons) && ValidBoundButtons(profile.bound) && ValidExtraCopies(profile.extras) && ValidSystemFights(profile.system);
}
// The layout of one pad, and when it was last edited.
struct StoredLayout : LayoutProfile {
    Identity identity;
    std::int64_t edited = 0;
    bool operator==(const StoredLayout& other) const {
        return LayoutProfile::operator==(other) && identity == other.identity && edited == other.edited;
    }
    bool operator!=(const StoredLayout& other) const { return !(*this == other); }
};
// Eight fixed slots, Profile 1 to Profile 8; an empty one holds nothing.
constexpr unsigned ProfileSlots = 8;
using LayoutProfiles = std::array<std::optional<LayoutProfile>, ProfileSlots>;
inline bool ValidProfiles(const LayoutProfiles& profiles) {
    return std::all_of(profiles.begin(), profiles.end(), [](const std::optional<LayoutProfile>& profile) { return !profile || ValidProfile(*profile); });
}
} }
