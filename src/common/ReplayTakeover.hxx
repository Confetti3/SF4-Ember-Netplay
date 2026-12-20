#pragma once
// Replay takeover (docs/design/REPLAY_TAKEOVER.md): a player takes one fighter
// of a replay the game plays and plays on from that moment, while the other
// fighter follows the replay or stands in as a training dummy. A takeover
// lasts until its round is over; Retry goes back to the moment it began, and
// Back to the replay plays on from there as recorded. This is the model: its
// phases, what the other fighter does, and a round's recording frame by frame.
// The commands that drive it are the replay controls' (ReplayTransport.hxx:
// StepOf); sf4e__ReplayTakeover runs it in the game; ReplayTakeoverTest covers it.
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <vector>

#include "ReplayInputs.hxx"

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
// Battle flows (Dimps::Game::Battle::System::BattleFlow) the replay code
// reads; sf4e__ReplayPlayback.cxx checks they agree. kFlowNone is no flow, from
// System::restart (requestRoundStart) to the round's start.
constexpr int kFlowNone = -1, kFlowReady = 1, kFlowFight = 2, kFlowBattleStart = 10, kFlowMatchStart = 12, kFlowRoundStart = 14;
// Whether the battle is setting a round up: no flow, the battle's, the
// match's or the round's start, or the round's call, where the recorder
// starts playing the round (Flow::StartReplayForRound). A takeover's round is
// in the fight or held at its finish, never in one of these.
inline bool RoundSetUp(int flow) {
	return flow == kFlowNone || flow == kFlowBattleStart || flow == kFlowMatchStart || flow == kFlowRoundStart || flow == kFlowReady;
}
// The phase a takeover goes on in before a battle update, from the one it is
// in, whether the battle is in its fight, and the battle's flow. A takeover's
// round ends at its knockout or time and is held there. A round set up under
// a takeover ends it: the game's own Restart from the replay's pause menu
// starts the replay over without the battle start that ends one, and the new
// round plays as recorded.
inline Phase PhaseBefore(Phase phase, bool fight, int flow) {
	if (phase == Phase::Off || RoundSetUp(flow)) return Phase::Off;
	return phase == Phase::Playing && !fight ? Phase::RoundOver : phase;
}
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

