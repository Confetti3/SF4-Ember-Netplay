#pragma once

namespace sf4e {
// Two upper limits are kept apart.
//
// Wire: the largest delay any snapshot, checkpoint, action or match record may
// hold. Earlier builds stored up to 10, which fits, so their data still loads
// and a committed match plays at the delay it recorded.
constexpr int InputDelayWireCeiling = 60;
// Choice: the largest input delay a fighter can choose now, in frames.
// Preferences and the room authority when it records Ready share it.
constexpr int MaximumInputDelay = 60;
static_assert(MaximumInputDelay <= InputDelayWireCeiling, "a choice always fits the wire");
// The smallest a fighter can choose, for their own side and for the least
// their opponent plays at.
constexpr int MinimumInputDelay = 0;
// The least delay a fighter asks of the opponent unless they choose a number
// (Safe). A fighter's delay is how late their inputs may reach the other PC,
// so at 0 every input is late and the opponent rolls back for it, more than
// the player who chose 0 (measured at 20 to 200 ms, in the pull request that
// set this). Lower input lag takes away the game's own frame of delay, which
// also hid one frame of every rewind, so a game with it on asks one frame
// more (room::GrantedDelay).
constexpr int SafeInputDelay(bool lowerInputLag) { return 1 + (lowerInputLag ? 1 : 0); }
// Where an opponent's least delay is a number, this stands for Safe: in
// preferences, Ready and the table (room::Table::opponentDelay).
constexpr int SafeOpponentDelayChoice = -1;
// Where a new profile's chosen delay starts, and what a saved delay that is
// not a whole number from 0 to InputDelayWireCeiling loads as
// (InputDelayPreference.hxx).
constexpr int DefaultInputDelay = 2;
// The connection check recommends from RecommendedInputDelayMinimum to
// RecommendedInputDelayMaximum (recovery.rs: recommended_delay); a 0 from it
// is no recommendation. A delay above the maximum is the player's choice.
constexpr int RecommendedInputDelayMinimum = 1;
constexpr int RecommendedInputDelayMaximum = 5;
static_assert(RecommendedInputDelayMaximum <= MaximumInputDelay, "a recommendation is a delay a fighter can choose");

// Auto takes the connection check's recommendation, held between these.
constexpr int AutoInputDelayMinimum = 1;
constexpr int AutoInputDelayMaximum = 3;
static_assert(AutoInputDelayMaximum <= RecommendedInputDelayMaximum, "Auto stays within the recommendation");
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
static_assert(AutoInputDelayRange(AutoDelayStyle::Smooth).maximum <= RecommendedInputDelayMaximum, "Auto stays within the recommendation");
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
// one more frame per 70 ms, up to RecommendedInputDelayMaximum. This is the connection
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
    return InputDelayFramesFor(rttMs) > RecommendedInputDelayMaximum ? RecommendedInputDelayMaximum : InputDelayFramesFor(rttMs);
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
// One step along the delay row: Auto, then MinimumInputDelay to MaximumInputDelay.
constexpr int StepInputDelay(bool automatic, int delay, int delta) {
    return automatic ? (delta > 0 ? MinimumInputDelay : AutoInputDelayChoice) :
        delay + delta < MinimumInputDelay ? AutoInputDelayChoice :
        delay + delta > MaximumInputDelay ? MaximumInputDelay : delay + delta;
}
// One step along the opponent's delay row: Safe, then MinimumInputDelay to
// MaximumInputDelay.
constexpr int StepOpponentDelay(int delay, int delta) {
    return delay == SafeOpponentDelayChoice ? (delta > 0 ? MinimumInputDelay : SafeOpponentDelayChoice) :
        delay + delta < MinimumInputDelay ? SafeOpponentDelayChoice :
        delay + delta > MaximumInputDelay ? MaximumInputDelay : delay + delta;
}
// The least delay an opponent plays at, from what this fighter asked: a
// number as chosen, Safe as SafeInputDelay.
constexpr int OpponentDelayFloor(int asked, bool lowerInputLag) {
    return asked == SafeOpponentDelayChoice ? SafeInputDelay(lowerInputLag) : asked;
}
}
