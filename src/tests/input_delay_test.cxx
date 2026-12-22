#include "../common/InputDelay.hxx"
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include "test_support.hxx"
int main() {
    using namespace sf4e;
    // The three limits: a choice fits the wire, and Auto fits the choice.
    static_assert(InputDelayWireCeiling == 10 && MaximumInputDelay == 5 && AutoInputDelayMaximum == 3, "the limits");
    static_assert(MinimumInputDelay <= AutoInputDelayMinimum && AutoInputDelayMaximum <= MaximumInputDelay &&
        MaximumInputDelay <= InputDelayWireCeiling, "nested ranges");
    // Auto holds the recommendation between its bounds (1 to 3) and never readies at 0.
    CHECK(AutoInputDelay(0) == 1 && AutoInputDelay(1) == 1 && AutoInputDelay(2) == 2 && AutoInputDelay(3) == 3);
    CHECK(AutoInputDelay(4) == 3 && AutoInputDelay(5) == 3 && AutoInputDelay(MaximumInputDelay) == AutoInputDelayMaximum);
    for (int recommended = -1; recommended <= InputDelayWireCeiling + 1; ++recommended)
        CHECK(AutoInputDelay(recommended) >= AutoInputDelayMinimum && AutoInputDelay(recommended) <= AutoInputDelayMaximum &&
            AutoInputDelay(recommended) > 0);
    // No recommendation, or one outside the wire range, is a new profile's two frames.
    CHECK(AutoInputDelay(-1) == DefaultInputDelay && AutoInputDelay(InputDelayWireCeiling + 1) == DefaultInputDelay && DefaultInputDelay == 2);
    // The styles: Responsive is one frame less from 1 to 2, so it never
    // readies at 0 either; Smooth one more from 1 to 4. With no
    // recommendation every style readies at the default.
    using S = AutoDelayStyle;
    CHECK(AutoInputDelay(1, S::Responsive) == 1 && AutoInputDelay(2, S::Responsive) == 1 && AutoInputDelay(3, S::Responsive) == 2 &&
        AutoInputDelay(5, S::Responsive) == 2);
    CHECK(AutoInputDelay(1, S::Smooth) == 2 && AutoInputDelay(3, S::Smooth) == 4 && AutoInputDelay(5, S::Smooth) == 4 &&
        AutoInputDelay(0, S::Smooth) == 1);
    for (const S style : {S::Balanced, S::Responsive, S::Smooth}) {
        CHECK(AutoInputDelay(-1, style) == DefaultInputDelay && AutoInputDelay(InputDelayWireCeiling + 1, style) == DefaultInputDelay);
        for (int recommended = 0; recommended <= InputDelayWireCeiling; ++recommended)
            CHECK(AutoInputDelay(recommended, style) >= AutoInputDelayRange(style).minimum &&
                AutoInputDelay(recommended, style) <= AutoInputDelayRange(style).maximum && AutoInputDelay(recommended, style) <= MaximumInputDelay);
    }
    CHECK(AutoInputDelay(2, S::Balanced) == AutoInputDelay(2));
    // Safe asks the opponent for one frame, two with Lower input lag; a
    // number is asked as chosen, 0 included.
    static_assert(SafeInputDelay(false) == 1 && SafeInputDelay(true) == 2, "Safe");
    CHECK(OpponentDelayFloor(SafeOpponentDelayChoice, false) == 1 && OpponentDelayFloor(SafeOpponentDelayChoice, true) == 2 &&
        OpponentDelayFloor(0, true) == 2 && OpponentDelayFloor(1, true) == 2 && OpponentDelayFloor(3, true) == 3 && OpponentDelayFloor(MaximumInputDelay, false) == MaximumInputDelay);
    // The round trip bands are the connection check's (recovery.rs, tests
    // probe_delay_uses_player_bands and probe_delay_tolerates_one_worse_tail_band
    // pin these edges in microseconds): change them together.
    struct Edge { int rttMs, delay; };
    for (const Edge edge : {Edge{0, 1}, Edge{1, 1}, Edge{80, 1}, Edge{81, 2}, Edge{150, 2}, Edge{151, 3}, Edge{220, 3},
        Edge{221, 4}, Edge{290, 4}, Edge{291, 5}, Edge{360, 5}, Edge{361, 5}, Edge{640, 5}, Edge{641, 5}, Edge{710, 5},
        Edge{711, 5}, Edge{1000, 5}, Edge{1000000, 5}})
        CHECK(InputDelayBand(edge.rttMs) == edge.delay);
    for (const Edge edge : {Edge{150, 1}, Edge{151, 2}, Edge{221, 3}})
        CHECK(RecommendedInputDelay(80, edge.rttMs) == edge.delay);
    CHECK(RecommendedInputDelay(151, 151) == 3 && RecommendedInputDelay(80, 80) == RecommendedInputDelayMinimum);
    // A recommendation never passes the choice limit, however bad the line.
    CHECK(RecommendedInputDelay(1000, 1000) == MaximumInputDelay && RecommendedInputDelay(1000000, 1000000) == MaximumInputDelay);
    CHECK(RecommendedInputDelay(80, 1000000) == MaximumInputDelay - 1);
    static_assert(InputDelayBand(80) == 1 && InputDelayBand(81) == 2 && RecommendedInputDelay(80, 221) == 3, "constant expressions");
    // A game's ping gives back the frame GGPO's polling adds before it is banded.
    static_assert(RecommendedInputDelayForGamePing(97, 97) == 1 && RecommendedInputDelayForGamePing(98, 98) == 2 &&
        RecommendedInputDelayForGamePing(0, 0) == RecommendedInputDelayMinimum &&
        RecommendedInputDelayForGamePing(97, 238) == 3, "game ping bands");
    // The delay row: Auto, then the floor to MaximumInputDelay, stopping at
    // either end. 0 is never a choice, and the floor is one more frame with
    // Lower input lag on.
    CHECK(MinimumInputDelay == 1 && SafeInputDelay(false) == 1 && SafeInputDelay(true) == 2);
    for (const bool lower : {false, true}) {
        const int floor = SafeInputDelay(lower);
        // Left from the floor goes to Auto, Right from Auto to the floor.
        CHECK(StepInputDelay(false, floor, -1, lower) == AutoInputDelayChoice && StepInputDelay(true, 3, 1, lower) == floor);
        CHECK(StepInputDelay(true, 3, -1, lower) == AutoInputDelayChoice);
        CHECK(StepInputDelay(false, 3, -1, lower) == 2 && StepInputDelay(false, 3, 1, lower) == 4);
        CHECK(StepInputDelay(false, MaximumInputDelay, 1, lower) == MaximumInputDelay);
        // A delay below the floor (a stored 0) steps from the floor.
        CHECK(StepInputDelay(false, 0, 1, lower) == floor + 1 && StepInputDelay(false, 0, -1, lower) == AutoInputDelayChoice);
        // Every step lands on Auto or a delay from the floor up, and walking
        // Right from Auto visits Auto, the floor, ... MaximumInputDelay in order.
        for (int delay = 0; delay <= InputDelayWireCeiling; ++delay)
            for (int delta : {-1, 1}) for (bool automatic : {false, true}) {
                const int next = StepInputDelay(automatic, delay, delta, lower);
                CHECK(next == AutoInputDelayChoice || (next >= floor && next <= MaximumInputDelay));
            }
        CHECK(StepInputDelay(false, MaximumInputDelay - 1, 1, lower) == MaximumInputDelay && StepInputDelay(false, InputDelayWireCeiling, 1, lower) == MaximumInputDelay);
        int walked = StepInputDelay(true, 5, 1, lower);
        for (int expected = floor; expected <= MaximumInputDelay; ++expected) {
            CHECK(walked == expected);
            walked = StepInputDelay(false, walked, 1, lower);
        }
        // The opponent's delay row: Safe, then the floor to MaximumInputDelay,
        // and walking Right from Safe visits every delay in order.
        CHECK(StepOpponentDelay(SafeOpponentDelayChoice, 1, lower) == floor && StepOpponentDelay(SafeOpponentDelayChoice, -1, lower) == SafeOpponentDelayChoice);
        CHECK(StepOpponentDelay(floor, -1, lower) == SafeOpponentDelayChoice && StepOpponentDelay(3, -1, lower) == 2 && StepOpponentDelay(3, 1, lower) == 4);
        CHECK(StepOpponentDelay(MaximumInputDelay, 1, lower) == MaximumInputDelay && StepOpponentDelay(0, 1, lower) == floor + 1);
        int opponentWalk = StepOpponentDelay(SafeOpponentDelayChoice, 1, lower);
        for (int expected = floor; expected <= MaximumInputDelay; ++expected) {
            CHECK(opponentWalk == expected);
            opponentWalk = StepOpponentDelay(opponentWalk, 1, lower);
        }
        // An ask below the floor plays at the floor.
        CHECK(OpponentDelayFloor(0, lower) == floor && OpponentDelayFloor(SafeOpponentDelayChoice, lower) == floor);
    }
    // The Auto choice is never a delay the room or a saved profile could hold.
    CHECK(AutoInputDelayChoice < MinimumInputDelay);
    static_assert(AutoInputDelay(-1) == 2 && StepInputDelay(true, 0, 1, false) == 1 && StepInputDelay(true, 0, 1, true) == 2, "constant expressions");
    // Safe is neither Auto nor a delay.
    static_assert(SafeOpponentDelayChoice < MinimumInputDelay && SafeOpponentDelayChoice != AutoInputDelayChoice, "Safe stands apart");
    std::cout << "Auto delay bounds and delay row steps passed\n";
}
