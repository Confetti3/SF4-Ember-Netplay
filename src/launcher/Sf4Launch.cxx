// SF4 Ember's launch steps (LaunchSteps.hxx): Sidecar.dll started inside
// SSFIV.exe by Detours with its payload, the networking helper and Discord
// companion it is handed, the replay archive before and after each run,
// USF4's language from its folder and the runtime libraries Sidecar imports.
// Each step is the code launcher.cxx ran before the steps were the product's,
// moved unchanged: the same calls, order and log lines.

#ifndef UNICODE
#define UNICODE
#endif

#include <windows.h>
#include <pathcch.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <strsafe.h>

#include <cstring>
#include <filesystem>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include <CLI/CLI.hpp>
#include <detours/detours.h>
#include <spdlog/spdlog.h>

#include "LaunchSteps.hxx"
#include "StreamHostFiles.hxx"
#include "GameLocator.hxx"
#include "netplay/netplay_persist.hxx"
#include "../sf4e/sf4e.hxx"
#include "../sidecar/sidecar.hxx"
#include "../common/CrashDump.hxx"
#include "../common/GameLanguage.hxx"
#include "../common/ProductIdentity.hxx"
#include "../common/ReplayLink.hxx"
#include "../common/install_paths.hxx"
#include "../common/sf4e__NetplayConfig.hxx"
#include "../platform/HelperPipe.hxx"
#include "../platform/HelperProcess.hxx"
#include "../platform/LocaleWindows.hxx"
#include "../common/Sf4MovieFrames.hxx"
#include "../platform/MovieFrameService.hxx"
#include "../platform/ReplayFiles.hxx"
#include "../platform/ReplayPath.hxx"

