#pragma once
// Vulkan: the game draws through DXVK, a Direct3D 9 on Vulkan, instead of the
// system's Direct3D 9, with DXVK's own options. Saved as one object, "dxvk",
// in the netplay section of settings.json (DxvkPreferenceJson.hxx).
// docs/design/DXVK_SETTINGS.md is the contract another program may rely on.
// Read once, before the game creates Direct3D, so a change applies the next
// time the game starts. Only this PC's picture changes, never the match.
#include <string>

namespace sf4e { namespace netplay {

// DXVK's Auto, True and False.
enum class DxvkTristate { Auto, On, Off };
// DXVK_HUD: nothing, "fps" or "full".
enum class DxvkHud { Off, Fps, Full };
// d3d9.floatEmulation: Auto, True, False or Strict.
enum class DxvkFloatEmulation { Auto, On, Off, Strict };

struct DxvkPreferences {
    // The object's "version"; a later format with other meanings raises it.
    enum { Version = 1 };
    bool enabled = false;
    DxvkHud hud = DxvkHud::Off;
    bool shaderCache = true;
    // dxvk.deviceFilter: part of the Vulkan device name to use; empty for any.
    std::string deviceFilter;
    bool hideIntegratedGraphics = false;
    DxvkTristate enableDescriptorBuffer = DxvkTristate::Auto;
    // dxvk.enableDescriptorHeap. Auto is written as False (DxvkConfig.hxx):
    // DXVK 3.2 and 3.2.1 turned heaps off on AMD's Windows driver and on
    // NVIDIA Blackwell because they hang the GPU there.
    DxvkTristate enableDescriptorHeap = DxvkTristate::Auto;
    DxvkTristate enableGraphicsPipelineLibrary = DxvkTristate::Auto;
    bool allowFse = false;
    // -1 follows the game, which Ember keeps at VSync off; 0 is VSync off.
    // VSync on would make Present wait for the screen, which Ember's pacing
    // cannot shift a frame through, so 1 and up are not kept (Normalize).
    int presentInterval = -1;
    // 0 is no limit; otherwise 120 to 1000 (MinFrameRateCap): a cap near the
    // game's 60 would hold the frames Ember's pacing moves.
    int maxFrameRate = 0;
    // 0 follows the game; 1 to 16 frames queued.
    int maxFrameLatency = 0;
    DxvkTristate tearFree = DxvkTristate::Auto;
    DxvkTristate latencySleep = DxvkTristate::Auto;
    // Microseconds, 0 to 20000; DXVK's default is 1000.
    int latencyTolerance = 1000;
    // 0 is off; otherwise 60 to 1000 Hz.
    int forceRefreshRate = 0;
    DxvkFloatEmulation floatEmulation = DxvkFloatEmulation::Auto;
    // -1 follows the game; 0 to 16.
    int samplerAnisotropy = -1;

    enum { MinFrameRateCap = 120, MaxRate = 1000, MaxFrameLatency = 16, MaxLatencyTolerance = 20000,
        MinRefreshRate = 60, MaxDeviceFilter = 255 };

    // Every value inside what DXVK and Ember's pacing accept; one outside is
    // the default (or no cap, no forced rate). The loader and the rows both
    // keep to this, so a hand-edited file can never slow the game.
    void Normalize() {
        if (presentInterval != -1 && presentInterval != 0) presentInterval = -1;
        if (maxFrameRate != 0 && (maxFrameRate < MinFrameRateCap || maxFrameRate > MaxRate)) maxFrameRate = 0;
        if (maxFrameLatency < 0 || maxFrameLatency > MaxFrameLatency) maxFrameLatency = 0;
        if (latencyTolerance < 0 || latencyTolerance > MaxLatencyTolerance) latencyTolerance = 1000;
        if (forceRefreshRate != 0 && (forceRefreshRate < MinRefreshRate || forceRefreshRate > MaxRate)) forceRefreshRate = 0;
        if (samplerAnisotropy < -1 || samplerAnisotropy > 16) samplerAnisotropy = -1;
        // The filter is written between quotes on one line of dxvk.conf.
        bool plain = deviceFilter.size() <= MaxDeviceFilter;
        for (unsigned char c : deviceFilter) if (c < 32 || c == '"' || c == 127) plain = false;
        if (!plain) deviceFilter.clear();
    }
};

} }
