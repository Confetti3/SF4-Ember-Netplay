#pragma once

// The steps of a launch that belong to one game: how it starts with Ember's
// module inside it, what it needs before and after a run, and what else its
// launcher takes on its command line. launcher.cxx is the same program for
// every product and calls these where the game's own work goes. Each product
// defines them once, in its own source (SF4 Ember's: launcher/Sf4Launch.cxx),
// as it defines Product() and Catalog(); a launcher without them fails to
// link instead of starting a game it does not know.

#include <windows.h>

#include <optional>
#include <string>
#include <vector>

namespace CLI { class App; }
namespace sf4e {
namespace crash { struct DumpChannel; }
namespace launcher { struct PersistedSettings; }
}

namespace ember { namespace launch {

// The options this game's launcher adds to the shared ones. Called before
// the command line is read.
void AddOptions(CLI::App& app);

// The launcher's log, under the logs folder, and the scope of its
// single-instance lock (platform/LauncherInstance.hxx). Read before the
// command line is parsed, so a product that varies them reads its own
// arguments. Empty scope: the one lock per user.
std::wstring LauncherLogName();
std::wstring InstanceScope();

// What the product's own options ask for in place of a start (SF4 Ember's
// --write-stream-host), once the command line is read: done, with the
// launcher's exit code; nothing when the launcher goes on to start the game.
std::optional<int> RunInsteadOfStart();

// The settings the launcher loaded and whether --console asked for the
// game's diagnostic console, before the first start (SF4 Ember builds
// Sidecar's payload from them).
void Prepare(sf4e::launcher::PersistedSettings& settings, bool showConsole);

// The game's language code from its folder, or empty when it is unknown.
std::string GameLanguage(const std::wstring& gameDirectory);

// The libraries the game module imports by name, which a copy left in the
// game's search path would replace (GameLocator.hxx). Empty: nothing to scan.
std::vector<const wchar_t*> RuntimeLibraries();

// The replay file a replay link names, or empty when the game has no replays
// or the link names none.
std::string ResolveReplayLink(const std::string& uri);

// Before each start, with the folder the game was found in.
void BeforeStart(const std::wstring& gameDirectory);

struct StartRequest {
	std::wstring installRoot;     // the package folder (Launcher.exe's)
	std::wstring gameDirectory;   // the folder the game starts in
	std::wstring executable;      // the game's exe in that folder
	std::wstring module;          // the product's gameModule in the package
	std::string moduleAnsi;       // the same path in the ANSI code page, no substitution
	sf4e::crash::DumpChannel* dumps; // the crash dump channel, open or not
	std::wstring logsDirectory;   // the launcher logs folder, where the helper writes sf4-net.log
};

// Why a start failed: the Win32 error of the start itself, which picks one of
// the shared messages, or the product's own message when its own check
// refused the start (for example with LaunchMessages.hxx's words).
struct StartFailure {
	DWORD error = 0;
	std::string message; // shown in place of the shared message when set
};

// How the game's start-up went, for telling a start that failed from a crash
// (common/CrashReport.hxx, ClassifyStartFailure): whether the game ended
// before the product's module said it was up, or when it said so. A product
// whose module says nothing leaves both false, and no exit is a failed start.
struct StartWatch {
	bool endedBeforeSignal = false;
	bool signalled = false;
	ULONGLONG signalTick = 0;
	// What the product found that can explain a failed start (the crash
	// report's startHint), comma separated; empty for nothing.
	std::string hints;
};

// Starts the game with the module inside it, before any of the game's own
// code runs. Returns the game's process, or null with why in failure. Logs
// its own steps, and how the start-up went in `watch`.
HANDLE StartGame(const StartRequest& request, StartFailure& failure, StartWatch& watch);

// What the launcher offers a product's steps: the localized message `key`
// in a message box with OK and Cancel, before the game starts. True for OK;
// the answer is logged.
bool AskOkCancel(const char* key);

// After each StartGame: ran when the game started and has now exited, false
// when the start failed. Releases what the run held.
void GameEnded(bool ran);

} } // namespace ember::launch
