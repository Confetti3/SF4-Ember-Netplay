#pragma once

namespace sf4e {
// Two limits are kept apart.
//
// Wire: the largest delay any snapshot, checkpoint, action or match record may
// hold. Earlier builds let a fighter choose up to 10, so stored data from them
// still loads, and a committed match plays at the delay it recorded.
constexpr int InputDelayWireCeiling = 10;
// Choice: the largest input delay a fighter can choose, in frames, for their
// own side and for the least their opponent plays at. Anything higher is
// unplayable. Preferences, the room authority when it records Ready and the
// connection check all share it.
constexpr int MaximumInputDelay = 5;
static_assert(MaximumInputDelay <= InputDelayWireCeiling, "a choice always fits the wire");
// The smallest delay in any room game, and the smallest a stored delay can be:
// a fighter's delay is how late their inputs may reach the other PC, so at 0
// every input is late and the opponent rolls back for it. Combined with the
// game's own frame it stutters every opponent (measured at 20 to 200 ms), so 0
// is not a choice anywhere; an older build's 0 loads as the floor.
constexpr int MinimumInputDelay = 1;
// The lowest a fighter can choose and the least a room game plays at, and what
// Safe asks of the opponent. Lower input lag takes away the game's own frame
// of delay, which also hid one frame of every rewind, so with it on the floor
// is one frame more (room::GrantedDelay).
constexpr int SafeInputDelay(bool lowerInputLag) { return MinimumInputDelay + (lowerInputLag ? 1 : 0); }
// A delay held to the floor and to the largest choice.
constexpr int FloorInputDelay(int delay, bool lowerInputLag) {
    return delay < SafeInputDelay(lowerInputLag) ? SafeInputDelay(lowerInputLag) :
        delay > MaximumInputDelay ? MaximumInputDelay : delay;
}
// Where an opponent's least delay is a number, this stands for Safe: in
// preferences, Ready and the table (room::Table::opponentDelay).
constexpr int SafeOpponentDelayChoice = -1;
// Where a new profile's chosen delay starts, and what a saved delay that is
// not a whole number from 0 to InputDelayWireCeiling loads as
// (InputDelayPreference.hxx).
constexpr int DefaultInputDelay = 2;
// The connection check recommends from RecommendedInputDelayMinimum to
// MaximumInputDelay (recovery.rs: recommended_delay); a 0 from it is no
// recommendation.
constexpr int RecommendedInputDelayMinimum = 1;

// Auto takes the connection check's recommendation, held between these.
constexpr int AutoInputDelayMinimum = 1;
constexpr int AutoInputDelayMaximum = 3;
static_assert(AutoInputDelayMaximum <= MaximumInputDelay, "Auto stays within the choice");
static_assert(AutoInputDelayMinimum >= RecommendedInputDelayMinimum, "Balanced Auto never readies at 0 frames");
// How Auto turns the recommendation into a delay, the player's choice:
// Balanced takes it within AutoInputDelayMinimum to AutoInputDelayMaximum;
// Responsive one frame less, from 1 to 2, never 0; Smooth one frame more,
// from 1 to 4, for fewer rollbacks.
enum class AutoDelayStyle : int { Balanced = 0, Responsive, Smooth };
constexpr int AutoDelayStyles = 3;
struct AutoDelayRange { int minimum, maximum, shift; };
constexpr AutoDelayRange AutoInputDelayRange(AutoDelayStyle style) {
    return style == AutoDelayStyle::Responsive ? AutoDelayRange{AutoInputDelayMinimum, 2, -1} :
        style == AutoDelayStyle::Smooth ? AutoDelayRange{AutoInputDelayMinimum, 4, 1} :
        AutoDelayRange{AutoInputDelayMinimum, AutoInputDelayMaximum, 0};
}
static_assert(AutoInputDelayRange(AutoDelayStyle::Smooth).maximum <= MaximumInputDelay, "Auto stays within the choice");
// The delay Auto readies with. Without a recommendation (-1) it is the
// default, where a chosen delay starts, in every style.
constexpr int ClampAutoDelay(int delay, AutoDelayRange range) {
    return delay < range.minimum ? range.minimum : delay > range.maximum ? range.maximum : delay;
}
constexpr int AutoInputDelay(int recommended, AutoDelayStyle style = AutoDelayStyle::Balanced) {
    return recommended < 0 || recommended > InputDelayWireCeiling ? DefaultInputDelay :
        ClampAutoDelay(recommended + AutoInputDelayRange(style).shift, AutoInputDelayRange(style));
}

// The delay a round trip of `rttMs` asks for: one frame through 80 ms, then
// one more frame per 70 ms, up to MaximumInputDelay. This is the connection
// check's band function in whole milliseconds (recovery.rs: delay_band). The
// game runs apart from the helper that owns that function, so the edges are
// kept in both places and pinned by the same table in each one's tests.
constexpr int InputDelayFirstBandMs = 80;
constexpr int InputDelayBandStepMs = 70;
constexpr int InputDelayFramesFor(int rttMs) {
    return rttMs <= InputDelayFirstBandMs ? RecommendedInputDelayMinimum :
        RecommendedInputDelayMinimum + (rttMs - InputDelayFirstBandMs + InputDelayBandStepMs - 1) / InputDelayBandStepMs;
}
constexpr int InputDelayBand(int rttMs) {
    return InputDelayFramesFor(rttMs) > MaximumInputDelay ? MaximumInputDelay : InputDelayFramesFor(rttMs);
}
// The recommendation for a median and a 95th percentile round trip: the
// median's band, raised to one below the tail's when the tail is more than
// one band worse (recovery.rs: recommended_delay).
constexpr int RecommendedInputDelay(int medianMs, int p95Ms) {
    return InputDelayBand(medianMs) > InputDelayBand(p95Ms) - 1 ? InputDelayBand(medianMs) : InputDelayBand(p95Ms) - 1;
}
// The recommendation for the pings GGPO reported over a game. GGPO's ping is
// the round trip plus each side's wait for its next poll (ggponet.h: "+ 2 the
// interval at which you call ggpo_idle"). Both games poll once a frame, so it
// reads in whole frames (16, 33, 50, 66, 82 ms in players' logs) and one frame
// above the link on average. The bands are the connection check's, which times
// the link itself, so a game's ping gives that frame back before it is banded.
constexpr int GamePingPollOvershootMs = 17;
constexpr int RecommendedInputDelayForGamePing(int medianMs, int p95Ms) {
    return RecommendedInputDelay(medianMs - GamePingPollOvershootMs, p95Ms - GamePingPollOvershootMs);
}

// Where a delay command carries a number, this asks for Auto. It is never
// stored as a delay: preferences keep Auto in its own autoInputDelay flag.
constexpr int AutoInputDelayChoice = -2;
// One step along the delay row: Auto, then the floor to MaximumInputDelay. The
// floor follows the player's Lower input lag, and a delay below it (a stored 0,
// or 1 after Lower input lag came on) steps from the floor.
constexpr int StepInputDelay(bool automatic, int delay, int delta, bool lowerInputLag) {
    return automatic ? (delta > 0 ? SafeInputDelay(lowerInputLag) : AutoInputDelayChoice) :
        FloorInputDelay(delay, lowerInputLag) + delta < SafeInputDelay(lowerInputLag) ? AutoInputDelayChoice :
        FloorInputDelay(FloorInputDelay(delay, lowerInputLag) + delta, lowerInputLag);
}
// One step along the opponent's delay row: Safe, then the floor to
// MaximumInputDelay.
constexpr int StepOpponentDelay(int delay, int delta, bool lowerInputLag) {
    return delay == SafeOpponentDelayChoice ? (delta > 0 ? SafeInputDelay(lowerInputLag) : SafeOpponentDelayChoice) :
        FloorInputDelay(delay, lowerInputLag) + delta < SafeInputDelay(lowerInputLag) ? SafeOpponentDelayChoice :
        FloorInputDelay(FloorInputDelay(delay, lowerInputLag) + delta, lowerInputLag);
}
// The least delay an opponent plays at, from what this fighter asked: a
// number held to the floor, Safe as SafeInputDelay.
constexpr int OpponentDelayFloor(int asked, bool lowerInputLag) {
    return asked == SafeOpponentDelayChoice ? SafeInputDelay(lowerInputLag) : FloorInputDelay(asked, lowerInputLag);
}
}
