#pragma once
#include <windows.h>
#include <cstdint>
#include <vector>

namespace Dimps { namespace Sound {
// Rows of the resident system sheet (ui/sound/se/GAME_SE.csb, or
// dl0/GAME_AE_SE.csb; both keep these ids). It loads at boot and stays until
// exit, so it plays at the menus as well as in battle.
enum class SystemCue : std::uint32_t {
    HereComesChallenger = 15, // the announcer's "Here comes a new challenger!", about 3 s
};
// The two players the sheet owns: 0 for menu effects, 1 for the announcer.
enum class SystemChannel : std::uint32_t { Effects = 0, Voice = 1 };
void Locate(HMODULE executable);
// Game thread only: the sound system's player lists are unlocked. Restarts the
// channel's cue, as the game's own sound options do, at scale (0..1) times the
// game's volume for that channel. False when the sound system is not up.
bool PlaySystemCue(SystemCue cue, SystemChannel channel, float scale = 1.f);

// The menus' music: the app sound manager's first member
// (GameEvents::MainMenu::GetAppSoundManager). Load reads its two banks' paths
// from the table at RVA 0x66b6f0 and does nothing while a bank is loaded,
// so a change of bank is Release, Load, then Play once Ready. Load streams,
// so Ready may take a few frames. Its two cue players are at +0 and +4.
struct MenuBgm;
// Whether these functions hold this game build's first bytes; when they do
// not, none of the menu calls below does anything.
bool MenuBgmKnown();
// The sound player's pause, bound apart from the menu functions.
bool PauseKnown();
void ReleaseMenuBgm(MenuBgm* bgm);
void LoadMenuBgm(MenuBgm* bgm);
bool MenuBgmReady(MenuBgm* bgm);
void PlayMenuBgm(MenuBgm* bgm);
// The menu music's two cue players (their handles), none without the manager.
std::vector<std::uint32_t> MenuBgmPlayers(MenuBgm* bgm);
// A battle's music players: the sound unit's BgmPlayer (+8) and its cue
// players (an array at +8 of a handle and a volume each, as many as +0x10
// says). None without the unit or its player. Game thread only.
std::vector<std::uint32_t> BattleBgmPlayers(void* soundUnit);
// A battle music sheet of Ember's own, made as the battle loader makes its
// own (Create, async, then RequestSetup) and polled each tick on the game
// thread until it is ready. Two callers make one: the battle loader's caller
// as the battle loads (the theme's sheet, BattleBankCode), and the music
// tick in a battle no peer shares, for a track changed while it runs.
struct SheetResource;
bool SheetsKnown();
SheetResource* LoadSheet(const char* path);
// 1 ready, 0 still loading, -1 failed.
int PollSheet(SheetResource* resource);
// The sheet's handle once ready; ~0u without.
std::uint32_t SheetOf(SheetResource* resource);
// Destroys it; only once PollSheet no longer says 0: its file is read on
// the game's file thread until then.
void ReleaseSheet(SheetResource* resource);
// The sheet the battle loaded for the game's music id `bank`, when it is that
// one and ready; ~0u otherwise.
std::uint32_t BattleBankSheet(int bank);
// Plays the sheet's cue on the player as music (category 0, the music volume).
bool PlayCue(std::uint32_t sheet, int cue, std::uint32_t player);
// Stops the player as the game stops its music at a battle's end; it stays Ember's.
void StopPlayer(std::uint32_t player);
// Stops the player and frees it.
void StopAndFree(std::uint32_t player);
// Pauses (or resumes) the players where they are.
void PausePlayers(const std::vector<std::uint32_t>& players, bool pause);
// The game's music volume (Options), 0..1; 1 before the sound system is up.
float MusicVolume();
// The Options music level itself (music::TopVolumeLevel at most), -1 while
// the game's options are not there or this build's functions are not
// these. Game thread only.
int MusicLevel();
// Sets it as the Options screen does: the sound settings through the
// options' own setter, and applied. The caller asks for the save
// (SaveDataController::RequestSave) once the level settles. False when it cannot.
// Game thread only.
bool SetMusicLevel(int level);
} }
