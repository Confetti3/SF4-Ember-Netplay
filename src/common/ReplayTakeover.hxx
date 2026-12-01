#pragma once
// Replay takeover (docs/design/REPLAY_TAKEOVER.md): a player takes one fighter
// of a replay the game plays and plays on from that moment, while the other
// fighter follows the replay or stands in as a training dummy. A takeover
// lasts until its round is over; Retry goes back to the moment it began, and
// Back to the replay plays on from there as recorded. This is the model, every
// game's: its phases, what the other fighter does and the word it reads, and
// the machine that moves a takeover through its phases (Machine) over what a
// game does for it (Port). The commands that drive it are the replay
// controls' (ReplayTransport.hxx: StepOf). SF4's adapter runs it in the game
// (sf4e__ReplayTakeover, over SF4's replay format:
// sf4e__ReplayTakeoverRecording.hxx), and SFV Ember's playback over its own
// (core/PlaybackTakeover); ReplayTakeoverTest covers it.
#include <cstdint>

namespace sf4e { namespace takeover {

// What the fighter the player did not take does: what the replay recorded,
// or a dummy that stands, blocks standing or blocks crouching.
enum class Other : std::uint8_t { FollowReplay, Stand, Block, LowBlock };
constexpr int OtherCount = 4;
inline Other NextOther(Other other) { return static_cast<Other>((static_cast<int>(other) + 1) % OtherCount); }

// Off: the replay plays as recorded. Playing: the player has a fighter.
// RoundOver: the round ended under a takeover and the battle is held there,
// waiting for Retry or Back to the replay.
enum class Phase : std::uint8_t { Off, Playing, RoundOver };
struct Plan {
	int side = 0;
	Other other = Other::FollowReplay;
};
// What a takeover command does (ReplayTransport.hxx: StepOf), decided in the
// phase the command was taken in.
enum class Step : std::uint8_t { TakePlayer1, TakePlayer2, Retry, BackToReplay, CycleOther };
// Whether a step still applies in the phase it is acted on: one taken with
// another in the same batch may find the phase changed (two takes at once
// take one fighter; a Retry after Back to the replay has nothing to retry).
inline bool Applies(Step step, Phase phase) {
	switch (step) {
	case Step::TakePlayer1: case Step::TakePlayer2: return phase == Phase::Off;
	case Step::Retry: case Step::BackToReplay: return phase != Phase::Off;
	case Step::CycleOther: return true;
	}
	return false;
}

// A game's direction bits in the word its battle reads, the screen's.
struct DirectionBits { unsigned left = 0, right = 0, down = 0; };
// The word the battle reads for the fighter the player did not take, in a
// game's own bits: `followed`, the word the replay recorded for it, while it
// follows the replay; else the dummy's, which blocks by holding away from the
// player's fighter (right while it stands to the right).
inline unsigned OtherWord(Other other, unsigned followed, bool otherOnRight, const DirectionBits& bits) {
	const unsigned away = otherOnRight ? bits.right : bits.left;
	switch (other) {
	case Other::FollowReplay: return followed;
	case Other::Stand: return 0;
	case Other::Block: return away;
	case Other::LowBlock: return away | bits.down;
	}
	return 0;
}

// What a game does for a takeover (Machine).
class Port {
public:
	virtual ~Port() = default;
	// Keep the moment the game stands at, for a takeover of `side` to begin
	// there; false when none can begin now (outside the fight, nothing to
	// follow, a state that would not keep), and the take is refused.
	virtual bool Keep(int side) = 0;
	// Put the kept moment back (Retry, Back to the replay); false when it
	// could not be: the takeover is over, and the battle is the game's to deal
	// with.
	virtual bool PutBack() = 0;
	// After each move (a take, a Retry, a Back, the round's end, a moment that
	// could not be put back), the phase the takeover is in now, also when it
	// was in it already (a Retry while playing): what the game does there.
	virtual void Entered(Phase phase) = 0;
};

// A takeover's phase and plan, moved by the steps of its commands and by the
// round's end, over a game's Port. Every game's takeover runs this one.
class Machine {
public:
	// What a step did.
	enum class Acted : std::uint8_t {
		None,    // it no longer applies (Applies), or it changed the other fighter only
		Took,    // a takeover began at the moment kept
		PutBack, // the moment kept is back (Retry, Back to the replay)
		Lost,    // the moment kept could not be put back: the takeover is over
		Refused, // a take where none can begin now
	};

	Phase GetPhase() const { return phase_; }
	// A player has a fighter: a takeover plays, or holds its round's end.
	bool Taken() const { return phase_ != Phase::Off; }
	const Plan& GetPlan() const { return plan_; }

	// A step acts now, if it still applies in the phase it is acted on.
	Acted Act(Step step, Port& port) {
		if (!Applies(step, phase_)) return Acted::None;
		switch (step) {
		case Step::TakePlayer1:
		case Step::TakePlayer2: {
			const int side = step == Step::TakePlayer1 ? 0 : 1;
			if (!port.Keep(side)) return Acted::Refused;
			plan_.side = side;
			Enter(Phase::Playing, port);
			return Acted::Took;
		}
		case Step::Retry:
		case Step::BackToReplay:
			if (!port.PutBack()) {
				Enter(Phase::Off, port);
				return Acted::Lost;
			}
			Enter(step == Step::Retry ? Phase::Playing : Phase::Off, port);
			return Acted::PutBack;
		case Step::CycleOther:
			plan_.other = NextOther(plan_.other);
			return Acted::None;
		}
		return Acted::None;
	}
	// While a takeover plays, whether the battle still reads the players'
	// inputs: once it does not (a knockout, the time) the round is over, and
	// the battle holds there (RoundOver) until Retry or Back to the replay.
	// True when it ends now.
	bool EndRound(bool fight, Port& port) {
		if (phase_ != Phase::Playing || fight) return false;
		Enter(Phase::RoundOver, port);
		return true;
	}
	// The battle or the playback ends: no takeover. The plan stays, and the
	// port is not called: what the game gives back then is its own.
	void End() { phase_ = Phase::Off; }

private:
	void Enter(Phase phase, Port& port) {
		phase_ = phase;
		port.Entered(phase);
	}
	Phase phase_ = Phase::Off;
	Plan plan_;
};

} }
