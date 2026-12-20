// Vulkan (DXVK): the saved settings (netplay::DxvkPreferences and its JSON),
// the dxvk.conf and environment Sidecar makes from them, what a start does
// when DXVK cannot draw, that docs/design/DXVK_SETTINGS.md lists the keys the
// code saves, and how the DXVK build is carried (cmake/dxvk-pin.json).
#include "../common/DxvkConfig.hxx"
#include "../netplay/DxvkPreferenceJson.hxx"
#include "test_support.hxx"
#include <fstream>
#include <iterator>
#include <map>
#include <regex>
#include <set>

using sf4e::netplay::DxvkPreferences;
using sf4e::netplay::DxvkTristate;
using Json = nlohmann::json;
namespace dxvk = sf4e::dxvk;

static std::string Read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    CHECK_MSG(static_cast<bool>(in), "%s", path.c_str());
    return std::string(std::istreambuf_iterator<char>(in), {});
}
static DxvkPreferences Load(const Json& object) { return sf4e::netplay::ReadDxvkPreferences(Json{{"dxvk", object}}); }

// Saved and read back the same; a field of the wrong type, an unknown word or
// another version loads as its default without costing the others.
static void PreferencesRoundTrip() {
    DxvkPreferences d;
    d.enabled = true; d.hud = sf4e::netplay::DxvkHud::Full; d.shaderCache = false; d.deviceFilter = "RTX 3070";
    d.hideIntegratedGraphics = true; d.enableDescriptorBuffer = DxvkTristate::Off; d.enableGraphicsPipelineLibrary = DxvkTristate::On;
    d.enableDescriptorHeap = DxvkTristate::On;
    d.allowFse = true; d.presentInterval = 0; d.maxFrameRate = 300; d.maxFrameLatency = 1; d.tearFree = DxvkTristate::On;
    d.latencySleep = DxvkTristate::Off; d.latencyTolerance = 1500; d.forceRefreshRate = 300;
    d.floatEmulation = sf4e::netplay::DxvkFloatEmulation::Strict; d.samplerAnisotropy = 16;
    const Json saved = sf4e::netplay::DxvkPreferencesJson(d);
    CHECK(sf4e::netplay::DxvkPreferencesJson(Load(saved)) == saved);
    CHECK(sf4e::netplay::DxvkPreferencesJson(Load(Json::object())) == sf4e::netplay::DxvkPreferencesJson(DxvkPreferences{}));
    const auto mixed = Load({{"enabled", "yes"}, {"hud", "everything"}, {"maxFrameLatency", 2}, {"tearFree", true}});
    CHECK(!mixed.enabled && mixed.hud == sf4e::netplay::DxvkHud::Off && mixed.maxFrameLatency == 2 && mixed.tearFree == DxvkTristate::Auto);
    CHECK(!Load({{"version", 2}, {"enabled", true}}).enabled);
    CHECK(Load({{"version", 1}, {"enabled", true}}).enabled);
}

// Values that would slow the game or fight Ember's pacing are not kept.
static void ValuesClamped() {
    const auto d = Load({{"presentInterval", 1}, {"maxFrameRate", 60}, {"forceRefreshRate", 30}, {"maxFrameLatency", 17},
        {"latencyTolerance", -5}, {"samplerAnisotropy", 32}, {"deviceFilter", "bad\"name"}});
    CHECK(d.presentInterval == -1 && d.maxFrameRate == 0 && d.forceRefreshRate == 0 && d.maxFrameLatency == 0);
    CHECK(d.latencyTolerance == 1000 && d.samplerAnisotropy == -1 && d.deviceFilter.empty());
    CHECK(Load({{"maxFrameRate", -60}}).maxFrameRate == 0);
    CHECK(Load({{"maxFrameRate", 120}}).maxFrameRate == 120 && Load({{"forceRefreshRate", 60}}).forceRefreshRate == 60);
    CHECK(Load({{"presentInterval", 0}}).presentInterval == 0);
}

