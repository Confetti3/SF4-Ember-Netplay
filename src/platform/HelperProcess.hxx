#pragma once

#ifdef _WIN32
#include <windows.h>
#endif
#include <cstdint>
#include <string>

namespace sf4e { namespace platform {

// POD copied into the game bootstrap payload. The nonce is a per-run secret;
// never serialize this structure into settings, command lines, or diagnostics.
struct HelperBootstrap {
    uint32_t version = 1;
    uint32_t helperPid = 0;
    wchar_t pipeName[96] = {};
    uint8_t nonce[32] = {};
};

#ifdef _WIN32
// The helper's command line, which sf4-net's launch.rs parses: the pipe, then
// --relay-only, --log-dir and --check-clock when asked. A log folder the helper could not
// read back as one argument (a quote in it, or a backslash before the closing
// quote) is left out, and the helper runs without its log.
std::wstring HelperCommandLine(const std::wstring& executable, const std::wstring& pipe, bool relayOnly,
    const std::wstring& logDirectory, bool checkClock = false);

// Launcher owns this for the full game lifetime, including when its temporary
// UI closes. A Windows job ensures no orphan helper survives launcher exit.
// Off Windows the helper is a stdio child of the room host (RoomHostHelperPosix.cxx).
class HelperProcess {
public:
    HelperProcess() = default;
    ~HelperProcess();
    HelperProcess(const HelperProcess&) = delete;
    HelperProcess& operator=(const HelperProcess&) = delete;

    // logDirectory: the folder the helper writes sf4-net.log to; empty for none.
    // checkClock: check this PC's clock against Ember's server (sf4-net
    // service/clock.rs). Only the player's launcher asks.
    bool Start(const std::wstring& executable, DWORD gamePid, bool relayOnly = false,
        const std::wstring& logDirectory = {}, bool checkClock = false);
    bool IsRunning() const;
    void Stop(DWORD graceMs = 2000);
    const HelperBootstrap& Bootstrap() const { return bootstrap_; }
    DWORD LastError() const { return error_; }

private:
    HelperBootstrap bootstrap_;
    HANDLE process_ = nullptr;
    HANDLE job_ = nullptr;
    DWORD error_ = ERROR_SUCCESS;
};
#endif

} }