namespace {

sf4e::Payload payload{};

// What one run of the game holds: the helper and the Discord companion
// handed to it, and the menu backdrop's movie frames, decoded here on the
// game's request and never in the game (platform/MovieFrameService.hxx),
// kept for the game's lifetime.
struct Run {
	sf4e::platform::HelperProcess helper, discord;
	sf4e::platform::movie_frames::MovieFrameService movieFrames;
};
std::unique_ptr<Run> run;

// True when the game folder has its steam_appid.txt (or this call made it).
bool CreateAppIDFile(LPWSTR szGuiltyDirectory) {
	wchar_t szAppIDPath[1024] = { 0 };
	DWORD nBytesWritten = 0;

	SetEnvironmentVariableA("SteamAppId", "45760");
	SetEnvironmentVariableA("SteamGameId", "45760");

	PathCombine(szAppIDPath, szGuiltyDirectory, L"steam_appid.txt");
	if (PathFileExistsW(szAppIDPath)) {
		return true;
	}

	char allow[8] = { 0 };
	if (GetEnvironmentVariableA("SF4E_ALLOW_STEAM_APPID_WRITE", allow, sizeof(allow)) == 0) {
		spdlog::warn(L"Game steam_appid.txt missing at {}; runtime write disabled, relying on inherited SteamAppId/SteamGameId env", szAppIDPath);
		return false;
	}

	HANDLE hAppIDHandle = CreateFile(
		szAppIDPath,
		GENERIC_READ | GENERIC_WRITE,
		0,
		NULL,
		CREATE_NEW,
		FILE_ATTRIBUTE_NORMAL,
		NULL
	);


	if (hAppIDHandle != INVALID_HANDLE_VALUE) {
		// Dev fallback only. Tester packages rely on env vars and packaged app id files.
		WriteFile(hAppIDHandle, "45760", 6, &nBytesWritten, NULL);
		spdlog::info(L"Created game steam_appid.txt dev fallback at {}", szAppIDPath);
		if (nBytesWritten != 6) {
			spdlog::warn(L"Could not fully write game steam_appid.txt at {}", szAppIDPath);
		}
		CloseHandle(hAppIDHandle);
		return true;
	}
	spdlog::warn(L"Could not create game steam_appid.txt dev fallback at {} (Win32 {})", szAppIDPath, GetLastError());
	return false;
}

// Copies every match replay into Ember's archive (platform/ReplayFiles.hxx)
// so the game's slots are not the only copy: before a game run, and after it
// for what Sidecar could not copy while it ran. Never blocks a start.
void ArchiveReplays() {
	static bool noted = false;
	if (sf4e::platform::replays::Archive() < 0 && !noted) { noted = true; spdlog::info("Replays: no settings folder, nothing archived"); }
}

HANDLE CreateSF4Process(
	const sf4e::Payload& payload,
	sf4e::platform::HelperProcess& helper,
    sf4e::platform::HelperProcess& discord,
	const std::wstring& helperPath,
	LPWSTR szGameDirectory,
	LPWSTR szExePath,
	int nDlls,
	LPCSTR* rlpDlls,
	sf4e::crash::DumpChannel& dumps,
	DWORD& startError,
	ember::launch::StartWatch& watch
) {
	wchar_t szErrorString[1024] = { 0 };
	DWORD dwError;
	STARTUPINFOW si;
	PROCESS_INFORMATION pi;
	ZeroMemory(&si, sizeof(si));
	ZeroMemory(&pi, sizeof(pi));
	si.cb = sizeof(si);
	spdlog::info(
		L"CreateSF4Process start exe={} gameDir={} mode={} configVersion={} devOverlay={}",
		szExePath,
		szGameDirectory,
		payload.netplay.mode,
		payload.netplay.version,
		(int)payload.netplay.devOverlay
	);
	HANDLE hSyncEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
	if (hSyncEvent == NULL) {
		spdlog::warn("CreateSF4Process: CreateEventW() could not create game sync handle, game may be unable to access Steam: err {}", GetLastError());
	}

	SetLastError(0);

	if (
		!DetourCreateProcessWithDllsW(
			szExePath,
			NULL,
			NULL,
			NULL,
			TRUE,
			CREATE_DEFAULT_ERROR_MODE | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT,
			NULL,
			szGameDirectory,
			&si,
			&pi,
			nDlls,
			rlpDlls,
			NULL
		)) {
		dwError = GetLastError();
		startError = dwError;
		StringCchPrintf(szErrorString, 1024, L"DetourCreateProcessWithDllEx failed: %d", dwError);
        spdlog::error("Could not start the game with Sidecar (Win32 {})", dwError);
        if (hSyncEvent) CloseHandle(hSyncEvent);
        return nullptr;
	}

	sf4e::Payload p = payload;
    wchar_t discordPath[32768] = {};
    if (sf4e::install::ResolveInstallFile(ember::Product().discordExe,discordPath,32768) &&
        discord.Start(discordPath,pi.dwProcessId)) p.discord=discord.Bootstrap();
	if (helper.Start(helperPath, pi.dwProcessId)) {
		p.helper = helper.Bootstrap();
	}
	else {
		p.helperError = helper.LastError();
		spdlog::warn("Networking helper unavailable (Win32 {}). Offline remains available.", p.helperError);
	}
	if (hSyncEvent != NULL) {
		if (!DuplicateHandle(GetCurrentProcess(), hSyncEvent, pi.hProcess, &p.hSyncEvent, 0, false, DUPLICATE_SAME_ACCESS)) {
			spdlog::warn("CreateSF4Process: DuplicateHandle() could not duplicate game sync handle, game may be unable to access Steam: err {}", GetLastError());
		}
	}
	// Without the channel the game writes its own crash dump.
	if (dumps.view && !(
		DuplicateHandle(GetCurrentProcess(), dumps.request, pi.hProcess, &p.hDumpRequest, 0, false, DUPLICATE_SAME_ACCESS) &&
		DuplicateHandle(GetCurrentProcess(), dumps.done, pi.hProcess, &p.hDumpDone, 0, false, DUPLICATE_SAME_ACCESS) &&
		DuplicateHandle(GetCurrentProcess(), dumps.mailbox, pi.hProcess, &p.hDumpMailbox, 0, false, DUPLICATE_SAME_ACCESS))) {
		spdlog::warn("CreateSF4Process: could not hand the crash dump channel to the game (Win32 {})", GetLastError());
		p.hDumpRequest = p.hDumpDone = p.hDumpMailbox = NULL;
	}
	if (!DetourCopyPayloadToProcess(pi.hProcess, sf4eSidecar::s_guidSidecarPayload, &p, sizeof(sf4e::Payload))) {
		StringCchPrintf(szErrorString, 1024, L"DetourCopyPayloadToProcess failed: %d", GetLastError());
		SecureZeroMemory(p.helper.nonce, sizeof(p.helper.nonce));
        SecureZeroMemory(p.discord.nonce, sizeof(p.discord.nonce));
		helper.Stop(0); discord.Stop(0);
		TerminateProcess(pi.hProcess, 9008);
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
		if (hSyncEvent) CloseHandle(hSyncEvent);
		return nullptr;
	}
	SecureZeroMemory(p.helper.nonce, sizeof(p.helper.nonce));
        SecureZeroMemory(p.discord.nonce, sizeof(p.discord.nonce));

	if (ResumeThread(pi.hThread) == static_cast<DWORD>(-1)) {
		helper.Stop(0); discord.Stop(0);
		TerminateProcess(pi.hProcess, 9007);
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
		if (hSyncEvent) CloseHandle(hSyncEvent);
		return NULL;
	}
	spdlog::info("CreateSF4Process resumed pid={}", pi.dwProcessId);
	if (hSyncEvent != NULL) {
		HANDLE startupHandles[] = { hSyncEvent, pi.hProcess };
		DWORD lockWaitResult = WaitForMultipleObjects(2, startupHandles, FALSE, 60 * 1000);
		if (lockWaitResult == WAIT_OBJECT_0 + 1) {
			DWORD exitCode = 0;
			GetExitCodeProcess(pi.hProcess, &exitCode);
			watch.endedBeforeSignal = true;
			spdlog::warn("Game exited before Sidecar startup completed (exit code {})", exitCode);
		}
		else if (lockWaitResult == WAIT_TIMEOUT) {
			spdlog::warn("Sidecar startup did not signal within 60 seconds");
		}
		else if (lockWaitResult == WAIT_FAILED) {
			spdlog::warn("Could not wait for Sidecar startup (Win32 {})", GetLastError());
		}
		else {
			watch.signalled = true;
			watch.signalTick = GetTickCount64();
			spdlog::info("CreateSF4Process received Sidecar sync signal");
		}
		CloseHandle(hSyncEvent);
	}

	CloseHandle(pi.hThread);
	return pi.hProcess;
}

} // namespace

