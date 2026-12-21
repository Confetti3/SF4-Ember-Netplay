#include "sf4e__Dxvk.hxx"

#include <windows.h>
#include <KnownFolders.h>
#include <ShlObj.h>
#include <dxgi.h>
#include <intrin.h>

#include <detours/detours.h>
#include <fmt/format.h>

#include <algorithm>
#include <filesystem>
#include <mutex>

#include "sf4e__StartupLog.hxx"
#include "../common/EnvFlag.hxx"
#include "../platform/DurableFile.hxx"
#include "../platform/Utf8.hxx"

namespace sf4e { namespace dxvk {
namespace {
namespace fs = std::filesystem;
using platform::WideToUtf8;

IDirect3D9* (WINAPI* s_systemCreate)(UINT) = nullptr;
std::mutex s_lock;
Status s_status;
bool s_chosen = false;
bool s_retried = false;
bool s_starting = false;
CallerLog s_callers;

fs::path KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    fs::path out;
    if (SHGetKnownFolderPath(id, 0, nullptr, &path) == S_OK) out = path;
    CoTaskMemFree(path);
    return out;
}
HMODULE ModuleAt(const void* address) {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)address, &module);
    return module;
}
HMODULE Sidecar() { return ModuleAt((const void*)&Install); }
fs::path ModuleFile(HMODULE module) {
    wchar_t path[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
    return n && n < MAX_PATH ? fs::path(path) : fs::path();
}
std::string Utf8(const fs::path& path) { return WideToUtf8(path.wstring()); }

bool InWindows(const fs::path& file) {
    wchar_t system[MAX_PATH] = {}, wow[MAX_PATH] = {};
    GetSystemDirectoryW(system, MAX_PATH);
    GetSystemWow64DirectoryW(wow, MAX_PATH);
    return WindowsFolder(file.parent_path().wstring(), system, wow);
}

// The game imports d3d9.dll by name, so one beside SSFIV.exe (another
// patch's DXVK, a wrapper) is loaded in place of the system's. Ember then
// leaves that one in charge instead of loading a second Direct3D 9.
bool ForeignD3d9(HMODULE d3d9, fs::path& where) {
    where = ModuleFile(d3d9);
    return !where.empty() && !InWindows(where);
}

std::string Where(const void* address) {
    const HMODULE module = ModuleAt(address);
    return module ? fmt::format("{}+{:#x}", Utf8(ModuleFile(module).filename()), (uintptr_t)address - (uintptr_t)module) : fmt::format("{}", address);
}
// Who a Direct3DCreate9 call is for: the return addresses on its stack, each
// with its module's kind. The x86 walk follows the frame pointer chain, so
// CallerOf and Create keep theirs (without, the walk stopped at the first
// frame); code that omits them elsewhere ends the walk early. The call's own
// return address leads, Sidecar's frames are left out.
#pragma optimize("y", off)
struct Caller { std::vector<const void*> frames; std::vector<Frame> kinds; };
__declspec(noinline) Caller CallerOf(const void* from) {
    void* walked[24] = {};
    const USHORT n = RtlCaptureStackBackTrace(0, 24, walked, nullptr);
    Caller caller;
    caller.frames.push_back(from);
    const HMODULE sidecar = Sidecar();
    for (USHORT i = 0; i < n; ++i) if (walked[i] != from && ModuleAt(walked[i]) != sidecar) caller.frames.push_back(walked[i]);
    const HMODULE game = GetModuleHandleW(nullptr);
    for (const void* frame : caller.frames) {
        const HMODULE module = ModuleAt(frame);
        caller.kinds.push_back(!module ? Frame::Other : module == game ? Frame::Game : InWindows(ModuleFile(module)) ? Frame::Windows : Frame::Other);
    }
    return caller;
}

// The adapters DXGI lists, without Microsoft's software one, each name once.
// DXVK matches dxvk.deviceFilter against the Vulkan device name, which is the
// same name on NVIDIA, AMD and Intel drivers.
std::vector<std::string> Gpus() {
    std::vector<std::string> names;
    const HMODULE dxgi = LoadLibraryW(L"dxgi.dll");
    const auto create = dxgi ? (HRESULT(WINAPI*)(REFIID, void**))GetProcAddress(dxgi, "CreateDXGIFactory1") : nullptr;
    IDXGIFactory1* factory = nullptr;
    if (create && SUCCEEDED(create(__uuidof(IDXGIFactory1), (void**)&factory))) {
        IDXGIAdapter1* adapter = nullptr;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i) {
            DXGI_ADAPTER_DESC1 desc = {};
            if (SUCCEEDED(adapter->GetDesc1(&desc)) && desc.VendorId != 0x1414 && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                const auto name = WideToUtf8(desc.Description);
                if (!name.empty() && std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
            }
            adapter->Release();
        }
        factory->Release();
    }
    return names;
}

// The shared bounded read (durable::ReadBounded): `found` unless the file is
// missing, empty text when it cannot be read whole within `most` bytes.
std::string ReadAtMost(const fs::path& path, std::size_t most, bool& found) {
    const auto read = durable::ReadBounded(path, most);
    found = read.status != durable::ReadStatus::Missing;
    if (read.status != durable::ReadStatus::Read) return {};
    return std::string(read.bytes.begin(), read.bytes.end());
}
// Replaces `path` through a fresh temporary beside it, flushed, as settings do
// (durable::PublishReplace). Logs the step that failed.
bool WriteWhole(const fs::path& path, const void* bytes, size_t size) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    const auto written = durable::PublishReplace(path, durable::PartialPath(path), bytes, size);
    if (!written) StartupLog::Log(spdlog::level::warn, fmt::format("Display: writing {} failed at step {} (Win32 {})",
        Utf8(path), static_cast<int>(written.failed), written.error));
    return static_cast<bool>(written);
}

