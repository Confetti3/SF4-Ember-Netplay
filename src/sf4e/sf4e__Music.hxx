#pragma once
#include "../common/MusicPlan.hxx"
#include "../common/MusicRequest.hxx"

// The music player on the game's side (docs/design/MUSIC_PLAYER.md): it has
// the game play what music::Plan answers. The menus' music through the
// menu's bank entry (MenuMusic) and its Release, Load and Play
// (Dimps::Sound); a battle's through the bank code its music loads by
// (custom::, the stage code lookup) and its player's constructor, hooked so a
// fighter's one-cue bank gets a one-cue player. Each entry point says the
// thread it runs on; the shared state is behind one lock, never held across
// a call into the game. Nothing here is battle state, so no save state or
// state hash holds it.
namespace sf4e { namespace Music {
// Hooks the battle music player's constructor, unless it holds other bytes
// than this build's (logged once). Inside the Detours transaction.
void Install();
// Finds the banks this PC has in the game folder's layers and takes the saved
// choices. Once, on the game thread, before the main menu.
void Start(const music::Choices& choices);
// The saved choices, after the music player changed them. Game thread.
void Use(const music::Choices& choices);
// One of the music player's buttons, or a track to play next. Game thread.
// Away from a battle Next, Previous and a track change the menus' music at
// once (at the main menu, or as the menus load it again). In a battle no
// rollback peer shares (Training, offline, a replay) they change its track
// at once; in any other they choose the next battle's track. With System
// media as the source, Pause, Play, Next and Previous go to the other app's
// session instead.
void Press(music::Button button);
void PlayNext(const music::PlayNext& next);
// The game's Options music level, set from the music controls. Game thread.
void SetVolume(const music::Volume& volume);
// Where the music comes from: System media only once its service shows it. Game thread.
void ChooseSource(const music::ChooseSource& choice);
// Once per runtime tick, on the game thread: a menu change starts at the
// main menu, a loaded bank plays, and a pause holds. `noPeer`: no rollback
// peer and no watched match share the battle, so its track can change.
void Tick(bool atMainMenu, bool noPeer);
// As a battle closes, from the battle system's CloseBattle on the game thread:
// Ember's players stopped and freed, its sheets handed on for release,
// and the menus' next track, when they change after every match.
void BattleClosed();
// The code the battle's music bank is loaded by (battle/sound/bgm/BGM_<code>.csb),
// for the stage code lookup at the music's caller: `gameCode` is what the game
// would load, `modBank` when that is a stage mod's own bank. Decided once a battle.
// Runs on the battle loader's thread, which may not be the game thread, and
// makes the theme's sheet there (Dimps::Sound::LoadSheet), as the loader makes its own.
const char* BattleBankCode(int stage, bool modBank, const char* gameCode);
// A battle frame just simulated (`battle` the battle system), read for the
// music once every input in it is confirmed: a frame at or before
// `lastConfirmedInput`, or any with `stateFrame` 0 (an offline battle, a
// replay, a watched match). Runs inside the GGPO advance and re-simulation
// callbacks (CaptureMeterSample) and the offline battle update: it reads the
// fighters, keeps the frame, and on a confirmed frame only decides that the
// theme plays (MoveTheme::Confirmed, OwnPlay::Start). Any frame also marks
// the battle open, so the tick reads its players even where its music did
// not load through BattleBankCode. It makes no native sound call; the next
// tick does.
void ObserveFrame(void* battle, int stateFrame, int lastConfirmedInput);
// For the screens; any thread.
music::Status Read();
} }
