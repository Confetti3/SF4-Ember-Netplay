// Replay takeover's model (common/ReplayTakeover.hxx): a round's recording
// read from the recorder's stream form, frame by frame, and what the battle
// reads for the fighter the player did not take. The commands, their steps and
// the pad's gestures are the replay controls' (ReplayTransportTest).

#include "../common/PictureThumb.hxx"
#include "../common/ReplayTakeover.hxx"
#include "../common/TaskHold.hxx"

#include <cstdint>
#include <vector>

#include "test_support.hxx"

using namespace sf4e::takeover;
namespace replayinputs = sf4e::replayinputs;

namespace {

void TestSteps() {
	// A step acts only in a phase it still applies to: two takes in one batch take one fighter, and nothing retries without a takeover.
	CHECK(Applies(Step::TakePlayer1, Phase::Off) && !Applies(Step::TakePlayer2, Phase::Playing) && !Applies(Step::TakePlayer1, Phase::RoundOver));
	CHECK(!Applies(Step::Retry, Phase::Off) && Applies(Step::Retry, Phase::Playing) && Applies(Step::Retry, Phase::RoundOver));
	CHECK(!Applies(Step::BackToReplay, Phase::Off) && Applies(Step::BackToReplay, Phase::RoundOver));
	for (Phase phase : {Phase::Off, Phase::Playing, Phase::RoundOver}) CHECK(Applies(Step::CycleOther, phase));
}

void TestPhases() {
	// The round under a takeover ends out of the fight and is held there; nothing happens without one.
	// The flows are the game's (BattleFlow): -1 none, 1 READY, 2 FIGHT, 3 FINISH, 4 ROUND_RESULT, 10 BTL_START, 12 MATCH_START, 14 ROUND_START, 15 ROUND_OVER.
	CHECK(PhaseBefore(Phase::Playing, true, 2) == Phase::Playing);
	for (const int flow : {2, 3, 4, 15}) {
		CHECK(PhaseBefore(Phase::Playing, false, flow) == Phase::RoundOver);
		CHECK(PhaseBefore(Phase::RoundOver, false, flow) == Phase::RoundOver);
	}
	CHECK(PhaseBefore(Phase::RoundOver, true, 2) == Phase::RoundOver);
	CHECK(PhaseBefore(Phase::Off, false, 3) == Phase::Off && PhaseBefore(Phase::Off, true, 2) == Phase::Off);
	// The game's Restart (System::restart) sets a round up under the takeover, playing or held:
	// no flow, then the battle's, match's and round's start and the round's call. The takeover
	// ends, so the restarted replay is not held at its start.
	for (const int flow : {-1, 10, 12, 14, 1}) {
		CHECK(RoundSetUp(flow));
		CHECK(PhaseBefore(Phase::Playing, false, flow) == Phase::Off);
		CHECK(PhaseBefore(Phase::RoundOver, false, flow) == Phase::Off);
	}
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
	FrameFeed feed;
	feed.recorded[0] = 0x101; feed.recorded[1] = 0x202;
	Plan plan;
	// Followed: the other fighter reads its recorded word, whichever side was taken.
	plan.side = 0;
	CHECK(OtherWord(plan, feed) == replayinputs::PadWord(0x202));
	plan.side = 1;
	CHECK(OtherWord(plan, feed) == replayinputs::PadWord(0x101));
	// Past the recording's end it has nothing to play: it blocks away from the player rather than stand still.
	feed.recorded[0] = feed.recorded[1] = 0; feed.recordingOver = true;
	CHECK(OtherWord(plan, feed) == replayinputs::Left);
	feed.otherOnRight = true;
	CHECK(OtherWord(plan, feed) == replayinputs::Right);
	feed.recordingOver = false; feed.otherOnRight = false;
	CHECK(OtherWord(plan, feed) == 0);
	feed.recorded[0] = 0x101; feed.recorded[1] = 0x202;
	// The dummy: still, or holding away from the player's fighter, low or not.
	plan.side = 0; plan.other = Other::Stand;
	CHECK(OtherWord(plan, feed) == 0);
	plan.other = Other::Block;
	feed.otherOnRight = true;
	CHECK(OtherWord(plan, feed) == replayinputs::Right);
	feed.otherOnRight = false;
	CHECK(OtherWord(plan, feed) == replayinputs::Left);
	plan.other = Other::LowBlock;
	CHECK(OtherWord(plan, feed) == (replayinputs::Left | replayinputs::Down));
	feed.otherOnRight = true;
	CHECK(OtherWord(plan, feed) == (replayinputs::Right | replayinputs::Down));
}

void TestCountInChoices() {
	// Off, 1, 3 or 5 seconds, 1 at first; anything else saved reads as the default.
	CHECK(kCountInDefault == 1);
	for (const int seconds : {0, 1, 3, 5}) CHECK(ValidCountIn(seconds) && CountInOrDefault(seconds) == seconds);
	for (const int seconds : {-1, 2, 4, 6, 60}) CHECK(!ValidCountIn(seconds) && CountInOrDefault(seconds) == kCountInDefault);
	// Right (and A) goes on round the list, Left back.
	CHECK(StepCountIn(0, 1) == 1 && StepCountIn(1, 1) == 3 && StepCountIn(3, 0) == 5 && StepCountIn(5, 1) == 0);
	CHECK(StepCountIn(0, -1) == 5 && StepCountIn(3, -1) == 1 && StepCountIn(7, 1) == 3);
}

// Holds updates until its frames are counted; returns how many it held.
int HeldUpdates(CountIn& countIn, int most = 1000) {
	int held = 0;
	while (held < most && countIn.Tick(false)) ++held;
	return held;
}

void TestCountIn() {
	for (const int seconds : {1, 3, 5}) {
		// A take starts it, either side, and it holds the battle for its seconds, then lets play start.
		for (const Step take : {Step::TakePlayer1, Step::TakePlayer2}) {
			CountIn countIn;
			countIn.After(take, seconds);
			CHECK(countIn.Active() && countIn.Total() == seconds * kCountInFrames && SecondsLeft(countIn.Left()) == seconds);
			CHECK(CountInFilled(countIn.Left(), countIn.Total()) == 0.f);
			CHECK(HeldUpdates(countIn) == seconds * kCountInFrames);
			CHECK(!countIn.Active() && !countIn.Tick(false) && CountInFilled(countIn.Left(), countIn.Total()) == 1.f);
		}
	}
	// Off holds nothing.
	CountIn off;
	off.After(Step::TakePlayer1, 0);
	CHECK(!off.Active() && !off.Tick(false));
	off.After(Step::Retry, 0);
	CHECK(HeldUpdates(off) == 0);
	// Every Retry starts it again, and one during the count-in starts it over.
	CountIn countIn;
	countIn.After(Step::TakePlayer1, 3);
	for (int i = 0; i < 100; ++i) countIn.Tick(false);
	CHECK(countIn.Left() == 180 - 100 && SecondsLeft(countIn.Left()) == 2);
	countIn.After(Step::Retry, 3);
	CHECK(countIn.Left() == 180 && HeldUpdates(countIn) == 180);
	countIn.After(Step::Retry, 1);
	CHECK(countIn.Left() == 60);
	// The pause menu or the panel holds the battle without counting.
	for (int i = 0; i < 500; ++i) CHECK(countIn.Tick(true));
	CHECK(countIn.Left() == 60);
	// Back to the replay ends it: no count-in there.
	countIn.After(Step::BackToReplay, 3);
	CHECK(!countIn.Active() && !countIn.Tick(false));
	// What the other fighter does is no new start.
	countIn.After(Step::CycleOther, 3);
	CHECK(!countIn.Active());
	countIn.After(Step::TakePlayer2, 5);
	countIn.After(Step::CycleOther, 5);
	CHECK(countIn.Left() == 300);
	countIn.Cancel();
	CHECK(!countIn.Active() && countIn.Total() == 0);
	// A seconds value that is no choice counts nothing.
	countIn.Start(2);
	CHECK(!countIn.Active());
}

}

