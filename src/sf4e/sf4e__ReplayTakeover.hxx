#pragma once
// Replay takeover in the game (common/ReplayTakeover.hxx, docs/design/REPLAY_TAKEOVER.md).
// Taking over saves the battle (fSystem::SaveState, which keeps the recorder);
// the recorder plays one more update, so the battle is drawn on the frame
// taken over (takeover::Opening), then stops, so its recorded words no longer
// land over what the battle reads; from then on the battle reads both sides
// from here (fSystem::ReadButtons): the player's own controller for the
// fighter taken, and the recording or the dummy for the other. Retry loads the
// save and opens the same way; Back to the replay loads it and leaves the
// recorder playing. Everything here is the game thread's.
#include <cstdint>
#include <optional>

#include "../common/ReplayTransport.hxx"
#include "sf4e__Pad.hxx"

namespace Dimps { namespace Game { namespace Battle { struct System; } } }
namespace sf4e { namespace replay { struct Recorder; } }

namespace sf4e { namespace replaytakeover {
// A step the replay cadence took (ReplayTransport.hxx: FateOf, StepOf), acted
// on before the next battle update if it still applies then (takeover::Applies).
void Ask(takeover::Step step);
// Before each offline battle update, from replayplayback::BeforeUpdate: acts
// on the steps asked for and plays the takeover's frame. The count of steps
// that could not act (no fight any more, no recording to follow, a battle
// that would not save), which the strip answers as refused.
std::uint32_t BeforeUpdate(Dimps::Game::Battle::System* system);

// What the battle reads for a side (0 or 1) during a takeover; none outside
// one, when the side reads its native pad. The fighter taken reads the
// player's own controller: the game's Player 1 words on `pad`, where Ember
// keeps the selected device outside a match (input::AssignToSide), mapped
// through the fight tables while the takeover plays (PadBindingRecords.hxx:
// FightMappingLoan), and read as a match reads it, so the self-test may play
// it (selftest::MatchInput). The other fighter reads the recording's word or
// the dummy's, the same in both.
std::optional<Pad::SideRead> ReadFor(int side, Pad::System& pad);

takeover::Phase GetPhase();
takeover::Plan GetPlan();
// The replay's frame the battle stands at as the recorder's cursor counts it,
// the next record to play, with `simulated` the battle's frames simulated now:
// the recorder's own cursor, or during a takeover the one it was taken at plus
// the frames simulated since. Held frames (a pause menu) do not count.
std::uint32_t Cursor(const sf4e::replay::Recorder& recorder, int simulated);
// The record the battle update under way plays during a takeover: what the
// fighter taken would have done there is the recording's at it.
std::uint32_t Frame();
// The count-in (ReplayTakeover.hxx: CountIn): whether it holds the battle on
// the update under way, and its frames left and in all, for the circle.
bool CountingIn();
int CountInLeft();
int CountInTotal();
// The self-test's count-in length in seconds, in place of the player's
// Takeover countdown; -1 gives it back.
void OverrideCountIn(int seconds);
// The battle starts or closes: any takeover ends and its save is given back,
// freed while the engine is alive and only its records once it is gone.
void End(bool engineAlive);
} }
