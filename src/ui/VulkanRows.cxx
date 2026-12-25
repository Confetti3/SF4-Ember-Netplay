#include "VulkanRows.hxx"
#include "Theme.hxx"
#include "../common/Localization.hxx"
#include <algorithm>

namespace sf4e { namespace ui {
namespace {
using netplay::DxvkFloatEmulation;
using netplay::DxvkHud;
using netplay::DxvkPreferences;
using netplay::DxvkTristate;

// A row's values in the order Left and Right step: each value and its words.
struct Choices { std::vector<int> values; std::vector<std::string> labels; };
// A number the list lacks (from a hand-edited file) is shown and stepped from
// in its place among the others.
Choices WithCurrent(Choices c, int current, const std::string& label) {
    if (std::find(c.values.begin(), c.values.end(), current) != c.values.end()) return c;
    const auto at = std::find_if(c.values.begin(), c.values.end(), [&](int v) { return v > current; }) - c.values.begin();
    c.values.insert(c.values.begin() + at, current);
    c.labels.insert(c.labels.begin() + at, label);
    return c;
}
std::string Label(const Choices& c, int value) {
    const auto at = std::find(c.values.begin(), c.values.end(), value);
    return at == c.values.end() ? std::to_string(value) : c.labels[at - c.values.begin()];
}
void StepIn(const Choices& c, int& value, int delta) { Step(value, c.values, delta); }

Choices Tristates() {
    return {{static_cast<int>(DxvkTristate::Auto), static_cast<int>(DxvkTristate::On), static_cast<int>(DxvkTristate::Off)},
        {loc::T("vulkan.auto"), loc::T("common.on"), loc::T("common.off")}};
}
// Auto is the safe choice here (heaps off), so it says so.
Choices HeapChoices() {
    auto c = Tristates();
    c.labels[0] = loc::T("vulkan.auto_safe");
    return c;
}
Choices Huds() {
    return {{static_cast<int>(DxvkHud::Off), static_cast<int>(DxvkHud::Fps), static_cast<int>(DxvkHud::Full)},
        {loc::T("common.off"), loc::T("vulkan.hud_fps"), loc::T("vulkan.hud_full")}};
}
Choices Floats() {
    return {{static_cast<int>(DxvkFloatEmulation::Auto), static_cast<int>(DxvkFloatEmulation::On), static_cast<int>(DxvkFloatEmulation::Off),
        static_cast<int>(DxvkFloatEmulation::Strict)}, {loc::T("vulkan.auto"), loc::T("common.on"), loc::T("common.off"), loc::T("vulkan.strict")}};
}
Choices Numbers(int zero, const char* zeroKey, std::vector<int> values, const char* unitKey) {
    Choices c{{zero}, {loc::T(zeroKey)}};
    for (int v : values) { c.values.push_back(v); c.labels.push_back(loc::Tf(unitKey, v)); }
    return c;
}
Choices FrameRates(int current) { return WithCurrent(Numbers(0, "common.off", {120, 144, 165, 240, 300, 360}, "vulkan.fps"), current, loc::Tf("vulkan.fps", current)); }
Choices RefreshRates(int current) { return WithCurrent(Numbers(0, "common.off", {60, 120, 144, 165, 240, 300, 360}, "vulkan.hz"), current, loc::Tf("vulkan.hz", current)); }
Choices Queued(int current) {
    Choices c{{0, 1, 2, 3, 4}, {loc::T("vulkan.game"), "1", "2", "3", "4"}};
    return WithCurrent(c, current, std::to_string(current));
}
// Microseconds as milliseconds: 250 is "0.25 ms", 1500 "1.5 ms".
std::string Milliseconds(int microseconds) {
    std::string text = std::to_string(microseconds / 1000);
    int rest = microseconds % 1000;
    if (rest) {
        std::string digits = std::to_string(1000 + rest).substr(1);
        while (digits.back() == '0') digits.pop_back();
        text += "." + digits;
    }
    return loc::Tf("vulkan.ms", text);
}
Choices Tolerances(int current) {
    Choices c;
    for (int v : {0, 250, 500, 1000, 1500, 2000, 3000, 5000}) { c.values.push_back(v); c.labels.push_back(Milliseconds(v)); }
    return WithCurrent(c, current, Milliseconds(current));
}
Choices Anisotropy() {
    Choices c{{-1, 0}, {loc::T("vulkan.game"), loc::T("common.off")}};
    for (int v : {2, 4, 8, 16}) { c.values.push_back(v); c.labels.push_back(loc::Tf("vulkan.times", v)); }
    return c;
}
// Automatic, then each GPU present by name; a saved one that is gone is shown after them.
std::vector<std::string> GpuNames(const dxvk::Status& s, const std::string& saved) {
    std::vector<std::string> names{std::string()};
    for (const auto& gpu : s.gpus) names.push_back(gpu);
    if (!saved.empty() && std::find(names.begin(), names.end(), saved) == names.end()) names.push_back(saved);
    return names;
}

// Why this start draws without Ember's DXVK, in a few words.
std::string VulkanFallbackReason(dxvk::Outcome o) {
    switch (o) {
    case dxvk::Outcome::Missing: return loc::T("vulkan.reason_missing");
    case dxvk::Outcome::NoVulkan: return loc::T("vulkan.reason_no_vulkan");
    case dxvk::Outcome::NoGpu: return loc::T("vulkan.reason_no_gpu");
    case dxvk::Outcome::DeviceFailed: return loc::T("vulkan.reason_device");
    case dxvk::Outcome::ForeignD3d9: return loc::T("vulkan.reason_foreign");
    default: return {};
    }
}
// What follows a DXVK option's detail: why it is greyed (Vulkan off, a room
// holding the settings, or `unusable`), and that a change waits for a restart.
std::string OptionDetail(const VulkanRowsInput& in, std::string detail, bool changed, bool usable, const char* unusable) {
    if (!in.canEdit) detail += "\n\n" + in.locked;
    else if (!in.preferences.dxvk.enabled) detail += "\n\n" + std::string(loc::T("vulkan.needs_on"));
    else if (!usable && unusable) detail += "\n\n" + std::string(unusable);
    if (changed && in.canEdit) detail += "\n\n" + std::string(loc::T("player.game_reads_pending"));
    return detail;
}
bool OptionEnabled(const VulkanRowsInput& in, bool usable) { return in.canEdit && in.preferences.dxvk.enabled && usable; }
// An on/off DXVK option.
MenuEntry Switch(const VulkanRowsInput& in, const char* id, const char* label, bool on, const char* detail, bool changed) {
    return Toggle(id, label, on, OptionDetail(in, detail, changed, true, nullptr), OptionEnabled(in, true));
}
// A DXVK option row: greyed with the reason while Vulkan is off or a room
// holds the settings, and saying when it waits for a restart.
MenuEntry Option(const VulkanRowsInput& in, const char* id, const char* label, const Choices& c, int value, std::string detail, bool changed,
    bool usable = true, const char* unusable = nullptr) {
    auto row = Value(id, label, Label(c, value), OptionDetail(in, std::move(detail), changed, usable, unusable), OptionEnabled(in, usable));
    OfferSteps(row, c.labels);
    return row;
}
int Int(DxvkTristate t) { return static_cast<int>(t); }
}

std::vector<MenuEntry> VulkanRows(const VulkanRowsInput& in) {
    const auto& d = in.preferences.dxvk;
    const auto& s = in.status;
    std::string detail = loc::T("player.vulkan_detail");
    if (s.outcome == dxvk::Outcome::InUse) detail += "\n\n" + loc::Tf("vulkan.in_use", s.version.empty() ? std::string("DXVK") : "DXVK " + s.version);
    else if (dxvk::FellBack(s.outcome)) detail += "\n\n" + loc::Tf("vulkan.not_in_use", VulkanFallbackReason(s.outcome));
    if (!in.canEdit) detail += "\n\n" + in.locked;
    else if (d.enabled != s.started.enabled) detail += "\n\n" + std::string(loc::T("player.game_reads_pending"));
    auto vulkan = Toggle("vulkan", loc::T("player.vulkan"), d.enabled, std::move(detail), in.canEdit);
    std::string extra = loc::Tf("vulkan.user_conf_detail", s.userConf.empty() ? std::string("%APPDATA%\\sf4e\\dxvk.user.conf") : s.userConf);
    if (!s.gameFolderConf.empty()) extra += "\n\n" + loc::Tf("vulkan.game_conf_ignored", s.gameFolderConf);
    auto user = InfoRow("dxvk-user-conf", loc::T("vulkan.user_conf"), loc::T(s.userConfFound ? "vulkan.found" : "common.none"), std::move(extra));
    NoteUserText(s.userConf.c_str()); NoteUserText(s.gameFolderConf.c_str());
    return {std::move(vulkan),
        Option(in, "dxvk-hud", loc::T("vulkan.hud"), Huds(), static_cast<int>(d.hud), loc::T("vulkan.hud_detail"), d.hud != s.started.hud),
        Switch(in, "dxvk-shader-cache", loc::T("vulkan.shader_cache"), d.shaderCache, loc::T("vulkan.shader_cache_detail"), d.shaderCache != s.started.shaderCache),
        std::move(user)};
}

std::vector<MenuEntry> VulkanPacingRows(const VulkanRowsInput& in) {
    const auto& d = in.preferences.dxvk;
    const auto& s = in.status.started;
    auto vsync = ReadOnlyValue("dxvk-vsync", loc::T("vulkan.vsync"), loc::T("common.off"), loc::T("vulkan.vsync_detail"));
    return {std::move(vsync),
        Option(in, "dxvk-tear-free", loc::T("vulkan.tear_free"), Tristates(), Int(d.tearFree), loc::T("vulkan.tear_free_detail"), d.tearFree != s.tearFree),
        Option(in, "dxvk-frames-queued", loc::T("vulkan.frames_queued"), Queued(d.maxFrameLatency), d.maxFrameLatency, loc::T("vulkan.frames_queued_detail"),
            d.maxFrameLatency != s.maxFrameLatency),
        Option(in, "dxvk-frame-cap", loc::T("vulkan.frame_cap"), FrameRates(d.maxFrameRate), d.maxFrameRate, loc::T("vulkan.frame_cap_detail"), d.maxFrameRate != s.maxFrameRate),
        Option(in, "dxvk-refresh", loc::T("vulkan.refresh"), RefreshRates(d.forceRefreshRate), d.forceRefreshRate, loc::T("vulkan.refresh_detail"),
            d.forceRefreshRate != s.forceRefreshRate),
        Switch(in, "dxvk-fullscreen", loc::T("vulkan.fullscreen"), d.allowFse, loc::T("vulkan.fullscreen_detail"), d.allowFse != s.allowFse),
        Option(in, "dxvk-latency-sleep", loc::T("vulkan.latency_sleep"), Tristates(), Int(d.latencySleep), loc::T("vulkan.latency_sleep_detail"),
            d.latencySleep != s.latencySleep),
        Option(in, "dxvk-latency-tolerance", loc::T("vulkan.latency_tolerance"), Tolerances(d.latencyTolerance), d.latencyTolerance,
            loc::T("vulkan.latency_tolerance_detail"), d.latencyTolerance != s.latencyTolerance, d.latencySleep == DxvkTristate::On, loc::T("vulkan.needs_sleep"))};
}

std::vector<MenuEntry> VulkanGpuRows(const VulkanRowsInput& in) {
    const auto& d = in.preferences.dxvk;
    const auto& s = in.status.started;
    std::vector<MenuEntry> rows;
    // Only a PC with more than one GPU has a choice to make.
    if (in.status.gpus.size() > 1 || !d.deviceFilter.empty()) {
        const auto names = GpuNames(in.status, d.deviceFilter);
        Choices c;
        for (std::size_t i = 0; i < names.size(); ++i) { c.values.push_back(static_cast<int>(i)); c.labels.push_back(names[i].empty() ? loc::T("vulkan.auto") : names[i]); }
        for (const auto& name : names) NoteUserText(name.c_str());
        const int at = static_cast<int>(std::find(names.begin(), names.end(), d.deviceFilter) - names.begin());
        auto row = Option(in, "dxvk-gpu", loc::T("vulkan.gpu"), c, at, loc::T("vulkan.gpu_detail"), d.deviceFilter != s.deviceFilter);
        row.detailText = DetailText::Name;
        rows.push_back(std::move(row));
    }
    rows.push_back(Switch(in, "dxvk-hide-igpu", loc::T("vulkan.hide_igpu"), d.hideIntegratedGraphics, loc::T("vulkan.hide_igpu_detail"),
        d.hideIntegratedGraphics != s.hideIntegratedGraphics));
    rows.push_back(Option(in, "dxvk-descriptor-buffer", loc::T("vulkan.descriptor_buffer"), Tristates(), Int(d.enableDescriptorBuffer),
        loc::T("vulkan.descriptor_buffer_detail"), d.enableDescriptorBuffer != s.enableDescriptorBuffer));
    rows.push_back(Option(in, "dxvk-descriptor-heap", loc::T("vulkan.descriptor_heap"), HeapChoices(), Int(d.enableDescriptorHeap),
        loc::T("vulkan.descriptor_heap_detail"), d.enableDescriptorHeap != s.enableDescriptorHeap));
    rows.push_back(Option(in, "dxvk-gpl", loc::T("vulkan.gpl"), Tristates(), Int(d.enableGraphicsPipelineLibrary), loc::T("vulkan.gpl_detail"),
        d.enableGraphicsPipelineLibrary != s.enableGraphicsPipelineLibrary));
    return rows;
}

std::vector<MenuEntry> VulkanImageRows(const VulkanRowsInput& in) {
    const auto& d = in.preferences.dxvk;
    const auto& s = in.status.started;
    return {Option(in, "dxvk-anisotropy", loc::T("vulkan.anisotropy"), Anisotropy(), d.samplerAnisotropy, loc::T("vulkan.anisotropy_detail"),
                d.samplerAnisotropy != s.samplerAnisotropy),
        Option(in, "dxvk-float-emulation", loc::T("vulkan.float_emulation"), Floats(), static_cast<int>(d.floatEmulation), loc::T("vulkan.float_emulation_detail"),
            d.floatEmulation != s.floatEmulation)};
}

bool AdjustVulkan(netplay::PlayerPreferences& p, const dxvk::Status& status, const std::string& id, int delta) {
    auto& d = p.dxvk;
    const auto tristate = [&](DxvkTristate& t) { int v = Int(t); StepIn(Tristates(), v, delta); t = static_cast<DxvkTristate>(v); };
    const auto flag = [&](bool& b) { b = delta > 0; };
    if (id == "vulkan") d.enabled = delta > 0;
    else if (id == "dxvk-hud") { int v = static_cast<int>(d.hud); StepIn(Huds(), v, delta); d.hud = static_cast<DxvkHud>(v); }
    else if (id == "dxvk-shader-cache") flag(d.shaderCache);
    else if (id == "dxvk-tear-free") tristate(d.tearFree);
    else if (id == "dxvk-frames-queued") StepIn(Queued(d.maxFrameLatency), d.maxFrameLatency, delta);
    else if (id == "dxvk-frame-cap") StepIn(FrameRates(d.maxFrameRate), d.maxFrameRate, delta);
    else if (id == "dxvk-refresh") StepIn(RefreshRates(d.forceRefreshRate), d.forceRefreshRate, delta);
    else if (id == "dxvk-fullscreen") flag(d.allowFse);
    else if (id == "dxvk-latency-sleep") tristate(d.latencySleep);
    else if (id == "dxvk-latency-tolerance") StepIn(Tolerances(d.latencyTolerance), d.latencyTolerance, delta);
    else if (id == "dxvk-gpu") {
        const auto names = GpuNames(status, d.deviceFilter);
        int at = static_cast<int>(std::find(names.begin(), names.end(), d.deviceFilter) - names.begin());
        at = (std::max)(0, (std::min)(static_cast<int>(names.size()) - 1, at + delta));
        d.deviceFilter = names[at];
    }
    else if (id == "dxvk-hide-igpu") flag(d.hideIntegratedGraphics);
    else if (id == "dxvk-descriptor-buffer") tristate(d.enableDescriptorBuffer);
    else if (id == "dxvk-descriptor-heap") tristate(d.enableDescriptorHeap);
    else if (id == "dxvk-gpl") tristate(d.enableGraphicsPipelineLibrary);
    else if (id == "dxvk-anisotropy") StepIn(Anisotropy(), d.samplerAnisotropy, delta);
    else if (id == "dxvk-float-emulation") { int v = static_cast<int>(d.floatEmulation); StepIn(Floats(), v, delta); d.floatEmulation = static_cast<DxvkFloatEmulation>(v); }
    else return false;
    d.Normalize();
    return true;
}

std::string VulkanFallbackNotice(const dxvk::Status& status) {
    if (!dxvk::FellBack(status.outcome)) return {};
    if (status.outcome == dxvk::Outcome::ForeignD3d9) return loc::T("vulkan.foreign_notice");
    return loc::Tf("vulkan.fallback_notice", VulkanFallbackReason(status.outcome));
}
} }
