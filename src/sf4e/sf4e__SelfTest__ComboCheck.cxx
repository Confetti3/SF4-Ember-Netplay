#include "sf4e__SelfTest.hxx"

#include <cmath>
#include <string>
#include <vector>

#include "../Dimps/Dimps__Game__Battle.hxx"
#include "../training/MoveInputs.hxx"
#include "../training/RemoteProtocol.hxx"
#include "../training/TrainingRuntime.hxx"
#include "sf4e__GameEvents.hxx"

// The Combo check test: Training entered from the main menu as Training
// select does, Ryu against Ryu; Player 1's combo recorded as the lab plays it,
// then checked against a few fighters as the dummy, each loaded in turn
// through Training's own character select. Ryu, the fighter it was recorded
// on, has to take every hit. A position saved away from where the recording
// began is where every run starts, after each load too, and the battle the
// last load left still has it saved. Then a position saved in the corner
// puts the dummy on the wall, and a saved combo played as the phone plays it
// starts where it was saved.
namespace sf4e { namespace selftest {
namespace {

using training::Action;
using training::Mode;
namespace cc = training::combo_check;

// Walked up to the dummy, then two jabs into a fireball.
constexpr const char* kCombo = "[6]100f > 2LP > 2LP xx 236LP";
const std::vector<int> kFighters = { 0, 3, 7 };
// The saved position: left of the middle, the dummy on Player 1's right.
constexpr float kSaved[2] = { -4.0f, -2.5f };
// Saved in the corner: the dummy against the wall on the right.
constexpr float kCorner[2] = { 6.0f, 7.5f };
// The phone's saved combo begins here.
constexpr float kPhone[2] = { -3.0f, -1.5f };

enum class Stage { ToTraining, Record, Recording, Checking, Corner, Phone, Done };
struct Lab : Steps<Stage> {
	std::uint64_t comboId = 0;
	// The dummy's x as each run's playback began.
	bool playing = false;
	std::vector<float> starts;
	// Both fighters' x as the corner check's or the phone's playback began.
	bool seen = false, countdown = false;
	float at[2] = { 0, 0 };
} s_lab;

bool Send(training::Command command) {
	command.generation = training::ReadPlace().generation;
	return training::Submit(std::move(command));
}
bool Send(Action action) { training::Command command; command.action = action; return Send(std::move(command)); }

void Report(const cc::FightView& check) {
	for (const auto& run : check.runs) {
		const std::string what = "fighter " + std::to_string(run.fighter) + (run.crouching ? " crouching" : " standing");
		// Only Ryu has to take it all; the others are what the check is for.
		Say(run.done && (run.fighter != 0 || cc::Landed(run, check.hits)), what, std::to_string(run.hits) + " of " + std::to_string(check.hits) + " hits" + (run.done ? "" : ", not run"));
	}
	Say(check.runs.size() == kFighters.size() * 2, "runs", std::to_string(check.runs.size()) + " of " + std::to_string(kFighters.size() * 2));
	// Only the dummy: Player 1 may already have walked when a playback is seen.
	for (std::size_t run = 0; run < s_lab.starts.size(); ++run)
		Say(std::abs(s_lab.starts[run] - kSaved[1]) < 0.05f, "start " + std::to_string(run + 1), "dummy at x " + std::to_string(s_lab.starts[run]) + ", saved " + std::to_string(kSaved[1]));
	Say(s_lab.starts.size() == check.runs.size(), "starts", std::to_string(s_lab.starts.size()) + " playbacks seen");
}
// Where both fighters stood as a playback began, against where they were put.
// Player 1 may have taken a step by then; a dummy put on the wall stands as
// close to it as its body lets it (the game's own wall, 0.0625 off for Dhalsim).
void SayStart(const char* what, const float (&at)[2], const float (&want)[2], float dummyOff = 0.05f) {
	Say(std::abs(at[1] - want[1]) < dummyOff && std::abs(at[0] - want[0]) < 0.2f, what,
		"fighters at x " + std::to_string(at[0]) + " " + std::to_string(at[1]) + ", placed " + std::to_string(want[0]) + " " + std::to_string(want[1]));
}
// The first frame of a playback: both fighters' x.
bool SeePlayback(Lab& lab, const training::View& view) {
	if (!lab.seen && view.available && view.mode == Mode::Playback) { lab.seen = true; lab.at[0] = view.x[0]; lab.at[1] = view.x[1]; }
	return lab.seen;
}
}

bool StartComboCheck() {
	GameEvents::TrainingSides sides;
	for (auto& side : sides.sides) { side.charaID = 0; side.unc_edition = Dimps::Game::Battle::ED_USF4; }
	GameEvents::TrainingMode::Choose(sides);
	s_lab.Enter(Stage::ToTraining);
	return true;
}

void TickComboCheck() {
	Lab& lab = s_lab;
	lab.waited++;
	const training::View view = training::ReadView();
	switch (lab.stage) {
	case Stage::ToTraining:
		if (view.available && view.ready && view.check.free) lab.held++; else lab.held = 0;
		if (lab.held > kSecond) { Say(true, "training", "Ryu against Ryu, the lab is in"); lab.Enter(Stage::Record); }
		else if (lab.Late(120)) lab.Fail("training", view.available ? "the round never began" : "Training never came up");
		break;
	case Stage::Record: {
		std::vector<std::string> steps; combo::Compiled compiled; std::string error;
		if (!combo::ParseSteps(kCombo, steps, error) || !combo::Synthesize(steps, true, compiled, error)) { lab.Fail("record", error); break; }
		training::Command loop; loop.action = Action::Loop; loop.loop = false;
		training::Command load; load.action = Action::Load; load.side = 0; load.frames = std::move(compiled.frames);
		lab.comboId = view.check.comboId;
		if (!Send(loop) || !Send(Action::ComboRecord) || !Send(std::move(load)) || !Send(Action::Play)) { lab.Fail("record", "the lab did not take the commands"); break; }
		lab.Enter(Stage::Recording);
		break;
	}
	case Stage::Recording:
		// The fight's prompt counts down once the combo has been let go.
		if (cc::RecordPrompt(view.check).kind == cc::Prompt::Keeping) lab.countdown = true;
		if (view.check.comboId != lab.comboId && view.mode == Mode::Idle) {
			const auto combo = training::LastCombo();
			Say(combo.hits >= 3, "record", std::to_string(combo.frames.size()) + " frames, " + std::to_string(combo.hits) + " hits");
			Say(lab.countdown && view.checkpoint, "record prompt", std::string(lab.countdown ? "counted down" : "no countdown") + (view.checkpoint ? ", position saved for it" : ", nothing saved"));
			training::Command place; place.action = Action::Place; place.place[0] = kSaved[0]; place.place[1] = kSaved[1];
			training::Command start; start.action = Action::ComboStart;
			start.check.fighters = kFighters; start.check.fast = true;
			if (!Send(std::move(place)) || !Send(Action::Save) || !Send(std::move(start))) { lab.Fail("check", "Combo check did not start from a saved position"); break; }
			lab.starts.clear(); lab.playing = false;
			lab.Enter(Stage::Checking);
		}
		else if (lab.Late(20)) lab.Fail("record", "the recording never ended");
		break;
	case Stage::Checking:
		// Running from the frame after it was sent; a load between runs shows no Training.
		if (view.available && view.mode == Mode::Playback && !lab.playing) lab.starts.push_back(view.x[1]);
		lab.playing = view.available && view.mode == Mode::Playback;
		if (view.check.running) lab.held = 1;
		else if (lab.held && view.available) {
			Report(view.check);
			Say(view.checkpoint, "saved again", view.checkpoint ? "the last dummy's battle has the position saved" : "nothing is saved after the loads");
			// The dummy loaded last, standing, from a position saved in the corner.
			training::Command place; place.action = Action::Place; place.place[0] = kCorner[0]; place.place[1] = kCorner[1];
			training::Command corner; corner.action = Action::ComboStart;
			corner.check.fighters = { kFighters.back() }; corner.check.crouching = false;
			if (!Send(std::move(place)) || !Send(Action::Save) || !Send(std::move(corner))) { lab.Fail("corner", "the corner check did not start"); break; }
			lab.seen = false; lab.Enter(Stage::Corner);
			break;
		}
		if (lab.Late(300)) { Send(Action::ComboStop); Report(view.check); lab.Fail("check", "the check did not finish in 5 minutes"); }
		break;
	case Stage::Corner:
		SeePlayback(lab, view);
		if (view.check.running) lab.held = 1;
		else if (lab.held && view.available) {
			if (lab.seen) SayStart("corner", lab.at, kCorner, 0.15f); else lab.Fail("corner", "no playback was seen");
			// A saved combo as the phone plays it (RemoteServer ComboOrder).
			training::SavedCombo saved; saved.frames = training::LastCombo().frames; saved.x[0] = kPhone[0]; saved.x[1] = kPhone[1];
			bool sent = true;
			for (auto& command : training::remote::ComboPlayCommands(saved, training::ReadPlace().generation)) sent &= training::Submit(std::move(command));
			if (!sent) { lab.Fail("phone", "the phone's combo was not taken"); break; }
			lab.seen = false; lab.Enter(Stage::Phone);
			break;
		}
		if (lab.Late(60)) { Send(Action::ComboStop); lab.Fail("corner", "the corner check did not finish"); }
		break;
	case Stage::Phone:
		if (SeePlayback(lab, view) && view.mode == Mode::Idle) { SayStart("phone", lab.at, kPhone); lab.Enter(Stage::Done); Finish(); }
		else if (lab.Late(20)) lab.Fail("phone", lab.seen ? "the phone's combo never ended" : "the phone's combo never played");
		break;
	case Stage::Done: break;
	}
}

} }
