#pragma once

// Pause, frame step and slower speeds for a replay the game's Battle Log
// plays, without Dimps: the transport, when it may act, and the rules the
// game thread (sf4e__ReplayPlayback.cxx) and the overlay share.
//
// How it acts, read from the code (REPLAY_PLAYBACK_CONTROLS_DESIGN): the
// game's own half speed is the replay cadence function (0x5D7750), which
// sets the freeze bit of the battle's simulation flags on one call and
// clears it on the next. With the bit set, SysMain_UpdatePauseState suspends
// the simulation tasks, the replay cursor among them, as the pause menu
// does. Ember replaces that function during playback: Hold() says, once a
// call, whether the bit is set. A call without it plays one frame.
//
// ReplayTransportTest covers every rule here.

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <vector>

#include "DirectionRepeat.hxx"
#include "PadKind.hxx"
#include "ReplayTakeover.hxx"
#include "TrainingPad.hxx"
#include "WindowKey.hxx"

namespace sf4e { namespace replaytransport {

// The recorder's modes (ReplayRecorder.hxx: RecorderMode); 1 plays a replay back.
constexpr int kRecorderPlaying = 1;
// The recorder's round streams (ReplayRecorder.hxx: kStreams).
constexpr int kRounds = 7;
// Battle flows the transport reads (ReplayTakeover.hxx).
using takeover::kFlowReady; using takeover::kFlowFight; using takeover::kFlowRoundStart;
// The simulation flags' pause menu or hold bit, and the freeze bit the
// cadence drives (System::SystemSimulationFlags).
constexpr unsigned kPauseOrHold = 0x1, kReplayFreeze = 0x8;

// What the player can ask for. Select is the game's Select (Transport::
// SelectPressed); the Picker commands move in the side picker it opens.
// StepBack, ToStart, ToEnd, PreviousRound and NextRound move along the replay
// (Jump below); HideBar hides the controls' bar or shows it again.
enum class Command : std::uint8_t { TogglePause, Step, Slower, Faster, CycleSpeed, Meter, Inputs, TakeoverPrimary, TakeoverSecondary, TakeoverOther,
	Select, PickerLeft, PickerRight, PickerConfirm, PickerClose, StepBack, ToStart, ToEnd, PreviousRound, NextRound, HideBar };
// What a command acts on: the transport, only in the fight; a layer shown or
// hidden (the meter, the input lanes, the bar) at any point of the playback; replay
// takeover (sf4e__ReplayTakeover), in the fight and while the player has a
// fighter; or the side picker (Picker), in the fight.
enum class Kind { Transport, Layer, Takeover, Picker };
inline Kind KindOf(Command command) {
	switch (command) {
	case Command::Meter: case Command::Inputs: case Command::HideBar: return Kind::Layer;
	case Command::TakeoverPrimary: case Command::TakeoverSecondary: case Command::TakeoverOther: return Kind::Takeover;
	case Command::Select: case Command::PickerLeft: case Command::PickerRight: case Command::PickerConfirm: case Command::PickerClose: return Kind::Picker;
	default: return Kind::Transport;
	}
}
// Select while the player has a fighter is Retry, as Back tapped is: the
// takeover goes back to where it began. In the replay it opens the picker.
inline Command Meaning(Command command, takeover::Phase phase) {
	return command == Command::Select && phase != takeover::Phase::Off ? Command::TakeoverPrimary : command;
}
// What a takeover command does in each phase: Primary takes Player 1, or
// retries a takeover; Secondary takes Player 2, or goes back to the replay;
// Other changes what the other fighter does. Taken in the phase it acts in.
inline takeover::Step StepOf(Command command, takeover::Phase phase) {
	using takeover::Step;
	if (command == Command::TakeoverOther) return Step::CycleOther;
	const bool primary = command == Command::TakeoverPrimary;
	if (phase == takeover::Phase::Off) return primary ? Step::TakePlayer1 : Step::TakePlayer2;
	return primary ? Step::Retry : Step::BackToReplay;
}
// Where a command came from, for the glyphs the strip shows: the keys, the pad,
// or a click on the strip or the panel (Pointer), which says nothing of the
// player's device: the strip keeps the glyphs it showed (the panel's Replay tab
// is driven by the pad as often as by the mouse).
enum class Device : std::uint8_t { Keyboard, Pad, Pointer };
inline Device ShownDevice(Device shown, Device from) { return from == Device::Pointer ? shown : from; }

// What the cadence call sees. Read only what is needed: nothing but
// `netplay` and `recorderMode` is read outside a replay's playback.
struct Context {
	bool netplay = false;     // a GGPO session exists
	int recorderMode = 0;     // ReplaySystem +0x708
	bool training = false;    // the battle is Training
	bool exporting = false;   // the playback is being made into a video
	// A takeover is on (ReplayTakeover.hxx: Phase): the recorder is stopped while
	// the player has a fighter, and the battle is held once its round is over.
	takeover::Phase takeover = takeover::Phase::Off;
	bool fight = false;       // IsFight (0x5D9F60)
	bool pauseMenu = false;   // kPauseOrHold is set
};

// A replay is playing back: the game reports it and nothing else owns the
// battle. Netplay, Versus and Training never are.
inline bool Playback(const Context& context) {
	return !context.netplay && (context.recorderMode == kRecorderPlaying || context.takeover != takeover::Phase::Off) && !context.training;
}

// What the cadence call does.
//   Original: the game's own function, unchanged.
//   FullSpeed: an export. The game's function with its half speed cleared
//              first, so the video always plays at 1x.
//   Transport: Ember's cadence; the controls act.
// Ember's cadence only runs in the fight with the pause menu closed. The
// game's own drives the knockout, the round's end and the pause menu, after
// Ember hands it back (Relinquish), so all of those play at 1x.
//   Takeover: a takeover's cadence, always 1x, held once its round is over;
//             the transport's own controls stand down.
enum class Route { Original, FullSpeed, Transport, Takeover };
inline Route Decide(const Context& context) {
	if (!Playback(context)) return Route::Original;
	if (context.exporting) return Route::FullSpeed;
	if (context.takeover != takeover::Phase::Off) return Route::Takeover;
	if (!context.fight || context.pauseMenu) return Route::Original;
	return Route::Transport;
}

// What the cadence call does with a command: acts on it, refuses it (a
// control asked for outside the fight, which the strip's chip answers), or
// drops it unseen: an export plays untouched, under the pause menu the keys
// are its own, and while the player has a fighter the transport stands down.
enum class Fate { Take, Refuse, Drop };
inline Fate FateOf(Command command, Route route, const Context& context) {
	if (context.exporting || context.pauseMenu) return Fate::Drop;
	switch (KindOf(command)) {
	case Kind::Layer: return Fate::Take;
	case Kind::Takeover: return route == Route::Transport || route == Route::Takeover ? Fate::Take : Fate::Refuse;
	case Kind::Transport: case Kind::Picker: break;
	}
	return route == Route::Transport ? Fate::Take : route == Route::Takeover ? Fate::Drop : Fate::Refuse;
}

// A new round is being set up: the transport starts it playing at 1x, so a
// pause left on at the end of a round cannot freeze the next one on its
// first frame of the fight.
inline bool RoundBoundary(int flow) { return flow == kFlowRoundStart || flow == kFlowReady; }

// The most single frames that can wait to be stepped.
constexpr unsigned kMostSteps = 30;

class Transport {
public:
	bool Paused() const { return paused_; }
	// 1, 2 or 4: one frame in that many calls.
	int Divisor() const { return divisor_; }
	unsigned Steps() const { return steps_; }

