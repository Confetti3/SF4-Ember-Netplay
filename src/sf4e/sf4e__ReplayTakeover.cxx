#include "sf4e__ReplayTakeover.hxx"

#include <utility>
#include <vector>

#include <spdlog/spdlog.h>

#include "../Dimps/Dimps__Game__Battle.hxx"
#include "../Dimps/Dimps__Game__Battle__System.hxx"
#include "../Dimps/Dimps__Pad.hxx"
#include "../common/TaskHold.hxx"
#include "../common/PadBindingRecords.hxx"
#include "../common/ReplayRecorder.hxx"
#include "../common/ReplayTransport.hxx"
#include "../training/CameraControl.hxx"
#include "../ui/TrainingPanel.hxx"
#include "sf4e__BattleFighters.hxx"
#include "sf4e__Game__Battle__System.hxx"
#include "sf4e__ReplayPlayback.hxx"
#include "sf4e__SelfTest.hxx"

namespace {
using rSystem = Dimps::Game::Battle::System;
using rPad = Dimps::Pad::System;
using fSystem = sf4e::Game::Battle::System;
namespace takeover = sf4e::takeover;
using takeover::Phase;
using takeover::Step;

// The moment a takeover began, kept until it ends: the battle as saved
// (optional to the match, as a replay's snapshots are), and the recorder's
// cursor and the battle's frames simulated there. The update after a load
// plays record `cursor`, and each frame simulated since moves it on by one; a
// load puts the count back with the battle.
struct Takeover {
	Phase phase = Phase::Off;
	takeover::Plan plan;
	fSystem::SaveState save;
	// Whether the game held its tasks as the save was made, put back with it (TaskHold.hxx: HeldTasks).
	sf4e::HeldTasks held;
	std::uint32_t cursor = 0;
	int simulated = 0;
	takeover::Recording recording;
	// The record the update under way plays, and the other fighter's word for it.
	std::uint32_t frame = 0;
	unsigned otherWord = 0;
	std::vector<Step> asked;
	sf4e::gamepads::FightMappingLoan mapping;
	// The update that settles the battle on the frame taken over (Opening), then the count-in before the player's
	// fighter moves, and whether the update under way is held by it.
	takeover::Opening opening;
	takeover::CountIn countIn;
	bool holding = false;
	Takeover() { save.stake = sf4e::memento::Stake::Optional; }
} s_takeover;
// The self-test's own count-in length, or -1 for the player's (the Replay tab's Takeover countdown).
int s_countInOverride = -1;
int CountInSeconds() { return s_countInOverride >= 0 ? s_countInOverride : sf4e::ui::TakeoverCountdown(); }

int Simulated(rSystem* system) { return rSystem::GetNumFramesSimulated_FixedPoint(system)->integral; }

// Whether the fighter not taken stands to the right of the player's.
bool OtherOnRight(rSystem* system, int side) {
	const auto roots = sf4e::battle::ReadRoots(system);
	return roots[0] && roots[1] && roots[1 - side][0] > roots[side][0];
}

// The round the recorder plays, from its own stream (ReplayRecorder.hxx), so a
// replay the game's own list started is taken over as one Ember started is.
// False when there is nothing whole to follow.
bool ReadRound(const sf4e::replay::Recorder& recorder, takeover::Recording& out) {
	if (recorder.round < 0 || recorder.round >= sf4e::replay::kStreams) return false;
	const auto& stream = recorder.streams[recorder.round];
	sf4e::replayinputs::Round round;
	std::uint32_t played = 0;
	if (!stream.buffer || !sf4e::replayinputs::ReadStream(stream.buffer, stream.bytes, played, round) || !round.frames) return false;
	out = takeover::Recording(round);
	return true;
}

// The fighter taken is the player's as in a fight. While the takeover plays,
// the game maps every pad and keyboard through its fight table, as it does in
// a match; held at the round's end or over, the tables are the replay's again
// (PadBindingRecords.hxx: FightMappingLoan). The game maps a replay for its
// menus, so a button the player set to Focus attack or 3P pressed nothing.
// The pad update read the tables before this frame's battle update, so the
// frame a takeover begins on is still the menu table's.
void MapForPhase() {
	rPad* pad = rPad::staticMethods.GetSingleton ? rPad::staticMethods.GetSingleton() : nullptr;
	if (!pad) return;
	int& mapping = *rPad::GetActiveButtonMapping(pad);
	if (s_takeover.phase == Phase::Playing && !s_takeover.opening.Settling()) s_takeover.mapping.Hold(mapping);
	else s_takeover.mapping.Return(mapping);
}
void Enter(Phase phase) {
	s_takeover.phase = phase;
	MapForPhase();
}

void GiveBack(bool engineAlive) {
	if (!s_takeover.save.used) return;
	if (engineAlive) fSystem::SaveState::Free(&s_takeover.save);
	else fSystem::SaveState::Reclaim(&s_takeover.save, "replay_takeover", 0);
}

// The takeover ends: its save is given back and the replay is the recorder's again.
void Finish(bool engineAlive) {
	GiveBack(engineAlive);
	s_takeover.opening.Cancel();
	s_takeover.countIn.Cancel();
	s_takeover.holding = false;
	Enter(Phase::Off);
}

// A save that does not load leaves the battle, as a replay's jump back does. One that loads puts back whether the game
// held its tasks with it, so a take from a paused replay is drawn on after a Retry made while playing.
bool Load(rSystem* system) {
	if (fSystem::SaveState::Load(&s_takeover.save)) { s_takeover.held.Load(*rSystem::GetTasksHeld(system)); return true; }
	spdlog::error("Takeover: the save did not load; leaving the battle");
	*rSystem::GetReadyState(system) = rSystem::RS_ISLEAVING;
	Finish(true);
	return false;
}

// Only in the fight, with a round to follow: the cadence takes a takeover's
// command only under Ember's controls, and the fight may end before it acts.
// False when it cannot begin. The recorder plays on for the update that
// settles the battle (takeover::Opening), and stops after it.
bool Begin(rSystem* system, sf4e::replay::Recorder& recorder, int side) {
	if (!(system->*rSystem::publicMethods.IsFight)()) return false;
	takeover::Recording recording;
	if (!ReadRound(recorder, recording)) { spdlog::warn("Takeover: round {} has no recording to follow", recorder.round + 1); return false; }
	if (!fSystem::SaveState::Save(&s_takeover.save)) { spdlog::warn("Takeover: the battle could not be saved"); return false; }
	fSystem::SaveState::ForgetFinishedSounds(&s_takeover.save);
	s_takeover.held.Save(*rSystem::GetTasksHeld(system));
	s_takeover.plan.side = side;
	s_takeover.cursor = recorder.cursor;
	s_takeover.simulated = Simulated(system);
	s_takeover.recording = std::move(recording);
	Enter(Phase::Playing);
	spdlog::info("Takeover: player {} taken at frame {} of round {} ({} recorded)", side + 1, recorder.cursor, recorder.round + 1, s_takeover.recording.Frames());
	return true;
}

// False when a takeover could not begin. A save that does not load leaves the battle (Load).
bool Act(rSystem* system, sf4e::replay::Recorder& recorder, Step step) {
	switch (step) {
	case Step::TakePlayer1: return Begin(system, recorder, 0);
	case Step::TakePlayer2: return Begin(system, recorder, 1);
	// The save holds the recorder playing: it plays the update that settles the battle (takeover::Opening), and stops after it.
	case Step::Retry: if (Load(system)) Enter(Phase::Playing); return true;
	// During a count-in the battle stands on the frame the opening settled, with the recorder stopped at its cursor:
	// the replay plays on from there.
	case Step::BackToReplay:
		if (s_takeover.countIn.Active()) { recorder.mode = sf4e::replay::RecorderPlaying; Finish(true); }
		else if (Load(system)) Finish(true);
		return true;
	case Step::CycleOther: s_takeover.plan.other = takeover::NextOther(s_takeover.plan.other); return true;
	}
	return true;
}
}

