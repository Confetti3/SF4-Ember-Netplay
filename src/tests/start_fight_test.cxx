// Start carrying an attack in fights (Ember's layout's startFight, written to
// entry 9 of the fight table): it is the fight's, so over a room's match it asks for no menu
// and in an offline fight it never pauses, while Select held then Start does.
#include "../common/ButtonLayoutTypes.hxx"
#include "../common/StartFight.hxx"
#include "test_support.hxx"
#include <array>
#include <cstring>

using namespace sf4e;

int main() {
    // Ember's layout decides, as it does for Select (BackFights): an attack on
    // Start from Ember's Button layout fights, nothing or no entry does not.
    {
        gamepads::SystemFights system{};
        CHECK(!gamepads::StartFights(system));
        system[gamepads::StartButton] = 0; CHECK(!gamepads::StartFights(system));
        system[gamepads::StartButton] = 0x430; CHECK(gamepads::StartFights(system));
        system = {}; system[gamepads::ViewButton] = 0x430; CHECK(!gamepads::StartFights(system));
    }
    // A Start that fights is not allowed to ask, and counts again only once let go after.
    {
        input::StartPress press; constexpr unsigned start = input::NativeStart;
        press.Update(true, 0);
        CHECK(!press.Update(false, start) && !press.Update(true, start));
        press.Update(true, 0); CHECK(press.Update(true, start));
    }
    // Over a Practice match it is the fight's while Ember's menu is not shown;
    // shown, Start still closes it. Elsewhere StartPress decides as before.
    {
        constexpr auto practice = input::MenuContext::PracticeMatch;
        CHECK(input::StartFightsMatch(practice, true, false) && !input::StartFightsMatch(practice, true, true));
        CHECK(!input::StartFightsMatch(practice, false, false) && !input::StartFightsMatch(input::MenuContext::WatchedMatch, true, false));
    }
    // The chord is ordered: Select held, then Start. Start then Select are two attacks.
    {
        using Chord = input::SystemChord; Chord chord;
        CHECK(!chord.Update(Chord::Select) && chord.Update(Chord::Select | Chord::Start) && !chord.Update(Chord::Select | Chord::Start));
        chord.Update(0); CHECK(!chord.Update(Chord::Start) && !chord.Update(Chord::Start | Chord::Select));
        chord.Update(0); CHECK(!chord.Update(Chord::Select | Chord::Start));
        chord.Update(0); chord.Update(Chord::Select); chord.Update(Chord::Select | Chord::Start); chord.Update(Chord::Select);
        CHECK(chord.Update(Chord::Select | Chord::Start));
        // After a reset, a Select still held is no chord until pressed again.
        chord.Reset(); CHECK(!chord.Update(Chord::Select) && !chord.Update(Chord::Select | Chord::Start));
        chord.Update(0); chord.Update(Chord::Select); CHECK(chord.Update(Chord::Select | Chord::Start));
    }
    // The caches: a fake Pad::System, two sides of 0x50 bytes from +0x18,
    // five words each (held, rising, falling, repeat, then the fight table's).
    {
        unsigned char system[0x18 + 2 * 0x50]{};
        const auto word = [&](unsigned side, unsigned cache) { std::uint32_t v; std::memcpy(&v, system + 0x18 + side * 0x50 + cache * 4, 4); return v; };
        const auto fill = [&] { for (unsigned side = 0; side < 2; ++side) for (unsigned cache = 0; cache < 5; ++cache) {
            const std::uint32_t v = 0x1000 | 0x10; std::memcpy(system + 0x18 + side * 0x50 + cache * 4, &v, 4); } };
        const bool second[2] = {false, true}, none[2] = {false, false};
        input::StartFightSides clearSecond; clearSecond.clear[1] = true;
        // Only that side's four menu caches lose Start; its fight-table word and the other side keep it.
        fill(); input::StartFightCaches(system, clearSecond);
        for (unsigned cache = 0; cache < 4; ++cache) CHECK(word(1, cache) == 0x10 && word(0, cache) == 0x1010);
        CHECK(word(1, 4) == 0x1010 && word(0, 4) == 0x1010);
        // The chord's pause goes on that side's rising cache alone.
        auto pauseSecond = clearSecond; pauseSecond.pauseSide = 1;
        fill(); input::StartFightCaches(system, pauseSecond);
        CHECK(word(1, 1) == 0x1010 && word(1, 0) == 0x10 && word(1, 2) == 0x10 && word(1, 3) == 0x10);
        // Any other side index is no pause.
        input::StartFightSides far; far.pauseSide = 2;
        std::memset(system, 0, sizeof(system)); input::StartFightCaches(system, far);
        for (unsigned side = 0; side < 2; ++side) CHECK(word(side, 1) == 0);
        // The plan: offline, a chord on a side whose Start fights pauses where the gate gives the game Start.
        const input::PadGate given{};
        constexpr auto versus = input::MenuContext::Unavailable;
        const bool both[2] = {true, true}, first[2] = {true, false};
        auto plan = input::StartFightPlan(second, both, second, given, versus, true);
        CHECK(!plan.clear[0] && plan.clear[1] && plan.pauseSide == 1);
        CHECK(input::StartFightPlan(second, both, none, given, versus, true).pauseSide == -1);
        const bool chordFirst[2] = {true, false};
        CHECK(input::StartFightPlan(second, both, chordFirst, given, versus, true).pauseSide == -1);
        CHECK(input::StartFightPlan(none, both, chordFirst, given, versus, true).pauseSide == -1);
        // Where the pad drives no fighter (online, the game's pause menu open, a
        // replay played or exported) Start keeps 0x1000 and the chord asks for nothing.
        plan = input::StartFightPlan(second, both, second, given, input::MenuContext::ReplayExport, false);
        fill(); input::StartFightCaches(system, plan);
        for (unsigned cache = 0; cache < 5; ++cache) CHECK(word(1, cache) == 0x1010);
        CHECK(!plan.clear[1] && plan.pauseSide == -1);
        // A Start the game's own button screen gave an attack, Ember's layout
        // leaving it unset, is no fighting side: it keeps 0x1000 and its chord
        // is not the plan's, so plain Start still pauses as before.
        plan = input::StartFightPlan(none, both, second, given, versus, true);
        fill(); input::StartFightCaches(system, plan);
        for (unsigned cache = 0; cache < 5; ++cache) CHECK(word(1, cache) == 0x1010);
        CHECK(!plan.clear[1] && plan.pauseSide == -1);
        // Training's chord is Training's.
        CHECK(input::StartFightPlan(second, both, second, given, input::MenuContext::OfflineTraining, true).pauseSide == -1);
        // Under Ember's menu or behind another window the gate withholds every
        // button, and after the menu Start's 0x1000 is kept until let go: Start
        // stays cleared, and no pause.
        input::PadGate blocked; blocked.blocked = true; blocked.withheld = ~0u;
        plan = input::StartFightPlan(second, both, second, blocked, versus, true);
        CHECK(plan.clear[1] && plan.pauseSide == -1);
        input::PadGate kept; kept.withheld = input::NativePause;
        CHECK(input::StartFightPlan(second, both, second, kept, versus, true).pauseSide == -1);
        // Against the CPU the second side holds no device and still names Player
        // 1's pad, whose chord it sees on the same sample: the pause is Player 1's,
        // and side 1, which reads that pad too, loses Start with it.
        const bool attacks[2] = {true, true};
        plan = input::StartFightPlan(attacks, first, attacks, given, versus, true);
        CHECK(plan.clear[0] && plan.clear[1] && plan.pauseSide == 0);
        // Named a pad whose Start does not fight, it still loses Player 1's Start.
        const bool firstFights[2] = {true, false};
        plan = input::StartFightPlan(firstFights, first, chordFirst, given, versus, true);
        CHECK(plan.clear[0] && plan.clear[1] && plan.pauseSide == 0);
        // And it never pauses on its own, nor loses Start when Player 1's Start is the game's.
        const bool secondChord[2] = {false, true};
        plan = input::StartFightPlan(second, first, secondChord, given, versus, true);
        CHECK(!plan.clear[0] && !plan.clear[1] && plan.pauseSide == -1);
    }
    return 0;
}