namespace ember { namespace launch {

// --write-stream-host: the stream PC's control panel, embedded here rather
// than shipped as a package file (cmake/sf4e_stream_host.cmake).
static bool writeStreamHost = false;
// Whether the last BeforeStart found the game's steam_appid.txt.
static bool appIdPresent = true;
void AddOptions(CLI::App& app) {
    app.add_flag("--write-stream-host", writeStreamHost, "Write the stream PC control panel to %APPDATA%\\sf4e\\stream-host and show that folder.");
}

std::optional<int> RunInsteadOfStart() {
    if (!writeStreamHost) return std::nullopt;
    const std::wstring folder = sf4e::launcher::WriteStreamHostFiles();
    if (folder.empty()) spdlog::error("Could not write the stream host files");
    else ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return folder.empty() ? 1 : 0;
}

std::wstring LauncherLogName() { return Product().launcherLog; }

std::wstring InstanceScope() { return L""; }

void Prepare(sf4e::launcher::PersistedSettings& settings, bool showConsole) {
    payload.args.bShowConsole = showConsole;
    sf4e::launcher::EnsureUniqueDisplayName(settings);
    payload.netplay.mode = static_cast<int>(sf4e::NetplayMode::Idle);
    payload.netplay.version = sf4e::SF4E_NETPLAY_CONFIG_VERSION;
    strncpy_s(payload.netplay.displayName, settings.displayName, _TRUNCATE);
    payload.netplay.inputDelay = settings.inputDelay;
    payload.netplay.editionSelect = settings.editionSelect;
    payload.netplay.roundCount = settings.roundCount;
    payload.netplay.roundTimeIntegral = settings.roundTimeIntegral;
    payload.netplay.useRelay = 0;
}

std::string GameLanguage(const std::wstring& gameDirectory) {
    return sf4e::loc::DetectGameLanguage(gameDirectory, sf4e::platform::SteamClientLanguage());
}

std::vector<const wchar_t*> RuntimeLibraries() {
    return {std::begin(sf4e::launcher::kSidecarRuntimeLibraries), std::end(sf4e::launcher::kSidecarRuntimeLibraries)};
}

std::string ResolveReplayLink(const std::string& uri) {
    return sf4e::platform::ResolveReplayFile(sf4e::replay_link::ParseReplayLink(uri));
}

void BeforeStart(const std::wstring& gameDirectory) {
    ArchiveReplays();
    std::wstring directory = gameDirectory;
    appIdPresent = CreateAppIDFile(directory.data());
}

HANDLE StartGame(const StartRequest& request, StartFailure& failure, StartWatch& watch) {
    if (!appIdPresent) watch.hints = "steam_appid_missing";
    run = std::make_unique<Run>();
    const auto helperPath = std::filesystem::path(request.installRoot)/sf4e::platform::helper_pipe::Executable;
    std::wstring directory = request.gameDirectory, executable = request.executable;
    const char* dlls[] = {request.moduleAnsi.c_str()};
    HANDLE game = CreateSF4Process(payload,run->helper,run->discord,helperPath.wstring(),directory.data(),executable.data(),1,dlls,*request.dumps,failure.error,watch);
    // Without the mailbox the game's menu shows its other pictures.
    if (game && !run->movieFrames.Start(GetProcessId(game), request.gameDirectory, sf4e::movie_frames::Sf4Catalog().frames, [](const std::string& line) { spdlog::info("{}", line); }))
        spdlog::warn("Movie frames: no mailbox for the game (Win32 {}); its menu shows its other pictures", GetLastError());
    return game;
}

void GameEnded(bool ran) {
    if (run && ran) {
        run->movieFrames.Stop(); run->discord.Stop(); run->helper.Stop();
        ArchiveReplays();
    }
    run.reset();
}

} } // namespace ember::launch