// The player's old dxvk.conf (another DXVK patch) as rows: every key Ember
// writes, the GPU only while present, their own lines last.
static void ConfFromSettings() {
    // Only the descriptor heap is written by default: off, as DXVK 3.2.1 has it
    // on RTX 50 and AMD's driver, where heaps hang the GPU.
    const auto defaults = dxvk::ConfText(DxvkPreferences{}, {"NVIDIA GeForce RTX 5070"}, "");
    CHECK(defaults.find(" = ") == defaults.find("dxvk.enableDescriptorHeap = False\n") + std::string("dxvk.enableDescriptorHeap").size());
    CHECK(defaults.find(" = ", defaults.find(" = ") + 1) == std::string::npos);
    DxvkPreferences heap; heap.enableDescriptorHeap = DxvkTristate::On;
    CHECK(dxvk::ConfText(heap, {}, "").find("dxvk.enableDescriptorHeap = True\n") != std::string::npos);
    heap.enableDescriptorHeap = DxvkTristate::Off;
    CHECK(dxvk::ConfText(heap, {}, "").find("dxvk.enableDescriptorHeap = False\n") != std::string::npos);
    DxvkPreferences d;
    d.hideIntegratedGraphics = true; d.enableDescriptorBuffer = DxvkTristate::Off; d.enableGraphicsPipelineLibrary = DxvkTristate::On;
    d.allowFse = true; d.presentInterval = 1; d.maxFrameRate = 300; d.maxFrameLatency = 1; d.tearFree = DxvkTristate::On;
    d.latencySleep = DxvkTristate::Off; d.latencyTolerance = 1500; d.forceRefreshRate = 300; d.samplerAnisotropy = 8;
    d.floatEmulation = sf4e::netplay::DxvkFloatEmulation::On; d.deviceFilter = "RTX 3070";
    const auto text = dxvk::ConfText(d, {"Intel(R) UHD Graphics 770", "NVIDIA GeForce RTX 3070"}, "dxvk.tearFree = False");
    for (const char* line : {"dxvk.deviceFilter = \"RTX 3070\"\n", "dxvk.hideIntegratedGraphics = True\n", "dxvk.enableDescriptorBuffer = False\n",
             "dxvk.enableGraphicsPipelineLibrary = True\n", "dxvk.allowFse = True\n", "d3d9.maxFrameRate = 300\n", "d3d9.maxFrameLatency = 1\n",
             "dxvk.tearFree = True\n", "dxvk.latencySleep = False\n", "dxvk.latencyTolerance = 1500\n", "d3d9.forceRefreshRate = 300\n",
             "d3d9.floatEmulation = True\n", "d3d9.samplerAnisotropy = 8\n"})
        CHECK_MSG(text.find(line) != std::string::npos, "%s", line);
    // VSync on would hold the frames Ember's pacing moves: not written.
    CHECK(text.find("presentInterval") == std::string::npos);
    // The player's own line comes after Ember's, so DXVK keeps theirs.
    CHECK(text.rfind("dxvk.tearFree = False\n") > text.find("dxvk.tearFree = True\n"));
    // A GPU that is not present is left out, so DXVK still finds one.
    CHECK(dxvk::ConfText(d, {"AMD Radeon RX 7800 XT"}, "").find("deviceFilter") == std::string::npos);
}

static void EnvironmentFromSettings() {
    using Env = std::map<std::string, std::string>;
    const dxvk::Paths paths{"C:\\conf\\dxvk.conf", "C:\\logs", "C:\\cache"};
    auto env = dxvk::Environment(DxvkPreferences{}, paths);
    Env plain(env.begin(), env.end());
    CHECK(plain == (Env{{"DXVK_CONFIG_FILE", paths.conf}, {"DXVK_LOG_PATH", paths.logs}, {"DXVK_SHADER_CACHE_PATH", paths.shaderCache}}));
    DxvkPreferences d; d.hud = sf4e::netplay::DxvkHud::Fps; d.shaderCache = false;
    env = dxvk::Environment(d, paths);
    Env changed(env.begin(), env.end());
    CHECK(changed.at("DXVK_HUD") == "fps" && changed.at("DXVK_SHADER_CACHE") == "0" && !changed.count("DXVK_SHADER_CACHE_PATH"));
    d.hud = sf4e::netplay::DxvkHud::Full;
    env = dxvk::Environment(d, paths);
    CHECK(Env(env.begin(), env.end()).at("DXVK_HUD") == "full");
}

