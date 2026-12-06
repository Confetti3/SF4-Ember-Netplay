#pragma once
#include "MenuRows.hxx"
#include "../common/ControllerView.hxx"
#include "../common/SettingsFeatures.hxx"
#include "../netplay/InputAssignment.hxx"
#include "../common/ControllerRequest.hxx"
#include <optional>

namespace sf4e { namespace ui {
std::string RawInputName(const gamepads::RawInput& input);
std::string RawInputList(const std::vector<gamepads::RawInput>& inputs);
MenuEntry ControllerRow(const gamepads::PadView& pad, bool canChange, bool canEdit, gamepads::Layer layer = gamepads::Layer::Active);
std::vector<MenuEntry> ControllerRows(gamepads::Layer layer, const std::vector<gamepads::PadView>& pads, bool canChange, bool canEdit);
std::optional<gamepads::ControllerRequest> ControllerAction(const MenuAction& action, const std::vector<gamepads::PadView>& pads);
// The game's features arrive with the rows: its Borderless row says the game's own detail (SettingsFeatures).
std::vector<MenuEntry> PlayerControllerRows(const netplay::PlayerPreferences& preferences,
    const std::string& controller, int deviceType, gamepads::PromptBrand brand,
    const std::vector<gamepads::PadView>& pads, bool pending, bool canChange, bool canEdit, bool idle,
    gamepads::Layer layer = gamepads::Layer::Active, const ember::SettingsFeatures& features = ember::SettingsFeatures{});
void DrawControllerDetail(const gamepads::PadView& pad, gamepads::ButtonPrompts prompts);
void DrawCaptureDetail(input::Capture capture, const std::vector<gamepads::PadView>& pads, unsigned candidate);
} }
