// Registers the product's browser link scheme (LinkScheme.hxx).
#include "LinkScheme.hxx"

#include <windows.h>

#include <string>

#include <spdlog/spdlog.h>

#include "../common/ProductIdentity.hxx"
#include "Utf8.hxx"

void sf4e::platform::RegisterJoinScheme() {
    wchar_t executable[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, executable, MAX_PATH);
    if (!length || length >= MAX_PATH) return;
    const std::wstring command = L"\"" + std::wstring(executable) + L"\" --join-link \"%1\"";
    const std::wstring schemeKey = L"Software\\Classes\\" + sf4e::platform::Utf8ToWide(ember::Product().urlScheme);
    const std::wstring commandKey = schemeKey + L"\\shell\\open\\command";
    wchar_t current[2 * MAX_PATH] = {};
    DWORD size = sizeof(current);
    if (RegGetValueW(HKEY_CURRENT_USER, commandKey.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, current, &size) == ERROR_SUCCESS &&
        command == current) return;
    const auto set = [](const std::wstring& key, const wchar_t* name, const std::wstring& value) {
        return RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, value.c_str(),
            static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    };
    const bool registered =
        set(schemeKey, nullptr, L"URL:" + sf4e::platform::Utf8ToWide(ember::Product().branding.productName) + L" room link") &&
        set(schemeKey, L"URL Protocol", L"") &&
        set(schemeKey + L"\\DefaultIcon", nullptr, L"\"" + std::wstring(executable) + L"\",0") &&
        set(commandKey, nullptr, command);
    if (registered) spdlog::info("Registered the {}: room link handler", ember::Product().urlScheme);
    else spdlog::warn("Could not register the {}: room link handler", ember::Product().urlScheme);
}