	// Playing at 1x, nothing waiting. The half speed last written is kept:
	// it is what the game's flag still holds.
	void Reset() { paused_ = false; divisor_ = 1; steps_ = 0; phase_ = 0; }

	// Step pauses a playing replay; paused, it queues one frame.
	void Apply(Command command) {
		switch (command) {
		case Command::TogglePause: paused_ = !paused_; steps_ = 0; phase_ = 0; break;
		case Command::Step: if (!paused_) { paused_ = true; phase_ = 0; } else if (steps_ < kMostSteps) ++steps_; break;
		case Command::Slower: SetDivisor(divisor_ == 1 ? 2 : 4); break;
		case Command::Faster: SetDivisor(divisor_ == 4 ? 2 : 1); break;
		case Command::CycleSpeed: SetDivisor(divisor_ == 1 ? 2 : divisor_ == 2 ? 4 : 1); break;
		default: break;
		}
	}

	// Once per cadence call: whether the freeze bit is set for it. A call
	// that releases plays one frame; at 1/N one call in N releases, starting
	// with the first after a change, and N = 2 is the game's own half speed.
	bool Hold() {
		if (paused_) {
			if (!steps_) return true;
			--steps_;
			return false;
		}
		const bool release = phase_ == 0;
		phase_ = (phase_ + 1) % static_cast<unsigned>(divisor_);
		return !release;
	}

