#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "../common/ReplayInputLane.hxx"
#include "../common/ReplayTakeover.hxx"
#include "../common/ReplayTransport.hxx"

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
    // The recorder's round (from 0) and cursor.
    int round = 0;
    std::uint32_t cursor = 0;
    // The legend's glyphs: the pad's when its last control came from one.
    bool pad = false;
    // The replay's inputs are known, so the legend offers the lanes.
    bool inputsKnown = false;
    // The strip's opacity (ReplayTransport.hxx: StripAlpha); 0 hides it.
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
// One of the strip's buttons: its pad and keyboard keys, what it does, whether
// that is on (lit), whether its words are dimmed (Speed and Take outside the
// fight), and the command a click on it sends, as its keys do.
struct StripControl {
    std::string keys, label;
    bool lit = false, dimmed = false;
    replaytransport::Command command = replaytransport::Command::TogglePause;
};
// What the mouse did on the replay's controls this frame: the command of the
// strip button or picker side clicked, and whether the pointer is over one, so
// the overlay keeps the click from the game.
struct ReplayHudInput {
    std::optional<replaytransport::Command> clicked;
    bool pointer = false;
};
// The unit the replay's controls are sized in, the strip and the F12 panel alike: the game's picture's (its
// height over 900 lines, from 1 to 1.5), like the training HUD, not the menu's scale, so they take the same share
// of the picture in a window of any size.
float ReplayHudScale();
// The strip's buttons: the transport's while the replay plays (Pause or Play,
// Step, Speed, Inputs when they are known, Meter, Take, Other), and while the
// player has a fighter the takeover's Retry, lit once the round is over, Back
// and Other.
std::vector<StripControl> StripControls(const ReplayHudView& view);
// The strip: a button per control, its keys over what it does, then the
// place in the round, at the bottom centre.
// Over it, while it is open, the side picker: Player 1 and Player 2, the
// chosen one lit, each with its keys, and the picker's own keys below. A
// click on a strip button or a side sends its command.
ReplayHudInput DrawReplayStrip(const ReplayHudView& view);
// Two narrow columns below the life bars, player 1 at the left edge of the
// game's picture and player 2 at the right.
void DrawReplayLanes(const ReplayHudView& view);
} }
