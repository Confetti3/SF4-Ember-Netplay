#pragma once
// What Sidecar does with the player's Vulkan choice (netplay::DxvkPreferences),
// kept apart from Windows so tests can run it: the dxvk.conf Ember writes, the
// environment DXVK reads, and what happened at the game's Direct3DCreate9
// call. sf4e__Dxvk.cxx carries it out. docs/design/DXVK_SETTINGS.md.
#include "../netplay/DxvkPreferences.hxx"
#include <algorithm>
#include <cstddef>
#include <cwctype>
#include <string>
#include <utility>
#include <vector>

namespace sf4e { namespace dxvk {

using netplay::DxvkPreferences;
using netplay::DxvkTristate;

inline const char* ConfTristate(DxvkTristate t) { return t == DxvkTristate::On ? "True" : "False"; }

// Ember's lines for dxvk.conf: only what differs from DXVK's own default, so
// DXVK's defaults (and any profile it has for the game) stay as they are.
// The player's own lines (dxvk.user.conf) follow these; DXVK keeps the last
// value it reads for a key, so theirs win.
inline std::string ConfText(DxvkPreferences d, const std::vector<std::string>& gpus, const std::string& userLines) {
    d.Normalize();
    std::string text = "# Written by SF4 Ember Netplay at each start with Vulkan on. Changes here are lost:\n"
        "# use Settings, or dxvk.user.conf beside this file for lines of your own.\n";
    const auto line = [&](const char* key, const std::string& value) { text += std::string(key) + " = " + value + "\n"; };
    // A GPU that is gone would leave DXVK with none, so the filter is only
    // written while a GPU of that name is present.
    bool present = false;
    for (const auto& gpu : gpus) present |= !d.deviceFilter.empty() && gpu.find(d.deviceFilter) != std::string::npos;
    if (present) line("dxvk.deviceFilter", "\"" + d.deviceFilter + "\"");
    if (d.hideIntegratedGraphics) line("dxvk.hideIntegratedGraphics", "True");
    if (d.enableDescriptorBuffer != DxvkTristate::Auto) line("dxvk.enableDescriptorBuffer", ConfTristate(d.enableDescriptorBuffer));
    // Descriptor heaps: v3.1.1 turns them on by itself only on NVIDIA's driver
    // 595.84 and later and on AMD's Windows driver. 3.2 turned them off on
    // AMD's (DXVK #5837) and 3.2.1 on NVIDIA Blackwell, RTX 50 (#6067, a GPU
    // hang). Blackwell can only be told from a Vulkan device property, which
    // DXVK reads after this file, so Auto is False on every GPU: the other
    // Windows drivers have heaps off already, descriptor buffers stay, and
    // the CPU cost heaps save is tiny for SF4.
    line("dxvk.enableDescriptorHeap", d.enableDescriptorHeap == DxvkTristate::On ? "True" : "False");
    if (d.enableGraphicsPipelineLibrary != DxvkTristate::Auto) line("dxvk.enableGraphicsPipelineLibrary", ConfTristate(d.enableGraphicsPipelineLibrary));
    if (d.allowFse) line("dxvk.allowFse", "True");
    if (d.presentInterval == 0) line("d3d9.presentInterval", "0");
    if (d.maxFrameRate) line("d3d9.maxFrameRate", std::to_string(d.maxFrameRate));
    if (d.maxFrameLatency) line("d3d9.maxFrameLatency", std::to_string(d.maxFrameLatency));
    if (d.tearFree != DxvkTristate::Auto) line("dxvk.tearFree", ConfTristate(d.tearFree));
    if (d.latencySleep != DxvkTristate::Auto) line("dxvk.latencySleep", ConfTristate(d.latencySleep));
    if (d.latencyTolerance != 1000) line("dxvk.latencyTolerance", std::to_string(d.latencyTolerance));
    if (d.forceRefreshRate) line("d3d9.forceRefreshRate", std::to_string(d.forceRefreshRate));
    using F = netplay::DxvkFloatEmulation;
    if (d.floatEmulation != F::Auto) line("d3d9.floatEmulation", d.floatEmulation == F::On ? "True" : d.floatEmulation == F::Off ? "False" : "Strict");
    if (d.samplerAnisotropy != -1) line("d3d9.samplerAnisotropy", std::to_string(d.samplerAnisotropy));
    if (!userLines.empty()) {
        text += "# dxvk.user.conf\n" + userLines;
        if (text.back() != '\n') text += "\n";
    }
    return text;
}

// The environment DXVK reads when it loads. Sidecar sets each one the player
// has not set already, so a lab run's own value wins.
struct Paths { std::string conf, logs, shaderCache; };
inline std::vector<std::pair<std::string, std::string>> Environment(const DxvkPreferences& d, const Paths& paths) {
    std::vector<std::pair<std::string, std::string>> env = {{"DXVK_CONFIG_FILE", paths.conf}, {"DXVK_LOG_PATH", paths.logs}};
    if (d.hud != netplay::DxvkHud::Off) env.push_back({"DXVK_HUD", d.hud == netplay::DxvkHud::Fps ? "fps" : "full"});
    if (d.shaderCache) env.push_back({"DXVK_SHADER_CACHE_PATH", paths.shaderCache});
    else env.push_back({"DXVK_SHADER_CACHE", "0"});
    return env;
}

// How the game's one Direct3DCreate9 call went.
enum class Outcome {
    Off,          // Vulkan is off: the system's Direct3D 9
    NotTried,     // Vulkan is on and the game's Direct3DCreate9 has not claimed the start yet
    InUse,        // DXVK draws the game
    Missing,      // no DXVK library, or it would not load or has no Direct3DCreate9
    NoVulkan,     // DXVK's Direct3DCreate9 failed: no Vulkan loader or driver
    NoGpu,        // DXVK found no GPU it can use (or none matching the chosen GPU)
    DeviceFailed, // DXVK could not create the device; the game's next try used Direct3D 9
    ForeignD3d9,  // the game loaded its own d3d9.dll (another patch), which Ember leaves alone
};
struct Attempt {
    bool chosen = false;
    bool foreignD3d9 = false;
    bool libraryLoaded = false;
    bool entryFound = false;
    bool created = false;
    unsigned adapters = 0;
};
inline Outcome Decide(const Attempt& a) {
    if (!a.chosen) return Outcome::Off;
    if (a.foreignD3d9) return Outcome::ForeignD3d9;
    if (!a.libraryLoaded || !a.entryFound) return Outcome::Missing;
    if (!a.created) return Outcome::NoVulkan;
    if (a.adapters == 0) return Outcome::NoGpu;
    return Outcome::InUse;
}
// The game's device creation failed on DXVK's Direct3D: it is tried once more
// on the system's. Any other failure is the game's own and stays as it was.
inline bool RetryOnSystem(Outcome current, long createResult) { return current == Outcome::InUse && createResult != 0; }
// The player turned Vulkan on and this start draws without Ember's DXVK.
inline bool FellBack(Outcome o) { return o != Outcome::Off && o != Outcome::NotTried && o != Outcome::InUse; }
inline const char* Describe(Outcome o) {
    switch (o) {
    case Outcome::Off: return "Vulkan is off; using the system's Direct3D 9";
    case Outcome::NotTried: return "Vulkan is on; DXVK starts with the game's Direct3D 9";
    case Outcome::InUse: return "drawing through Vulkan (DXVK)";
    case Outcome::Missing: return "Vulkan is on but the DXVK library could not be loaded; using the system's Direct3D 9";
    case Outcome::NoVulkan: return "Vulkan is on but DXVK could not start (no Vulkan driver?); using the system's Direct3D 9";
    case Outcome::NoGpu: return "Vulkan is on but DXVK found no GPU it can use; using the system's Direct3D 9";
    case Outcome::DeviceFailed: return "Vulkan is on but DXVK could not create the device; using the system's Direct3D 9";
    case Outcome::ForeignD3d9: return "Vulkan is on but the game loads its own d3d9.dll, which Ember leaves in charge";
    }
    return "";
}

// Who a Direct3DCreate9 call is for. The game calls once
// (Renderer::initDirect3D, 0x772040). The opening movie's DirectShow graph,
// inside Windows' own modules, calls again each time the movie plays (about
// every 15 s in the attract loop); sent to DXVK, each of those started Vulkan
// again and held a frame over a second. Steam's overlay hooks the export too,
// so every call arrives from gameoverlayrenderer.dll: the caller is the first
// frame on the stack in the game or in Windows (System32, SysWOW64), passing
// over hooks (the overlay, Sidecar). Windows gets the system's Direct3D 9 and
// the game DXVK. A stack that reaches neither (the walk ends early in code
// without frame pointers) gets DXVK only if DXVK was not tried yet: the game's
// call comes first, at boot.
enum class Frame { Game, Windows, Other };
// The index of the frame that decides, or stack.size() when none does.
inline std::size_t DecidingFrame(const std::vector<Frame>& stack) {
    for (std::size_t i = 0; i < stack.size(); ++i) if (stack[i] != Frame::Other) return i;
    return stack.size();
}
inline bool ToSystem(const std::vector<Frame>& stack, bool dxvkTried) {
    const auto i = DecidingFrame(stack);
    return i < stack.size() ? stack[i] == Frame::Windows : dxvkTried;
}
// Where one Direct3DCreate9 call goes. The outcome is the one record of how
// DXVK's start went: NotTried until a call claims the start. The claimant runs
// it unlocked with `starting` set; a call that arrives while it runs (another
// thread, or a hook calling the export again from inside it) gets the system's
// Direct3D 9 at once instead of waiting or starting Vulkan twice. After a start
// that worked (InUse) the game's later calls (a device re-create, a reset path)
// still go to DXVK; after any fallback outcome, DeviceFailed included, every
// later call gets the system's.
enum class Route { Off, System, Dxvk };
inline Route RouteCall(const std::vector<Frame>& stack, bool chosen, bool starting, Outcome outcome) {
    if (!chosen) return Route::Off;
    const bool open = outcome == Outcome::NotTried || outcome == Outcome::InUse;
    if (starting || !open || ToSystem(stack, outcome != Outcome::NotTried)) return Route::System;
    return Route::Dxvk;
}
inline std::wstring FolderKey(std::wstring folder) {
    while (!folder.empty() && (folder.back() == L'\\' || folder.back() == L'/')) folder.pop_back();
    std::transform(folder.begin(), folder.end(), folder.begin(), [](wchar_t c) { return c == L'/' ? L'\\' : static_cast<wchar_t>(std::towlower(c)); });
    return folder;
}
inline bool WindowsFolder(const std::wstring& folder, const std::wstring& system, const std::wstring& wow) {
    const auto key = FolderKey(folder);
    return !key.empty() && ((!system.empty() && key == FolderKey(system)) || (!wow.empty() && key == FolderKey(wow)));
}
// Each caller's routing is logged the first time it calls (by the module
// of the frame that decides).
struct CallerLog {
    std::vector<std::wstring> seen;
    bool First(const std::wstring& module) {
        const auto key = FolderKey(module);
        if (std::find(seen.begin(), seen.end(), key) != seen.end()) return false;
        seen.push_back(key);
        return true;
    }
};

// What the menu shows of this start (ShellView::dxvk): how it went, the
// settings it started with (a row that differs waits for a restart), the
// GPUs present, and the files beside Ember's.
struct Status {
    Outcome outcome = Outcome::Off;
    DxvkPreferences started;
    std::vector<std::string> gpus;
    // The player's own lines and the dxvk.conf a game-folder DXVK reads, when present.
    std::string userConf;
    bool userConfFound = false;
    std::string gameFolderConf;
    // The DXVK release Sidecar carries ("v3.1.1"); empty when it carries none.
    std::string version;
};

} }
