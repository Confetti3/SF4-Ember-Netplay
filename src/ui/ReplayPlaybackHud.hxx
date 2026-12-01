#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "../common/ReplayInputLane.hxx"
#include "../common/ReplayTransport.hxx"
#include "../common/ReplayTakeover.hxx"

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
    // The game draws a frame meter over a replay, so the strip offers F5
    // for it; and a game whose replays end only from Ember (no pause menu of
    // its own over them) offers Stop watching on View and Esc.
    bool meterOffered = true, stopOffered = false;
    // A game that seeks (seek.offered) gets a thin timeline in the strip, the
    // loop's marks on it, and a chip for each seek control; SF4 offers none.
    replaytransport::SeekView seek;
    // The game's replay player takes a fighter over (SF4's, sf4e__ReplayTakeover),
    // so the strip offers Take and Other while the replay plays. True by
    // default, as meterOffered is: a game without takeover clears it.
    bool takeoverOffered = true;
    // Replay takeover (ReplayTakeover.hxx): the strip offers it while the
    // replay plays, and shows its own controls while the player has a fighter.
    takeover::Phase takeover = takeover::Phase::Off;
    takeover::Plan plan;
};
struct ReplaysView;
// Fills the view from the published controls each frame, timing the strip
// (shown for a while after each control) and the "unavailable" chip (after
// one pressed outside the fight) from the counts' changes. `now` is seconds
// on a clock that outlives ImGui's, which restarts with a device reset.
class ReplayHudFeed {
public:
    // `covered`: something of the game's own is drawn over the picture where the
    // strip goes (SF4's camera editor), which hides the strip.
    void Fill(ReplayHudView& view, const ReplaysView& replays, bool keys, bool covered, double now);
private:
    std::uint32_t takenSeen_ = 0, refusedSeen_ = 0;
    double takenAt_ = -1, refusedAt_ = -1;
};
// One of the strip's buttons: its pad and keyboard keys, what it does, whether
// that is on (lit), and whether its words are dimmed (Speed and Take outside the fight).
struct StripControl {
    std::string keys, label;
    bool lit = false, dimmed = false;
};
// The unit the replay's controls are sized in, the strip and the F12 panel alike: the game's picture's (its
// height over 900 lines, from 1 to 1.5), like the training HUD, not the menu's scale, so they take the same share
// of the picture in a window of any size.
float ReplayHudScale();
// The strip's buttons: the transport's while the replay plays (Pause or Play,
// Step, Speed, Inputs when they are known) and what the game offers of the
// rest (Meter, the seek controls, Take and Other, Stop watching), and while
// the player has a fighter the takeover's Retry, lit once the round is over,
// Back and Other.
std::vector<StripControl> StripControls(const ReplayHudView& view);
// The strip: a button per control, its keys over what it does, then the
// place in the round, at the bottom centre; with seek.offered a timeline over
// the buttons: the position in the playback, the earliest point a seek can
// reach and the loop's marks.
void DrawReplayStrip(const ReplayHudView& view);
// Where the frame meter's bottom edge is, as a fraction of the viewport's
// height (TrainingHudLayout.hxx), which the strip keeps below: the Training
// meter hands its own over (TrainingMeter.cxx). A game without that meter
// hands none, and the strip keeps below the meter's default place,
// TrainingHudBottom.
void SetReplayStripMeterBottom(float (*meterBottom)());
// Two narrow columns below the life bars, player 1 at the left edge of the
// game's picture and player 2 at the right.
void DrawReplayLanes(const ReplayHudView& view);
} }
