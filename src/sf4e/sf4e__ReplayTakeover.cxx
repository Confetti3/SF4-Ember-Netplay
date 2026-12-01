#include "sf4e__ReplayTakeover.hxx"

#include <utility>
#include <vector>

#include <spdlog/spdlog.h>

#include "../Dimps/Dimps__Game__Battle.hxx"
#include "../Dimps/Dimps__Game__Battle__System.hxx"
#include "../Dimps/Dimps__Pad.hxx"
#include "../common/PadBindingRecords.hxx"
#include "../common/ReplayRecorder.hxx"
#include "sf4e__BattleFighters.hxx"
#include "sf4e__Game__Battle__System.hxx"
#include "sf4e__ReplayPlayback.hxx"
#include "sf4e__ReplayTakeoverRecording.hxx"
#include "sf4e__SelfTest.hxx"

namespace {
using rSystem = Dimps::Game::Battle::System;
using rPad = Dimps::Pad::System;
using fSystem = sf4e::Game::Battle::System;
namespace takeover = sf4e::takeover;
using takeover::Phase;
using takeover::Step;
using Acted = takeover::Machine::Acted;
using sf4e::replaytakeover::Recording;

// The takeover (takeover::Machine: its phase and plan) and the moment it
// began, kept until it ends: the battle as saved (optional to the match, as a
// replay's snapshots are), and the recorder's cursor and the battle's frames
// simulated there. The update after a load plays record `cursor`, and each
// frame simulated since moves it on by one; a load puts the count back with
// the battle.
struct Takeover {
	takeover::Machine machine;
	fSystem::SaveState save;
	std::uint32_t cursor = 0;
	int simulated = 0;
	Recording recording;
	// The record the update under way plays, and the other fighter's word for it.
	std::uint32_t frame = 0;
	unsigned otherWord = 0;
	std::vector<Step> asked;
	sf4e::gamepads::FightMappingLoan mapping;
	Takeover() { save.stake = sf4e::memento::Stake::Optional; }
} s_takeover;

int Simulated(rSystem* system) { return rSystem::GetNumFramesSimulated_FixedPoint(system)->integral; }

// Whether the fighter not taken stands to the right of the player's.
bool OtherOnRight(rSystem* system, int side) {
	const auto roots = sf4e::battle::ReadRoots(system);
	return roots[0] && roots[1] && roots[1 - side][0] > roots[side][0];
}

// The round the recorder plays, from its own stream (ReplayRecorder.hxx), so a
// replay the game's own list started is taken over as one Ember started is.
// False when there is nothing whole to follow.
bool ReadRound(const sf4e::replay::Recorder& recorder, Recording& out) {
	if (recorder.round < 0 || recorder.round >= sf4e::replay::kStreams) return false;
	const auto& stream = recorder.streams[recorder.round];
	sf4e::replayinputs::Round round;
	std::uint32_t played = 0;
	if (!stream.buffer || !sf4e::replayinputs::ReadStream(stream.buffer, stream.bytes, played, round) || !round.frames) return false;
	out = Recording(round);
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
	if (s_takeover.machine.GetPhase() == Phase::Playing) s_takeover.mapping.Hold(mapping);
	else s_takeover.mapping.Return(mapping);
}

void GiveBack(bool engineAlive) {
	if (!s_takeover.save.used) return;
	if (engineAlive) fSystem::SaveState::Free(&s_takeover.save);
	else fSystem::SaveState::Reclaim(&s_takeover.save, "replay_takeover", 0);
}

// A save that does not load leaves the battle, as a replay's jump back does;
// the takeover is over then.
bool Load(rSystem* system) {
	if (fSystem::SaveState::Load(&s_takeover.save)) return true;
	spdlog::error("Takeover: the save did not load; leaving the battle");
	*rSystem::GetReadyState(system) = rSystem::RS_ISLEAVING;
	return false;
}

// Only in the fight, with a round to follow: the cadence takes a takeover's
// command only under Ember's controls, and the fight may end before it acts.
// False when it cannot begin.
bool Begin(rSystem* system, const sf4e::replay::Recorder& recorder) {
	if (!(system->*rSystem::publicMethods.IsFight)()) return false;
	Recording recording;
	if (!ReadRound(recorder, recording)) { spdlog::warn("Takeover: round {} has no recording to follow", recorder.round + 1); return false; }
	if (!fSystem::SaveState::Save(&s_takeover.save)) { spdlog::warn("Takeover: the battle could not be saved"); return false; }
	fSystem::SaveState::ForgetFinishedSounds(&s_takeover.save);
	s_takeover.cursor = recorder.cursor;
	s_takeover.simulated = Simulated(system);
	s_takeover.recording = std::move(recording);
	return true;
}

// SF4's side of the machine (takeover::Port), over the battle update under way
// and the recorder playing it: the battle's save is the moment kept, and its
// load puts it back. While a fighter is taken the recorder stops, so its
// recorded words no longer land over what the battle reads (a load brings it
// back playing, as it was saved); in every phase the pad system maps for it
// (MapForPhase); and once the takeover is over its save is given back.
class Sf4Port final : public takeover::Port {
public:
	Sf4Port(rSystem* system, sf4e::replay::Recorder& recorder) : system_(system), recorder_(recorder) {}
	bool Keep(int) override { return Begin(system_, recorder_); }
	bool PutBack() override { return Load(system_); }
	void Entered(Phase phase) override {
		if (phase == Phase::Playing) recorder_.mode = sf4e::replay::RecorderStopped;
		if (phase == Phase::Off) GiveBack(true);
		MapForPhase();
	}
private:
	rSystem* system_;
	sf4e::replay::Recorder& recorder_;
};
}

