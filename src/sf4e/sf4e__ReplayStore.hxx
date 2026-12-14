#pragma once

#include <cstdint>
#include <string>

#include "../common/ReplayExport.hxx"
#include "../common/ReplayRequest.hxx"

// The game's replay table while it runs, so an archived replay put into the
// game's files (platform/ReplayFiles.hxx) shows in the native replay menu
// without a restart, and the one replay operation Ember runs on it: put a
// replay in, open the battle log, play it there, come back. Everything here
// is the game thread's.
namespace sf4e { namespace replaystore {

// Hooks Dimps::Game::ReplayInfoList::Read, which fills the table from the
// save files and is where the table is first seen. Inside the Detours
// transaction, like the other installs.
void Install();

// A replay can be put into the game: the table has been seen with the stock
// shape, and the match list has its 30 slots (sf4e__Game__Battle.hxx:
// MatchReplayListWidened), which are the ones an import writes into.
bool Ready();

// Where the operation is. One step leads to the next and every wait has an
// end, so it always comes back to Idle:
//   PreparingImport worker preparation; commit only while native save/table
//                 revision and file/account notification guards remain fresh
//   OpeningLog    the main menu was asked for the battle log; until its list
//                 is up, or ten seconds
//   SelectingRow  Watch: until the save controller is free and the list has
//                 the imported slot's row, which is then played the way the
//                 list's own DECIDE plays it; or ten seconds
//   Playing       the log runs the replay (its Versus and Battle states);
//                 until it is back on its list, which Ember then leaves for
//                 the main menu. Ten seconds for the replay to start, thirty
//                 for its Versus screen to reach the battle, two for a
//                 battle log that went away
//   InLog         the player is in the game's own menus; until the main menu
//                 is back, or they are in a room
enum class Step { Idle, PreparingImport, OpeningLog, SelectingRow, Playing, InLog };

// notice: the last request's outcome for the Replays screen, an error when
// it failed. logOpens: times the battle log was opened from here, which is
// when Ember's menu gets out of the way. returns: times the main menu came
// back after that, which is when it reopens on the Replays screen.
struct Status {
	Step step = Step::Idle;
	std::string notice;
	bool noticeError = false;
	std::uint64_t logOpens = 0, returns = 0;
	std::uint64_t watchEnded = 0;
	replay::WatchOutcome watchOutcome = replay::WatchOutcome::Finished;
	// The running export's caption, and whether it is to be drawn now
	// (while the replay's battle records).
	replay::Caption caption;
	bool captionShown = false;
	// How far the export has got, and the frames of its replay played so
	// far out of all of them, at 60 a second (common/ReplayExport.hxx:
	// ExportClock): what the Replays screen shows. Total is 0 until known.
	replay::ExportStage exportStage = replay::ExportStage::None;
	std::uint32_t exportFrames = 0, exportTotal = 0;
	// The last export to end, by its request's id (replay::Request::id),
	// whether its video was saved, and the video's file (UTF-8) when it was.
	// 0 until one ends.
	std::uint64_t exportEnded = 0;
	bool exportSaved = false;
	std::string exportVideo;
};
const Status& GetStatus();
// A playback that is being made into a video is running: the game is then
// kept playing and sounding behind another window (sf4e__BackgroundPlay.cxx).
bool Exporting();
// An export's replay is playing, recording or cancelled: a cancelled one
// plays on to its end, and the replay controls stay off for all of it
// (sf4e__ReplayPlayback.cxx).
bool ExportPlaying();
// The replay that is playing was asked for with the frame meter: each of its
// frames is then shown to the meter (sf4e__Game__Battle__System.cxx).
bool MeterWanted();
// The archived file a Watch request is playing, while it plays; empty for
// an export and for a replay the player started from the game's own list.
const std::string& PlayingFile();

// Runs a request (common/ReplayRequest.hxx: Add, Watch, Export or OpenLog). An export records from the Battle state to the log's return
// (sf4e__ReplayCapture.hxx) and its outcome becomes the notice. CancelExport
// is taken wherever the game is: the running export keeps no video, and the
// replay plays on to its end, which Ember leaves as it leaves an export's. Refused
// with a notice while another runs, or where it cannot be done: an import
// writes the game's table and files, so only at the native main menu with
// the save controller free; the battle log leaves Ember's menu, so only with
// no room.
void Start(const replay::Request& request, bool atMainMenu, bool noRoom);

#ifdef SF4E_SELFTEST
// For the in-game self-test: the write after this many succeed fails once,
// as a full disk or Steam refusing would. -1 for none.
void FailWriteForTest(int after);
#endif

// Once a game tick: moves the operation on. noRoom as for Start: an operation
// whose player has gone into a room ends without reopening Ember's menu.
void Tick(bool atMainMenu, bool noRoom);

} }
