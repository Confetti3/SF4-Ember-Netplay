#pragma once
#include "MenuRows.hxx"
#include "../common/ControllerView.hxx"
#include "../netplay/InputAssignment.hxx"
#include "../common/ControllerRequest.hxx"
#include <optional>

namespace sf4e { namespace ui {
std::string RawInputName(const gamepads::RawInput& input);
std::string RawInputList(const std::vector<gamepads::RawInput>& inputs);
// A pad's layout is named as Button layout names it (LayoutInUseName), so profiles name it too.
MenuEntry ControllerRow(const gamepads::PadView& pad, const gamepads::LayoutProfiles& profiles, bool canChange, bool canEdit, gamepads::Layer layer = gamepads::Layer::Active);
std::vector<MenuEntry> ControllerRows(gamepads::Layer layer, const std::vector<gamepads::PadView>& pads, const gamepads::LayoutProfiles& profiles, bool canChange, bool canEdit);
std::optional<gamepads::ControllerRequest> ControllerAction(const MenuAction& action, const std::vector<gamepads::PadView>& pads);
// The rows about which controller plays: the pads, changing or capturing one,
// the keyboard, and whether the game reads the pads itself (`pending` until a
// restart applies it).
std::vector<MenuEntry> ControllerSettingRows(const netplay::PlayerPreferences& preferences, const std::string& controller,
    const std::vector<gamepads::PadView>& pads, bool pending, bool canChange, bool canEdit);
// The rows about the playing controller's buttons: its layout, the game's own
// buttons and the prompts shown.
std::vector<MenuEntry> ButtonSettingRows(const netplay::PlayerPreferences& preferences, const std::string& controller, int deviceType,
    gamepads::PromptBrand brand, const std::vector<gamepads::PadView>& pads, bool canEdit, bool idle, gamepads::Layer layer = gamepads::Layer::Active);
void DrawControllerDetail(const gamepads::PadView& pad, gamepads::ButtonPrompts prompts);
void DrawCaptureDetail(input::Capture capture, const std::vector<gamepads::PadView>& pads, unsigned candidate);
} }