// The DXVK library: SF4E_DXVK_LIBRARY (lab runs), else the build Sidecar
// carries, written once to %LOCALAPPDATA%\sf4e\dxvk\<release>-<hash> and kept
// there while its bytes match. Empty when there is none.
fs::path Library() {
    wchar_t lab[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableW(L"SF4E_DXVK_LIBRARY", lab, MAX_PATH);
    if (n && n < MAX_PATH) return fs::path(lab);
#ifdef SF4E_DXVK_SHA256
    const HMODULE sidecar = Sidecar();
    const HRSRC found = sidecar ? FindResourceW(sidecar, L"SF4E_DXVK", MAKEINTRESOURCEW(10) /* RT_RCDATA, wide */) : nullptr;
    const HGLOBAL loaded = found ? LoadResource(sidecar, found) : nullptr;
    const void* bytes = loaded ? LockResource(loaded) : nullptr;
    const DWORD size = found ? SizeofResource(sidecar, found) : 0;
    if (!bytes || !size) return {};
    const auto local = KnownFolder(FOLDERID_LocalAppData);
    if (local.empty()) return {};
    const auto path = local / L"sf4e" / L"dxvk" / (std::string(SF4E_DXVK_VERSION) + "-" + std::string(SF4E_DXVK_SHA256).substr(0, 12)) / L"dxvk_d3d9.dll";
    bool exists = false;
    const auto present = ReadAtMost(path, static_cast<std::size_t>(size) + 1, exists);
    if (exists && present.size() == size && std::equal(present.begin(), present.end(), static_cast<const char*>(bytes))) return path;
    if (!WriteWhole(path, bytes, size)) {
        StartupLog::Log(spdlog::level::warn, fmt::format("Display: DXVK could not be written to {}", Utf8(path)));
        return {};
    }
    return path;
#else
    return {};
#endif
}

// The files beside Ember's settings: the dxvk.conf Ember writes, the player's
// own lines, DXVK's log and its shader cache.
struct Files { fs::path conf, user, logs, cache; };
Files FilesNow() {
    const auto roaming = KnownFolder(FOLDERID_RoamingAppData) / L"sf4e";
    const auto local = KnownFolder(FOLDERID_LocalAppData) / L"sf4e";
    return {roaming / L"dxvk" / L"dxvk.conf", roaming / L"dxvk.user.conf", roaming / L"logs", local / L"dxvk" / L"cache"};
}

void SetUnset(const std::string& name, const std::string& value) {
    const auto wide = platform::Utf8ToWide(name.c_str());
    if (GetEnvironmentVariableW(wide.c_str(), nullptr, 0)) {
        StartupLog::Log(spdlog::level::info, fmt::format("Display: {} is already set, so Ember leaves it", name));
        return;
    }
    SetEnvironmentVariableW(wide.c_str(), platform::Utf8ToWide(value.c_str()).c_str());
    StartupLog::Log(spdlog::level::info, fmt::format("Display: {}={}", name, value));
}

// The lock only moves state: it reads the player's choice, decides the route
// and claims the one DXVK attempt, then publishes the result. LoadLibrary,
// DXVK's own Direct3DCreate9 (Vulkan, the driver, DXVK's threads), DXGI and the
// file work all run unlocked, so CurrentStatus() and other callers never wait
// on a Vulkan start and a call that re-enters the export cannot deadlock.
IDirect3D9* WINAPI Create(UINT sdkVersion) {
    const void* from = _ReturnAddress();
    const auto caller = CallerOf(from);
    // The caller's key and the stack text take the loader lock (module lookups),
    // so they are built before s_lock; the lock only routes and claims.
    const auto decides = DecidingFrame(caller.kinds);
    const bool known = decides < caller.frames.size();
    const auto deciderFile = known ? ModuleFile(ModuleAt(caller.frames[decides])).wstring() : std::wstring();
    const auto deciderAt = known ? Where(caller.frames[decides]) : std::string("an unknown caller");
    std::string stack;
    for (const void* frame : caller.frames) stack += (stack.empty() ? "" : " < ") + Where(frame);
    Route route;
    Status work;
    std::string routeLog;
    {
        std::lock_guard<std::mutex> hold(s_lock);
        route = RouteCall(caller.kinds, s_chosen, s_starting, s_status.outcome);
        if (route == Route::Off) s_status.outcome = Outcome::Off;
        else if (s_callers.First(deciderFile + (route == Route::System ? L"|system" : L"|dxvk")))
            // Only the game's Direct3D goes to DXVK; Windows' own callers (the
            // opening movie's DirectShow graph) get the system's. DxvkConfig.hxx.
            routeLog = fmt::format("Display: Direct3DCreate9 for {} gets {} (stack {})", deciderAt,
                route == Route::System ? "the system's Direct3D 9" : "DXVK", stack);
        if (route == Route::Dxvk) { s_starting = true; work = s_status; }
    }
    if (!routeLog.empty()) StartupLog::Log(spdlog::level::info, routeLog);
    if (route != Route::Dxvk) return s_systemCreate(sdkVersion);

    Attempt attempt;
    attempt.chosen = true;
    const auto publish = [&] {
        std::lock_guard<std::mutex> hold(s_lock);
        s_starting = false;
        s_status.outcome = work.outcome;
        s_status.gpus = work.gpus;
        s_status.gameFolderConf = work.gameFolderConf;
        s_status.userConf = work.userConf;
        s_status.userConfFound = work.userConfFound;
    };
    fs::path foreign;
    attempt.foreignD3d9 = ForeignD3d9(GetModuleHandleW(L"d3d9.dll"), foreign);
    work.gpus = Gpus();
    const auto game = ModuleFile(nullptr).parent_path() / L"dxvk.conf";
    std::error_code ec;
    if (fs::is_regular_file(game, ec)) work.gameFolderConf = Utf8(game);
    if (attempt.foreignD3d9) {
        work.outcome = Decide(attempt);
        publish();
        StartupLog::Log(spdlog::level::warn, fmt::format("Display: {} ({})", Describe(work.outcome), Utf8(foreign)));
        return s_systemCreate(sdkVersion);
    }
    const auto files = FilesNow();
    // The player's own lines, up to 64 KB; a bigger file is not read.
    const auto user = ReadAtMost(files.user, 64 * 1024, work.userConfFound);
    work.userConf = Utf8(files.user);
    const auto conf = ConfText(work.started, work.gpus, user);
    if (!WriteWhole(files.conf, conf.data(), conf.size()))
        StartupLog::Log(spdlog::level::warn, fmt::format("Display: {} could not be written; DXVK uses its defaults", Utf8(files.conf)));
    for (const auto& [name, value] : Environment(work.started, {Utf8(files.conf), Utf8(files.logs), Utf8(files.cache)})) SetUnset(name, value);
    if (!work.gameFolderConf.empty())
        StartupLog::Log(spdlog::level::info, fmt::format("Display: {} is not read while Ember's Vulkan is on; Ember's own dxvk.conf ({}) is, "
            "with the lines of {} last", work.gameFolderConf, Utf8(files.conf), Utf8(files.user)));
    const auto library = Library();
    const HMODULE module = library.empty() ? nullptr : LoadLibraryW(library.c_str());
    const DWORD loadError = GetLastError();
    attempt.libraryLoaded = module != nullptr;
    const auto create = module ? (IDirect3D9 * (WINAPI*)(UINT))GetProcAddress(module, "Direct3DCreate9") : nullptr;
    attempt.entryFound = create != nullptr;
    IDirect3D9* d3d = create ? create(sdkVersion) : nullptr;
    attempt.created = d3d != nullptr;
    attempt.adapters = d3d ? d3d->GetAdapterCount() : 0;
    work.outcome = Decide(attempt);
    publish();
    if (work.outcome == Outcome::InUse) {
        StartupLog::Log(spdlog::level::info, fmt::format("Display: {} {} ({}), {} adapter(s)", Describe(work.outcome), work.version, Utf8(library), attempt.adapters));
        return d3d;
    }
    if (d3d) d3d->Release();
    StartupLog::Log(spdlog::level::warn, work.outcome == Outcome::Missing && !library.empty() && !module
        ? fmt::format("Display: {} ({}, Win32 {})", Describe(work.outcome), Utf8(library), loadError)
        : fmt::format("Display: {}", Describe(work.outcome)));
    return s_systemCreate(sdkVersion);
}
#pragma optimize("", on)
}

