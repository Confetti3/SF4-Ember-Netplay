#pragma once
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>
#include "../common/ReplayInputLane.hxx"
#include "../common/ReplayTakeover.hxx"
#include "../common/ReplayTransport.hxx"
#include "../netplay/PanelKeyPreference.hxx"
#include "ReplayBarDraw.hxx"

namespace sf4e { namespace ui {
// The passive HUD over a replay the game plays: the control strip at the
// bottom centre and the two input lanes at the sides. Presentation only;
// the overlay fills it from the published replay controls
// (common/ReplayTransport.hxx: View) and nothing here reads the game.
struct ReplayHudView {
    // A replay plays, not for a video: the strip and lanes may draw.
    bool shown = false;
    // The controls act now (the fight, no pause menu). Outside it the strip
    // shows the chosen speed dimmed.
    bool armed = false, paused = false;
    int divisor = 1;
    // The recorder's round (from 0) and cursor, and each round's recorded frames (0 past the last), for the bar's
    // rounds and playhead.
    int round = 0;
    std::uint32_t cursor = 0;
    int roundFrames[replaytransport::kRounds] = {};
    // The legend's glyphs: the pad's when its last control came from one.
    bool pad = false;
    // The replay's inputs are known (the lanes can show).
    bool inputsKnown = false;
    // The key that opens the panel (PanelKeyPreference.hxx), which the hint line names for the Replay options.
    int panelKey = netplay::DefaultPanelKey;
    // The strip's opacity (ReplayTransport.hxx: StripAlpha); 0 hides it, as RS does while the replay plays.
    float stripAlpha = 0;
    // A control was pressed outside the fight: "Controls work during the fight".
    bool unavailable = false;
    // The lanes, newest row first.
    bool lanes = false;
    replaylane::Row rows[2][replaylane::kRows];
    int rowCount[2] = {0, 0};
    // The frame meter over the replay; drawn during an export as well.
    bool meter = false;
    // Replay takeover (ReplayTakeover.hxx): the strip offers it while the
    // replay plays, and shows its own controls while the player has a fighter.
    takeover::Phase takeover = takeover::Phase::Off;
    takeover::Plan plan;
    // The takeover's count-in (ReplayTakeover.hxx: CountIn): its frames left and in all; none once play starts.
    int countInLeft = 0, countInTotal = 0;
    // The side picker Select opened, and the side it has chosen (ReplayTransport.hxx: Picker).
    bool picker = false;
    int pickerSide = 0;
};
struct ReplaysView;
// Fills the view from the published controls each frame, timing the strip
// (shown for a while after each control) and the "unavailable" chip (after
// one pressed outside the fight) from the counts' changes. `now` is seconds
// on a clock that outlives ImGui's, which restarts with a device reset.
class ReplayHudFeed {
public:
    void Fill(ReplayHudView& view, const ReplaysView& replays, bool keys, double now);
private:
    std::uint32_t takenSeen_ = 0, refusedSeen_ = 0;
    double takenAt_ = -1, refusedAt_ = -1;
};
// One of the bar's seven buttons while the replay plays (ReplayTransport.hxx: kBarButtons): its icon, the pad's
// glyph, its keyboard key (empty: the mouse and the pad only), its name and the command a click sends.
struct BarControl {
    replaybar::Icon icon;
    const char* glyph;
    std::string key, label;
    replaytransport::Command command;
};
// One of the strip's other buttons: its pad and keyboard keys, what it does, whether
// that is on (lit), whether its words are dimmed (outside the fight), and the
// command a click on it sends, as its keys do.
struct StripControl {
    std::string keys, label;
    bool lit = false, dimmed = false;
    replaytransport::Command command = replaytransport::Command::TogglePause;
    // With the pad: its button's glyph id (MenuGlyphs.hxx: BrandGlyph), drawn as the pad's art over what it does.
    const char* glyph = nullptr;
};
// One item of the hint line under the bar while the replay plays: its key, what it does, and what a click does: the
// command it sends, or with none it opens the panel's Replay tab.
struct StripHint {
    std::string keys, label;
    bool lit = false, dimmed = false;
    std::optional<replaytransport::Command> command;
    // With the pad: its button's glyph id, drawn as the pad's art in place of the keys.
    const char* glyph = nullptr;
};
// What the mouse did on the replay's controls this frame: the command of the
// strip button or picker side clicked, whether the hint for the Replay options
// was clicked, and whether the pointer is over one, so the overlay keeps the
// click from the game.
struct ReplayHudInput {
    std::optional<replaytransport::Command> clicked;
    bool options = false;
    bool pointer = false;
};
// The unit the replay's controls are sized in, the strip and the panel alike: the game's picture's (its
// height over 900 lines, from 1 to 1.5), like the training HUD, not the menu's scale, so they take the same share
// of the picture in a window of any size.
float ReplayHudScale();
// The bar's seven while the replay plays, laid out as SF6 lays out its replay
// controls: the start (LT), the previous round (LB), a frame back (Left),
// play or pause (X), a frame on (Right), the next round (RB), the end (RT).
std::vector<BarControl> BarControls(const ReplayHudView& view);
// The strip's other buttons: while the replay plays Hide (RS) after a pad
// press; while the player has a fighter the takeover's Retry, lit once the
// round is over, Back and Other.
std::vector<StripControl> StripControls(const ReplayHudView& view);
// The hint line under the bar while the replay plays (none in a takeover): Take over (Select, or F6 F7), the Replay
// options (the panel's key, so the player learns it) and the speed (Y on the pad), lit when slower.
std::vector<StripHint> StripHints(const ReplayHudView& view);
// Pad buttons by their glyph ids, named as the player's pad names them (MenuGlyphs.hxx: BrandGlyph), one space apart.
std::string PadButtonNames(std::initializer_list<const char*> ids);
// The strip at the bottom centre. While the replay plays: the rounds with the
// playhead over a row of the bar's seven, Hide and the place in the round,
// and the hint line under them. While the player has a fighter: the
// takeover's buttons and the place.
// Over it, while it is open, the side picker: Player 1 and Player 2, the
// chosen one lit, each with its keys, and the picker's own keys below. A
// click on a strip button or a side sends its command.
ReplayHudInput DrawReplayStrip(const ReplayHudView& view);
// Two narrow columns below the life bars, player 1 at the left edge of the
// game's picture and player 2 at the right.
void DrawReplayLanes(const ReplayHudView& view);
// The takeover's count-in over the fight while it runs: an ink disc whose ivory
// ring the accent fills clockwise, with the seconds left in it.
void DrawTakeoverCountIn(const ReplayHudView& view);
} }