void sf4e::replaytakeover::Ask(Step step) { s_takeover.asked.push_back(step); }

std::uint32_t sf4e::replaytakeover::BeforeUpdate(rSystem* system) {
	sf4e::replay::Recorder* recorder = sf4e::replayplayback::OfflineRecorder();
	const auto asked = std::exchange(s_takeover.asked, {});
	takeover::Machine& machine = s_takeover.machine;
	// A step acts on a replay the recorder plays, or on the takeover holding one.
	if (!recorder || (!machine.Taken() && recorder->mode != sf4e::replay::RecorderPlaying)) return 0;
	Sf4Port port(system, *recorder);
	std::uint32_t refused = 0;
	for (const Step step : asked) {
		switch (machine.Act(step, port)) {
		case Acted::Refused: ++refused; break;
		case Acted::Took:
			spdlog::info("Takeover: player {} taken at frame {} of round {} ({} recorded)", machine.GetPlan().side + 1, recorder->cursor,
				recorder->round + 1, s_takeover.recording.Frames());
			break;
		case Acted::None: case Acted::PutBack: case Acted::Lost: break;
		}
	}
	if (machine.GetPhase() != Phase::Playing) return refused;
	// The knockout or the time running out ends the takeover's round; the cadence holds the battle there.
	if (machine.EndRound((system->*rSystem::publicMethods.IsFight)(), port)) {
		spdlog::info("Takeover: the round is over at frame {}", sf4e::replaytakeover::Cursor(*recorder, Simulated(system)));
		return refused;
	}
	MapForPhase();
	const takeover::Plan& plan = machine.GetPlan();
	const std::uint32_t frame = sf4e::replaytakeover::Cursor(*recorder, Simulated(system));
	s_takeover.frame = frame;
	s_takeover.otherWord = takeover::OtherWord(plan.other, sf4e::replayinputs::PadWord(s_takeover.recording.At(1 - plan.side, frame)),
		OtherOnRight(system, plan.side), sf4e::replaytakeover::kPadDirections);
	return refused;
}

std::optional<sf4e::Pad::SideRead> sf4e::replaytakeover::ReadFor(int side, sf4e::Pad::System& pad) {
	if (!s_takeover.machine.Taken() || side < 0 || side > 1) return std::nullopt;
	if (side != s_takeover.machine.GetPlan().side) return sf4e::Pad::SideRead{s_takeover.otherWord, s_takeover.otherWord};
	// Both words on every read, mapped first: NativeButtons keeps a menu capture for each.
	sf4e::Pad::SideRead player{pad.NativeButtons(0, false), pad.NativeButtons(0, true)};
	sf4e::selftest::MatchInput(side, player.mapped, player.raw);
	return player;
}

sf4e::takeover::Phase sf4e::replaytakeover::GetPhase() { return s_takeover.machine.GetPhase(); }
sf4e::takeover::Plan sf4e::replaytakeover::GetPlan() { return s_takeover.machine.GetPlan(); }

std::uint32_t sf4e::replaytakeover::Cursor(const sf4e::replay::Recorder& recorder, int simulated) {
	if (!s_takeover.machine.Taken()) return recorder.cursor;
	// The engine counts frames in 16 bits: the difference is taken in them, so a count that wraps still adds up.
	return s_takeover.cursor + static_cast<std::uint16_t>(simulated - s_takeover.simulated);
}

std::uint32_t sf4e::replaytakeover::Frame() { return s_takeover.frame; }

void sf4e::replaytakeover::End(bool engineAlive) {
	GiveBack(engineAlive);
	s_takeover.machine.End();
	MapForPhase();
	s_takeover.asked.clear();
}
