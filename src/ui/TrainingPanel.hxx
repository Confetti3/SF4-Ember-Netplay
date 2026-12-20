#pragma once
#include "../training/TrainingSession.hxx"
#include "../common/TrainingPad.hxx"
#include "../common/ButtonPrompts.hxx"
#include "../netplay/PlayerPreferences.hxx"
#include <algorithm>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>
#include "MenuNavigation.hxx"
#include "MusicPanel.hxx"
#include "TrainingInRoom.hxx"

namespace sf4e { namespace ui {
using TrainingSubmit = std::function<bool(training::Command)>;
// The phone remote the live overlay offers (training::remote); unset in the UI lab, which hides its page.
struct TrainingRemote { std::function<bool()> start; std::function<void()> stop; std::function<std::string()> url, pin, link; std::function<bool()> open; std::function<bool()> hudAllowed; std::function<void(bool)> allowHud; };  // link: the address with the PIN, what the QR code holds
void SetTrainingRemote(TrainingRemote remote);
// room: where the member waits in their room's Training; the panel then has a
// row that goes back to it (TrainingBackToRoomPress).
// music: the music player this frame, for the Music tab.
void DrawTrainingPanel(const training::View& view, const TrainingSubmit& submit, const TrainingRoomStatus& room = {}, const PanelMusic& music = {});
// The lab's window, F6's and Music settings': centred, as wide as the
// player's Training controls width `width` makes it for a tab strip `tabs`
// wide (TrainingFlyoutWidth; Auto with no strip is the usual 820) and 600
// high at most, never over 80% of the screen, the theme's panel with its
// accent as the border, its type shrunk to fit; it holds the keyboard and the
// mouse. Draw in it while BeginLabWindow returns true; EndLabWindow always follows.
// `fresh`: the full-screen look drew in this window last frame, so ImGui's
// measure of the content is the look's; this frame takes the window's size.
bool BeginLabWindow(const std::string& title, int width, float tabs = 0, bool fresh = false);
void EndLabWindow();
// Shared by the live overlay and render tests; owns its geometry and input
// focus. `width` is the player's Training controls width (PlayerPreferences).
// The pages of the row table draw in the SF6-style look over the whole screen
// (TrainingMenuDraw.hxx); Music, the phone remote and the readers keep the
// centred window, `width` wide (TrainingFlyoutWidth).
void DrawTrainingFlyout(const training::View& view, const TrainingSubmit& submit, const TrainingRoomStatus& room = {}, int width = netplay::TrainingWidthAuto, const PanelMusic& music = {});
// Live view: LT (Tab on the keyboard) held on Screen Display hides the
// controls this frame, so the fight and the training HUD show as they are.
bool TrainingLiveView();
// The Training controls' width on a screen `screen` wide at interface scale
// `scale`, for `width` (PlayerPreferences::trainingWidth). Auto keeps the 820
// they always had on a screen under 1600 units wide (a Steam Deck's is 1280),
// and on a wider one opens as wide as `tabs`, the width their tab strip and
// its margins need, never below 820. A share is of the screen, at least the
// 500 their text is laid out for. Either way 80% of the screen is the most.
inline float TrainingFlyoutWidth(int width, float screen, float scale, float tabs) {
    const float most = screen * .8f, usual = 820 * scale;
    if (width == netplay::TrainingWidthAuto) return (std::min)(most, screen >= 1600 * scale ? (std::max)(usual, tabs) : usual);
    return (std::min)(most, (std::max)(500 * scale, screen * width / 100.f));
}
// F7 on a recorded slot: opens the controls under token on their recordings,
// asking before the slot is overwritten. Refused (the focus period ended),
// it changes nothing and leaves no request for a later opening.
bool OpenTrainingRecordings(input::TrainingControls& controls, const input::TrainingControls::Token& token);
// The press of Record (F7, or the pad button the player bound) and of Play
// (F8, or its button): the keys and the pad send the same command, which the
// session resolves as it stands when it runs (Action::Record, AdvancePlayback).
// token: the owner the Record press went down under (TakeOverwriteAsk).
void TrainingRecordPress(const training::View& view,const TrainingSubmit& submit,const input::TrainingControls::Token& token);
// Whether the session asked about overwriting a recorded slot for the last
// Record sent (View::overwriteAsk), once; token is then that press's owner,
// under which the overlay opens the recordings, or nothing once it has gone.
bool TakeOverwriteAsk(const training::View& view,input::TrainingControls::Token& token);
void TrainingPlayPress(const training::View& view,const TrainingSubmit& submit);
// F10 and the controls' row, in a room's Training: leave for the room at the
// next tick that may, the way the call's go now does, with no question asked.
// Sent only for a status that InRoom, and never under the call. A press the
// battle takes while it is already leaving is no news; one the queue refuses is told.
void TrainingBackToRoomPress(const training::View& view,const TrainingSubmit& submit);
// Where the lab keeps the dummy's reply and the hotkeys (training.json) and
// the saved recordings. Until this is set they live in memory only, which is
// what the render tests want.
void SetTrainingDirectory(std::wstring directory);
// Whether the game's music hook is on; off greys the Data page's Ultra music row.
void SetUltraMusicAvailable(bool available);
// Music settings asked for in Training (CameraPanel.hxx: ShowMusicSettings):
// the controls open on the Music tab (MusicPanel.hxx's pages). The overlay
// opens them when TakeTrainingMusicOpen says so, under its focus period.
void AskTrainingMusic();
bool TakeTrainingMusicOpen();
// Reset position and save position on keys the player picks (F2 and F11 at
// first), over the fight or the controls. Also sends the dummy's plan each battle.
// backToRoom: F10 goes back to the room now (a room's Training, not under the call).
void TrainingHotkeys(const training::View& view,const TrainingSubmit& submit,bool backToRoom=false);
// Whether Record and Play, by key or pad, may act now: not while the controls
// are open, nor while a room calls the player back (TRAINING_IN_ROOMS.md),
// where the controls stay shut.
inline bool TrainingPressesAct(const input::TrainingControls& controls,bool called) { return !controls.Open()&&!called; }
// What the pad asked for (TrainingPad.hxx), for the battle it was pressed in
// only: Back's tap resets the position and its hold saves where the fighters
// stood as it went down; Record (the chord on standby, or the player's own
// button) and Play do what F7 and F8 do, under the focus period they went down
// in, when TrainingPressesAct as each is applied.
void ApplyTrainingPadEvent(const training::View& view,const TrainingSubmit& submit,input::TrainingControls& controls,const input::TrainingPadEvent& pad,bool called);
// Whether a hotkey sits on the key that many after F1, so the game is not given it.
bool TrainingHotkeyBound(int fromF1);
// The keys that record and play a slot, and stop either again, counted from
// F1 as the hotkeys are. Fixed: no hotkey can take them (FreePositionKey).
constexpr int TrainingRecordKey = 6, TrainingPlayKey = 7;
// A key counted from F1 as the controls and the HUD name it.
std::string TrainingKeyName(int fromF1);
// The pad's Back and Start as the prompts name them (an Xbox pad's unless a
// DirectInput pad is in use), and the two as the chord that, on standby,
// starts a recording (TrainingPadInput).
gamepads::PositionNames TrainingPadNames();
// Training's "View on the pad": off leaves Back to the fight (gamepads::BackFights).
// Read by the game thread, so it is kept apart from the lab, and right from
// SetTrainingDirectory on, which reads the lab's file at once.
bool TrainingPadBackOn();
// Shortcut Settings' On/Off flags, readable from the game thread.
input::ShortcutFlags TrainingShortcuts();
// The Replay tab's Takeover countdown, in seconds (0 Off, 1, 3 or 5; 1 at
// first), saved in training.json; read by the game thread as a takeover or
// its Retry counts in (sf4e__ReplayTakeover.hxx). Set from the overlay thread.
int TakeoverCountdown();
void SetTakeoverCountdown(int seconds);
// The gameplay pad's own Training buttons as the runtime resolves them
// (masks and names; none for one that is off or does not work). The overlay
// sets them each frame for the strip of hints.
void SetTrainingPadButtons(const input::TrainingButtons& buttons);
const input::TrainingButtons& TrainingPadButtons();
std::string TrainingPadChord();
// The position hotkeys as the HUD's strip names them: reset then save, each
// with its key and a short locale key for what it does; a hotkey set to Off
// is left out.
struct TrainingKeyHint { std::string key; const char* label; };
std::vector<TrainingKeyHint> TrainingPositionKeys();
// What the last position command did, while it is news; empty after a few seconds.
std::string TrainingNotice(bool& failed);
MenuNavigation& TrainingNavigation();
// The phone remote's changes, applied on the overlay thread; call every frame.
void ServeTrainingPhone(const training::View& view, const TrainingSubmit& submit);
std::string TrainingFrameData(const training::MeterView& meter, int side);
// The Frame data page's choices for drawing the meter, as training.json keeps
// them; the training HUD and the match meter read them every frame. Set is for
// tests, as the page sets them.
training::MeterOptions TrainingMeterOptions();
void SetTrainingMeterOptions(const training::MeterOptions& options);
// The reset and save hotkeys counted from F1, -1 for Off, as the Position
// page sets them; for tests.
void SetTrainingPositionKeys(int reset, int save);
void DrawTrainingColorKey(bool angled);
// One row of the F6 colour key: a locale key, what it names and the exact
// colour (ImU32) the frame meter bars draw for it. Flat bars colour a cell by
// its phase; angled bars by its resolved kind (training::MeterCell; an entry
// names one kind; Knockdown covers Down and Rise).
struct TrainingKeyEntry { const char* label; training::Phase phase; training::MeterKind kind; unsigned color; };
std::vector<TrainingKeyEntry> TrainingColorKeyEntries(bool angled);
// The colour a bar cell draws, angled or flat: the one function the bars and
// the key both take their colours from.
unsigned TrainingCellColor(const training::MeterCell& cell, bool angled);
// Over the battle while it is about to be taken away, with who called and go
// now under the game's words when the call has them.
void ChallengerBanner(const training::View& view, const ChallengerCall& call = {});
// Top of Combo check's recording prompt as a fraction of the viewport height:
// under the game's timer and Ember's room line.
constexpr float TrainingPromptTop = .31f;
// While Combo check records Player 1's combo: what to do, the hits so far and
// the seconds of neutral left, then the combo kept (combo_check::RecordPrompt);
// shown: nothing covers the fight. Passive.
void ComboCheckPrompt(const training::View& view, bool shown);
// Top of the room line as a fraction of the viewport height: under the game's
// timer, round markers and name logos, which end about a quarter of the way down.
constexpr float TrainingRoomStatusTop = .26f;
// The recording's countdown (View::countdown) across the middle of the screen. Passive.
void DrawTrainingCountdown(const training::View& view);
// Where a member waiting in Training stands in their room, on one muted line.
// Passive: takes no input.
void DrawTrainingRoomStatus(const TrainingRoomStatus& status);
// The screen the training HUD's windows cover: the meter, the shortcut strip
// over it and the input displays beside it, in the viewport's pixels. An area
// with no width covers nothing.
struct TrainingHudArea {
    float left = 0, top = 0, right = 0, bottom = 0;
    // Grows to cover other too.
    void Cover(const TrainingHudArea& other) {
        if (other.right <= other.left) return;
        if (right <= left) { *this = other; return; }
        left = left < other.left ? left : other.left; top = top < other.top ? top : other.top;
        right = right > other.right ? right : other.right; bottom = bottom > other.bottom ? bottom : other.bottom;
    }
};
// Passive, except for the chip that opens the controls.
// pointer: the pointer is over the chip, so the overlay takes
// the mouse (only) from the game. area: what the HUD drew, which the Data
// panel keeps clear of.
struct TrainingHudInput { bool open = false, pointer = false; TrainingHudArea area; };
// Bottom edge of the frame meter as a fraction of the viewport height: just
// above the game's super meters, where MeterOptions::position puts it by
// default, or where the player moved it. What sits under the meter (the keys
// notice, the replay strip) goes with it.
constexpr float TrainingHudBottom = .82f;
float TrainingMeterBottom();
// The meter's width at this viewport and HUD scale, centred on the screen.
float TrainingMeterWidth(float hudScale);
// The passive HUD's size: it follows the game's window, smaller with a smaller
// or narrower one down to the smallest text that still reads, times the HUD
// size picked on the HUD page and the player's Interface size. Windows' DPI is
// left out: the HUD is laid out in the game's pixels, which the window's size
// already measures.
float TrainingHudScale();
// The HUD's windows: dark enough to read over a bright stage, which still shows through.
constexpr float TrainingHudBackground = .62f;
// called: a room calls the player back (ChallengerCall::called); the chip is
// not drawn then. backToRoom: the strip names F10 as the way back to the room.
TrainingHudInput DrawTrainingHud(const training::View& view, bool called = false, bool backToRoom = false);
// The strip of keys over the meter (TrainingShortcuts.cxx): its left edge at
// left, its bottom just above meterTop, and no wider than width. The result's
// area is the strip's.
TrainingHudInput DrawTrainingShortcuts(const training::View& view, bool called, bool backToRoom, float left, float meterTop, float width, float hudScale);
// What the HUD's shortcut strip drew in its last call, for the render tests:
// its text height in pixels, the width its line took and the width it had,
// and each piece's text in order (key, button, chip, label or notice).
// Empty when the strip was not drawn.
struct TrainingStripShown { float textPixels = 0, width = 0, room = 0; std::vector<std::string> pieces; };
const TrainingStripShown& LastTrainingStrip();
// The "Hold for game menu" bar for a Start held held seconds that may still
// be a tap (TrainingControls::StartHeld); false when too short to show.
bool DrawTrainingHoldIndicator(double held);
// The frame meter's window, alone over a rollback match or a replay the
// runtime is watching, or with the training HUD.
constexpr const char* FrameMeterWindow = "Training frame meter";
// The fighters' boxes over the fight, when Hitboxes on the lab's HUD page is on.
void DrawTrainingBoxes(const training::View& view);
// The Data panel (TrainingData.cxx), while it is on and the game has read it,
// clear of the HUD's area (DrawTrainingHud).
void DrawTrainingData(const training::View& view, const TrainingHudArea& hud);
// The frame meter alone, over a rollback match the runtime is watching.
void DrawMatchMeter(const training::View& view);
// Over a fight Ember's menu opens over (input::MenuOverFight): the lines that
// say what Start or F10 does there, one locale key each, at the bottom of the
// screen. A Practice match says that shared save and reset are not available
// and that End practice ends it; a watched game, that Stop watching leaves it.
constexpr const char* MatchKeysWindow = "Match keys";
// Each fighter's input display beside the training HUD's meter, P1 and P2.
constexpr const char* InputDisplayWindows[2] = {"Input display P1", "Input display P2"};
void DrawMatchKeysNotice(std::initializer_list<const char*> keys);
} }
