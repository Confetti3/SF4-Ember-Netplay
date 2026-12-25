#pragma once
#include "../common/MenuInputCapture.hxx"

namespace Dimps { namespace Pad { struct System; } }
namespace sf4e {
namespace NetplayFacade { struct RuntimeSnapshot; }
// Start that carries an attack in Ember's layout (gamepads::StartFights), as
// the game's pad update meets it (common/StartFight.hxx). Game thread.
namespace StartFight {
// The pad (type, index) presses a Start that is the fight's over a room's
// match, so it may open no Ember menu; shown, the menu still closes on it.
bool HoldsStart(const NetplayFacade::RuntimeSnapshot& snapshot, int type, int index);
// After the gate (input::GatePad), in a fight: each side's Start that fights
// is taken from its menu caches, and its Select then Start pauses where the
// gate gives the game Start (input::StartFightPlan). Owns both sides' chords.
// trainingHold: Training's Start held to the game's pause this update; the
// press reaches the side holding the snapshot's pad (Player 1's if none does).
void AfterGate(Dimps::Pad::System& system, const input::PadGate& gate, const NetplayFacade::RuntimeSnapshot& snapshot, bool trainingHold);
}
}
