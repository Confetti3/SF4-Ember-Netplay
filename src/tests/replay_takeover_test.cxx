// Replay takeover's model (common/ReplayTakeover.hxx): the machine every
// game's takeover runs, over a port that says what it was asked; what the
// battle reads for the fighter the player did not take, in SF4's pad word and
// in another game's bits; and SF4's round recording read from the recorder's
// stream form, frame by frame (sf4e__ReplayTakeoverRecording.hxx). The
// commands, their steps and the pad's gestures are the replay controls'
// (ReplayTransportTest).

#include "../common/ReplayTakeover.hxx"
#include "../sf4e/sf4e__ReplayTakeoverRecording.hxx"

#include <cstdint>
#include <string>
#include <vector>

#include "test_support.hxx"

using namespace sf4e::takeover;
using sf4e::replaytakeover::Recording;
using sf4e::replaytakeover::kPadDirections;
namespace replayinputs = sf4e::replayinputs;

namespace {

void TestSteps() {
	// A step acts only in a phase it still applies to: two takes in one batch take one fighter, and nothing retries without a takeover.
	CHECK(Applies(Step::TakePlayer1, Phase::Off) && !Applies(Step::TakePlayer2, Phase::Playing) && !Applies(Step::TakePlayer1, Phase::RoundOver));
	CHECK(!Applies(Step::Retry, Phase::Off) && Applies(Step::Retry, Phase::Playing) && Applies(Step::Retry, Phase::RoundOver));
	CHECK(!Applies(Step::BackToReplay, Phase::Off) && Applies(Step::BackToReplay, Phase::RoundOver));
	for (Phase phase : {Phase::Off, Phase::Playing, Phase::RoundOver}) CHECK(Applies(Step::CycleOther, phase));
}

void TestOthers() {
	// The other fighter's modes go round.
	Other other = Other::FollowReplay;
	const Other order[] = {Other::Stand, Other::Block, Other::LowBlock, Other::FollowReplay};
	for (Other next : order) { other = NextOther(other); CHECK(other == next); }
}

// One 3-byte record: Player 1's 11 bits, then Player 2's, or a repeat of the run before.
void Record(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
	bytes.push_back(static_cast<std::uint8_t>(value)); bytes.push_back(static_cast<std::uint8_t>(value >> 8)); bytes.push_back(static_cast<std::uint8_t>(value >> 16));
}
std::uint32_t Inputs(std::uint16_t p1, std::uint16_t p2) { return p1 | (static_cast<std::uint32_t>(p2) << 11); }

void TestRecording() {
	std::vector<std::uint8_t> bytes;
	Record(bytes, Inputs(replayinputs::Right, 0x10));
	Record(bytes, 0x400000 | 4);  // four more frames of it
	Record(bytes, Inputs(replayinputs::Left | 0x400, 0));
	replayinputs::Round round;
	std::uint32_t played = 0;
	CHECK(replayinputs::ReadStream(bytes.data(), bytes.size(), played, round));
	CHECK(played == 6 && round.frames == 6);
	const Recording recording(round);
	CHECK(recording.Frames() == 6);
	for (std::uint32_t frame = 0; frame < 5; ++frame) CHECK(recording.At(0, frame) == replayinputs::Right && recording.At(1, frame) == 0x10);
	CHECK(recording.At(0, 5) == (replayinputs::Left | 0x400) && recording.At(1, 5) == 0);
	// Select, recorded at 0x400, is the pad word's 0x2000.
	CHECK(replayinputs::PadWord(recording.At(0, 5)) == (replayinputs::Left | 0x2000u));
	// Past the round's end, and for no side, nothing.
	CHECK(recording.At(0, 6) == 0 && recording.At(1, 1000) == 0);
	CHECK(recording.At(2, 0) == 0 && recording.At(-1, 0) == 0);
	// An empty round is all nothing.
	CHECK(Recording().At(0, 0) == 0 && Recording().Frames() == 0);
	// A match longer than the reader takes is refused.
	std::vector<std::uint8_t> endless;
	Record(endless, Inputs(0, 0));
	Record(endless, 0x400000 | 0x3FFFFF);
	replayinputs::Round refused;
	std::uint32_t most = replayinputs::kMostFrames - 2;
	CHECK(!replayinputs::ReadStream(endless.data(), endless.size(), most, refused));
}

void TestOtherWord() {
	// SF4's: followed, the other fighter reads its recorded bits as the pad word.
	CHECK(OtherWord(Other::FollowReplay, replayinputs::PadWord(0x202), true, kPadDirections) == replayinputs::PadWord(0x202));
	// The dummy: still, or holding away from the player's fighter, low or not, in the pad word's directions.
	CHECK(OtherWord(Other::Stand, replayinputs::PadWord(0x202), true, kPadDirections) == 0);
	CHECK(OtherWord(Other::Block, 0, true, kPadDirections) == replayinputs::Right);
	CHECK(OtherWord(Other::Block, 0, false, kPadDirections) == replayinputs::Left);
	CHECK(OtherWord(Other::LowBlock, 0, false, kPadDirections) == (replayinputs::Left | replayinputs::Down));
	CHECK(OtherWord(Other::LowBlock, 0, true, kPadDirections) == (replayinputs::Right | replayinputs::Down));
}

void TestOtherWordInBits() {
	// Another game's word and direction bits: the followed word as given, the dummy that game's away and down.
	const DirectionBits bits{0x40, 0x80, 0x10};
	CHECK(OtherWord(Other::FollowReplay, 0x123, true, bits) == 0x123 && OtherWord(Other::Stand, 0x123, true, bits) == 0);
	CHECK(OtherWord(Other::Block, 0x123, true, bits) == 0x80 && OtherWord(Other::Block, 0x123, false, bits) == 0x40);
	CHECK(OtherWord(Other::LowBlock, 0, true, bits) == 0x90 && OtherWord(Other::LowBlock, 0, false, bits) == 0x50);
}

// A game's side of the machine that does what the test says and notes what it
// was asked, in order.
struct NotingPort final : Port {
	bool keeps = true, putsBack = true;
	std::string asked;
	bool Keep(int side) override { asked += side == 0 ? "keep1 " : "keep2 "; return keeps; }
	bool PutBack() override { asked += "putback "; return putsBack; }
	void Entered(Phase phase) override { asked += phase == Phase::Off ? "off " : phase == Phase::Playing ? "playing " : "roundover "; }
	std::string Take() { std::string taken; taken.swap(asked); return taken; }
};

void TestMachine() {
	using Acted = Machine::Acted;
	Machine machine;
	NotingPort port;
	// Nothing to retry or go back to before a take; the other fighter's choice is any phase's.
	CHECK(machine.Act(Step::Retry, port) == Acted::None && machine.Act(Step::BackToReplay, port) == Acted::None && port.Take().empty());
	CHECK(machine.Act(Step::CycleOther, port) == Acted::None && machine.GetPlan().other == Other::Stand && port.Take().empty());
	// A take the game cannot keep is refused, and nothing moves.
	port.keeps = false;
	CHECK(machine.Act(Step::TakePlayer2, port) == Acted::Refused && port.Take() == "keep2 ");
	CHECK(machine.GetPhase() == Phase::Off && !machine.Taken() && machine.GetPlan().side == 0);
	// A take: the moment kept, the side taken, then playing. A second take finds the phase changed and takes nothing.
	port.keeps = true;
	CHECK(machine.Act(Step::TakePlayer2, port) == Acted::Took && port.Take() == "keep2 playing ");
	CHECK(machine.GetPhase() == Phase::Playing && machine.Taken() && machine.GetPlan().side == 1);
	CHECK(machine.Act(Step::TakePlayer1, port) == Acted::None && port.Take().empty() && machine.GetPlan().side == 1);
	// The round goes on while the battle reads inputs, and ends, once, where it does not.
	CHECK(!machine.EndRound(true, port) && port.Take().empty());
	CHECK(machine.EndRound(false, port) && machine.GetPhase() == Phase::RoundOver && port.Take() == "roundover ");
	CHECK(!machine.EndRound(false, port) && port.Take().empty());
	// Retry: the moment back and playing, from the round's end and while playing alike.
	CHECK(machine.Act(Step::Retry, port) == Acted::PutBack && port.Take() == "putback playing ");
	CHECK(machine.Act(Step::Retry, port) == Acted::PutBack && port.Take() == "putback playing " && machine.GetPhase() == Phase::Playing);
	// Back to the replay: the moment back, and no takeover.
	CHECK(machine.Act(Step::BackToReplay, port) == Acted::PutBack && port.Take() == "putback off " && !machine.Taken());
	// A moment that cannot be put back ends the takeover; that is no refusal.
	CHECK(machine.Act(Step::TakePlayer1, port) == Acted::Took && port.Take() == "keep1 playing ");
	port.putsBack = false;
	CHECK(machine.Act(Step::BackToReplay, port) == Acted::Lost && port.Take() == "putback off " && !machine.Taken());
	// The battle's end: no takeover, the port not called, the plan kept.
	port.putsBack = true;
	CHECK(machine.Act(Step::TakePlayer2, port) == Acted::Took && port.Take() == "keep2 playing ");
	machine.End();
	CHECK(machine.GetPhase() == Phase::Off && port.Take().empty() && machine.GetPlan().side == 1 && machine.GetPlan().other == Other::Stand);
	CHECK(!machine.EndRound(false, port) && port.Take().empty());
}

}

int main() {
	TestSteps();
	TestOthers();
	TestRecording();
	TestOtherWord();
	TestOtherWordInBits();
	TestMachine();
	return 0;
}