void sf4e::replaytakeover::Ask(Step step) { s_takeover.asked.push_back(step); }

std::uint32_t sf4e::replaytakeover::BeforeUpdate(rSystem* system) {
	sf4e::replay::Recorder* recorder = sf4e::replayplayback::OfflineRecorder();
	const auto asked = std::exchange(s_takeover.asked, {});
	// A step acts on a replay the recorder plays, or on the takeover holding one.
	if (!recorder || (s_takeover.phase == Phase::Off && recorder->mode != sf4e::replay::RecorderPlaying)) return 0;
	// The update that settled the battle is over: what the battle reads is the takeover's from this one.
	if (s_takeover.opening.TakeStop()) recorder->mode = sf4e::replay::RecorderStopped;
	std::uint32_t refused = 0;
	for (const Step step : asked) {
		if (!takeover::Applies(step, s_takeover.phase)) continue;
		if (!Act(system, *recorder, step)) { ++refused; continue; }
		// A take and a Retry settle the battle, then count in (a Retry during one starts it over); Back to the replay has none.
		if (s_takeover.phase == Phase::Off) continue;
		s_takeover.opening.After(step);
		s_takeover.countIn.After(step, CountInSeconds());
	}
	const Phase was = s_takeover.phase;
	const Phase next = takeover::PhaseBefore(was, (system->*rSystem::publicMethods.IsFight)(), static_cast<int>(*rSystem::staticVars.CurrentBattleFlow));
	if (next != was) {
		if (next == Phase::Off) {
			// The game restarted the replay (System::restart): its round's call plays the recording again.
			// The cadence lets go of the hold at the round's end when the phase drops.
			Finish(true);
			spdlog::info("Takeover: the replay started a round over; the takeover is over");
			return refused;
		}
		// The knockout or the time running out ends the takeover's round; the cadence holds the battle there.
		Enter(next);
		spdlog::info("Takeover: the round is over at frame {}", sf4e::replaytakeover::Cursor(*recorder, Simulated(system)));
	}
	if (s_takeover.phase != Phase::Playing) return refused;
	DWORD* const flags = rSystem::GetSimulationFlags(system);
	if (s_takeover.opening.Settle()) {
		// This update plays the frame taken over as the replay did, so the battle is drawn there before the count-in
		// holds it. The freeze bit a Retry's load or the round's end left is cleared for it.
		MapForPhase();
		s_takeover.holding = false;
		const DWORD before = *flags;
		*flags &= ~static_cast<DWORD>(sf4e::replaytransport::kReplayFreeze);
		s_takeover.frame = sf4e::replaytakeover::Cursor(*recorder, Simulated(system));
		spdlog::info("Takeover: opening at frame {} (flags {:#x}, tasks held {:#x})", s_takeover.frame, before, *rSystem::GetTasksHeld(system));
		return refused;
	}
	MapForPhase();
	// The count-in holds the battle on the frame taken over with the freeze bit, as the round's end is held: no frame
	// is simulated, so the replay's frame (Cursor) stays where it was taken. The pause menu or the panel stops the count.
	// The cadence keeps the bit while it holds (CountingIn); set here too, as the cadence's own write acts from the update after.
	const bool covered = (*flags & sf4e::replaytransport::kPauseOrHold) != 0 || sf4e::training::camera::Phone().PanelShown();
	const bool held = s_takeover.holding;
	s_takeover.holding = s_takeover.countIn.Tick(covered);
	if (s_takeover.holding) *flags |= sf4e::replaytransport::kReplayFreeze;
	else if (held) *flags &= ~static_cast<DWORD>(sf4e::replaytransport::kReplayFreeze);
	const int side = s_takeover.plan.side;
	const std::uint32_t frame = sf4e::replaytakeover::Cursor(*recorder, Simulated(system));
	takeover::FrameFeed feed;
	feed.recorded[0] = s_takeover.recording.At(0, frame);
	feed.recorded[1] = s_takeover.recording.At(1, frame);
	feed.recordingOver = frame >= s_takeover.recording.Frames();
	feed.otherOnRight = OtherOnRight(system, side);
	s_takeover.frame = frame;
	s_takeover.otherWord = takeover::OtherWord(s_takeover.plan, feed);
	return refused;
}

