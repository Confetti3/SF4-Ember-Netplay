#pragma once
// Vulkan (Settings, Interface, Vulkan): the game's one Direct3DCreate9 call
// goes to DXVK, a Direct3D 9 on Vulkan, in place of the system's. Sidecar
// carries a pinned DXVK build (cmake/dxvk-pin.json) and writes it out to
// %LOCALAPPDATA%\sf4e\dxvk the first time; SF4E_DXVK_LIBRARY names another
// for lab runs. DXVK's options go into a dxvk.conf Ember writes at each start
// (dxvk::ConfText) and the environment DXVK reads. Anything missing or failing
// leaves the game on the system's Direct3D 9 for that start, and the menu says
// so. The game folder and SSFIV.exe are untouched. Only the picture changes:
// the simulation and the match never see which Direct3D draws.
// docs/development/VULKAN_RENDERER.md, docs/design/DXVK_SETTINGS.md.
#include "../common/DxvkConfig.hxx"
#include <d3d9.h>

namespace sf4e { namespace dxvk {
// Detours the system's Direct3DCreate9. From fD3D::Install, inside DllMain:
// nothing is loaded here.
void Install();
// The player's choice, from fMain::ApplyStartupParams, before the game creates
// Direct3D. SF4E_VULKAN=1 turns Vulkan on whatever the setting says.
void Choose(const netplay::DxvkPreferences& preferences);
// After the game's CreateDevice failed with `result` on `current`: the
// system's Direct3D to try again on, with `current` released, or null to
// leave the failure as it is (Direct3D 9 already, or tried once).
IDirect3D9* SystemAfterFailedDevice(IDirect3D9* current, long result);
// This start, for the menu.
Status CurrentStatus();
} }
