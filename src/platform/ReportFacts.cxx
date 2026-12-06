#include "ReportFacts.hxx"
#include "Utf8.hxx"

#include "../netplay/BoolPreferences.hxx"
#include "../netplay/SettingsStore.hxx"

#include <windows.h>
#include <objbase.h>
#include <shlobj.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <thread>

namespace sf4e { namespace reports {
namespace {
const char* SendReportsKey() {
    for (const auto& preference : netplay::BoolPreferences)
        if (preference.member == &netplay::PlayerPreferences::sendProblemReports) return preference.key;
    return "";
}
// The launcher settings in `directory`, tried again while another process holds them, until `wait` is spent or the
// work is cancelled; nothing when they cannot be read.
std::optional<nlohmann::json> LoadLauncherSettings(const std::wstring& directory, const std::function<bool()>& cancelled,
    std::chrono::milliseconds wait) {
    if (directory.empty()) return std::nullopt;
    const auto until = std::chrono::steady_clock::now() + wait;
    for (;;) {
        nlohmann::json settings; std::string error;
        try { if (netplay::SettingsStore(directory).LoadLauncher(settings, error)) return settings; } catch (...) {}
        if (std::chrono::steady_clock::now() >= until || (cancelled && cancelled())) return std::nullopt;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}
} // namespace

std::optional<bool> ReportsOn(const std::wstring& settingsDirectory) {
    const auto saved = LoadLauncherSettings(settingsDirectory, {}, std::chrono::milliseconds(3000));
    if (!saved) return std::nullopt;
    const char* key = SendReportsKey();
    if (!saved->contains(key)) return false;
    if (!(*saved)[key].is_boolean()) return std::nullopt;
    return (*saved)[key].get<bool>();
}

bool TurnReportsOn(const std::wstring& settingsDirectory) {
    if (settingsDirectory.empty()) return false;
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(3000);
    for (;;) {
        std::string error;
        try { if (netplay::SettingsStore(settingsDirectory).SaveLauncher({{SendReportsKey(), true}}, error)) return true; } catch (...) {}
        if (std::chrono::steady_clock::now() >= until) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

std::string ReportBoundary() {
    GUID guid{};
    if (FAILED(CoCreateGuid(&guid))) throw std::runtime_error("report boundary");
    wchar_t wide[40] = {}; StringFromGUID2(guid, wide, 40);
    std::string boundary = "EmberReport";
    for (const wchar_t c : wide) if ((c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'F') || (c >= L'a' && c <= L'f'))
        boundary += static_cast<char>(c);
    return boundary;
}
std::string WindowsVersion() {
    OSVERSIONINFOW version{}; version.dwOSVersionInfoSize = sizeof(version);
    const auto rtl = reinterpret_cast<LONG (WINAPI*)(OSVERSIONINFOW*)>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    return rtl && rtl(&version) == 0 ? "Windows " + std::to_string(version.dwMajorVersion) + "." +
        std::to_string(version.dwMinorVersion) + " build " + std::to_string(version.dwBuildNumber) : "Windows (version unavailable)";
}
Identity CollectIdentity(const std::wstring& settingsDirectory, const std::function<bool()>& cancelled, std::chrono::milliseconds wait) {
    Identity identity;
    const auto saved = LoadLauncherSettings(settingsDirectory, cancelled, wait);
    if (!saved) return identity;
    std::string player;
    if (saved->contains("displayName")) {
        if (!(*saved)["displayName"].is_string()) return identity;
        player = (*saved)["displayName"].get<std::string>();
    }
    auto& names = identity.account.names;
    PWSTR profile = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Profile, KF_FLAG_DEFAULT, nullptr, &profile)) || !profile) {
        if (profile) CoTaskMemFree(profile);
        return identity;
    }
    const std::wstring path = profile;
    CoTaskMemFree(profile);
    names.push_back(platform::WideToUtf8(std::filesystem::path(path).filename().wstring()));
    // The 8.3 form of the profile folder; without one Windows gives the long path back.
    const DWORD needed = GetShortPathNameW(path.c_str(), nullptr, 0);
    if (!needed) return identity;
    std::wstring shortPath(needed, L'\0');
    const DWORD length = GetShortPathNameW(path.c_str(), &shortPath[0], needed);
    if (!length || length >= needed) return identity;
    shortPath.resize(length);
    names.push_back(platform::WideToUtf8(std::filesystem::path(shortPath).filename().wstring()));
    wchar_t user[257] = {}; DWORD userLength = 257;
    if (!GetUserNameW(user, &userLength)) return identity;
    names.push_back(platform::WideToUtf8(user));
    wchar_t computer[MAX_COMPUTERNAME_LENGTH + 1] = {}; DWORD computerLength = MAX_COMPUTERNAME_LENGTH + 1;
    if (!GetComputerNameW(computer, &computerLength)) return identity;
    names.push_back(platform::WideToUtf8(computer));
    // "Player" is the name every new profile starts with, so it names no one.
    if (!player.empty() && player != "Player") names.push_back(player);
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    identity.ok = true;
    return identity;
}

} } // namespace sf4e::reports