// The count-in (the Replay tab's Takeover countdown): before the player's
// fighter moves, on a take and on every Retry, the fight holds on the frame
// taken over while a circle fills, as SF6 counts in a recording. Its length is
// the player's choice of these seconds (0 is Off), kept in training.json.
constexpr int kCountInChoices[] = {0, 1, 3, 5};
constexpr int kCountInDefault = 1, kCountInFrames = 60;
inline bool ValidCountIn(int seconds) {
	return std::find(std::begin(kCountInChoices), std::end(kCountInChoices), seconds) != std::end(kCountInChoices);
}
inline int CountInOrDefault(int seconds) { return ValidCountIn(seconds) ? seconds : kCountInDefault; }
// The choice `step` from `seconds` (Left -1, Right and A +1), round the list.
inline int StepCountIn(int seconds, int step) {
	constexpr int count = static_cast<int>(std::size(kCountInChoices));
	const int at = static_cast<int>(std::find(std::begin(kCountInChoices), std::end(kCountInChoices), CountInOrDefault(seconds)) - std::begin(kCountInChoices));
	return kCountInChoices[(at + (step < 0 ? count - 1 : 1)) % count];
}
// The count-in's frames left, counted by the battle updates it holds. A take
// and a Retry start it (a Retry during one starts it again); Back to the
// replay ends it, and so does the takeover ending. A held update the pause
// menu or the panel covers does not count.
class CountIn {
public:
	void Start(int seconds) { total_ = left_ = ValidCountIn(seconds) ? seconds * kCountInFrames : 0; }
	void Cancel() { total_ = left_ = 0; }
	void After(Step step, int seconds) {
		if (step == Step::TakePlayer1 || step == Step::TakePlayer2 || step == Step::Retry) Start(seconds);
		else if (step == Step::BackToReplay) Cancel();
	}
	// One battle update: whether it is held. The last held one counts the last
	// frame, so the update after it plays.
	bool Tick(bool paused) {
		if (left_ == 0) return false;
		if (!paused) --left_;
		return true;
	}
	bool Active() const { return left_ > 0; }
	int Left() const { return left_; }
	int Total() const { return total_; }
private:
	int left_ = 0, total_ = 0;
};
// How a take or a Retry opens. The battle stands on the save of the moment
// taken (a Retry loads it), but the game draws a battle only as an update
// simulates it, and a load under the freeze bit is neither drawn nor exact.
// So the update after a take or a Retry plays the frame with the recorder
// still playing, as the replay did (Settle): the battle is drawn there, the
// same for the take and every Retry. The recorder stops before the next
// update (TakeStop), where the count-in holds that frame and then the player
// plays. Back to the replay and the takeover's end drop an opening under way.
class Opening {
public:
	void After(Step step) {
		if (step == Step::TakePlayer1 || step == Step::TakePlayer2 || step == Step::Retry) settle_ = true;
		else if (step == Step::BackToReplay) Cancel();
	}
	void Cancel() { settle_ = stopDue_ = false; }
	// Before an update in the Playing phase: whether it is the one that settles.
	bool Settle() {
		if (!settle_) return false;
		settle_ = false; stopDue_ = true;
		return true;
	}
	// Before the next update, first: whether the recorder stops now.
	bool TakeStop() {
		const bool due = stopDue_;
		stopDue_ = false;
		return due;
	}
	// The update under way settles: the battle reads the recorder's words, not the player's.
	bool Settling() const { return stopDue_; }
private:
	bool settle_ = false, stopDue_ = false;
};
// What the replay was doing when a take was made, for Back to the replay to
// put back: paused or playing, and the speed (the transport's divisor). A take
// from a paused replay goes back to it paused, at the frame taken. Only Back
// restores it: the game's own Restart plays the round again from the start.
class Resume {
public:
	struct State { bool paused = false; int divisor = 1; };
	void Remember(State state) { saved_ = state; back_ = false; }
	void BackToReplay() { back_ = true; }
	// The takeover is over: whether Back ended it, and then the state to put back.
	bool Restore(State& out) {
		const bool back = back_;
		back_ = false;
		out = saved_;
		return back;
	}
private:
	State saved_;
	bool back_ = false;
};
// The whole seconds the circle shows: 3, 2, 1 for a count of three.
inline int SecondsLeft(int framesLeft) { return (framesLeft + kCountInFrames - 1) / kCountInFrames; }
// How full the circle is, 0 as it starts and 1 as play starts.
inline float CountInFilled(int framesLeft, int framesTotal) {
	return framesTotal <= 0 ? 1.f : 1.f - static_cast<float>(framesLeft) / static_cast<float>(framesTotal);
}

// One round's recorded inputs, frame by frame (ReplayInputs::ReadStream).
class Recording {
public:
	Recording() = default;
	explicit Recording(const replayinputs::Round& round) : runs_(round.runs) {
		std::uint32_t start = 0;
		for (const auto& run : runs_) { starts_.push_back(start); start += run.frames; }
		frames_ = start;
	}
	std::uint32_t Frames() const { return frames_; }
	// The recorded bits of `side` on `frame`; nothing past the round's end.
	std::uint16_t At(int side, std::uint32_t frame) const {
		if (frame >= frames_ || side < 0 || side > 1) return 0;
		const auto at = std::upper_bound(starts_.begin(), starts_.end(), frame) - starts_.begin() - 1;
		return runs_[static_cast<std::size_t>(at)].inputs[side];
	}
private:
	std::vector<replayinputs::Run> runs_;
	std::vector<std::uint32_t> starts_;
	std::uint32_t frames_ = 0;
};

// What one battle frame of a takeover knows besides the plan: both sides'
// recorded bits for the frame, whether the recording has run out (the round
// goes on past the frames the replay recorded of it), and whether the other
// fighter stands to the right of the player's.
struct FrameFeed {
	std::uint16_t recorded[2] = {0, 0};
	bool recordingOver = false;
	bool otherOnRight = false;
};
// The pad word the battle reads for the fighter the player did not take. A
// dummy blocks by holding away from the player's fighter: Right while it
// stands to the right. Directions are the screen's, as the pad word's are.
// A fighter that follows the replay has nothing left to play once the
// recording runs out, which a takeover that keeps the round going longer
// than the replay did soon reaches: it blocks from then on rather than stand
// still.
inline unsigned OtherWord(const Plan& plan, const FrameFeed& feed) {
	const unsigned away = feed.otherOnRight ? replayinputs::Right : replayinputs::Left;
	switch (plan.other) {
	case Other::FollowReplay: return feed.recordingOver ? away : replayinputs::PadWord(feed.recorded[plan.side == 0 ? 1 : 0]);
	case Other::Stand: return 0;
	case Other::Block: return away;
	case Other::LowBlock: return away | replayinputs::Down;
	}
	return 0;
}

} }
