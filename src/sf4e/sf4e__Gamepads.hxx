#pragma once
#include "../common/ControllerView.hxx"
#include "../common/ButtonLayoutSlots.hxx"
#include <map>
#include <string>

namespace sf4e { namespace Gamepads {

// Install patches imports in DllMain. Providers pass through until Start succeeds.
// Start and Shutdown run on Main's game thread. Start takes the saved button
// layouts and SDL setups from the runtime's one read of the settings at start
// (NetplayFacade::StartHelper): a second read that failed would leave them
// empty here, and the runtime would then save the empty list over them.
void Install();
void Start(std::vector<gamepads::StoredLayout> layouts, const std::map<std::string, std::string>& mappings);
void Update();
void Shutdown();
void LogInventory();
std::optional<gamepads::Identity> IdentityForSlot(int slot);
gamepads::PromptBrand BrandForDevice(int deviceType, int slot);
// A copied inventory, safe for the overlay's rendering thread to read.
std::vector<gamepads::Pad> ReadPads();
struct LayerFrame {
    gamepads::Layer mode = gamepads::Layer::Failed;
    bool requested = true;
    std::vector<gamepads::PadFrame> pads;
    gamepads::SetupSnapshot setup;
    std::vector<gamepads::StoredLayout> layouts;
};
LayerFrame ReadFrame();
void SetLayouts(std::vector<gamepads::StoredLayout> layouts);
// Game thread: around the game's button screen and its .ctrlsav loader, which
// rewrite the binding records (GamepadLayouts, GameTableSwap).
void LendGameTables(gamepads::GameTableUse use);
void ReturnGameTables(gamepads::GameTableUse use);
void SetupPrompt(const gamepads::Identity& identity);
void BeginSetup(const gamepads::Identity& identity, unsigned padId);
void ControlSetup(gamepads::SetupCommand command, int step);
std::optional<std::string> SaveSetup();

} }