	// The game's half speed flag as this call found it, taken as a speed: to
	// 1, from 1x, asks for 1/2; to 0, from a slower speed, asks for 1x.
	void FoldNative(bool slow) {
		if (slow == written_) return;
		if (slow && divisor_ == 1) SetDivisor(2);
		else if (!slow && divisor_ != 1) SetDivisor(1);
	}
	// The game's half speed flag at a call under Ember's controls. The game
	// flips it on a Select press before the cadence runs (BATTLE CHECK SLOW,
	// 0x484170, from any pad or keyboard through its menu tables), so a flag
	// changed from what Ember last wrote is that press, which opens the side
	// picker rather than changing the speed. On the first call after the
	// game's own cadence ran (`resumed`), a changed flag is the half speed the
	// player set with Select there, and it becomes Ember's (FoldNative).
	bool SelectPressed(bool slow, bool resumed) {
		if (slow == written_) return false;
		if (resumed) { FoldNative(slow); return false; }
		return true;
	}
	// The flag to write back this call: set at any slower speed.
	bool SlowFlag() { written_ = divisor_ != 1; return written_; }
	// Ember wrote the flag outside the transport (cleared it).
	void Wrote(bool slow) { written_ = slow; }
	bool Written() const { return written_; }

private:
	void SetDivisor(int divisor) { if (divisor != divisor_) { divisor_ = divisor; phase_ = 0; } }
	bool paused_ = false, written_ = false;
	int divisor_ = 1;
	unsigned steps_ = 0, phase_ = 0;
};

// The frame meter is shown a frame only when the battle moved on: a held
// call leaves the frames-simulated counter where it was, and the meter
// starts over on any frame number that does not follow the last.
class AdvanceGate {
public:
	bool Advanced(std::uint16_t frame) {
		if (seen_ && frame == last_) return false;
		seen_ = true; last_ = frame;
		return true;
	}
	void Reset() { seen_ = false; }
private:
	bool seen_ = false;
	std::uint16_t last_ = 0;
};

// The side picker Select opens under Ember's controls, as SF6 offers its
// takeover: the replay pauses on the frame it opened at, Left and Right choose
// Player 1 or Player 2, Confirm takes that side over from there, and Select
// again or Close shuts it, the replay playing on as before. A side taken by
// its own key (F6, F7, L3, R3) shuts it too (Shut), as does leaving Ember's
// controls. The side last chosen stays chosen for the playback.
class Picker {
public:
	bool Shown() const { return shown_; }
	int Side() const { return side_; }
	// A picker command (Kind::Picker). True when it takes a side, the takeover step it asks for in `step`.
	bool Apply(Command command, Transport& transport, takeover::Step& step) {
		switch (command) {
		case Command::Select: if (shown_) Shut(transport); else Show(transport); break;
		case Command::PickerLeft: case Command::PickerRight: if (shown_) side_ = command == Command::PickerRight ? 1 : 0; break;
		case Command::PickerConfirm:
			if (!shown_) break;
			Shut(transport);
			step = side_ ? takeover::Step::TakePlayer2 : takeover::Step::TakePlayer1;
			return true;
		case Command::PickerClose: Shut(transport); break;
		default: break;
		}
		return false;
	}
	// The picker shuts; the replay plays again unless it was paused when the picker opened.
	void Shut(Transport& transport) {
		if (!shown_) return;
		shown_ = false;
		if (!wasPaused_ && transport.Paused()) transport.Apply(Command::TogglePause);
	}
	void Reset() { shown_ = wasPaused_ = false; side_ = 0; }
private:
	void Show(Transport& transport) {
		shown_ = true; wasPaused_ = transport.Paused();
		if (!wasPaused_) transport.Apply(Command::TogglePause);
	}
	bool shown_ = false, wasPaused_ = false;
	int side_ = 0;
};

// Commands from any thread for the cadence, each with the playback session
// it was made under (View::session). Bounded: the cadence does not run
// outside a battle, and nothing waits that long. Take hands over, in order,
// only the commands of the session that plays now; one made under an earlier
// session, even posted after that session ended, is dropped.
class CommandQueue {
public:
	struct Entry { Command command; Device device; std::uint32_t session; };
	static constexpr std::size_t kMost = 16;
	void Submit(Command command, Device device, std::uint32_t session) {
		std::lock_guard<std::mutex> lock(mutex_);
		if (entries_.size() < kMost) entries_.push_back({command, device, session});
	}
	std::vector<Entry> Take(std::uint32_t session) {
		std::vector<Entry> taken;
		{ std::lock_guard<std::mutex> lock(mutex_); taken.swap(entries_); }
		taken.erase(std::remove_if(taken.begin(), taken.end(), [session](const Entry& entry) { return entry.session != session; }), taken.end());
		return taken;
	}
	void Clear() { std::lock_guard<std::mutex> lock(mutex_); entries_.clear(); }
private:
	std::mutex mutex_;
	std::vector<Entry> entries_;
};

// Handing the cadence back to the game's own function (Route::Original):
// with its half speed flag set, that function toggles the freeze bit from
// call to call instead of clearing it, so a half speed Ember wrote is taken
// back first and the game's function clears the bit; that part plays at 1x.
// The transport keeps the speed the player asked for and writes it again
// when Ember's cadence resumes. A half speed the player set with Select
// outside it is the game's, and stays.
inline void Relinquish(Transport& transport, int& slow) {
	if (!transport.Written()) return;
	slow = 0; transport.Wrote(false);
}

// What the playback observes of the replay once a battle update is over: the
// recorder's round and cursor and its rounds' frames as that update left
// them, the cursor already moved on by the update's CMD POST task, and
// whether the battle moved on, for the frame meter (AdvanceGate). Taken after
// the update, never at the cadence call, which runs before CMD POST.
struct Observation {
	int round = 0;
	std::uint32_t cursor = 0;
	std::uint32_t roundFrames[kRounds] = {};
	bool advanced = false;
};
inline Observation ObserveUpdate(AdvanceGate& gate, int round, std::uint32_t cursor, const std::uint32_t (&roundFrames)[kRounds], std::uint16_t simulated) {
	Observation seen;
	seen.round = round; seen.cursor = cursor;
	for (int i = 0; i < kRounds; i++) seen.roundFrames[i] = roundFrames[i];
	seen.advanced = gate.Advanced(simulated);
	return seen;
}

// The strip's opacity. Paused or slower it stays; at 1x it shows for
// kStripSeconds after the last command, then fades over kStripFade.
// `since` is negative before any command.
constexpr double kStripSeconds = 3, kStripFade = .5, kChipSeconds = 2;
inline float StripAlpha(bool paused, int divisor, double since) {
	if (paused || divisor != 1) return 1;
	if (since < 0 || since >= kStripSeconds + kStripFade) return 0;
	return since <= kStripSeconds ? 1.f : static_cast<float>(1 - (since - kStripSeconds) / kStripFade);
}

// The pad while a replay plays, from its physical XInput buttons sampled once
// a game tick, in one mode at a time:
//   Transport: the replay bar, laid out as SF6 lays out its replay controls:
//     A pause or play; Left and Right (the D-pad or the left stick) a frame
//     back or on, held again at the menus' pace (DirectionRepeat); LT the
//     replay's start, LB the previous round, RB the next round, RT the end;
//     RS hides the bar or shows it again, Y the next speed. Start and Back stay
//     the game's: Back is its Select, which opens the side picker
//     (Transport::SelectPressed). The rest (the input lanes, the meter, what
//     the other fighter does) is the panel's Replay tab (ReplayOption).
//   Picker: the side picker is open. Left and Right choose a side, A takes
//     it, B shuts the picker; L3 and R3 take a side at once. Back is still the
//     game's Select, which shuts it.
//   Takeover: the player has a fighter, whose buttons they all are but Back:
//     a tap retries and a hold goes back to the replay, timed as Training's
//     Back resets and saves (TrainingPadGesture).
//   Blocked: the game's pause menu is open, whose input the buttons are, or
//     Ember's panel is (ui/CameraPanel.hxx): the video editor, which takes the
//     mouse and the keyboard only, or the Replay tab, which takes the pad
//     itself; the pad asks for nothing.
// A change of mode starts the pad over: what is held then counts as already
// pressed, so neither a press made in one mode nor a held direction or Back
// acts in the next; each needs a fresh press.
// The most commands one sample asks for: every Transport or Picker control at
// once. Takeover asks for one at most.
constexpr int kMostPadCommands = 9;
enum class PadMode : std::uint8_t { Blocked, Transport, Takeover, Picker };
// The mode the pad is in: the pause menu blocks it, then a takeover owns it,
// then Ember's panel (`panel`: the video editor or the Replay tab) blocks it, then the side picker while it is open.
inline PadMode PadModeOf(bool pauseMenu, takeover::Phase phase, bool picker, bool panel = false) {
	if (pauseMenu) return PadMode::Blocked;
	if (phase != takeover::Phase::Off) return PadMode::Takeover;
	if (panel) return PadMode::Blocked;
	return picker ? PadMode::Picker : PadMode::Transport;
}
// One of the bar's buttons on the pad and what it asks for, in the order the bar
// draws them; the glyph names it for the strip (ui/MenuGlyphs.hxx: BrandGlyph).
struct PadBinding { std::uint32_t button; Command command; const char* glyph; };
constexpr PadBinding kBarButtons[] = {{input::xinput::LT, Command::ToStart, "LT"}, {input::xinput::LB, Command::PreviousRound, "LB"},
	{input::PhysicalLeft, Command::StepBack, "left"}, {input::xinput::A, Command::TogglePause, "A"}, {input::PhysicalRight, Command::Step, "right"},
	{input::xinput::RB, Command::NextRound, "RB"}, {input::xinput::RT, Command::ToEnd, "RT"}};
// The rest of the Transport mode's buttons.
constexpr PadBinding kOtherButtons[] = {{input::xinput::RS, Command::HideBar, "RS"}, {input::xinput::Y, Command::CycleSpeed, "Y"}};
class ReplayPad {
public:
	// Writes what this sample asks for to `out` (room for kMostPadCommands); the
	// count. `physical` is the pad's physical word with the left stick's Left and
	// Right added (the game's mapped directions); `now` is seconds.
	int Sample(std::uint32_t physical, double now, PadMode mode, Command* out) {
		if (mode != mode_) { mode_ = mode; repeat_.Hold(physical & kSteps); gesture_.Reset(); }
		const std::uint32_t down = physical & ~previous_;
		previous_ = physical;
		switch (mode) {
		case PadMode::Transport: return Controls(physical, down, now, out);
		case PadMode::Takeover: return Gesture(physical, now, out);
		case PadMode::Picker: return Pick(down, out);
		case PadMode::Blocked: break;
		}
		return 0;
	}
	// The pad starts over: the buttons held now count as already pressed, and
	// neither a held direction nor a held Back acts until it is pressed again.
	void Reset(std::uint32_t held = 0) { previous_ = held; repeat_.Hold(held & kSteps); gesture_.Reset(); }
private:
	static constexpr std::uint32_t kSteps = input::PhysicalLeft | input::PhysicalRight;
	int Controls(std::uint32_t physical, std::uint32_t down, double now, Command* out) {
		int count = 0;
		// Only Left and Right step, a diagonal too.
		const std::uint32_t step = repeat_.Step(physical & kSteps, now);
		for (const PadBinding& b : kBarButtons) if (((b.button & kSteps) ? step : down) & b.button) out[count++] = b.command;
		for (const PadBinding& b : kOtherButtons) if (down & b.button) out[count++] = b.command;
		return count;
	}
	int Pick(std::uint32_t down, Command* out) {
		namespace xinput = input::xinput;
		int count = 0;
		if (down & input::PhysicalLeft) out[count++] = Command::PickerLeft;
		if (down & input::PhysicalRight) out[count++] = Command::PickerRight;
		if (down & xinput::A) out[count++] = Command::PickerConfirm;
		if (down & xinput::B) out[count++] = Command::PickerClose;
		if (down & xinput::LS) out[count++] = Command::TakeoverPrimary;
		if (down & xinput::RS) out[count++] = Command::TakeoverSecondary;
		return count;
	}
	int Gesture(std::uint32_t physical, double now, Command* out) {
		const input::TrainingPadEvents events = gesture_.Update(physical, false, now);
		if (events.reset) { out[0] = Command::TakeoverPrimary; return 1; }
		if (events.save) { out[0] = Command::TakeoverSecondary; return 1; }
		return 0;
	}
	PadMode mode_ = PadMode::Blocked;
	// The buttons the last sample saw, in any mode.
	std::uint32_t previous_ = 0;
	input::DirectionRepeat repeat_;
	input::TrainingPadGesture gesture_;
};

// The panel's Replay tab (ui/CameraPanel.hxx): its rows, top to bottom, and the
// commands a change asks for, the same the strip's and the keys' were. `step`
// is -1 (Left), 1 (Right) or 0 (A or a click on the value): the speed goes
// slower to the left, faster to the right and round on A; the other fighter
// goes through its four (Follow replay, Stand, Block, Low block), back to the
// left; the rest switch on or off whatever the step. The Takeover countdown
// is the player's saved choice, not the playback's: it asks for no command,
// and the tab keeps it itself (ui/TrainingPanel.hxx: SetTakeoverCountdown).
enum class ReplayOption : std::uint8_t { Speed, Lanes, Meter, Other, Countdown, Bar };
constexpr int kReplayOptions = 6;
inline std::vector<Command> OptionCommands(ReplayOption option, int step) {
	switch (option) {
	case ReplayOption::Speed: return {step < 0 ? Command::Slower : step > 0 ? Command::Faster : Command::CycleSpeed};
	case ReplayOption::Lanes: return {Command::Inputs};
	case ReplayOption::Meter: return {Command::Meter};
	case ReplayOption::Other: return std::vector<Command>(step < 0 ? takeover::OtherCount - 1 : 1, Command::TakeoverOther);
	case ReplayOption::Bar: return {Command::HideBar};
	case ReplayOption::Countdown: break;
	}
	return {};
}

// A jump back loads a snapshot before a battle update, and that update plays
// the snapshot's frame, so the battle stands one frame after the snapshot: a
// goal is reached from the latest snapshot before it (SnapshotFor), and the
// first frame a round's snapshots reach is one after its earliest
// (Reachable). A goal on a snapshot's own frame loaded that snapshot and
// stood one frame past it (the dev PC's log of 12-20: "jumping back to frame
// 150 ... from the snapshot at 150", then "the jump reached frame 151").
inline int SnapshotFor(int goal) { return goal - 1; }
inline int Reachable(int earliestSnapshot) { return earliestSnapshot < 0 ? -1 : earliestSnapshot + 1; }

// Where a jump along the replay goes (Jump): a round's frame, as the battle
// counts it (its frames simulated), and whether the replay plays on there or
// waits.
struct Place { int round = 0, frame = 0; };
struct JumpGoal { Place to; bool play = false; };
// What the playback knows for a jump: where the battle stands, whether the
// replay is paused, the recorded frames of each round (0 past the last), and
// the first frame a jump back reaches in each round (Reachable from its
// earliest snapshot, -1 where it has none; a jump ahead needs none).
struct JumpFrom {
	Place at;
	bool paused = false;
	std::uint32_t roundFrames[kRounds] = {};
	int earliest[kRounds] = {-1, -1, -1, -1, -1, -1, -1};
};
// A frame back stops on the round's earliest reachable frame; LB goes to the
// start of the round, or to the previous round's from within this many frames of it.
constexpr int kRoundStartReach = 60;
inline int LastRound(const JumpFrom& from) {
	int last = 0;
	for (int r = 0; r < kRounds; ++r) if (from.roundFrames[r]) last = r;
	return last;
}
// The goal of a jump command (StepBack, ToStart, ToEnd, PreviousRound,
// NextRound), or false when it has nowhere to go. A frame back waits there
// (paused, as a step does); the start, the end and the rounds keep the replay
// playing or paused as it was, and the end waits on the last round's last frame.
inline bool Jump(Command command, const JumpFrom& from, JumpGoal& goal) {
	const int round = from.at.round, last = LastRound(from);
	const auto earliest = [&](int r) { return r >= 0 && r < kRounds ? from.earliest[r] : -1; };
	goal.play = !from.paused;
	switch (command) {
	case Command::StepBack:
		if (earliest(round) < 0 || from.at.frame - 1 < earliest(round)) return false;
		goal.to = {round, from.at.frame - 1}; goal.play = false; return true;
	case Command::ToStart:
		for (int r = 0; r <= round; ++r) if (earliest(r) >= 0) { goal.to = {r, earliest(r)}; return true; }
		return false;
	case Command::PreviousRound:
		if (earliest(round) >= 0 && from.at.frame - earliest(round) > kRoundStartReach) { goal.to = {round, earliest(round)}; return true; }
		for (int r = round - 1; r >= 0; --r) if (earliest(r) >= 0) { goal.to = {r, earliest(r)}; return true; }
		if (earliest(round) < 0 || from.at.frame == earliest(round)) return false;
		goal.to = {round, earliest(round)}; return true;
	case Command::NextRound:
		if (round < last) { goal.to = {round + 1, 0}; return true; }
		[[fallthrough]];
	case Command::ToEnd: {
		const int end = static_cast<int>(from.roundFrames[last]) - 1;
		if (end < 0 || (round == last && from.at.frame >= end)) return false;
		goal.to = {last, end}; goal.play = false; return true;
	}
	default: return false;
	}
}
// The simulation flags as a jump lands, before the next battle update. The
// cadence's freeze bit acts from the update after the call that writes it,
// and the jump's updates ran with it clear, so a jump that waits at its goal
// sets it itself: otherwise the next update plays one frame more, and a frame
// back ends on the frame it began from (the in-game log of 12-20 showed each
// press jumping to the same frame). One that plays on leaves it.
inline unsigned LandedFlags(unsigned flags, bool play) { return play ? flags : flags | kReplayFreeze; }
// Whether the playback takes a snapshot of the replay this update (one is due
// by its spacing): the jumps back need them, and the game shows its save icon at
// each one, so not always. While the video editor is open; once at the start of
// each round's fight (the round has none yet), so a frame back, LB and LT reach
// it; while the player uses the controls (paused, slower, or a control within
// kStripSeconds); and on a jump's way to its goal within one spacing of it, so
// the next frame back from there plays few frames again.
inline bool SnapshotWanted(bool editing, bool roundHasNone, bool paused, int divisor, double sinceCommand, int toGoal, int spacing) {
	if (editing || roundHasNone || paused || divisor != 1) return true;
	if (sinceCommand >= 0 && sinceCommand < kStripSeconds) return true;
	return toGoal >= 0 && toGoal <= spacing;
}

// The keyboard's controls during playback: F1 pause or play, F2 a frame on
// and Shift+F2 a frame back, F6 and F7 take Player 1 or Player 2 (a
// takeover's Retry and Back); the bar's other buttons take a click, and the
// rest is the panel's Replay tab. Virtual key codes.
constexpr unsigned kKeyF1 = 0x70, kKeyF2 = 0x71, kKeyF6 = 0x75, kKeyF7 = 0x76;
inline bool PlaybackKey(unsigned key) { return key == kKeyF1 || key == kKeyF2 || key == kKeyF6 || key == kKeyF7; }
// Whether the window procedure keeps a key message from the game: the
// playback keys as plain key presses and releases while a replay plays.
// With Alt they are system keys and reach the game, so Alt+F4 still closes it.
constexpr unsigned kKeyDown = input::WindowKeyDown, kKeyUp = input::WindowKeyUp;
inline bool KeepsKey(bool playback, unsigned message, unsigned key) {
	return playback && (message == kKeyDown || message == kKeyUp) && PlaybackKey(key);
}

// What the game thread publishes for the overlay each tick.
struct View {
	// The playback this view is of: it changes each time a battle starts or
	// closes. A command names the playback it was made under and is taken
	// only for that one (sf4e__ReplayPlayback.hxx: Submit).
	std::uint32_t session = 0;
	bool playback = false;   // Playback(), in a battle
	bool armed = false;      // the transport acts now (Route::Transport)
	bool exporting = false;
	bool paused = false;
	int divisor = 1;
	// The round, cursor and rounds' frames as the last battle update left
	// them (Observation); roundFrames are the recorder's streams' frames
	// (ReplayRecorder.hxx: Stream::frames), 0 past its last round.
	int round = 0;
	std::uint32_t cursor = 0;
	std::uint32_t roundFrames[kRounds] = {};
	bool meter = false;      // the frame meter is shown (the request, or the Replay tab)
	bool lanes = false;      // the input lanes are asked for (the Replay tab)
	Device device = Device::Keyboard;  // where the last command came from
	// RS (or a click) hid the controls' bar; the strip stays hidden until it is shown again.
	bool barHidden = false;
	// The takeover as the last battle update left it.
	takeover::Phase takeover = takeover::Phase::Off;
	takeover::Plan plan;
	// The takeover's count-in (ReplayTakeover.hxx: CountIn), its frames left and in all; none left once play starts.
	int countInLeft = 0, countInTotal = 0;
	// The side picker is open (Picker), and the side it has chosen.
	bool picker = false;
	int pickerSide = 0;
	// The battle plays the replay file's inputs (the lanes and the meter's
	// inputs are the file's): not while a takeover plays something else.
	bool FileInputs() const { return takeover == takeover::Phase::Off; }
	// Counts that only go up: commands taken, and transport commands
	// refused outside the fight. The overlay times the strip and the
	// "works during the fight" chip from their changes.
	std::uint32_t taken = 0, refused = 0;
};


// A cursor as a time into the round at 60 frames a second, "0:41.17".
// Digits only, so it needs no translation.
inline void FormatClock(std::uint32_t frames, char (&out)[16]) {
	const std::uint32_t seconds = frames / 60, hundredths = frames % 60 * 100 / 60;
	const std::uint32_t minutes = seconds / 60 % 1000;
	int at = 0;
	char digits[4]; int count = 0;
	std::uint32_t m = minutes;
	do { digits[count++] = static_cast<char>('0' + m % 10); m /= 10; } while (m && count < 3);
	while (count) out[at++] = digits[--count];
	out[at++] = ':';
	out[at++] = static_cast<char>('0' + seconds % 60 / 10); out[at++] = static_cast<char>('0' + seconds % 10);
	out[at++] = '.';
	out[at++] = static_cast<char>('0' + hundredths / 10); out[at++] = static_cast<char>('0' + hundredths % 10);
	out[at] = 0;
}

} }