// A take and every Retry play one update from the save with the recorder before
// the count-in holds (the battle is drawn on the frame taken over, and exact),
// then the recorder stops before the next update. Back to the replay and the
// other fighter's choice open nothing.
void TestOpening() {
	for (const Step step : {Step::TakePlayer1, Step::TakePlayer2, Step::Retry}) {
		Opening opening;
		CountIn countIn;
		opening.After(step); countIn.After(step, 1);
		CHECK(!opening.Settling() && !opening.TakeStop());
		// The update after the step settles: the count-in has not counted, and the battle reads the recorder.
		CHECK(opening.Settle() && opening.Settling() && countIn.Left() == kCountInFrames);
		// Before the next update the recorder stops, once; from then on the count-in holds it.
		CHECK(opening.TakeStop() && !opening.Settling() && !opening.TakeStop() && !opening.Settle());
		CHECK(HeldUpdates(countIn) == kCountInFrames);
	}
	// A Retry during the count-in settles again, and one before the recorder stopped too.
	Opening opening;
	opening.After(Step::TakePlayer1);
	CHECK(opening.Settle());
	opening.After(Step::Retry);
	CHECK(opening.TakeStop() && opening.Settle() && opening.Settling());
	// Back to the replay drops it: nothing settles, and the recorder is not stopped.
	opening.After(Step::BackToReplay);
	CHECK(!opening.Settling() && !opening.TakeStop() && !opening.Settle());
	opening.After(Step::CycleOther);
	CHECK(!opening.Settle());
	opening.After(Step::Retry);
	opening.Cancel();
	CHECK(!opening.Settle() && !opening.TakeStop());
}