void Install() {
    // The game imports d3d9.dll, so it is mapped before Sidecar's DllMain runs.
    const HMODULE d3d9 = GetModuleHandleW(L"d3d9.dll");
    s_systemCreate = d3d9 ? (IDirect3D9 * (WINAPI*)(UINT))GetProcAddress(d3d9, "Direct3DCreate9") : nullptr;
    if (s_systemCreate) DetourAttach((PVOID*)&s_systemCreate, &Create);
}

void Choose(const netplay::DxvkPreferences& preferences) {
    std::lock_guard<std::mutex> hold(s_lock);
    s_status.started = preferences;
    s_status.started.Normalize();
    s_chosen = preferences.enabled || EnvFlag("SF4E_VULKAN");
    // Before the start is claimed the outcome is the not-yet-tried value; a start that ran keeps its own.
    if (s_status.outcome == Outcome::Off || s_status.outcome == Outcome::NotTried) s_status.outcome = s_chosen ? Outcome::NotTried : Outcome::Off;
#ifdef SF4E_DXVK_VERSION
    s_status.version = SF4E_DXVK_VERSION;
#endif
}

IDirect3D9* SystemAfterFailedDevice(IDirect3D9* current, long result) {
    {
        std::lock_guard<std::mutex> hold(s_lock);
        if (s_retried || s_starting || !RetryOnSystem(s_status.outcome, result) || !s_systemCreate) return nullptr;
        // The DXVK device failed whatever the system's create returns, so later
        // calls route to the system from here on, with no window left open.
        s_retried = true;
        s_status.outcome = Outcome::DeviceFailed;
    }
    IDirect3D9* system = s_systemCreate(D3D_SDK_VERSION);
    if (!system) return nullptr;
    if (current) current->Release();
    StartupLog::Log(spdlog::level::warn, fmt::format("Display: {} (CreateDevice {:#010x})", Describe(Outcome::DeviceFailed), static_cast<unsigned long>(result)));
    return system;
}

Status CurrentStatus() {
    std::lock_guard<std::mutex> hold(s_lock);
    return s_status;
}
} }
