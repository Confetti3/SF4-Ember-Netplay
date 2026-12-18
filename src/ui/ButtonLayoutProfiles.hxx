#pragma once
#include "ButtonLayoutScreen.hxx"

namespace sf4e { namespace ui {
// Button layout's Layout list: the ready-made layouts (gamepads::LayoutPresets),
// rows "layout-<preset id>", then the eight profile slots, rows "profile-1"
// to "profile-8". Every state a row shows is in its words, for speech.
std::string ProfileName(unsigned slot);
std::string ProfileRowId(unsigned slot);
// What a list row names: a preset, or a slot (0 to 7); neither for any other row.
struct LayoutListItem { const gamepads::LayoutPreset* preset = nullptr; std::optional<unsigned> slot; };
LayoutListItem LayoutListItemOf(const std::string& id);
// The one answer to "which layout is in use": the profile that holds what the
// pad plays (its stored layout or the game's), else the preset its stored
// layout is, else neither (Custom, or the game's layout). Every In use, the
// Save row, X and Y read it, so the layout in use is in one slot at most.
LayoutListItem LayoutInUse(const gamepads::PadView& pad, const gamepads::LayoutProfiles& profiles);
// The name of the layout in use: the profile, the preset, Custom or the game's layout.
std::string LayoutInUseName(const gamepads::PadView& pad, const gamepads::LayoutProfiles& profiles);
// The list row of the layout in use, Default's when it is none of them.
std::string LayoutInUseRowId(const gamepads::PadView& pad, const gamepads::LayoutProfiles& profiles);
// The buttons a layout gives a combined press (3P, Throw), "3P on LB, 3K on LT".
std::string LayoutSummary(const gamepads::PadView& pad, const gamepads::ButtonLayout& buttons);
// What the layout puts on buttons the pad lacks, each as "LT (HK)"; none when it fits.
std::vector<std::string> MissingOnPad(const gamepads::PadView& pad, const gamepads::LayoutProfile& layout);
// Parts as one line, "LT (HK), LS (Training record)".
std::string JoinedParts(const std::vector<std::string>& parts);
// The Layout row and the Save as profile row of the Button layout page.
MenuEntry LayoutRow(const gamepads::PadView& pad, const gamepads::LayoutProfiles& profiles, bool editable, const std::string& unavailable);
MenuEntry SaveProfileRow(const gamepads::PadView& pad, const gamepads::LayoutProfiles& profiles, bool editable, const std::string& unavailable);
// The list opens only while the layout can be edited, so every row is.
std::vector<MenuEntry> LayoutListRows(const gamepads::PadView& pad, const gamepads::LayoutProfiles& profiles);
// The layout a list row shows in the pane: the preset with the pad's bindings,
// the slot's profile, or for an empty slot what saving there would store.
gamepads::LayoutProfile LayoutShown(const gamepads::PadView& pad, const gamepads::LayoutProfiles& profiles, const LayoutListItem& item);
// Each action and its button under that layout, as the pane lists them.
std::vector<std::pair<std::string, std::string>> LayoutActionLines(const gamepads::PadView& pad, const gamepads::LayoutProfile& layout);
void DrawLayoutListDetail(const gamepads::PadView& pad, const gamepads::LayoutProfiles& profiles, const std::string& id);
} }
