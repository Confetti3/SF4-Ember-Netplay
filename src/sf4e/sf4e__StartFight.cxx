#include "sf4e__StartFight.hxx"
#include "../Dimps/Dimps__Pad.hxx"
#include "../common/BattlePause.hxx"
#include "../common/StartFight.hxx"
#include "sf4e__Game__Battle__System.hxx"
#include "sf4e__InputDevices.hxx"
#include "sf4e__NetplayFacade.hxx"
#include "sf4e__Overlay.hxx"
#include "sf4e__ReplayPlayback.hxx"

namespace sf4e { namespace StartFight {
namespace {
using rSystem = Dimps::Pad::System;
bool Fights(const NetplayFacade::RuntimeSnapshot& snapshot, int type, int index) {
    return type == input::PadXInput && index >= 0 && index < 4 && snapshot.startFights[static_cast<unsigned>(index)];
}
}
bool HoldsStart(const NetplayFacade::RuntimeSnapshot& snapshot, int type, int index) {
    return input::StartFightsMatch(snapshot.menuContext, Fights(snapshot, type, index), Overlay::CapturesMenuInput());
}
void AfterGate(rSystem& system, const input::PadGate& gate, const NetplayFacade::RuntimeSnapshot& snapshot, bool trainingHold) {
    if (!battlePause.InBattle()) return;
    static input::SystemChord chords[2];
    bool fights[2]{}, assigned[2]{}, chord[2]{};
    int holdSide = trainingHold ? 0 : -1;
    bool holdFound = false;
    for (int side = 0; side < 2; ++side) {
        assigned[side] = input::SideAssigned(side);
        const int type = (system.*rSystem::publicMethods.GetDeviceTypeForPlayer)(side), index = (system.*rSystem::publicMethods.GetDeviceIndexForPlayer)(side);
        fights[side] = Fights(snapshot, type, index);
        if (trainingHold && !holdFound && type == snapshot.inputDevice.type && index == snapshot.inputDevice.index) { holdSide = side; holdFound = true; }
        unsigned held = 0, physical = 0;
        if (!fights[side] || !Dimps::Pad::ReadController(type, index, held, &physical)) physical = 0;
        chord[side] = chords[side].Update(physical);
    }
    const bool drives = Game::Battle::System::simGate.LocalControllerOwnsBattle(Game::Battle::System::ggpo != nullptr) &&
        !battlePause.Paused() && !replayplayback::GetView().playback;
    input::StartFightCaches(&system, input::StartFightPlan(fights, assigned, chord, gate, snapshot.menuContext, drives, holdSide));
}
} }