// The self-test's picture copy (PictureThumb.hxx): grey from BGRA rows, and the mean difference a pixel.
void TestPictureThumb() {
	// Two rows of two pixels, the second row padded: white, black / grey, red.
	const std::uint8_t pixels[] = {255, 255, 255, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		128, 128, 128, 0, 0, 0, 255, 0, 0, 0, 0, 0};
	const sf4e::picture::Thumb a = sf4e::picture::FromBgra(pixels, 12, 2, 2);
	CHECK(a.width == 2 && a.height == 2 && a.luma.size() == 4);
	CHECK(a.luma[0] == 255 && a.luma[1] == 0 && a.luma[2] == 128 && a.luma[3] == 76);
	CHECK(sf4e::picture::Difference(a, a) == 0.f);
	sf4e::picture::Thumb b = a;
	b.luma[1] = 40;
	CHECK(sf4e::picture::Difference(a, b) == 10.f);
	sf4e::picture::Thumb small; small.width = 1; small.height = 1; small.luma = {0};
	CHECK(sf4e::picture::Difference(a, small) < 0);
	CHECK(sf4e::picture::Difference(sf4e::picture::Thumb(), a) < 0);
}

// The game's pause state as 0x5DBAA0 runs it after the cadence (TaskHold.hxx): the update core's tasks suspended or
// running, and its record of what it last did. A save keeps the tasks, and SaveState keeps the record with them
// (d.tasksHeld): a load puts both back.
struct PauseState {
	bool suspended = false;
	unsigned long record = 0;
	void Update(unsigned flags) {
		const unsigned long hold = (flags & sf4e::NativeTaskHoldFlags) != 0 ? 1 : 0;
		if (hold != record) { suspended = hold != 0; record = hold; }
	}
};
void TestTasksHeldRecord() {
	constexpr unsigned freeze = 0x8;
	PauseState game;
	// Paused (the replay's freeze), a take saves the battle with its tasks held.
	game.Update(freeze);
	CHECK(game.suspended && game.record == 1);
	const bool savedSuspended = game.suspended;
	const unsigned long savedRecord = game.record;
	// The opening clears the freeze and the tasks run; the count-in holds them, and play runs them again.
	game.Update(0); CHECK(!game.suspended);
	game.Update(freeze); game.Update(0);
	CHECK(!game.suspended && game.record == 0);
	// Retry while playing loads the tasks as saved, held, and with them the record: the opening runs them.
	game.suspended = savedSuspended;
	game.record = savedRecord;
	game.Update(0);
	CHECK(!game.suspended && game.record == 0);
	// Without the record the opening and the count-in leave them held (12-20: the Retry's count-in showed the frame
	// played last), and only play after it runs them.
	PauseState unrecorded;
	unrecorded.suspended = savedSuspended;
	unrecorded.Update(0); CHECK(unrecorded.suspended);
	unrecorded.Update(freeze); CHECK(unrecorded.suspended);
	unrecorded.Update(0); CHECK(!unrecorded.suspended);
	// A save made while playing, loaded while paused: its tasks run, and the record says so.
	PauseState paused;
	paused.Update(freeze);
	paused.suspended = false;
	paused.record = 0;
	paused.Update(freeze);
	CHECK(paused.suspended && paused.record == 1);
}

// Back to the replay puts back what the replay was doing at the take: paused or playing, and its speed. Only Back does.
void TestResume() {
	Resume resume;
	Resume::State state;
	resume.Remember({true, 2});
	resume.BackToReplay();
	CHECK(resume.Restore(state) && state.paused && state.divisor == 2);
	// A takeover ended any other way (the game's Restart) plays as recorded: nothing to put back.
	resume.Remember({true, 1});
	CHECK(!resume.Restore(state));
	// A take made while playing goes back to playing at 1x.
	resume.Remember({false, 1});
	resume.BackToReplay();
	CHECK(resume.Restore(state) && !state.paused && state.divisor == 1);
	// Back once is spent: the next take's end is not a Back unless it asks.
	CHECK(!resume.Restore(state));
	// A new take forgets a Back left over from before it.
	resume.BackToReplay();
	resume.Remember({true, 1});
	CHECK(!resume.Restore(state));
}

int main() {
	TestSteps();
	TestPhases();
	TestOthers();
	TestRecording();
	TestOtherWord();
	TestCountInChoices();
	TestCountIn();
	TestOpening();
	TestPictureThumb();
	TestTasksHeldRecord();
	TestResume();
	return 0;
}
