#pragma once
#include "../common/MusicPlan.hxx"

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
// once (at the main menu, or as the menus load it again). In a battle they
// choose the next battle's track.
void Press(const music::Request& button);
// Once per runtime tick, on the game thread: a menu change starts at the
// main menu, a loaded bank plays, and a pause holds.
void Tick(bool atMainMenu);
// As a battle closes, from the battle system's CloseBattle on the game thread:
// what Ember played in it ends, and the menus get their next track, when
// they change after every match.
void BattleClosed();
// The code the battle's music bank is loaded by (battle/sound/bgm/BGM_<code>.csb),
// for the stage code lookup at the music's caller: `gameCode` is what the game
// would load, `modBank` when that is a stage mod's own bank. Decided once a battle.
// Runs on the battle loader's thread, which may not be the game thread.
const char* BattleBankCode(int stage, bool modBank, const char* gameCode);
// A battle frame just simulated (`battle` the battle system). Runs inside
// the GGPO advance and re-simulation callbacks (CaptureMeterSample) and the
// offline battle update: it marks the battle open, so the tick reads its
// players even where its music did not load through BattleBankCode. It
// makes no native sound call; the next tick does.
void ObserveFrame(void* battle);
// For the screens; any thread.
music::Status Read();
} }