// What the game's Direct3DCreate9 call ends in, and when the device is tried again on Direct3D 9.
static void FallbackDecision() {
    using O = dxvk::Outcome;
    dxvk::Attempt a;
    CHECK(dxvk::Decide(a) == O::Off);
    a.chosen = true;
    CHECK(dxvk::Decide(a) == O::Missing);
    a.libraryLoaded = true;
    CHECK(dxvk::Decide(a) == O::Missing);
    a.entryFound = true;
    CHECK(dxvk::Decide(a) == O::NoVulkan);
    a.created = true;
    CHECK(dxvk::Decide(a) == O::NoGpu);
    a.adapters = 1;
    CHECK(dxvk::Decide(a) == O::InUse);
    a.foreignD3d9 = true;
    CHECK(dxvk::Decide(a) == O::ForeignD3d9);
    CHECK(dxvk::RetryOnSystem(O::InUse, 1) && !dxvk::RetryOnSystem(O::InUse, 0) && !dxvk::RetryOnSystem(O::Off, 1) && !dxvk::RetryOnSystem(O::NoGpu, 1));
    for (const auto o : {O::Missing, O::NoVulkan, O::NoGpu, O::DeviceFailed, O::ForeignD3d9}) CHECK(dxvk::FellBack(o) && *dxvk::Describe(o));
    CHECK(!dxvk::FellBack(O::Off) && !dxvk::FellBack(O::NotTried) && !dxvk::FellBack(O::InUse));
}

// Only the game's Direct3DCreate9 goes to DXVK: a caller inside Windows' own
// folders (the opening movie's DirectShow graph) gets the system's, and each
// caller is logged once.
static void CallerRouting() {
    const std::wstring system = L"C:\\Windows\\system32", wow = L"C:\\Windows\\SysWOW64";
    CHECK(dxvk::WindowsFolder(L"C:\\WINDOWS\\SysWOW64", system, wow));
    CHECK(dxvk::WindowsFolder(L"c:/windows/syswow64/", system, wow));
    CHECK(dxvk::WindowsFolder(L"C:\\Windows\\System32", system, L""));
    CHECK(!dxvk::WindowsFolder(L"D:\\Steam\\steamapps\\common\\Super Street Fighter IV - Arcade Edition", system, wow));
    CHECK(!dxvk::WindowsFolder(L"C:\\Windows\\SysWOW64\\wbem", system, wow));
    CHECK(!dxvk::WindowsFolder(L"", system, wow) && !dxvk::WindowsFolder(L"C:\\Windows", L"", L""));
    // Steam's overlay hooks Direct3DCreate9 as well: the frame that decides is
    // the first in the game or in Windows, past any hook.
    using F = dxvk::Frame;
    CHECK(dxvk::DecidingFrame({F::Other, F::Game, F::Windows}) == 1);
    CHECK(dxvk::DecidingFrame({F::Other, F::Other, F::Windows, F::Windows, F::Game}) == 2);
    CHECK(dxvk::DecidingFrame({F::Game}) == 0 && dxvk::DecidingFrame({F::Other}) == 1 && dxvk::DecidingFrame({}) == 0);
    CHECK(!dxvk::ToSystem({F::Other, F::Game}, true) && dxvk::ToSystem({F::Other, F::Windows, F::Game}, false));
    // A walk that reaches neither: DXVK for the first call (the game's, at boot), the system's after.
    CHECK(!dxvk::ToSystem({F::Other}, false) && dxvk::ToSystem({F::Other}, true) && dxvk::ToSystem({}, true));
    // One start at a time: a call that arrives while DXVK starts gets the
    // system's; after a start that worked the game's later calls still go to
    // DXVK; after any fallback, the device failure included, they get the system's.
    using R = dxvk::Route; using O = dxvk::Outcome;
    const auto route = [](std::vector<F> stack, bool starting, O outcome) { return dxvk::RouteCall(stack, true, starting, outcome); };
    CHECK(route({F::Game}, false, O::NotTried) == R::Dxvk && route({F::Game}, true, O::NotTried) == R::System);
    CHECK(route({F::Game}, false, O::InUse) == R::Dxvk && route({F::Game}, true, O::InUse) == R::System);
    for (const auto o : {O::Off, O::Missing, O::NoVulkan, O::NoGpu, O::DeviceFailed, O::ForeignD3d9})
        CHECK(route({F::Game}, false, o) == R::System && route({F::Other}, false, o) == R::System && route({F::Windows}, false, o) == R::System);
    CHECK(route({F::Other}, false, O::NotTried) == R::Dxvk && route({F::Other}, false, O::InUse) == R::System);
    CHECK(route({F::Windows}, false, O::NotTried) == R::System && dxvk::RouteCall({F::Game}, false, false, O::Off) == R::Off);
    dxvk::CallerLog log;
    CHECK(log.First(L"C:\\Windows\\SysWOW64\\quartz.dll"));
    CHECK(!log.First(L"C:\\WINDOWS\\SysWOW64\\QUARTZ.dll"));
    CHECK(log.First(L"D:\\Games\\SSFIV.exe") && !log.First(L"D:\\Games\\SSFIV.exe"));
}

