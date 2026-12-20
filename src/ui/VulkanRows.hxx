#pragma once
// Settings, Interface: the Vulkan panels. Vulkan itself with DXVK's HUD,
// shader cache and the player's own dxvk.conf lines; then frame pacing, the
// GPU and the picture. Every DXVK row is greyed, saying why, while Vulkan is
// off. All of it applies the next time the game starts, and a row the player
// changed since this start says so. netplay::DxvkPreferences holds the values,
// docs/design/DXVK_SETTINGS.md describes them.
#include "MenuRows.hxx"
#include "../common/DxvkConfig.hxx"
#include <string>
#include <vector>

namespace sf4e { namespace ui {
struct VulkanRowsInput {
    const netplay::PlayerPreferences& preferences;
    const dxvk::Status& status;
    bool canEdit;
    // What a row says when canEdit is false (a room holds the settings).
    std::string locked;
};
// Whether this build has a DXVK to switch to: the one Sidecar carries (its
// version is set) or, in a lab run, the library that is drawing. A build without
// either shows no Vulkan panels.
inline bool CarriesDxvk(const dxvk::Status& status) { return !status.version.empty() || status.outcome == dxvk::Outcome::InUse; }
std::vector<MenuEntry> VulkanRows(const VulkanRowsInput& in);
std::vector<MenuEntry> VulkanPacingRows(const VulkanRowsInput& in);
std::vector<MenuEntry> VulkanGpuRows(const VulkanRowsInput& in);
std::vector<MenuEntry> VulkanImageRows(const VulkanRowsInput& in);
// Left or Right on one of those rows; false for any other row.
bool AdjustVulkan(netplay::PlayerPreferences& p, const dxvk::Status& status, const std::string& id, int delta);
// The notice for a start where the player's Vulkan did not draw; empty when it did, or was off.
std::string VulkanFallbackNotice(const dxvk::Status& status);
} }
