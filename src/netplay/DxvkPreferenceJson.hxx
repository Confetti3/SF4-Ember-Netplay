#pragma once
// The "dxvk" object of the netplay section (DxvkPreferences.hxx), as
// docs/design/DXVK_SETTINGS.md describes it. A field that is missing, of
// another type or outside its values loads as its default; the others load as
// saved. An object of another version loads as all defaults.
#include "PlayerPreferences.hxx"
#include <nlohmann/json.hpp>

namespace sf4e { namespace netplay {
namespace dxvk_json {
inline const char* TristateWord(DxvkTristate t) { return t == DxvkTristate::On ? "true" : t == DxvkTristate::Off ? "false" : "auto"; }
inline const char* HudWord(DxvkHud h) { return h == DxvkHud::Fps ? "fps" : h == DxvkHud::Full ? "full" : "off"; }
inline const char* FloatWord(DxvkFloatEmulation f) {
    return f == DxvkFloatEmulation::On ? "true" : f == DxvkFloatEmulation::Off ? "false" : f == DxvkFloatEmulation::Strict ? "strict" : "auto";
}
}

inline DxvkPreferences ReadDxvkPreferences(const nlohmann::json& saved) {
    using namespace dxvk_json;
    DxvkPreferences value;
    if (!saved.is_object()) return value;
    const auto found = saved.find("dxvk");
    if (found == saved.end() || !found->is_object()) return value;
    const auto& o = *found;
    const auto version = o.find("version");
    if (version != o.end() && !(version->is_number_integer() && version->get<int>() == DxvkPreferences::Version)) return value;
    const auto flag = [&](const char* key, bool& member) {
        const auto it = o.find(key);
        if (it != o.end() && it->is_boolean()) member = it->get<bool>();
    };
    const auto number = [&](const char* key, int& member) {
        const auto it = o.find(key);
        if (it != o.end() && it->is_number_integer() && *it >= -100000 && *it <= 100000) member = it->get<int>();
    };
    const auto word = [&](const char* key) {
        const auto it = o.find(key);
        return it != o.end() && it->is_string() ? it->get<std::string>() : std::string();
    };
    const auto tristate = [&](const char* key, DxvkTristate& member) {
        for (const auto t : {DxvkTristate::Auto, DxvkTristate::On, DxvkTristate::Off}) if (word(key) == TristateWord(t)) member = t;
    };
    flag("enabled", value.enabled);
    for (const auto h : {DxvkHud::Off, DxvkHud::Fps, DxvkHud::Full}) if (word("hud") == HudWord(h)) value.hud = h;
    flag("shaderCache", value.shaderCache);
    value.deviceFilter = word("deviceFilter");
    flag("hideIntegratedGraphics", value.hideIntegratedGraphics);
    tristate("enableDescriptorBuffer", value.enableDescriptorBuffer);
    tristate("enableDescriptorHeap", value.enableDescriptorHeap);
    tristate("enableGraphicsPipelineLibrary", value.enableGraphicsPipelineLibrary);
    flag("allowFse", value.allowFse);
    number("presentInterval", value.presentInterval);
    number("maxFrameRate", value.maxFrameRate);
    number("maxFrameLatency", value.maxFrameLatency);
    tristate("tearFree", value.tearFree);
    tristate("latencySleep", value.latencySleep);
    number("latencyTolerance", value.latencyTolerance);
    number("forceRefreshRate", value.forceRefreshRate);
    for (const auto f : {DxvkFloatEmulation::Auto, DxvkFloatEmulation::On, DxvkFloatEmulation::Off, DxvkFloatEmulation::Strict})
        if (word("floatEmulation") == FloatWord(f)) value.floatEmulation = f;
    number("samplerAnisotropy", value.samplerAnisotropy);
    value.Normalize();
    return value;
}

inline nlohmann::json DxvkPreferencesJson(const DxvkPreferences& d) {
    using namespace dxvk_json;
    return {{"version", static_cast<int>(DxvkPreferences::Version)}, {"enabled", d.enabled}, {"hud", HudWord(d.hud)}, {"shaderCache", d.shaderCache},
        {"deviceFilter", d.deviceFilter}, {"hideIntegratedGraphics", d.hideIntegratedGraphics},
        {"enableDescriptorBuffer", TristateWord(d.enableDescriptorBuffer)}, {"enableDescriptorHeap", TristateWord(d.enableDescriptorHeap)},
        {"enableGraphicsPipelineLibrary", TristateWord(d.enableGraphicsPipelineLibrary)},
        {"allowFse", d.allowFse}, {"presentInterval", d.presentInterval}, {"maxFrameRate", d.maxFrameRate}, {"maxFrameLatency", d.maxFrameLatency},
        {"tearFree", TristateWord(d.tearFree)}, {"latencySleep", TristateWord(d.latencySleep)}, {"latencyTolerance", d.latencyTolerance},
        {"forceRefreshRate", d.forceRefreshRate}, {"floatEmulation", FloatWord(d.floatEmulation)}, {"samplerAnisotropy", d.samplerAnisotropy}};
}
inline void WriteDxvkPreferences(const PlayerPreferences& value, nlohmann::json& saved) { saved["dxvk"] = DxvkPreferencesJson(value.dxvk); }
} }
