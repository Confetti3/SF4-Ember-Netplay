// The replay controls' rules (common/ReplayTransport.hxx): the cadence at
// each speed, pause and step, the game's own Select opening the side picker
// (and folded into the speed where Ember's controls resume), the round reset, when the controls may act, the meter fed only on frames
// that moved on, and the pad and keyboard mappings.

#include "../common/ReplayTransport.hxx"

#include <cstring>
#include <initializer_list>
#include <utility>
#include <vector>

#include "test_support.hxx"

using namespace sf4e::replaytransport;
namespace xinput = sf4e::input::xinput;

namespace {

// Releases (calls that play a frame) in `calls` cadence calls.
int Releases(Transport& transport, int calls) {
	int released = 0;
	for (int i = 0; i < calls; i++) if (!transport.Hold()) released++;
	return released;
}

void TestCadence() {
	Transport t;
	CHECK(!t.Paused() && t.Divisor() == 1);
	CHECK(Releases(t, 240) == 240);
	t.Apply(Command::Slower);
	CHECK(t.Divisor() == 2);
	// Half speed is the game's own: release, hold, release, hold.
	for (int i = 0; i < 8; i++) CHECK(t.Hold() == (i % 2 == 1));
	CHECK(Releases(t, 240) == 120);
	t.Apply(Command::Slower);
	CHECK(t.Divisor() == 4);
	for (int i = 0; i < 8; i++) CHECK(t.Hold() == (i % 4 != 0));
	CHECK(Releases(t, 240) == 60);
	t.Apply(Command::Slower);
	CHECK(t.Divisor() == 4);
	// A change of speed releases on the very next call.
	t.Hold();
	t.Apply(Command::Faster);
	CHECK(t.Divisor() == 2 && !t.Hold() && t.Hold());
	t.Apply(Command::Faster);
	CHECK(t.Divisor() == 1);
	t.Apply(Command::Faster);
	CHECK(t.Divisor() == 1);
	// LB cycles 1x, 1/2, 1/4 and back.
	t.Apply(Command::CycleSpeed); CHECK(t.Divisor() == 2);
	t.Apply(Command::CycleSpeed); CHECK(t.Divisor() == 4);
	t.Apply(Command::CycleSpeed); CHECK(t.Divisor() == 1);
}

void TestPauseAndStep() {
	Transport t;
	t.Apply(Command::TogglePause);
	CHECK(t.Paused() && Releases(t, 240) == 0);
	// Each step plays exactly one frame, and only once.
	t.Apply(Command::Step);
	CHECK(!t.Hold() && t.Hold() && t.Hold());
	t.Apply(Command::Step); t.Apply(Command::Step); t.Apply(Command::Step);
	CHECK(t.Steps() == 3 && Releases(t, 10) == 3 && t.Steps() == 0);
	// Steps wait in a bounded queue.
	for (unsigned i = 0; i < kMostSteps + 10; i++) t.Apply(Command::Step);
	CHECK(t.Steps() == kMostSteps && Releases(t, 100) == static_cast<int>(kMostSteps));
	// A speed change while paused stays paused.
	t.Apply(Command::Slower);
	CHECK(t.Paused() && t.Divisor() == 2 && Releases(t, 20) == 0);
	// Resuming drops waiting steps and plays the next call.
	t.Apply(Command::Step); t.Apply(Command::Step);
	t.Apply(Command::TogglePause);
	CHECK(!t.Paused() && t.Steps() == 0 && !t.Hold() && t.Hold());
	// Step while playing pauses without playing a frame.
	Transport playing;
	playing.Apply(Command::Step);
	CHECK(playing.Paused() && playing.Steps() == 0 && playing.Hold());
	// Meter and Inputs leave the transport alone.
	playing.Apply(Command::Meter); playing.Apply(Command::Inputs);
	CHECK(playing.Paused() && playing.Divisor() == 1);
	for (Command command : {Command::TogglePause, Command::Step, Command::Slower, Command::Faster, Command::CycleSpeed}) CHECK(KindOf(command) == Kind::Transport);
	CHECK(KindOf(Command::Meter) == Kind::Layer && KindOf(Command::Inputs) == Kind::Layer);
	for (Command command : {Command::TakeoverPrimary, Command::TakeoverSecondary, Command::TakeoverOther}) CHECK(KindOf(command) == Kind::Takeover);
}

void TestNativeSelectFolds() {
	Transport t;
	// Nothing changed from what was written: nothing to fold.
	t.FoldNative(false);
	CHECK(t.Divisor() == 1 && !t.SlowFlag());
	// Select at 1x: the game set its flag, which is a request for 1/2.
	t.FoldNative(true);
	CHECK(t.Divisor() == 2 && t.SlowFlag());
	// Ember goes to 1/4; the flag it writes stays set and is not a press.
	t.Apply(Command::Slower);
	CHECK(t.SlowFlag());
	t.FoldNative(true);
	CHECK(t.Divisor() == 4);
	// Select at 1/4: the game cleared its flag, a request for 1x.
	t.FoldNative(false);
	CHECK(t.Divisor() == 1 && !t.SlowFlag());
	// Ember's own speed change is not undone by the flag it wrote last.
	t.Apply(Command::Slower);
	t.FoldNative(false);
	CHECK(t.Divisor() == 2 && t.SlowFlag());
	// Ember cleared the flag (a new round, an export): no press either.
	t.Reset(); t.Wrote(false);
	t.FoldNative(false);
	CHECK(t.Divisor() == 1);
	// A reset keeps what the flag holds: a flag Ember left set is not a press.
	t.Apply(Command::CycleSpeed);
	CHECK(t.SlowFlag());
	t.Reset();
	t.FoldNative(true);
	CHECK(t.Divisor() == 1 && !t.SlowFlag());
	// Folding pauses nothing.
	t.Apply(Command::TogglePause);
	t.FoldNative(true);
	CHECK(t.Paused() && t.Divisor() == 2);
}

void TestRoundReset() {
	Transport t;
	t.Apply(Command::TogglePause); t.Apply(Command::Slower); t.Apply(Command::Slower); t.Apply(Command::Step);
	t.Reset();
	CHECK(!t.Paused() && t.Divisor() == 1 && t.Steps() == 0 && !t.Hold());
	CHECK(RoundBoundary(kFlowRoundStart) && RoundBoundary(kFlowReady) && !RoundBoundary(kFlowFight));
	// The knockout, the round's end and the result are not round starts.
	for (int flow : {3, 4, 5, 6, 15}) CHECK(!RoundBoundary(flow));
}

Context Replay() {
	Context c;
	c.recorderMode = kRecorderPlaying; c.fight = true;
	return c;
}

void TestGuard() {
	CHECK(Decide(Replay()) == Route::Transport);
	CHECK(Playback(Replay()));
	// Netplay, recording (Versus, netplay), stopped and Training: the game's own.
	Context c = Replay(); c.netplay = true;
	CHECK(Decide(c) == Route::Original && !Playback(c));
	c = Replay(); c.recorderMode = 2;
	CHECK(Decide(c) == Route::Original && !Playback(c));
	c = Replay(); c.recorderMode = 0;
	CHECK(Decide(c) == Route::Original);
	c = Replay(); c.training = true;
	CHECK(Decide(c) == Route::Original && !Playback(c));
	// Out of the fight (the intro, the knockout, the round's end): the game's
	// cadence, which clears the freeze bit, so they play at 1x.
	c = Replay(); c.fight = false;
	CHECK(Decide(c) == Route::Original && Playback(c));
	// Under the pause menu.
	c = Replay(); c.pauseMenu = true;
	CHECK(Decide(c) == Route::Original);
	// An export: the game's cadence at 1x, in the fight and out of it.
	c = Replay(); c.exporting = true;
	CHECK(Decide(c) == Route::FullSpeed);
	c.fight = false;
	CHECK(Decide(c) == Route::FullSpeed);
	// An export flag never touches netplay.
	c.netplay = true;
	CHECK(Decide(c) == Route::Original);
	// A takeover: its own route in the fight and after its round, and still a
	// playback though the recorder is stopped; an export is never taken over.
	c = Replay(); c.recorderMode = 0; c.takeover = sf4e::takeover::Phase::Playing;
	CHECK(Decide(c) == Route::Takeover && Playback(c));
	c.takeover = sf4e::takeover::Phase::RoundOver; c.fight = false;
	CHECK(Decide(c) == Route::Takeover);
	c.pauseMenu = true;
	CHECK(Decide(c) == Route::Takeover);
	c.netplay = true;
	CHECK(Decide(c) == Route::Original && !Playback(c));
}

void TestFate() {
	const Command transport[] = {Command::TogglePause, Command::Step, Command::Slower, Command::Faster, Command::CycleSpeed, Command::StepBack,
		Command::ToStart, Command::ToEnd, Command::PreviousRound, Command::NextRound};
	const Command takeovers[] = {Command::TakeoverPrimary, Command::TakeoverSecondary, Command::TakeoverOther};
	const Context replay = Replay();
	for (Command command : transport) {
		CHECK(FateOf(command, Route::Transport, replay) == Fate::Take);
		CHECK(FateOf(command, Route::Original, replay) == Fate::Refuse);
		// Taking over, the transport stands down without a word.
		CHECK(FateOf(command, Route::Takeover, replay) == Fate::Drop);
	}
	for (Command command : takeovers) {
		CHECK(FateOf(command, Route::Transport, replay) == Fate::Take);
		CHECK(FateOf(command, Route::Takeover, replay) == Fate::Take);
		CHECK(FateOf(command, Route::Original, replay) == Fate::Refuse);
	}
	// The layers show or hide anywhere in the playback.
	for (Command command : {Command::Meter, Command::Inputs, Command::HideBar})
		for (Route route : {Route::Transport, Route::Takeover, Route::Original}) CHECK(FateOf(command, route, replay) == Fate::Take);
	// An export and the pause menu keep every key.
	Context busy = replay; busy.exporting = true;
	CHECK(FateOf(Command::TakeoverPrimary, Route::FullSpeed, busy) == Fate::Drop && FateOf(Command::Meter, Route::FullSpeed, busy) == Fate::Drop);
	busy = replay; busy.pauseMenu = true;
	CHECK(FateOf(Command::TakeoverPrimary, Route::Takeover, busy) == Fate::Drop);
}

void TestTakeoverSteps() {
	using sf4e::takeover::Phase;
	using sf4e::takeover::Step;
	CHECK(StepOf(Command::TakeoverPrimary, Phase::Off) == Step::TakePlayer1);
	CHECK(StepOf(Command::TakeoverSecondary, Phase::Off) == Step::TakePlayer2);
	// Taking over, the same commands retry and go back, in the fight and after it.
	for (Phase phase : {Phase::Playing, Phase::RoundOver}) {
		CHECK(StepOf(Command::TakeoverPrimary, phase) == Step::Retry);
		CHECK(StepOf(Command::TakeoverSecondary, phase) == Step::BackToReplay);
	}
	for (Phase phase : {Phase::Off, Phase::Playing, Phase::RoundOver}) CHECK(StepOf(Command::TakeoverOther, phase) == Step::CycleOther);
}

void TestAdvanceGate() {
	AdvanceGate gate;
	CHECK(gate.Advanced(100));
	CHECK(!gate.Advanced(100) && !gate.Advanced(100));
	CHECK(gate.Advanced(101));
	CHECK(gate.Advanced(0xFFFF) && gate.Advanced(0));
	gate.Reset();
	CHECK(gate.Advanced(0));
}

// The battle's frame counter moves only on a call that released; the meter
// is fed once per outer frame through the gate. It must see every frame
// that moved on, once, and each one after the last, at every speed and
// through pause and steps.
void TestMeterFedOnlyOnAdvance() {
	Transport t;
	AdvanceGate gate;
	std::uint16_t frame = 500;
	int fed = 0, advanced = 0;
	std::uint16_t last = frame;
	bool any = false;
	const auto outerFrame = [&] {
		if (!t.Hold()) { ++frame; ++advanced; }
		if (gate.Advanced(frame)) {
			if (any) CHECK(static_cast<std::uint16_t>(frame - last) == 1);
			any = true; last = frame; ++fed;
		}
	};
	gate.Advanced(frame); // the frame the meter already shows
	for (int i = 0; i < 60; i++) outerFrame();
	t.Apply(Command::Slower); t.Apply(Command::Slower);
	for (int i = 0; i < 60; i++) outerFrame();
	t.Apply(Command::TogglePause);
	for (int i = 0; i < 60; i++) outerFrame();
	for (int i = 0; i < 5; i++) { t.Apply(Command::Step); outerFrame(); outerFrame(); outerFrame(); }
	t.Apply(Command::TogglePause); t.Apply(Command::Faster);
	for (int i = 0; i < 60; i++) outerFrame();
	CHECK(fed == advanced && advanced == 60 + 15 + 0 + 5 + 30);
}

// One battle update, in the order the game runs its tasks: SYS MAIN runs the
// cadence, which holds or releases; CMD POST moves the recorder's cursor on
// a released frame; then Ember observes. What it observes is the cursor and
// the frame that update reached, on release, step and pause alike.
void TestObservedAfterUpdate() {
	Transport t;
	AdvanceGate gate;
	const std::uint32_t frames[kRounds] = {900, 900};
	std::uint32_t cursor = 0;
	std::uint16_t simulated = 100;
	gate.Advanced(simulated);
	const auto update = [&] {
		const bool hold = t.Hold();               // SYS MAIN: the cadence
		if (!hold) { ++cursor; ++simulated; }     // CMD POST: the cursor moves
		return ObserveUpdate(gate, 0, cursor, frames, simulated);  // after the update
	};
	for (int i = 0; i < 10; i++) {
		const auto seen = update();
		CHECK(seen.cursor == cursor && seen.advanced && seen.roundFrames[1] == 900);
	}
	t.Apply(Command::TogglePause);
	const std::uint32_t paused = cursor;
	for (int i = 0; i < 10; i++) { const auto seen = update(); CHECK(seen.cursor == paused && !seen.advanced); }
	t.Apply(Command::Step);
	auto seen = update();
	CHECK(seen.cursor == paused + 1 && seen.advanced);
	seen = update();
	CHECK(seen.cursor == paused + 1 && !seen.advanced);
	t.Apply(Command::TogglePause); t.Apply(Command::Slower);
	for (int i = 0; i < 8; i++) { seen = update(); CHECK(seen.cursor == cursor && seen.advanced == (i % 2 == 0)); }
}

// The game's cadence function as the design reads it: with the half speed
// flag set it toggles the freeze bit each call; without, it clears it.
void NativeCadence(unsigned& flags, int slow) {
	if (slow) flags ^= kReplayFreeze;
	else flags &= ~kReplayFreeze;
}

// At 1/2 or 1/4 the pause menu opens and the game's cadence takes over: the
// freeze bit is released on every call of it, the speed asked for is kept,
// and it is written again when Ember's cadence resumes. Select pressed under
// the pause menu stays the game's.
void TestPauseMenuReleasesFreeze() {
	for (const int slower : {1, 2}) {
		Transport t;
		unsigned flags = 0;
		int slow = 0;
		for (int i = 0; i < slower; i++) t.Apply(Command::Slower);
		// Ember's cadence in the fight.
		for (int i = 0; i < 6; i++) {
			t.FoldNative(slow != 0);
			if (t.Hold()) flags |= kReplayFreeze; else flags &= ~kReplayFreeze;
			slow = t.SlowFlag() ? 1 : 0;
		}
		CHECK(slow == 1);
		// The pause menu: the game's cadence, handed back each call.
		flags |= kPauseOrHold;
		for (int i = 0; i < 7; i++) {
			Relinquish(t, slow);
			NativeCadence(flags, slow);
			CHECK((flags & kReplayFreeze) == 0 && slow == 0);
		}
		CHECK(t.Divisor() == (slower == 1 ? 2 : 4));
		// Closed again: Ember's cadence writes the speed back.
		flags &= ~kPauseOrHold;
		t.FoldNative(slow != 0);
		CHECK(t.Divisor() == (slower == 1 ? 2 : 4) && t.SlowFlag());
	}
	// Select under the pause menu sets the game's half speed: it is the game's.
	Transport t;
	int slow = 1;
	Relinquish(t, slow);
	CHECK(slow == 1);
	t.FoldNative(slow != 0);
	CHECK(t.Divisor() == 2);
}

// Commands are the playback session's they were made under: one posted under
// an earlier session, even after it ended, never acts on the next.
void TestSessionQueue() {
	CommandQueue queue;
	queue.Submit(Command::TogglePause, Device::Keyboard, 1);
	queue.Submit(Command::Step, Device::Pad, 1);
	auto taken = queue.Take(1);
	CHECK(taken.size() == 2 && taken[0].command == Command::TogglePause && taken[1].device == Device::Pad);
	// A key pressed over an older snapshot arrives after the next session began.
	queue.Submit(Command::Step, Device::Keyboard, 1);
	queue.Submit(Command::Faster, Device::Keyboard, 2);
	taken = queue.Take(2);
	CHECK(taken.size() == 1 && taken[0].command == Command::Faster);
	CHECK(queue.Take(1).empty());
	for (std::size_t i = 0; i < CommandQueue::kMost + 4; i++) queue.Submit(Command::Step, Device::Pad, 3);
	queue.Clear();
	CHECK(queue.Take(3).empty());
	for (std::size_t i = 0; i < CommandQueue::kMost + 4; i++) queue.Submit(Command::Step, Device::Pad, 3);
	CHECK(queue.Take(3).size() == CommandQueue::kMost);
	// The game's pause menu: what the pad does under it asks for nothing, and
	// once it closes a button held through it needs a fresh press, a held
	// direction included.
	{
		ReplayPad paused;
		Command made[kMostPadCommands];
		const std::uint32_t left = sf4e::input::PhysicalLeft;
		paused.Reset(0);
		CHECK(paused.Sample(left, 0, PadMode::Blocked, made) == 0 && paused.Sample(left | xinput::A, .1, PadMode::Blocked, made) == 0);
		// The menu closes with Left and A still down: nothing, however long they are held.
		for (int i = 0; i < 60; i++) CHECK(paused.Sample(left | xinput::A, .2 + i / 60.0, PadMode::Transport, made) == 0);
		// Let go and pressed again: the press acts.
		CHECK(paused.Sample(0, 2, PadMode::Transport, made) == 0 && paused.Sample(left, 2.1, PadMode::Transport, made) == 1 && made[0] == Command::StepBack);
	}
	// A held direction does not repeat into the next session: the pad starts over.
	ReplayPad pad;
	Command out[kMostPadCommands];
	pad.Reset(0);
	pad.Sample(sf4e::input::PhysicalRight, 0, PadMode::Transport, out);
	pad.Reset(sf4e::input::PhysicalRight);
	for (int i = 0; i < 60; i++) CHECK(pad.Sample(sf4e::input::PhysicalRight, i / 30.0, PadMode::Transport, out) == 0);
}

// The bar as SF6 lays out its replay controls: A pause or play, Left and Right a frame back or on (held, again at
// the menus' pace), LT the start, LB the previous round, RB the next, RT the end, RS hides the bar; Y the speed.
// Back (the game's Select), Start, X, B and Up ask for nothing: the lanes and the other fighter are the Replay tab's.
void TestPad() {
	using sf4e::input::PhysicalLeft; using sf4e::input::PhysicalRight; using sf4e::input::PhysicalUp; using sf4e::input::PhysicalDown;
	ReplayPad pad;
	Command out[kMostPadCommands];
	double now = 0;
	const auto sample = [&](std::uint32_t physical) { now += 1.0 / 60; return pad.Sample(physical, now, PadMode::Transport, out); };
	CHECK(sample(xinput::Start | xinput::View | xinput::X | PhysicalDown) == 0);
	CHECK(sample(0) == 0);
	CHECK(sample(xinput::B) == 0 && sample(0) == 0 && sample(PhysicalUp) == 0 && sample(0) == 0);
	// Presses, not holds.
	CHECK(sample(xinput::A) == 1 && out[0] == Command::TogglePause);
	CHECK(sample(xinput::A) == 0 && sample(0) == 0);
	const std::pair<std::uint32_t, Command> buttons[] = {{xinput::LT, Command::ToStart}, {xinput::LB, Command::PreviousRound}, {xinput::RB, Command::NextRound},
		{xinput::RT, Command::ToEnd}, {xinput::RS, Command::HideBar}, {xinput::Y, Command::CycleSpeed}};
	for (const auto& [button, command] : buttons) {
		CHECK(sample(button) == 1 && out[0] == command);
		for (int i = 0; i < 60; i++) CHECK(sample(button) == 0);
		CHECK(sample(0) == 0);
	}
	// L3 and R3 take a side only in the picker: RS is the bar's.
	CHECK(sample(xinput::LS) == 0 && sample(0) == 0);
	// Left steps back on the press, then again after the menus' delay and at their pace.
	constexpr double delay = sf4e::input::DirectionRepeat::RepeatDelay, every = sf4e::input::DirectionRepeat::RepeatInterval;
	now = 10;
	CHECK(pad.Sample(PhysicalLeft, now, PadMode::Transport, out) == 1 && out[0] == Command::StepBack);
	CHECK(pad.Sample(PhysicalLeft, now + delay / 2, PadMode::Transport, out) == 0);
	CHECK(pad.Sample(PhysicalLeft, now + delay + .001, PadMode::Transport, out) == 1 && out[0] == Command::StepBack);
	CHECK(pad.Sample(PhysicalLeft, now + delay + every / 2, PadMode::Transport, out) == 0);
	CHECK(pad.Sample(PhysicalLeft, now + delay + every + .002, PadMode::Transport, out) == 1);
	// Right steps on, and a diagonal still steps.
	CHECK(pad.Sample(0, 12, PadMode::Transport, out) == 0);
	CHECK(pad.Sample(PhysicalRight, 12.1, PadMode::Transport, out) == 1 && out[0] == Command::Step);
	CHECK(pad.Sample(PhysicalRight | PhysicalDown, 12.2, PadMode::Transport, out) == 0);
	CHECK(pad.Sample(0, 13, PadMode::Transport, out) == 0);
	CHECK(pad.Sample(PhysicalLeft | PhysicalDown, 13.1, PadMode::Transport, out) == 1 && out[0] == Command::StepBack);
	CHECK(pad.Sample(0, 14, PadMode::Transport, out) == 0);
	// Several at once, in the bar's order, then the others.
	CHECK(pad.Sample(xinput::LT | xinput::A | xinput::RT | xinput::Y, 15, PadMode::Transport, out) == 4);
	CHECK(out[0] == Command::ToStart && out[1] == Command::TogglePause && out[2] == Command::ToEnd && out[3] == Command::CycleSpeed);
	// Buttons held when the playback starts are not presses.
	pad.Reset(xinput::A | PhysicalLeft);
	CHECK(pad.Sample(xinput::A | PhysicalLeft, 16, PadMode::Transport, out) == 0 && pad.Sample(xinput::A | PhysicalLeft, 17, PadMode::Transport, out) == 0);
	CHECK(pad.Sample(0, 17.1, PadMode::Transport, out) == 0 && pad.Sample(xinput::A, 17.2, PadMode::Transport, out) == 1);
	// Every control at once fits.
	pad.Reset();
	std::uint32_t every_ = PhysicalLeft | PhysicalRight;
	for (const auto& b : kBarButtons) every_ |= b.button;
	for (const auto& b : kOtherButtons) every_ |= b.button;
	CHECK(pad.Sample(every_, 20, PadMode::Transport, out) == kMostPadCommands);
	// Under the pause menu nothing, and what is held there is no press after.
	CHECK(pad.Sample(0, 21, PadMode::Blocked, out) == 0 && pad.Sample(xinput::A, 21.1, PadMode::Blocked, out) == 0);
	CHECK(pad.Sample(xinput::A, 21.2, PadMode::Transport, out) == 0);
}

// The bar's jumps: a frame back as far as the round's earliest snapshot; the start; the previous round, or this
// round's start when well into it; the next round; the end.
void TestJump() {
	JumpFrom from;
	from.roundFrames[0] = 2698; from.roundFrames[1] = 1778; from.roundFrames[2] = 1200;
	from.earliest[0] = 0; from.earliest[1] = 5;
	from.at = {1, 500};
	JumpGoal goal;
	CHECK(Jump(Command::StepBack, from, goal) && goal.to.round == 1 && goal.to.frame == 499 && !goal.play);
	from.at.frame = 5;
	CHECK(!Jump(Command::StepBack, from, goal));
	from.at.frame = 500;
	CHECK(Jump(Command::ToStart, from, goal) && goal.to.round == 0 && goal.to.frame == 0 && goal.play);
	from.paused = true;
	CHECK(Jump(Command::ToStart, from, goal) && !goal.play);
	from.paused = false;
	// Well into the round, LB goes to its start; near it, to the previous round's.
	CHECK(Jump(Command::PreviousRound, from, goal) && goal.to.round == 1 && goal.to.frame == 5);
	from.at.frame = 5 + kRoundStartReach;
	CHECK(Jump(Command::PreviousRound, from, goal) && goal.to.round == 0 && goal.to.frame == 0);
	// The first round has no earlier one: its start, unless already there.
	from.at = {0, 30};
	CHECK(Jump(Command::PreviousRound, from, goal) && goal.to.round == 0 && goal.to.frame == 0);
	from.at.frame = 0;
	CHECK(!Jump(Command::PreviousRound, from, goal));
	// The next round plays from its start; from the last, RB goes to the end as RT does.
	CHECK(Jump(Command::NextRound, from, goal) && goal.to.round == 1 && goal.to.frame == 0 && goal.play);
	from.at = {2, 100};
	CHECK(Jump(Command::NextRound, from, goal) && goal.to.round == 2 && goal.to.frame == 1199 && !goal.play);
	from.at = {0, 100};
	CHECK(Jump(Command::ToEnd, from, goal) && goal.to.round == 2 && goal.to.frame == 1199 && !goal.play);
	from.at = {2, 1199};
	CHECK(!Jump(Command::ToEnd, from, goal));
	// Without a snapshot of the round a frame back has nowhere to go.
	JumpFrom none; none.roundFrames[0] = 100; none.at = {0, 50};
	CHECK(!Jump(Command::StepBack, none, goal) && !Jump(Command::ToStart, none, goal) && !Jump(Command::PreviousRound, none, goal));
	CHECK(Jump(Command::ToEnd, none, goal) && goal.to.frame == 99);
	CHECK(!Jump(Command::TogglePause, from, goal));
}

// A frame back, played as the game runs it: the flags a battle update starts
// with decide whether it simulates a frame; the cadence, during the update,
// writes the freeze bit for the next one (clear while a jump plays); a jump
// back loads its snapshot before an update, which plays the snapshot's frame,
// so it plays at least one, and lands after the update that reaches its goal.
// Each press has to stand one frame further back, paused, and stay there:
// without LandedFlags the update after the landing played on and every press
// jumped to the same frame; without SnapshotFor and Reachable a press onto the
// snapshot's own frame stood one past it, on the frame it began from.
struct FrameBackBattle {
	Transport transport;
	unsigned flags = 0;
	int frame = 0;
	// One battle update; `seeking` while a jump plays.
	void Update(bool seeking) {
		if (!(flags & kReplayFreeze)) ++frame;
		if (transport.Hold() && !seeking) flags |= kReplayFreeze; else flags &= ~kReplayFreeze;
	}
	// A StepBack press, from the snapshot at `snapshot` of the round, and the ticks after it.
	bool StepBack(int snapshot) {
		JumpFrom from;
		from.at = {0, frame}; from.paused = transport.Paused();
		from.roundFrames[0] = 1000; from.earliest[0] = Reachable(snapshot);
		JumpGoal goal;
		if (!Jump(Command::StepBack, from, goal)) return false;
		// The playback loads the latest snapshot the goal is reached from; the round has only this one.
		if (snapshot > SnapshotFor(goal.to.frame)) return false;
		if (!goal.play && !transport.Paused()) transport.Apply(Command::TogglePause);
		// The update the press is taken in runs as its flags say and clears the bit for the next; then the snapshot loads.
		Update(true);
		frame = snapshot; flags = 0;
		do Update(true); while (frame < goal.to.frame);
		flags = LandedFlags(flags, goal.play);
		for (int tick = 0; tick < 10; ++tick) Update(false);
		return true;
	}
};
void TestFrameBackLands() {
	FrameBackBattle battle;
	for (int i = 0; i < 300; ++i) battle.Update(false);
	CHECK(battle.frame == 300 && !battle.transport.Paused());
	// From a playing replay and then paused: one frame back each press, and it stays there.
	for (int expect = 299; expect > 290; --expect) {
		CHECK(battle.StepBack(120));
		CHECK(battle.frame == expect && battle.transport.Paused());
	}
	// One frame after the round's first snapshot is as far back as it goes, and a press there stays.
	battle.frame = 122;
	CHECK(battle.StepBack(120) && battle.frame == 121);
	CHECK(!battle.StepBack(120) && battle.frame == 121);
	CHECK(SnapshotFor(121) == 120 && Reachable(120) == 121 && Reachable(-1) == -1);
	// A jump that plays on leaves the flags as the cadence wrote them.
	CHECK(LandedFlags(0, true) == 0 && LandedFlags(kPauseOrHold, true) == kPauseOrHold);
	CHECK(LandedFlags(0, false) == kReplayFreeze && LandedFlags(kPauseOrHold, false) == (kPauseOrHold | kReplayFreeze));
}

// The strip shows the glyphs of the device last used: a click on the strip or the panel (Pointer) says nothing of it.
void TestShownDevice() {
	CHECK(ShownDevice(Device::Keyboard, Device::Pad) == Device::Pad && ShownDevice(Device::Pad, Device::Keyboard) == Device::Keyboard);
	CHECK(ShownDevice(Device::Pad, Device::Pointer) == Device::Pad && ShownDevice(Device::Keyboard, Device::Pointer) == Device::Keyboard);
}

// Snapshots show the game's save icon: taken with the video editor open, at each round's start, while the controls
// are in use and on a jump's last stretch, and not while the replay only plays.
void TestSnapshotWanted() {
	CHECK(!SnapshotWanted(false, false, false, 1, -1, -1, 120));
	CHECK(!SnapshotWanted(false, false, false, 1, kStripSeconds + 1, -1, 120));
	CHECK(SnapshotWanted(true, false, false, 1, -1, -1, 120));
	CHECK(SnapshotWanted(false, true, false, 1, -1, -1, 120));
	CHECK(SnapshotWanted(false, false, true, 1, -1, -1, 120));
	CHECK(SnapshotWanted(false, false, false, 2, -1, -1, 120));
	CHECK(SnapshotWanted(false, false, false, 1, 1, -1, 120));
	CHECK(SnapshotWanted(false, false, false, 1, -1, 120, 120) && !SnapshotWanted(false, false, false, 1, -1, 121, 120));
}

void TestTakeoverPad() {
	ReplayPad pad;
	Command out[kMostPadCommands];
	const std::uint32_t back = sf4e::input::PhysicalBack;
	double now = 0;
	const auto at = [&](std::uint32_t physical, double seconds) { now = seconds; return pad.Sample(physical, now, PadMode::Takeover, out); };
	// Taking over, the fight's buttons are the fighter's.
	for (std::uint32_t button : {xinput::RB, xinput::RT, xinput::LB, xinput::LT, xinput::LS, xinput::RS, sf4e::input::PhysicalUp, xinput::A}) {
		CHECK(at(button, now + .1) == 0);
		CHECK(at(0, now + .1) == 0);
	}
	// A tap of Back retries as it is let go.
	CHECK(at(back, 1.0) == 0);
	CHECK(at(0, 1.2) == 1 && out[0] == Command::TakeoverPrimary);
	// Held half a second, as Training's Back saves, it goes back to the replay once, as it is let go.
	CHECK(at(back, 2.0) == 0 && at(back, 2.3) == 0 && at(back, 2.5) == 0 && at(back, 2.9) == 0);
	CHECK(at(0, 3.0) == 1 && out[0] == Command::TakeoverSecondary);
	CHECK(at(0, 3.1) == 0);
	// Not taking over, or under the pause menu, it asks for nothing, and a Back held then is no press after.
	for (const PadMode mode : {PadMode::Transport, PadMode::Blocked}) {
		CHECK(pad.Sample(back, 4.0, mode, out) == 0);
		CHECK(at(back, 4.1) == 0 && at(back, 5.0) == 0 && at(0, 5.1) == 0);
	}
}

// The pad's mode: the pause menu blocks it, then a takeover in any phase owns
// it, then Ember's panel blocks it: the video editor (mouse and keys only) or the Replay tab, which reads the pad itself.
// A takeover's fighter keeps the pad over either.
void TestPadMode() {
	using sf4e::takeover::Phase;
	CHECK(PadModeOf(false, Phase::Off, false) == PadMode::Transport);
	CHECK(PadModeOf(false, Phase::Off, true) == PadMode::Picker);
	CHECK(PadModeOf(false, Phase::Off, false, true) == PadMode::Blocked);
	CHECK(PadModeOf(false, Phase::Off, true, true) == PadMode::Blocked);
	for (const bool picker : {false, true}) {
		for (const Phase phase : {Phase::Playing, Phase::RoundOver}) {
			CHECK(PadModeOf(false, phase, picker) == PadMode::Takeover);
			CHECK(PadModeOf(false, phase, picker, true) == PadMode::Takeover);
			CHECK(PadModeOf(true, phase, picker) == PadMode::Blocked);
		}
		CHECK(PadModeOf(true, Phase::Off, picker) == PadMode::Blocked);
	}
}

// One mode acts at a time, and a change of mode starts the pad over: what is
// held across it acts in neither, a press made on the sample the mode changes
// is the new mode's, and the buffer holds the most any one mode asks for.
void TestPadModeChange() {
	ReplayPad pad;
	Command out[kMostPadCommands];
	const std::uint32_t back = sf4e::input::PhysicalBack;
	std::uint32_t every = sf4e::input::PhysicalLeft | sf4e::input::PhysicalRight;
	for (const auto& b : kBarButtons) every |= b.button;
	for (const auto& b : kOtherButtons) every |= b.button;
	// R3 takes Player 2 in the picker; held into the takeover, it is the fighter's, and neither it nor Left acts.
	CHECK(pad.Sample(xinput::RS, 0, PadMode::Picker, out) == 1 && out[0] == Command::TakeoverSecondary);
	CHECK(pad.Sample(xinput::RS | sf4e::input::PhysicalLeft, .1, PadMode::Takeover, out) == 0);
	for (int tick = 0; tick < 40; tick++) CHECK(pad.Sample(every, .2 + tick / 60.0, PadMode::Takeover, out) == 0);
	// Back held from the replay into the takeover is no press: neither a hold nor its release acts.
	CHECK(pad.Sample(0, 1.0, PadMode::Transport, out) == 0 && pad.Sample(back, 1.1, PadMode::Transport, out) == 0);
	CHECK(pad.Sample(back, 1.2, PadMode::Takeover, out) == 0 && pad.Sample(back, 2.0, PadMode::Takeover, out) == 0);
	CHECK(pad.Sample(0, 2.1, PadMode::Takeover, out) == 0);
	// A Back press under way is dropped by the pause menu, and held through it is no press after.
	CHECK(pad.Sample(back, 3.0, PadMode::Takeover, out) == 0 && pad.Sample(back, 3.1, PadMode::Blocked, out) == 0);
	CHECK(pad.Sample(back, 3.2, PadMode::Takeover, out) == 0 && pad.Sample(back, 4.0, PadMode::Takeover, out) == 0);
	CHECK(pad.Sample(0, 4.1, PadMode::Takeover, out) == 0);
	// A tap still retries, and asks for one command.
	CHECK(pad.Sample(back | every, 5.0, PadMode::Takeover, out) == 0 && pad.Sample(0, 5.1, PadMode::Takeover, out) == 1 && out[0] == Command::TakeoverPrimary);
	// Every control held as the takeover ends acts in the replay only once pressed again; a held direction does not repeat.
	CHECK(pad.Sample(every, 6.0, PadMode::Takeover, out) == 0);
	for (int tick = 0; tick < 60; tick++) CHECK(pad.Sample(every, 6.1 + tick / 60.0, PadMode::Transport, out) == 0);
	CHECK(pad.Sample(0, 7.5, PadMode::Transport, out) == 0 && pad.Sample(every, 7.6, PadMode::Transport, out) == kMostPadCommands);
	// A press made on the sample the mode changes is the new mode's: A as the takeover ends acts in the replay.
	CHECK(pad.Sample(0, 8.0, PadMode::Takeover, out) == 0);
	CHECK(pad.Sample(xinput::A, 8.1, PadMode::Transport, out) == 1 && out[0] == Command::TogglePause);
}

// Select is the game's half speed flag changing under Ember's controls: it
// opens the picker and leaves the speed alone. Where the controls resume, a
// changed flag is the game's half speed and becomes Ember's, as before.
void TestSelectPressed() {
	Transport t;
	CHECK(!t.SelectPressed(false, false));
	CHECK(t.SelectPressed(true, false) && t.Divisor() == 1);
	// The flag written back is Ember's speed, so the press is seen once.
	CHECK(!t.SlowFlag() && !t.SelectPressed(false, false));
	// At 1/2 Ember writes the flag set; Select clears it: a press, and the speed stays.
	t.Apply(Command::Slower);
	CHECK(t.SlowFlag() && !t.SelectPressed(true, false));
	CHECK(t.SelectPressed(false, false) && t.Divisor() == 2);
	// Resumed after the game's cadence: the half speed set there is taken as a speed.
	Transport resumed;
	CHECK(!resumed.SelectPressed(true, true) && resumed.Divisor() == 2 && resumed.SlowFlag());
}

void TestPicker() {
	using sf4e::takeover::Step;
	Transport t;
	Picker picker;
	Step step = Step::Retry;
	// Shut, its moves do nothing.
	CHECK(!picker.Apply(Command::PickerRight, t, step) && !picker.Apply(Command::PickerConfirm, t, step) && !picker.Shown() && picker.Side() == 0);
	// Select opens it on Player 1 and pauses the replay where it is.
	CHECK(!picker.Apply(Command::Select, t, step) && picker.Shown() && picker.Side() == 0 && t.Paused());
	CHECK(Releases(t, 10) == 0);
	CHECK(!picker.Apply(Command::PickerRight, t, step) && picker.Side() == 1);
	CHECK(!picker.Apply(Command::PickerLeft, t, step) && picker.Side() == 0);
	CHECK(!picker.Apply(Command::PickerRight, t, step));
	// Confirm takes the side chosen and shuts it; the replay plays to the takeover.
	CHECK(picker.Apply(Command::PickerConfirm, t, step) && step == Step::TakePlayer2 && !picker.Shown() && !t.Paused());
	// The side chosen stays chosen; Select again shuts it, and the replay plays on.
	CHECK(!picker.Apply(Command::Select, t, step) && picker.Shown() && picker.Side() == 1 && t.Paused());
	CHECK(!picker.Apply(Command::Select, t, step) && !picker.Shown() && !t.Paused());
	// Close shuts it too; a replay paused before it opened stays paused.
	t.Apply(Command::TogglePause);
	CHECK(!picker.Apply(Command::Select, t, step) && picker.Shown() && t.Paused());
	CHECK(!picker.Apply(Command::PickerClose, t, step) && !picker.Shown() && t.Paused());
	t.Apply(Command::TogglePause);
	// Shut from outside (a side taken by its own key, the controls leaving) plays on as well.
	picker.Apply(Command::Select, t, step);
	picker.Shut(t);
	CHECK(!picker.Shown() && !t.Paused());
	picker.Shut(t);
	CHECK(!t.Paused());
	picker.Reset();
	CHECK(!picker.Shown() && picker.Side() == 0);
}

// The picker's commands act under Ember's controls only, and Select during a takeover retries it.
void TestPickerCommands() {
	using sf4e::takeover::Phase;
	using sf4e::takeover::Step;
	const Command picker[] = {Command::Select, Command::PickerLeft, Command::PickerRight, Command::PickerConfirm, Command::PickerClose};
	const Context replay = Replay();
	for (Command command : picker) {
		CHECK(KindOf(command) == Kind::Picker);
		CHECK(Meaning(command, Phase::Off) == command);
		CHECK(FateOf(command, Route::Transport, replay) == Fate::Take);
		CHECK(FateOf(command, Route::Original, replay) == Fate::Refuse);
		CHECK(FateOf(command, Route::Takeover, replay) == Fate::Drop);
		Context busy = replay; busy.pauseMenu = true;
		CHECK(FateOf(command, Route::Original, busy) == Fate::Drop);
	}
	for (Phase phase : {Phase::Playing, Phase::RoundOver}) {
		const Command select = Meaning(Command::Select, phase);
		CHECK(select == Command::TakeoverPrimary && FateOf(select, Route::Takeover, replay) == Fate::Take && StepOf(select, phase) == Step::Retry);
		CHECK(Meaning(Command::PickerConfirm, phase) == Command::PickerConfirm);
	}
}

// The pad while the picker is open: Left and Right choose, A takes, B shuts,
// L3 and R3 take at once; Back is the game's, and Up asks for nothing.
void TestPickerPad() {
	ReplayPad pad;
	Command out[kMostPadCommands];
	const auto sample = [&](std::uint32_t physical) { return pad.Sample(physical, 0, PadMode::Picker, out); };
	CHECK(sample(0) == 0);
	CHECK(sample(sf4e::input::PhysicalRight) == 1 && out[0] == Command::PickerRight);
	CHECK(sample(sf4e::input::PhysicalRight) == 0);
	CHECK(sample(sf4e::input::PhysicalLeft) == 1 && out[0] == Command::PickerLeft);
	CHECK(sample(xinput::A) == 1 && out[0] == Command::PickerConfirm);
	CHECK(sample(xinput::B) == 1 && out[0] == Command::PickerClose);
	CHECK(sample(xinput::LS) == 1 && out[0] == Command::TakeoverPrimary);
	CHECK(sample(xinput::RS) == 1 && out[0] == Command::TakeoverSecondary);
	CHECK(sample(sf4e::input::PhysicalUp) == 0);
	// The bar's buttons, Back and Start ask for nothing here.
	CHECK(sample(0) == 0 && sample(xinput::RB | xinput::RT | xinput::LB | xinput::LT | xinput::X | xinput::Y | xinput::View | xinput::Start) == 0);
	// Every control at once fits.
	CHECK(sample(0) == 0);
	CHECK(sample(sf4e::input::PhysicalLeft | sf4e::input::PhysicalRight | sf4e::input::PhysicalUp | xinput::A | xinput::B | xinput::LS | xinput::RS) == 6);
	// A press held as the picker opens is no press in it: A held from the replay, where it paused, does not take a side.
	pad.Reset();
	CHECK(pad.Sample(xinput::A, 0, PadMode::Transport, out) == 1 && sample(xinput::A) == 0);
	CHECK(sample(0) == 0 && sample(xinput::A) == 1);
}

void TestKeys() {
	for (unsigned key : {kKeyF1, kKeyF2, kKeyF6, kKeyF7}) {
		CHECK(KeepsKey(true, kKeyDown, key) && KeepsKey(true, kKeyUp, key));
		// Only while a replay plays.
		CHECK(!KeepsKey(false, kKeyDown, key));
		// With Alt they are system keys and reach the game: Alt+F4 closes it.
		CHECK(!KeepsKey(true, 0x104, key) && !KeepsKey(true, 0x105, key));
	}
	// F6 and F7 are takeover's here (Training's are off in a replay), F10 the
	// shell's; F3 to F5, F8, F9, F11 and F12 are nobody's (the speed, the meter,
	// the lanes and the other fighter are the Replay tab's).
	for (unsigned key : {0x72u, 0x73u, 0x74u, 0x77u, 0x78u, 0x79u, 0x7Au, 0x7Bu, 0x41u, 0x0Du}) CHECK(!KeepsKey(true, kKeyDown, key));
}

// The Replay tab's rows ask for the commands the strip and the keys did: the speed slower to the left, faster to the
// right and round on A; the other fighter through its four, back to the left (three on); the rest switch whatever
// the step.
void TestReplayOptions() {
	using V = std::vector<Command>;
	CHECK(OptionCommands(ReplayOption::Speed, -1) == V{Command::Slower} && OptionCommands(ReplayOption::Speed, 1) == V{Command::Faster} &&
		OptionCommands(ReplayOption::Speed, 0) == V{Command::CycleSpeed});
	for (int step : {-1, 0, 1}) {
		CHECK(OptionCommands(ReplayOption::Lanes, step) == V{Command::Inputs});
		CHECK(OptionCommands(ReplayOption::Meter, step) == V{Command::Meter});
		CHECK(OptionCommands(ReplayOption::Bar, step) == V{Command::HideBar});
	}
	CHECK(OptionCommands(ReplayOption::Other, 1) == V{Command::TakeoverOther} && OptionCommands(ReplayOption::Other, 0) == V{Command::TakeoverOther});
	const V back = OptionCommands(ReplayOption::Other, -1);
	sf4e::takeover::Other other = sf4e::takeover::Other::Stand;
	for (Command command : back) { CHECK(command == Command::TakeoverOther); other = sf4e::takeover::NextOther(other); }
	CHECK(other == sf4e::takeover::Other::FollowReplay);
	// Every row but the Takeover countdown asks for something, and the layers' are taken at any point of the playback.
	// The countdown is the player's saved choice, which the tab keeps itself.
	for (int row = 0; row < kReplayOptions; ++row) {
		const ReplayOption option = static_cast<ReplayOption>(row);
		for (int step : {-1, 0, 1}) CHECK(OptionCommands(option, step).empty() == (option == ReplayOption::Countdown));
	}
	CHECK(KindOf(Command::HideBar) == Kind::Layer && KindOf(Command::Inputs) == Kind::Layer && KindOf(Command::Meter) == Kind::Layer);
}

void TestStrip() {
	CHECK(StripAlpha(true, 1, -1) == 1 && StripAlpha(false, 2, -1) == 1 && StripAlpha(false, 4, 100) == 1);
	CHECK(StripAlpha(false, 1, -1) == 0);
	CHECK(StripAlpha(false, 1, 0) == 1 && StripAlpha(false, 1, 3) == 1);
	CHECK(StripAlpha(false, 1, 3.25) > .49f && StripAlpha(false, 1, 3.25) < .51f);
	CHECK(StripAlpha(false, 1, 3.5) == 0 && StripAlpha(false, 1, 60) == 0);
	char clock[16];
	FormatClock(0, clock); CHECK(!std::strcmp(clock, "0:00.00"));
	// 2477 frames: 41 seconds and 17 frames, 28 hundredths.
	FormatClock(2477, clock); CHECK(!std::strcmp(clock, "0:41.28"));
	FormatClock(59, clock); CHECK(!std::strcmp(clock, "0:00.98"));
	FormatClock(60 * 60 * 61 + 30, clock); CHECK(!std::strcmp(clock, "61:00.50"));
	FormatClock(0xFFFFFFFFu, clock); CHECK(std::strlen(clock) < sizeof(clock));
}

}

int main() {
	TestCadence();
	TestPauseAndStep();
	TestNativeSelectFolds();
	TestRoundReset();
	TestGuard();
	TestFate();
	TestTakeoverSteps();
	TestAdvanceGate();
	TestMeterFedOnlyOnAdvance();
	TestObservedAfterUpdate();
	TestPauseMenuReleasesFreeze();
	TestSessionQueue();
	TestPad();
	TestJump();
	TestFrameBackLands();
	TestShownDevice();
	TestSnapshotWanted();
	TestTakeoverPad();
	TestPadMode();
	TestPadModeChange();
	TestSelectPressed();
	TestPicker();
	TestPickerCommands();
	TestPickerPad();
	TestKeys();
	TestReplayOptions();
	TestStrip();
	return 0;
}