std::optional<sf4e::Pad::SideRead> sf4e::replaytakeover::ReadFor(int side, sf4e::Pad::System& pad) {
	if (s_takeover.phase == Phase::Off || side < 0 || side > 1) return std::nullopt;
	// The update that settles the battle reads the native pads, which the recorder's words land over.
	if (s_takeover.opening.Settling()) return std::nullopt;
	if (side != s_takeover.plan.side) return sf4e::Pad::SideRead{s_takeover.otherWord, s_takeover.otherWord};
	// Both words on every read, mapped first: NativeButtons keeps a menu capture for each.
	sf4e::Pad::SideRead player{pad.NativeButtons(0, false), pad.NativeButtons(0, true)};
	sf4e::selftest::MatchInput(side, player.mapped, player.raw);
	// Nothing reaches the fighter during the count-in: what the player holds at its end is read on the first frame played,
	// as a start buffered before a round's call.
	if (s_takeover.holding) player = {0, 0};
	return player;
}

sf4e::takeover::Phase sf4e::replaytakeover::GetPhase() { return s_takeover.phase; }
sf4e::takeover::Plan sf4e::replaytakeover::GetPlan() { return s_takeover.plan; }

std::uint32_t sf4e::replaytakeover::Cursor(const sf4e::replay::Recorder& recorder, int simulated) {
	if (s_takeover.phase == Phase::Off) return recorder.cursor;
	// The engine counts frames in 16 bits: the difference is taken in them, so a count that wraps still adds up.
	return s_takeover.cursor + static_cast<std::uint16_t>(simulated - s_takeover.simulated);
}

std::uint32_t sf4e::replaytakeover::Frame() { return s_takeover.frame; }

bool sf4e::replaytakeover::CountingIn() { return s_takeover.holding; }
int sf4e::replaytakeover::CountInLeft() { return s_takeover.countIn.Left(); }
int sf4e::replaytakeover::CountInTotal() { return s_takeover.countIn.Total(); }
void sf4e::replaytakeover::OverrideCountIn(int seconds) { s_countInOverride = seconds; }

void sf4e::replaytakeover::End(bool engineAlive) {
	Finish(engineAlive);
	s_takeover.asked.clear();
}