// docs/design/DXVK_SETTINGS.md's key table lists exactly the keys the code
// saves, each with the default the code saves.
static void DxvkSettingsDoc(const std::string& root) {
    const auto doc = Read(root + "/docs/design/DXVK_SETTINGS.md");
    const std::regex row(R"(^\| `([A-Za-z]+)` \| [^|]* \| [^|]* \| `([^`]*)` \|)");
    std::map<std::string, Json> documented;
    std::size_t start = 0;
    while (start < doc.size()) {
        const auto end = doc.find('\n', start);
        const auto line = doc.substr(start, end == std::string::npos ? std::string::npos : end - start);
        std::smatch m;
        if (std::regex_search(line, m, row)) documented[m[1]] = Json::parse(m[2].str());
        if (end == std::string::npos) break;
        start = end + 1;
    }
    const Json code = sf4e::netplay::DxvkPreferencesJson(DxvkPreferences{});
    CHECK_MSG(documented.size() == code.size(), "%zu documented, %zu in code", documented.size(), code.size());
    for (const auto& [key, value] : code.items()) {
        CHECK_MSG(documented.count(key), "%s is not in DXVK_SETTINGS.md", key.c_str());
        CHECK_MSG(documented[key] == value, "%s: the doc's default is not the code's", key.c_str());
    }
}

// The DXVK build is pinned, and carried inside Sidecar.dll rather than as a
// package file: the oldest Stable updater (1.4.1) refuses a file it does not
// know, so the package inventory must not list it.
static void PinAndInventory(const std::string& root) {
    const auto pin = Json::parse(Read(root + "/cmake/dxvk-pin.json"));
    CHECK(std::regex_match(pin.at("tag").get<std::string>(), std::regex(R"(v\d+\.\d+\.\d+)")));
    CHECK(std::regex_match(pin.at("commit").get<std::string>(), std::regex("[0-9a-f]{40}")));
    CHECK(std::regex_match(pin.at("sha256").get<std::string>(), std::regex("[0-9a-f]{64}")));
    CHECK(pin.at("licence").get<std::string>() == "zlib");
    const auto inventory = Read(root + "/src/common/PackageInventory.inc");
    CHECK(inventory.find("dxvk") == std::string::npos && inventory.find("DXVK") == std::string::npos);
    CHECK(Read(root + "/scripts/collect-notices.py").find("third_party' / 'dxvk' / 'LICENSE") != std::string::npos);
    CHECK(Read(root + "/src/third_party/dxvk/LICENSE").find("zlib/libpng") != std::string::npos);
}

int main() {
    PreferencesRoundTrip();
    ValuesClamped();
    ConfFromSettings();
    EnvironmentFromSettings();
    FallbackDecision();
    CallerRouting();
    DxvkSettingsDoc(SF4E_SOURCE_ROOT);
    PinAndInventory(SF4E_SOURCE_ROOT);
    std::puts("DXVK settings, conf, fallback, doc and pin checks passed.");
    return 0;
}
