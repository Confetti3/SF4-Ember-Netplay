#pragma once

#include <string>

#include "../common/PictureThumb.hxx"
#include "../training/FrameMeter.hxx"

// The in-game self-test (docs/development/IN_GAME_SELFTEST.md), for what a
// unit test cannot reach. SF4E_SELFTEST names the test; every step's outcome
// goes to the log and to the file SF4E_SELFTEST_RESULT names, and the game
// closes itself at the end. Without the variable nothing here runs.
struct IDirect3DDevice9;
namespace sf4e { namespace ui { class MenuNavigation; } }
namespace sf4e { namespace selftest {

enum class Test { None, Training, RoomHost, RoomGuest, RoomGameHost, RoomGameGuest, RoomChatHost, RoomChatGuest, RoomChatKeyGuest, RoomChatOffGuest, RoomLayout, Replay, TournamentHost, TournamentGuest, Menu, ComboCheck, Export, Takeover, Steam };
// The tests that play replays, so start only once the game's replay table is read.
inline bool NeedsReplayTable(Test test) { return test == Test::Replay || test == Test::Export || test == Test::Takeover; }

// The test a name names; None for a name no test has. scripts/run-selftest.ps1
// checks its -Test against the same names.
inline Test Parse(const std::wstring& name) {
	if (name == L"training") return Test::Training;
	if (name == L"room-host") return Test::RoomHost;
	if (name == L"room-guest") return Test::RoomGuest;
	if (name == L"room-game-host") return Test::RoomGameHost;
	if (name == L"room-game-guest") return Test::RoomGameGuest;
	if (name == L"room-chat-host") return Test::RoomChatHost;
	if (name == L"room-chat-guest") return Test::RoomChatGuest;
	if (name == L"room-chat-key-guest") return Test::RoomChatKeyGuest;
	if (name == L"room-chat-off-guest") return Test::RoomChatOffGuest;
	if (name == L"room-layout") return Test::RoomLayout;
	if (name == L"replay") return Test::Replay;
	if (name == L"tournament-host") return Test::TournamentHost;
	if (name == L"tournament-guest") return Test::TournamentGuest;
	if (name == L"menu") return Test::Menu;
	if (name == L"combo-check") return Test::ComboCheck;
	if (name == L"export") return Test::Export;
	if (name == L"takeover") return Test::Takeover;
	if (name == L"steam") return Test::Steam;
	return Test::None;
}

#ifdef SF4E_SELFTEST
// The test SF4E_SELFTEST names, read once. A name no test has is logged.
// Any thread.
Test Requested();

// Game thread, once a runtime tick. screen: the native screen in front, empty
// while it changes.
void Tick(bool atMainMenu, const std::string& screen);
// Game thread, each time the runtime reads the controller for a room's match
// this PC fights in, or the battle reads the player's controller for a replay
// taken over, after the read: a test that plays `side` itself replaces the
// input it was given. The read is also made on a frame GGPO
// then stalls and repeats, so a test counts reads, not frames.
void MatchInput(int side, unsigned& mapped, unsigned& raw);
// Overlay thread, each frame before the menu reads its input: the menu test
// adds the buttons its walk presses. True while the walk wants the menu shown.
bool MenuFrame(const ui::MenuNavigation& nav, unsigned& buttons);
// The device's thread, each frame once the game's scene is drawn and before
// Ember's menu and HUD: while a test wants pictures (WantPictures), a small
// grey copy of it is kept (LatestPicture, sf4e__SelfTest__Picture.cxx).
// ReleasePictures before the device resets or goes.
void Picture(IDirect3DDevice9* device);
void ReleasePictures();
#else
// A build without the self-test (CMake option SF4E_SELFTEST) runs none.
inline Test Requested() { return Test::None; }
inline void Tick(bool, const std::string&) {}
inline void MatchInput(int, unsigned&, unsigned&) {}
inline bool MenuFrame(const ui::MenuNavigation&, unsigned&) { return false; }
inline void Picture(IDirect3DDevice9*) {}
inline void ReleasePictures() {}
#endif

// A test runs: nobody sits in front of the game, so it runs on behind other
// windows as a watched match does. Any thread.
inline bool Running() { return Requested() != Test::None; }

// For each test's own steps, in a file of its own: Tick reaches the main menu,
// then hands every tick to the requested test until the test calls Finish.
// Ticks are the runtime's, sixty a second.
constexpr int kSecond = 60;
// An environment variable, empty when it is not set.
std::wstring Environment(const wchar_t* name);
// The newest picture presented while pictures are wanted, and its number,
// which grows by one a picture. False before the first. Any thread.
void WantPictures(bool wanted);
bool LatestPicture(picture::Thumb& out, unsigned& serial);
// With SF4E_SELFTEST_PICTURES naming a folder, a picture goes there as <name>.pgm, to look at.
void SavePicture(const picture::Thumb& thumb, const char* name);
// A step's outcome, to the log and the result file.
void Say(bool pass, const std::string& step, const std::string& detail = {});
// The run is over: the outcome is written and the game asked to close.
void Finish();
// A test's stage: the ticks spent in it, and the frames its condition has
// held in a row. Every test's Stage ends with Done, where the outcome is written.
template <class Stage> struct Steps {
	Stage stage{};
	int waited = 0, held = 0;
	void Enter(Stage next) { stage = next; waited = 0; held = 0; }
	bool Late(int seconds) const { return waited > seconds * kSecond; }
	// The first tick of the stage and every `seconds` after it: a waiting step
	// sends again, since the runtime drops a command whose generation moved on.
	bool Every(int seconds) const { return waited % (seconds * kSecond) == 1; }
	// A failed step goes on at `otherwise`, or ends the run at Done.
	void Fail(const std::string& step, const std::string& detail, Stage otherwise = Stage::Done) {
		Say(false, step, detail);
		Enter(otherwise);
		if (otherwise == Stage::Done) Finish();
	}
};

// The training test (sf4e__SelfTest__Training.cxx). Start, at the main menu,
// is false when the test could not begin; Tick then runs every tick.
bool StartTraining();
void TickTraining();

// The room test (sf4e__SelfTest__Room.cxx), both of its sides.
bool StartRoom();
void TickRoom();
// The room game test's fighters, from MatchInput.
void RoomMatchInput(int side, unsigned& mapped, unsigned& raw);

// The room layout test (sf4e__SelfTest__RoomLayout.cxx), on one PC.
bool StartRoomLayout();
void TickRoomLayout();

// The replay test (sf4e__SelfTest__Replay.cxx). It starts once the main menu
// is in front and ReplayReady, the game's replay table is.
bool ReplayReady();
bool StartReplay();
void TickReplay(bool atMainMenu);

// The export run (sf4e__SelfTest__Export.cxx): no test, but a video of each
// replay its job file names. It starts as the replay test does.
bool StartExport();
void TickExport(bool atMainMenu);
// The takeover test (sf4e__SelfTest__Takeover.cxx). It starts as the replay
// test does, and plays the fighter it takes from MatchInput.
bool StartTakeover();
void TickTakeover(bool atMainMenu);
void TakeoverMatchInput(int side, unsigned& mapped, unsigned& raw);

// The tournament test (sf4e__SelfTest__Tournament.cxx), both of its sides.
bool StartTournament();
void TickTournament();
void TournamentMatchInput(int side, unsigned& mapped, unsigned& raw);

// The Combo check test (sf4e__SelfTest__ComboCheck.cxx).
bool StartComboCheck();
void TickComboCheck();

// The menu test (sf4e__SelfTest__Menu.cxx).
bool StartMenu();
void TickMenu(bool atMainMenu);

// The Steam test (sf4e__SelfTest__Steam.cxx): the account and its ticket.
bool StartSteam();
void TickSteam();

// The cells the meter draws for one side, by kind.
struct Cells { int startup = 0, active = 0, recovery = 0; std::array<int, 3> invincible{}; };
inline Cells CountCells(const training::MeterView& meter, int side) {
	Cells cells;
	for (const auto& frame : meter.frames) {
		const auto kind = frame.cells[side].kind;
		cells.startup += kind == training::MeterKind::Startup;
		cells.active += kind == training::MeterKind::Active;
		cells.recovery += kind == training::MeterKind::Recovery;
		cells.invincible[static_cast<int>(frame.cells[side].invincibility)]++;
	}
	return cells;
}

} }
