#pragma once
// Start carrying an attack in fights (gamepads::StartFights): over a room's
// match it asks for no Ember menu, and in an offline fight it never pauses,
// while Select held then Start does. sf4e::StartFight applies it each pad update.
#include "MenuInputCapture.hxx"
#include "SystemChord.hxx"
#include <cstdint>
#include <cstring>

namespace sf4e { namespace input {
// Over a room's match: a Start that carries an attack (gamepads::StartFights)
// is the fight's in a Practice match, so StartPress may not take it, unless
// Ember's menu is shown over it (menuShown), where Start still closes the menu.
inline bool StartFightsMatch(MenuContext context, bool startFights, bool menuShown) {
    return context == MenuContext::PracticeMatch && startFights && !menuShown;
}
// Start's bit in the menu table, 0x1000: the game's caches at +0x18 (held),
// +0x1c (rising), +0x20 (falling) and +0x24 (repeat) of each side (stride
// 0x50) read the menu table, where Start stays 0x1000 whatever the fight
// table gives it, and the native pause opens on a rising 0x1000. +0x28 reads
// the fight table and is never touched here.
constexpr std::uint32_t NativePause = NativeCacheStart;
// What a fight's pad update does with Start on a side whose Start carries an
// attack: clear[side] takes 0x1000 from that side's menu caches, so the
// attack never pauses, and pauseSide (-1 for none) gets the chord's pause.
struct StartFightSides { bool clear[2] = {false, false}; int pauseSide = -1; };
// In a fight, after the gate (GatePad): fights[side] is a side whose Start
// carries an attack, chords[side] a side whose SystemChord went down, and
// assigned[side] a side the game holds a device for (input::SideAssigned).
// A side without one reads every pad, the other player's included, and still
// names a device it once held: it gets no chord of its own, and it loses
// 0x1000 whenever an assigned side does. drives: the pad drives this fight's
// fighter. Where it does not, nothing changes: with a live GGPO session the
// native pause is not the match's, and GGPO reads +0x18; the game's pause
// menu, open, reads the caches; a replay in the Battle Log, exported or not,
// keeps Start and Select the game's (ReplayTransport.hxx: PadControls).
// The chord pauses only where the gate gives the game Start this update (its
// menu-table 0x1000, not withheld: behind another window and under Ember's
// menu every button is), and not in offline Training, where that chord is
// Training's. trainingHold: the side whose pad holds Start to the game's pause
// in Training (TrainingPadEvents::startHold, -1 for none), true for the one
// update it fires in: the press the gesture kept from the game reaches that
// side as one rising Start, unless the gate blocks every button. It is the
// pad's own, so it needs no drives.
inline StartFightSides StartFightPlan(const bool (&fights)[2], const bool (&assigned)[2], const bool (&chords)[2], const PadGate& gate, MenuContext context, bool drives, int trainingHold = -1) {
    StartFightSides sides;
    if (context == MenuContext::OfflineTraining && (trainingHold == 0 || trainingHold == 1) && !gate.blocked) sides.pauseSide = trainingHold;
    if (!drives) return sides;
    const bool anyClears = (assigned[0] && fights[0]) || (assigned[1] && fights[1]);
    const bool given = (gate.withheld & NativePause) == 0 && context != MenuContext::OfflineTraining;
    for (int side = 1; side >= 0; --side) {
        sides.clear[side] = assigned[side] ? fights[side] : anyClears;
        if (given && assigned[side] && fights[side] && chords[side]) sides.pauseSide = side;
    }
    return sides;
}
inline void StartFightCaches(void* system, const StartFightSides& sides) {
    auto* bytes=static_cast<unsigned char*>(system);
    const auto change=[&](unsigned side,unsigned cache,bool set) {
        auto* address=bytes+0x18+side*0x50+cache*sizeof(std::uint32_t);
        std::uint32_t value;std::memcpy(&value,address,sizeof(value));
        value=set?value|NativePause:value&~NativePause;
        std::memcpy(address,&value,sizeof(value));
    };
    for(unsigned side=0;side<2;++side) if(sides.clear[side]) for(unsigned cache=0;cache<4;++cache) change(side,cache,false);
    if(sides.pauseSide==0||sides.pauseSide==1) change(static_cast<unsigned>(sides.pauseSide),1,true);
}
} }
