// The takeover test (docs/design/REPLAY_TAKEOVER.md), on a replay the battle
// log plays out of Ember's archive (its largest, for a long first round). It
// sends the takeover's commands as the keys do (replayplayback::Submit) and
// plays the fighter taken itself (MatchInput). Each pass plays kPass frames
// from the moment taken; frames are compared by the replay's frame they stand
// at (the view's cursor), so a tick that sees two updates or none costs a
// sample, never a false difference.
//   StepBack  before any takeover: the replay plays a few seconds, keeping each
//             frame's positions, pauses, and steps back kStepsBack frames as
//             Shift+F2 does: each press stands one frame further back, stays
//             paused there, and shows the positions the forward pass had there.
//             LT then goes back to the round's start, paused, and play goes on
//             from there, so the passes below start where they always did.
//   CountIn   then, with a 1 s count-in: P1 taken walking right, the fight
//             has to stand still on the frame taken over until the circle is
//             full, the walk held all the while, then play on. Retry counts
//             in again from the same frame, showing the take's positions from
//             its first tick, a second Retry during it starts it over, and Back to the replay during a count-in plays on at once. The
//             passes below run with the count-in Off.
//   Followed  P1 taken and played as recorded, P2 following: the recording.
//   Taken     Retry, P1 walking right then left: it has to differ.
//   Retried   Retry, the same walk: equal to Taken, frame for frame.
//   Recorded  Back to the replay: equal to Followed.
//   Tables    while P1 is taken the game maps buttons through its fight
//             tables; back in the replay its pad system is as it was before.
//   Stand, Block, Low   P2 taken and still, P1 the dummy, one Retry apart:
//             blocking walks P1 away, and a low block is another stance.
//   Followed2 one Retry on, P2 played as recorded and P1 following, then
//             back to the replay from that frame (Recorded2): equal, so the
//             fighter not taken plays its recording whichever side is taken.
//   Select    the game's Select (its half speed flag flipped, as 0x484170
//             does) opens the side picker and pauses the replay there; Select
//             again shuts it and the replay plays on at its speed. Opened
//             again, Right and Confirm take P2 from the frame it opened at
//             (SelectTaken, P2 walking), and Select during the takeover goes
//             back to where it began (SelectRetried, the same walk): equal.
//   RoundEnd  near the round's end the replay pauses, steps three frames back and P1 is taken again from there, with a 1 s count-in,
//             and played as recorded, so the round ends under the takeover:
//             the battle has to hold there, Retry has to bring the fight
//             back, and Back to the replay has to play on.
//   Pictures  each Retry's count-in has to show the take's picture on the
//             screen (selftest::Picture), not the frame played last: after
//             play (CountInRetry) and from the held round's end (Again).
//   Roam      a Retry after six seconds of play in which P1 walks into P2 and
//             jumps back across the stage, so the camera moves well away:
//             the count-in has to show the take's view, its camera (targets,
//             follow points, view) as the take's count-in held it from the
//             first tick and mid-way, and the take's picture at its first
//             ticks and mid-way. Once after a take from a paused replay
//             stepped back frame by frame (after StepBack, the dev PC flow of
//             12-20), and once after the take of CountIn.
#include "sf4e__SelfTest.hxx"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include <spdlog/spdlog.h>

#include "../Dimps/Dimps__Game__Battle__Chara.hxx"
#include "../Dimps/Dimps__Game__Battle__System.hxx"
#include "../Dimps/Dimps__Pad.hxx"
#include "../common/PadBindingRecords.hxx"
#include "../common/ReplayTakeover.hxx"
#include "../platform/ReplayFiles.hxx"
#include "../platform/Utf8.hxx"
#include "sf4e__BattleFighters.hxx"
#include "sf4e__GameEvents.hxx"
#include "sf4e__ReplayPlayback.hxx"
#include "sf4e__ReplayStore.hxx"
#include "sf4e__ReplayTakeover.hxx"
#include "../training/CameraControl.hxx"

namespace sf4e { namespace selftest {
namespace {
namespace fs = std::filesystem;
using rSystem = Dimps::Game::Battle::System;
using replaystore::Step;
using replaytransport::Command;
using takeover::Phase;

enum class Stage { Listing, Watch, Watching, Done };
enum class Pass { Waiting, Forward, Pausing, StepBack, RoamTake, RoamBack, ToStart, CountIn, CountInRetry, Roam, RoamRetry, CountInBack, Followed, Taken, Retried, Recorded, Stand, Block, Low, Followed2, Recorded2, Select, Picking, Shut, PickAgain, SelectTaken, SelectRetried,
	Replay, RoundEnd, Held, Again, Back, Over };
// What the fighter taken does: nothing, what was recorded, a walk right then left, or a walk right then jumps back.
enum class Own { Nothing, Recording, Walk, Roam };
constexpr int kTakeAt = 120, kPass = 90, kHeld = 2 * kSecond;
// The frame back pass: frames played before it pauses, presses, and ticks a press has to land in.
constexpr int kForward = 3 * kSecond, kStepsBack = 12, kStepTicks = kSecond / 4;
// How long before the round's recorded end the last takeover begins, and how long it may take to end.
constexpr std::uint32_t kBeforeEnd = 600;
constexpr int kRoundEndTicks = 30 * kSecond;
// The Roam passes' play after the count-in, and the frames of it that walk right before the jumps back.
constexpr int kRoam = 6 * kSecond, kRoamRight = 2 * kSecond;

struct Frame {
	float x[2] = {0, 0};
	int action[2] = {-1, -1};
	bool operator==(const Frame& o) const { return x[0] == o.x[0] && x[1] == o.x[1] && action[0] == o.action[0] && action[1] == o.action[1]; }
	float Distance() const { return std::fabs(x[0] - x[1]); }
};
using Frames = std::map<std::uint32_t, Frame>;

// The game's pad system as a takeover may touch it: the table it maps through
// and, per side, the assignment and the device it names.
struct PadState {
	int mapping = -1, assigned[2] = {-2, -2}, device[2] = {-2, -2};
	bool operator==(const PadState& o) const {
		return mapping == o.mapping && assigned[0] == o.assigned[0] && assigned[1] == o.assigned[1] && device[0] == o.device[0] && device[1] == o.device[1];
	}
	std::string Text() const {
		return "mapping " + std::to_string(mapping) + ", assigned " + std::to_string(assigned[0]) + "/" + std::to_string(assigned[1]) +
			", device " + std::to_string(device[0]) + "/" + std::to_string(device[1]);
	}
};
PadState ReadPad() {
	using Pad = Dimps::Pad::System;
	PadState state;
	Pad* pad = Pad::staticMethods.GetSingleton ? Pad::staticMethods.GetSingleton() : nullptr;
	if (!pad) return state;
	state.mapping = *Pad::GetActiveButtonMapping(pad);
	for (int side = 0; side < 2; ++side) {
		Pad::PlayerEntry* entry = Pad::GetPlayerEntry(pad, side);
		state.assigned[side] = *Pad::PlayerEntry::AssignedController(entry);
		state.device[side] = *Pad::PlayerEntry::DeviceIndex(entry);
	}
	return state;
}

struct Run : Steps<Stage> {
	std::wstring replay;
	int tries = 0, ticks = 0;
	bool left = false;
	Pass pass = Pass::Waiting;
	// The pass's first replay frame, whether it has begun (the jump back seen), and its ticks.
	std::uint32_t base = 0, roundEnd = 0;
	int round = 0;
	bool begun = false;
	int passTicks = 0, fight = 0;
	Own own = Own::Nothing;
	takeover::Recording recording;
	std::map<Pass, Frames> frames;
	Frame held;
	int heldSame = 0;
	// The replay's frame the picker opened at, and how many ticks it stood there.
	std::uint32_t pickedAt = 0;
	int pickerStill = 0;
	PadState padWatching, padTaken, padBack;
	// The count-in passes: the replay's frame it held, its ticks and those that stood still, its most frames left
	// after the second Retry, and whether that Retry was sent.
	std::uint32_t countInAt = 0;
	int countInTicks = 0, countInStill = 0, countInMost = 0;
	bool countInSeen = false, retriedAgain = false, backSent = false;
	// The first tick of a count-in that did not stand still, for the report.
	std::string countInMoved;
	// The positions the take's count-in held, which every Retry's has to show.
	Frame takeHeld;
	// The frame back pass: the paused frame, presses sent, presses that landed one frame back and stayed, those whose
	// positions matched the forward pass (and those it had), and the first that did not, for the report.
	std::uint32_t stepFrom = 0;
	bool stepDone = false;
	int stepsSent = 0, stepsLanded = 0, stepsSame = 0, stepsCompared = 0;
	std::string stepMissed, stepCursors;
	// What was on the screen (selftest::Picture): the count-in's, kPictureTick ticks in; the take's count-in; the last
	// frame played before the Retry; and each of the first ticks of a count-in, for the report.
	picture::Thumb countInPicture, takePicture, playedPicture;
	std::string pictureTrail;
	// What a count-in showed (CountedIn): the camera on its first tick and kPictureTick ticks in, the picture
	// kEarlyTick ticks in and kPictureTick ticks in, and each first tick's camera x for the report. The take's for
	// the Roam passes, the frame played last before their Retry, and whether the take was from a paused replay.
	struct Shown { battle::Camera first, mid; picture::Thumb early, middle; std::string trail; };
	Shown shown, takeShown;
	battle::Camera playedCamera;
	bool roamPaused = false;
	// The round's end passes' count-in ticks (WatchCountIn), and whether Retry there was seen to bring the fight back.
	int pictureTicks = 0;
	bool againSeen = false, pauseSent = false, resumeSent = false, stillSeen = false, stillMoved = false;
	int stillTicks = 0;
	std::uint32_t stillFrame = 0;
	int roundBacks = 0;
} s_run;

constexpr int kPictureTick = 20, kTrailTicks = 12, kEarlyTick = 3;
picture::Thumb Latest(unsigned* serial = nullptr) {
	picture::Thumb thumb; unsigned number = 0;
	LatestPicture(thumb, number);
	if (serial) *serial = number;
	return thumb;
}
std::string Hundredths(float value) { return value < 0 ? std::string("none") : fmt::format("{:.2f}", value); }
battle::Camera Camera() { return battle::ReadCamera(rSystem::staticMethods.GetSingleton ? rSystem::staticMethods.GetSingleton() : nullptr); }
// The largest difference between two cameras' values, or -1 when either was not read.
float CameraDifference(const battle::Camera& a, const battle::Camera& b) {
	if (!a.valid || !b.valid) return -1.f;
	float most = 0;
	const auto add = [&](const float* x, const float* y, int count) { for (int i = 0; i < count; ++i) most = (std::max)(most, std::fabs(x[i] - y[i])); };
	add(a.targets, b.targets, 16); add(a.follow[0], b.follow[0], 4); add(a.follow[1], b.follow[1], 4); add(a.view, b.view, 16);
	return most;
}
std::string CameraText(const battle::Camera& c) {
	if (!c.valid) return "none";
	return fmt::format("target {:.3f}/{:.3f} follow {:.3f}/{:.3f} view x {:.3f}", c.targets[0], c.targets[8], c.follow[0][0], c.follow[1][0], c.view[12]);
}

bool Read(Frame& frame) {
	using Actor = Dimps::Game::Battle::Chara::Actor;
	const auto actors = battle::ReadActors(rSystem::staticMethods.GetSingleton ? rSystem::staticMethods.GetSingleton() : nullptr);
	for (unsigned side = 0; side < 2; ++side) {
		if (!actors[side]) return false;
		frame.x[side] = (actors[side]->*Actor::publicMethods.GetCurrentRootPosition)()[0];
		frame.action[side] = (actors[side]->*Actor::publicMethods.GetActionID)();
	}
	return true;
}

void Send(Command command) { replayplayback::Submit(command, replaytransport::Device::Keyboard, replayplayback::GetView().session); }

// The game's Select in the fight: BATTLE CHECK SLOW (0x484170) flips the battle's half speed flag before the cadence
// runs, from whichever pad or keyboard pressed it; the cadence reads the flip as the press (Transport::SelectPressed).
void PressSelect() {
	rSystem* system = rSystem::staticMethods.GetSingleton ? rSystem::staticMethods.GetSingleton() : nullptr;
	if (!system) return;
	int* slow = rSystem::GetSlowMotion(system);
	*slow = !*slow;
}

// The round the recorder plays, from the replay's file (ReplayInputs.hxx): the
// fighter taken plays it from there, not from the recorder's own stream that
// the takeover reads, so the two have to agree.
void ReadRecording(int round) {
	std::ifstream in(fs::path(s_run.replay), std::ios::binary);
	const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	replayinputs::Match match;
	if (replayinputs::Parse(bytes.data(), bytes.size(), match) && round < static_cast<int>(match.rounds.size()))
		s_run.recording = takeover::Recording(match.rounds[static_cast<std::size_t>(round)]);
	spdlog::info("Takeover test: the file's round {} holds {} frames", round + 1, s_run.recording.Frames());
}

int Differing(const Frames& a, const Frames& b, int& common) {
	int count = 0; common = 0;
	for (const auto& [frame, seen] : a) {
		const auto other = b.find(frame);
		if (other == b.end()) continue;
		++common; count += !(seen == other->second);
	}
	return count;
}
float DistanceAtEnd(const Frames& frames) { return frames.empty() ? 0.f : frames.rbegin()->second.Distance(); }

// The next pass, after the commands that start it.
void Next(Pass pass, Own own, std::initializer_list<Command> commands) {
	for (const Command command : commands) Send(command);
	s_run.pass = pass; s_run.own = own; s_run.begun = false; s_run.passTicks = 0;
}

void Report() {
	auto& f = s_run.frames;
	int common = 0;
	const int followed = Differing(f[Pass::Followed], f[Pass::Recorded], common);
	Say(followed == 0 && common > kPass * 2 / 3, "the fighter taken and the other follow the recording",
		std::to_string(followed) + " of " + std::to_string(common) + " frames differ");
	const int followed2 = Differing(f[Pass::Followed2], f[Pass::Recorded2], common);
	Say(followed2 == 0 && common > kPass * 2 / 3, "with Player 2 taken, Player 1 follows the recording",
		std::to_string(followed2) + " of " + std::to_string(common) + " frames differ");
	const int live = Differing(f[Pass::Taken], f[Pass::Recorded], common);
	Say(live > 10, "the player's input reaches the fighter taken", std::to_string(live) + " of " + std::to_string(common) + " frames differ from the recording");
	const int retried = Differing(f[Pass::Taken], f[Pass::Retried], common);
	Say(retried == 0 && common > kPass * 2 / 3, "Retry plays the takeover again exactly", std::to_string(retried) + " of " + std::to_string(common) + " frames differ");
	const float stand = DistanceAtEnd(f[Pass::Stand]), block = DistanceAtEnd(f[Pass::Block]);
	Say(block > stand, "the dummy blocks away from the player", "apart " + std::to_string(stand) + " standing, " + std::to_string(block) + " blocking");
	const int low = Differing(f[Pass::Block], f[Pass::Low], common);
	Say(low > 10, "the dummy's low block is another stance", std::to_string(low) + " of " + std::to_string(common) + " frames differ");
	Say(s_run.padTaken.mapping == gamepads::FightMapping, "the fighter taken reads the fight button tables",
		"watching: " + s_run.padWatching.Text() + "; taken: " + s_run.padTaken.Text());
	Say(s_run.padBack == s_run.padWatching, "the replay's pad system is back as it was", "back: " + s_run.padBack.Text());
}

void Leave(const char* why) {
	s_run.pass = Pass::Over;
	s_run.left = GameEvents::MainMenu::LeaveLocalBattleLog();
	spdlog::info("Takeover test: leaving the replay ({}), {}", why, s_run.left ? "asked" : "the battle log is not in front");
}

// The first ticks of a count-in, on the screen: how far from the frame played last and from the take's count-in.
void Trail(int tick) {
	Run& s = s_run;
	if (tick > kTrailTicks) return;
	unsigned serial = 0;
	const picture::Thumb shown = Latest(&serial);
	s.pictureTrail += " " + std::to_string(tick) + ":#" + std::to_string(serial) + " played " + Hundredths(picture::Difference(shown, s.playedPicture)) +
		" take " + Hundredths(picture::Difference(shown, s.takePicture));
}
// One tick of the round's end passes: a count-in's picture kPictureTick ticks in, as CountedIn keeps it.
void WatchCountIn(const replaytransport::View& view) {
	Run& s = s_run;
	if (view.takeover != Phase::Playing || view.countInLeft <= 0) return;
	Trail(++s.pictureTicks);
	if (s.pictureTicks == kPictureTick) s.countInPicture = Latest();
}
void ClearPicture() { s_run.pictureTicks = 0; s_run.countInPicture = {}; s_run.pictureTrail.clear(); }
// The screen during a Retry's count-in shows the take's picture, not the frame played last.
void SayRetryPicture(const char* what, const char* name) {
	const Run& s = s_run;
	SavePicture(s.takePicture, (std::string(name) + "-take").c_str());
	SavePicture(s.playedPicture, (std::string(name) + "-played").c_str());
	SavePicture(s.countInPicture, (std::string(name) + "-retry").c_str());
	const float walked = picture::Difference(s.playedPicture, s.takePicture);
	const float fromTake = picture::Difference(s.countInPicture, s.takePicture), fromPlayed = picture::Difference(s.countInPicture, s.playedPicture);
	Say(walked >= 0.3f && fromTake >= 0 && fromTake * 3 <= fromPlayed, what,
		"tick " + std::to_string(kPictureTick) + " differs " + Hundredths(fromTake) + " from the take's count-in and " + Hundredths(fromPlayed) +
		" from the frame played last (those two " + Hundredths(walked) + " apart); ticks:" + s.pictureTrail);
}

// A Retry after a long play: its count-in shows the take's camera and picture from its first ticks, not the view the
// play left, which the game would scroll back from only once play starts.
void SayRoamRetry(const char* name) {
	const Run& s = s_run;
	const Run::Shown& take = s.takeShown;
	const Run::Shown& retry = s.shown;
	const std::string label = s.roamPaused ? " (taken from a paused replay)" : " (taken while playing)";
	SavePicture(take.early, (std::string(name) + "-take").c_str());
	SavePicture(s.playedPicture, (std::string(name) + "-played").c_str());
	SavePicture(retry.early, (std::string(name) + "-retry").c_str());
	SavePicture(retry.middle, (std::string(name) + "-retry-mid").c_str());
	const float moved = CameraDifference(s.playedCamera, take.first);
	Say(moved >= 0.5f, "the play before a long Retry moves the camera" + label,
		"played " + CameraText(s.playedCamera) + "; take " + CameraText(take.first));
	Say(s.held == s.takeHeld, "a long Retry shows the frame taken over" + label,
		"P1 " + std::to_string(s.held.x[0]) + " (take " + std::to_string(s.takeHeld.x[0]) + "), P2 " + std::to_string(s.held.x[1]) +
		" (take " + std::to_string(s.takeHeld.x[1]) + ")");
	const float first = CameraDifference(retry.first, take.first), mid = CameraDifference(retry.mid, take.mid);
	Say(first >= 0 && first < 1e-3f && mid >= 0 && mid < 1e-3f, "a long Retry's count-in holds the take's camera" + label,
		"first tick differs " + fmt::format("{:.4f}", first) + ", tick " + std::to_string(kPictureTick) + " " + fmt::format("{:.4f}", mid) +
		"; retry " + CameraText(retry.first) + ", take " + CameraText(take.first) + "; view x by tick, retry:" + retry.trail + " take:" + take.trail);
	const auto shows = [&](const picture::Thumb& shown, const picture::Thumb& taken, std::string& text) {
		const float fromTake = picture::Difference(shown, taken), fromPlayed = picture::Difference(shown, s.playedPicture);
		text += Hundredths(fromTake) + " from the take's, " + Hundredths(fromPlayed) + " from the frame played last; ";
		return fromTake >= 0 && fromTake * 3 <= fromPlayed;
	};
	std::string text;
	const float walked = picture::Difference(s.playedPicture, take.early);
	const bool early = shows(retry.early, take.early, text), middle = shows(retry.middle, take.middle, text);
	Say(walked >= 0.3f && early && middle, "a long Retry's count-in shows the take's picture at its first ticks and mid-way" + label,
		"tick " + std::to_string(kEarlyTick) + " and " + std::to_string(kPictureTick) + ": " + text + "played and take " + Hundredths(walked) + " apart; ticks:" + s.pictureTrail);
}

// One tick of a count-in pass: until it has been seen and run out, false. The fight has to stand on one frame while it
// counts, and the fighter taken has to move once it is over.
bool CountedIn(const replaytransport::View& view, const Frame& now, const char* what, int playFor = 20) {
	Run& s = s_run;
	// The frames played after it, for comparing a take's count-in with a Retry's.
	if (s.countInSeen && view.countInLeft == 0 && view.cursor > s.countInAt) s.frames[s.pass][view.cursor] = now;
	if (!s.countInSeen) {
		if (view.takeover != Phase::Playing || view.countInLeft <= 0) {
			if (s.passTicks > 3 * kSecond) { Say(false, what, "no count-in after 3 s"); Leave("no count-in"); }
			return false;
		}
		s.countInSeen = true; s.held = now; s.countInAt = view.cursor; s.countInTicks = s.countInStill = 0; s.countInMoved.clear();
		s.countInPicture = {}; s.pictureTrail.clear(); s.shown = {};
	}
	if (view.countInLeft > 0) {
		++s.countInTicks;
		Trail(s.countInTicks);
		const battle::Camera camera = Camera();
		if (s.countInTicks <= kTrailTicks) s.shown.trail += fmt::format(" {}:{:.3f}", s.countInTicks, camera.valid ? camera.view[12] : 0.f);
		if (s.countInTicks == 1) s.shown.first = camera;
		if (s.countInTicks == kEarlyTick) s.shown.early = Latest();
		if (s.countInTicks == kPictureTick) { s.countInPicture = Latest(); s.shown.middle = s.countInPicture; s.shown.mid = camera; }
		const bool still = now == s.held && view.cursor == s.countInAt;
		s.countInStill += still;
		if (!still && s.countInMoved.empty())
			s.countInMoved = "; tick " + std::to_string(s.countInTicks) + " frame " + std::to_string(view.cursor) + " left " + std::to_string(view.countInLeft) +
				" P1 " + std::to_string(s.held.x[0]) + "->" + std::to_string(now.x[0]) + " act " + std::to_string(s.held.action[0]) + "->" + std::to_string(now.action[0]) +
				" P2 " + std::to_string(s.held.x[1]) + "->" + std::to_string(now.x[1]) + " act " + std::to_string(s.held.action[1]) + "->" + std::to_string(now.action[1]);
		return false;
	}
	if (view.cursor < s.countInAt + static_cast<std::uint32_t>(playFor)) return false;
	Say(s.countInTicks >= kSecond * 9 / 10 && s.countInStill == s.countInTicks && view.countInTotal == kSecond, what,
		std::to_string(s.countInStill) + " of " + std::to_string(s.countInTicks) + " ticks still at frame " + std::to_string(s.countInAt) +
		", " + std::to_string(view.countInTotal) + " frames counted" + s.countInMoved);
	Say(now.x[0] != s.held.x[0], "play starts after the count-in, the input held reaching the fighter",
		"P1 at " + std::to_string(s.held.x[0]) + " then " + std::to_string(now.x[0]));
	s.countInSeen = false;
	return true;
}

// One tick of the passes, once the replay plays.
void Passes(const replaytransport::View& view) {
	Run& s = s_run;
	Frame now;
	if (!Read(now)) return;
	++s.passTicks;
	// A pass begins once its jump back is seen; then it keeps its window's frames.
	const auto keep = [&](Pass done, Phase phase) {
		if (!s.begun) s.begun = view.takeover == phase && view.cursor <= s.base + kPass / 2;
		if (s.begun && view.cursor > s.base && view.cursor <= s.base + kPass) s.frames[done][view.cursor] = now;
		return s.begun && view.cursor >= s.base + kPass;
	};
	switch (s.pass) {
	case Pass::Waiting:
		if (!view.armed || view.takeover != Phase::Off) return;
		// The frame back pass first, from a replay playing under Ember's controls.
		if (!s.stepDone) { s.stepDone = true; Next(Pass::Forward, Own::Nothing, {}); return; }
		if (++s.fight < kTakeAt) return;
		s.round = view.round;
		ReadRecording(view.round);
		s.base = view.cursor;
		s.padWatching = ReadPad();
		replaytakeover::OverrideCountIn(1);
		Next(Pass::CountIn, Own::Walk, {Command::TakeoverPrimary});
		return;
	case Pass::Forward:
		// The replay plays, each frame's positions kept, then pauses.
		if (view.paused) { Say(false, "a frame back", "the replay did not play"); Leave("no play"); break; }
		s.frames[Pass::Forward][view.cursor] = now;
		if (s.passTicks >= kForward) Next(Pass::Pausing, Own::Nothing, {Command::TogglePause});
		break;
	case Pass::Pausing:
		if (!view.paused) { if (s.passTicks > kSecond) { Say(false, "a frame back", "the replay did not pause"); Leave("no pause"); } break; }
		if (s.passTicks < kSecond / 2) break;
		s.stepFrom = view.cursor;
		Next(Pass::StepBack, Own::Nothing, {Command::StepBack});
		s.stepsSent = 1;
		break;
	case Pass::StepBack: {
		// Each press has landed one frame further back, paused, by kStepTicks, and stays there until the next.
		if (s.passTicks < kStepTicks) break;
		const std::uint32_t want = s.stepFrom - static_cast<std::uint32_t>(s.stepsSent);
		const bool landed = view.cursor == want && view.paused && training::camera::Phone().GetSeek() == training::camera::Seek::None;
		const auto forward = s.frames[Pass::Forward].find(view.cursor);
		const bool compared = forward != s.frames[Pass::Forward].end(), same = compared && forward->second == now;
		s.stepsLanded += landed; s.stepsCompared += compared; s.stepsSame += same;
		s.stepCursors += (s.stepCursors.empty() ? "; frames " : " ") + std::to_string(view.cursor);
		if ((!landed || (compared && !same)) && s.stepMissed.empty())
			s.stepMissed = "; press " + std::to_string(s.stepsSent) + " wanted " + std::to_string(want) + ", at " + std::to_string(view.cursor) +
				(view.paused ? " paused" : " playing") + ", P1 " + std::to_string(now.x[0]) + (compared ? " (forward " + std::to_string(forward->second.x[0]) + ")" : "");
		if (s.stepsSent < kStepsBack) { Send(Command::StepBack); ++s.stepsSent; s.passTicks = 0; break; }
		Say(s.stepsLanded == kStepsBack, "a frame back steps one frame each press and stays paused there",
			std::to_string(s.stepsLanded) + " of " + std::to_string(kStepsBack) + " presses from frame " + std::to_string(s.stepFrom) + s.stepMissed + s.stepCursors);
		Say(s.stepsCompared >= kStepsBack / 2 && s.stepsSame == s.stepsCompared, "a frame back shows the positions the replay had there",
			std::to_string(s.stepsSame) + " of " + std::to_string(s.stepsCompared) + " frames match the forward pass");
		// P1 taken here, paused, with a count-in, as the dev PC's player did; then the long play and its Retry (Roam).
		s.base = view.cursor;
		s.roamPaused = true;
		replaytakeover::OverrideCountIn(1);
		Next(Pass::RoamTake, Own::Roam, {Command::TakeoverPrimary});
		break;
	}
	case Pass::RoamTake:
		if (!CountedIn(view, now, "a take from a paused replay counts in on the frame taken over", kRoam)) break;
		s.takeShown = s.shown; s.takeHeld = s.held;
		s.playedPicture = Latest(); s.playedCamera = Camera();
		Next(Pass::RoamRetry, Own::Walk, {Command::TakeoverPrimary});
		break;
	case Pass::Roam:
		if (!CountedIn(view, now, "Retry counts in before a long play", kRoam)) break;
		s.playedPicture = Latest(); s.playedCamera = Camera();
		Next(Pass::RoamRetry, Own::Walk, {Command::TakeoverPrimary});
		break;
	case Pass::RoamRetry:
		if (!CountedIn(view, now, "a long Retry counts in on the frame taken over")) break;
		SayRoamRetry(s.roamPaused ? "roam-paused" : "roam");
		if (s.roamPaused) { s.roamPaused = false; Next(Pass::RoamBack, Own::Nothing, {Command::TakeoverSecondary}); }
		// Retry once more, and Back to the replay halfway through its count-in.
		else Next(Pass::CountInBack, Own::Nothing, {Command::TakeoverPrimary});
		break;
	case Pass::RoamBack:
		// Back in the replay, paused where it was taken (checked below); then LT back to the round's start, where the takeover passes
		// begin as they did without these passes.
		if (view.takeover != Phase::Off || s.passTicks < kSecond / 2) {
			if (s.passTicks > 5 * kSecond) { Say(false, "Back to the replay after a long Retry", "phase " + std::to_string(static_cast<int>(view.takeover))); Leave("no replay"); }
			break;
		}
		// The take was made paused: Back returns it paused at the take's frame, and it stays still.
		if (!s.stillSeen) { s.stillSeen = true; s.stillTicks = 0; s.stillFrame = view.cursor; s.stillMoved = false; }
		if (view.cursor != s.stillFrame || !view.paused) s.stillMoved = true;
		if (++s.stillTicks < kSecond) break;
		Say(!s.stillMoved && s.stillFrame == s.base, "Back to the replay from a paused take returns it paused at the take's frame, standing still",
			"frame " + std::to_string(s.stillFrame) + " (taken at " + std::to_string(s.base) + "), now " + std::to_string(view.cursor) + (view.paused ? " paused" : " playing") +
			(s.stillMoved ? ", it moved" : ", it stood still"));
		s.stillSeen = false;
		replaytakeover::OverrideCountIn(0);
		Next(Pass::ToStart, Own::Nothing, {Command::ToStart});
		break;
	case Pass::ToStart: {
		if (s.passTicks < kSecond / 2) break;
		const std::uint32_t first = s.frames[Pass::Forward].empty() ? 0 : s.frames[Pass::Forward].begin()->first;
		Say(view.cursor + 2 >= first && view.cursor <= first + 2 && view.paused, "LT goes back to the round's start and stays paused",
			"at frame " + std::to_string(view.cursor) + ", the forward pass began at " + std::to_string(first));
		s.fight = 0;
		Next(Pass::Waiting, Own::Nothing, {Command::TogglePause});
		break;
	}
	case Pass::CountIn:
		// Played on for most of a second, so the picture before the Retry is another than the take's.
		if (!CountedIn(view, now, "the fight stays frozen during the count-in", kSecond)) break;
		// The frame taken over, which Retry goes back to, and the positions and picture it showed.
		s.base = s.countInAt;
		s.takeHeld = s.held;
		s.takePicture = s.countInPicture;
		s.takeShown = s.shown;
		s.playedPicture = Latest();
		spdlog::info("Takeover test: the take's count-in on the screen:{}", s.pictureTrail);
		Next(Pass::CountInRetry, Own::Walk, {Command::TakeoverPrimary});
		break;
	case Pass::CountInRetry:
		// Retry halfway through the count-in starts it over.
		if (s.countInSeen && !s.retriedAgain && view.countInLeft > 0 && view.countInLeft <= kSecond / 2) {
			s.retriedAgain = true; s.countInMost = 0;
			Send(Command::TakeoverPrimary);
		}
		else if (s.retriedAgain && view.countInLeft > s.countInMost) s.countInMost = view.countInLeft;
		if (!CountedIn(view, now, "Retry counts in again on the frame taken over")) break;
		{
			int common = 0;
			const int differing = Differing(s.frames[Pass::CountIn], s.frames[Pass::CountInRetry], common);
			Say(differing == 0 && common >= 15, "play after a Retry's count-in is the take's again, frame for frame",
				std::to_string(differing) + " of " + std::to_string(common) + " frames differ");
		}
		// From its first tick the count-in shows the battle back where the take's held it, to the hundredth.
		Say(s.held == s.takeHeld, "Retry shows the frame taken over before and during its count-in",
			"P1 " + std::to_string(s.held.x[0]) + " (take " + std::to_string(s.takeHeld.x[0]) + "), P2 " + std::to_string(s.held.x[1]) +
			" (take " + std::to_string(s.takeHeld.x[1]) + ")");
		// What the screen showed during the count-in, not only the battle's state.
		SayRetryPicture("the screen shows the frame taken over during a Retry's count-in", "played");
		Say(s.countInAt == s.base && s.countInMost > kSecond * 3 / 4, "Retry during the count-in starts it over",
			"held at " + std::to_string(s.countInAt) + " (taken at " + std::to_string(s.base) + "), " + std::to_string(s.countInMost) + " frames left after it");
		// Retry, a long play, and Retry again (Roam).
		Next(Pass::Roam, Own::Roam, {Command::TakeoverPrimary});
		break;
	case Pass::CountInBack:
		if (!s.backSent) {
			if (view.takeover == Phase::Playing && view.countInLeft > 0 && view.countInLeft <= kSecond / 2) { s.backSent = true; s.passTicks = 0; Send(Command::TakeoverSecondary); }
			else if (s.passTicks > 3 * kSecond) { Say(false, "Back to the replay during the count-in", "no count-in after Retry"); Leave("no count-in"); }
			break;
		}
		// Back to the replay plays on at once, with no count-in, from the frame taken over.
		if (view.takeover == Phase::Off && view.countInLeft > 0) { Say(false, "Back to the replay has no count-in", std::to_string(view.countInLeft) + " frames left"); Leave("count-in on Back"); break; }
		if (view.takeover != Phase::Off || view.cursor < s.base + kSecond / 2) {
			if (s.passTicks > 5 * kSecond) { Say(false, "Back to the replay has no count-in", "the replay did not play on"); Leave("no replay"); }
			break;
		}
		Say(s.passTicks < kSecond, "Back to the replay during the count-in plays on at once", "playing at frame " + std::to_string(view.cursor) + " after " + std::to_string(s.passTicks) + " ticks");
		replaytakeover::OverrideCountIn(0);
		s.base = view.cursor;
		Next(Pass::Followed, Own::Recording, {Command::TakeoverPrimary});
		break;
	case Pass::Followed:
		if (keep(Pass::Followed, Phase::Playing)) Next(Pass::Taken, Own::Walk, {Command::TakeoverPrimary});
		break;
	case Pass::Taken:
		if (keep(Pass::Taken, Phase::Playing)) { s.padTaken = ReadPad(); Next(Pass::Retried, Own::Walk, {Command::TakeoverPrimary}); }
		break;
	case Pass::Retried:
		if (keep(Pass::Retried, Phase::Playing)) Next(Pass::Recorded, Own::Nothing, {Command::TakeoverSecondary});
		break;
	case Pass::Recorded:
		if (!keep(Pass::Recorded, Phase::Off)) break;
		s.padBack = ReadPad();
		s.base = view.cursor;
		Next(Pass::Stand, Own::Nothing, {Command::TakeoverOther, Command::TakeoverSecondary});
		break;
	case Pass::Stand:
		if (keep(Pass::Stand, Phase::Playing)) Next(Pass::Block, Own::Nothing, {Command::TakeoverOther, Command::TakeoverPrimary});
		break;
	case Pass::Block:
		if (keep(Pass::Block, Phase::Playing)) Next(Pass::Low, Own::Nothing, {Command::TakeoverOther, Command::TakeoverPrimary});
		break;
	case Pass::Low:
		// Other back to following the replay, and Retry: P2 plays its recording, P1 follows.
		if (keep(Pass::Low, Phase::Playing)) Next(Pass::Followed2, Own::Recording, {Command::TakeoverOther, Command::TakeoverPrimary});
		break;
	case Pass::Followed2:
		if (keep(Pass::Followed2, Phase::Playing)) Next(Pass::Recorded2, Own::Nothing, {Command::TakeoverSecondary});
		break;
	case Pass::Recorded2:
		// Back in the replay from the same frame; then Select is tried.
		if (!keep(Pass::Recorded2, Phase::Off)) break;
		Report();
		s.roundEnd = view.roundFrames[view.round];
		Next(Pass::Select, Own::Nothing, {});
		break;
	case Pass::Select:
		// Back in the replay, playing under Ember's controls: Select.
		if (view.takeover != Phase::Off || !view.armed || view.paused || s.passTicks < kSecond / 2) {
			if (s.passTicks > 10 * kSecond) { Say(false, "Select opens the side picker", "the replay never played again"); Leave("no replay for Select"); }
			break;
		}
		PressSelect();
		Next(Pass::Picking, Own::Nothing, {});
		break;
	case Pass::Picking:
		// Open and paused: the replay stands still on its frame for a second.
		if (!view.picker) {
			if (s.passTicks > 2 * kSecond) { Say(false, "Select opens the side picker", "not open after 2 s"); Leave("no picker"); }
			break;
		}
		if (s.pickerStill == 0) s.pickedAt = view.cursor;
		s.pickerStill += view.paused && view.cursor == s.pickedAt;
		if (s.passTicks < kSecond + 2 * kSecond / 10) break;
		Say(s.pickerStill >= kSecond && view.divisor == 1, "Select opens the side picker and pauses the replay",
			"still for " + std::to_string(s.pickerStill) + " ticks at frame " + std::to_string(s.pickedAt) + ", speed 1/" + std::to_string(view.divisor));
		PressSelect();
		Next(Pass::Shut, Own::Nothing, {});
		break;
	case Pass::Shut:
		// Select again shuts it, and the replay plays on at 1x.
		if (view.picker || view.paused || view.cursor <= s.pickedAt + 10) {
			if (s.passTicks > 3 * kSecond) { Say(false, "Select again shuts the picker and plays on", "picker " + std::to_string(view.picker) + ", paused " + std::to_string(view.paused)); Leave("picker stuck"); }
			break;
		}
		Say(view.divisor == 1, "Select again shuts the picker and plays on", "at frame " + std::to_string(view.cursor) + ", speed 1/" + std::to_string(view.divisor));
		PressSelect();
		s.pickerStill = 0;
		Next(Pass::PickAgain, Own::Nothing, {});
		break;
	case Pass::PickAgain:
		if (!view.picker || !view.paused) {
			if (s.passTicks > 2 * kSecond) { Say(false, "the picker takes a side", "it did not open again"); Leave("no picker"); }
			break;
		}
		// Player 2 from the frame the picker stands at.
		s.base = view.cursor;
		Next(Pass::SelectTaken, Own::Walk, {Command::PickerRight, Command::PickerConfirm});
		break;
	case Pass::SelectTaken:
		if (s.passTicks == kSecond && !(view.takeover == Phase::Playing && view.plan.side == 1 && !view.picker)) {
			Say(false, "the picker takes Player 2 from the frame it opened at", "phase " + std::to_string(static_cast<int>(view.takeover)) + ", side " + std::to_string(view.plan.side + 1));
			Leave("no pick"); break;
		}
		if (keep(Pass::SelectTaken, Phase::Playing)) Next(Pass::SelectRetried, Own::Walk, {Command::Select});
		break;
	case Pass::SelectRetried: {
		if (!keep(Pass::SelectRetried, Phase::Playing)) break;
		const Frames& taken = s.frames[Pass::SelectTaken];
		const std::uint32_t first = taken.empty() ? 0 : taken.begin()->first;
		Say(view.plan.side == 1 && !taken.empty() && first <= s.base + 3, "the picker takes Player 2 from the frame it opened at",
			"opened at " + std::to_string(s.base) + ", the takeover's first frame " + std::to_string(first));
		int common = 0;
		const int retried = Differing(s.frames[Pass::SelectTaken], s.frames[Pass::SelectRetried], common);
		Say(retried == 0 && common > kPass * 2 / 3, "Select during a takeover goes back to where it began",
			std::to_string(retried) + " of " + std::to_string(common) + " frames differ");
		Next(Pass::Replay, Own::Nothing, {Command::TakeoverSecondary});
		break;
	}
	case Pass::Replay:
		// The replay plays on to near the round's end, where the last takeover begins.
		if (view.round != s.round) { Say(false, "a takeover's round ends", "the round was over more than 10 s before its recording"); Leave("no fight left"); break; }
		if (view.takeover != Phase::Off || !view.armed || (!s.pauseSent && view.cursor + kBeforeEnd < s.roundEnd)) break;
		// Taken from a paused replay, as a player does after stepping back to the frame.
		if (!view.paused) { if (!s.pauseSent) { s.pauseSent = true; s.passTicks = 0; Send(Command::TogglePause); } break; }
		// A few frames back first, each loading a snapshot, then a moment's wait on the last.
		if (s.passTicks % kStepTicks == 0 && s.roundBacks < 3) { ++s.roundBacks; Send(Command::StepBack); }
		if (s.roundBacks < 3 || s.passTicks < 5 * kStepTicks) break;
		s.base = view.cursor;
		// With a count-in again: a Retry from the held round's end loads while the game's tasks are held.
		replaytakeover::OverrideCountIn(1);
		ClearPicture(); s.playedPicture = {};
		Next(Pass::RoundEnd, Own::Recording, {Command::TakeoverPrimary});
		break;
	case Pass::RoundEnd:
		WatchCountIn(view);
		if (view.takeover == Phase::RoundOver) { s.held = now; s.heldSame = 0; s.takePicture = s.countInPicture; Next(Pass::Held, Own::Nothing, {}); }
		else if (s.passTicks > kRoundEndTicks) { Say(false, "a takeover's round ends", "still " + std::to_string(static_cast<int>(view.takeover)) + " after 30 s"); Leave("no round end"); }
		break;
	case Pass::Held:
		s.heldSame += now == s.held && view.takeover == Phase::RoundOver;
		if (s.passTicks < kHeld) break;
		Say(s.heldSame == s.passTicks, "the battle holds at a takeover's round end", std::to_string(s.heldSame) + " of " + std::to_string(s.passTicks) + " ticks unchanged");
		Say(ReadPad() == s.padWatching, "held at the round's end the pad system is the replay's", ReadPad().Text());
		s.playedPicture = Latest();
		ClearPicture(); s.againSeen = false;
		Next(Pass::Again, Own::Nothing, {Command::TakeoverPrimary});
		break;
	case Pass::Again:
		WatchCountIn(view);
		if (!s.againSeen && view.takeover == Phase::Playing && view.cursor <= s.base + kPass) {
			s.againSeen = true;
			Say(true, "Retry after the round's end brings the fight back", "at frame " + std::to_string(view.cursor));
		}
		if (s.againSeen && !s.countInPicture.Empty()) {
			SayRetryPicture("the screen shows the frame taken over during a Retry's count-in after the round's end", "roundend");
			Next(Pass::Back, Own::Nothing, {Command::TakeoverSecondary});
		}
		else if (s.passTicks > 5 * kSecond) { Say(false, "Retry after the round's end brings the fight back", "phase " + std::to_string(static_cast<int>(view.takeover))); Leave("no retry"); }
		break;
	case Pass::Back:
		// The replay was paused when taken over: it plays on once unpaused.
		if (view.takeover == Phase::Off && view.paused && !s.resumeSent) { s.resumeSent = true; Send(Command::TogglePause); }
		if (view.takeover == Phase::Off && view.cursor > s.base + kPass) { Say(true, "Back to the replay plays on", "at frame " + std::to_string(view.cursor)); Leave("done"); }
		else if (s.passTicks > 10 * kSecond) { Say(false, "Back to the replay plays on", "phase " + std::to_string(static_cast<int>(view.takeover))); Leave("no replay"); }
		break;
	case Pass::Over:
		break;
	}
}
}

void TakeoverMatchInput(int side, unsigned& mapped, unsigned& raw) {
	Run& s = s_run;
	if (s.stage != Stage::Watching) return;
	const std::uint32_t frame = replaytakeover::Frame();
	switch (s.own) {
	case Own::Nothing: mapped = raw = 0; break;
	case Own::Recording: mapped = raw = replayinputs::PadWord(s.recording.At(side, frame)); break;
	case Own::Walk: mapped = raw = frame - s.base < kPass / 2 ? replayinputs::Right : replayinputs::Left; break;
	// Into the other fighter, then jumps back, one each half second, toward the other side of the stage.
	case Own::Roam: {
		const std::uint32_t at = frame - s.base;
		mapped = raw = at < static_cast<std::uint32_t>(kRoamRight) ? replayinputs::Right : (at / 30 % 2 ? replayinputs::Up | replayinputs::Left : replayinputs::Left);
		break;
	}
	}
}

bool StartTakeover() {
	platform::replays::WantListing();
	// Off until the count-in passes ask for theirs, whatever the player's Replay tab says.
	replaytakeover::OverrideCountIn(0);
	WantPictures(true);
	s_run.Enter(Stage::Listing);
	return true;
}

void TickTakeover(bool atMainMenu) {
	Run& run = s_run;
	run.waited++;
	const replaystore::Status& status = replaystore::GetStatus();
	switch (run.stage) {
	case Stage::Listing: {
		const auto listing = platform::replays::LatestListing();
		if (!listing) {
			if (run.waited % kSecond == 0) platform::replays::WantListing();
			if (run.Late(120)) run.Fail("archive listing", "none after two minutes");
			break;
		}
		std::uintmax_t largest = 0;
		for (const auto& replay : *listing) {
			std::error_code failed;
			const std::uintmax_t size = fs::file_size(replay.path, failed);
			if (!failed && size > largest) { largest = size; run.replay = replay.path.wstring(); }
		}
		if (run.replay.empty()) { run.Fail("archive listing", "no replay"); break; }
		Say(true, "archive listing", "testing with " + platform::WideToUtf8(fs::path(run.replay).filename().wstring()));
		replaystore::Start({replay::Mode::Watch, platform::WideToUtf8(run.replay), {}, true}, atMainMenu, true);
		run.Enter(Stage::Watch);
		break;
	}
	case Stage::Watch:
		if (status.step != Step::Idle) { run.Enter(Stage::Watching); break; }
		// Just after the main menu comes up the game is still settling: asked again each second, for half a minute.
		if (run.tries >= 30) { run.Fail("watch", "not started: '" + status.notice + "'"); break; }
		if (run.waited < kSecond) break;
		run.tries++;
		replaystore::Start({replay::Mode::Watch, platform::WideToUtf8(run.replay), {}, true}, atMainMenu, true);
		run.waited = 0;
		break;
	case Stage::Watching: {
		const replaytransport::View view = replayplayback::GetView();
		if (status.step == Step::Playing && view.playback && run.pass != Pass::Over) Passes(view);
		if (status.step == Step::Playing && run.pass != Pass::Over && ++run.ticks == 240 * kSecond) {
			Say(false, "takeover", "the passes never finished (" + std::to_string(static_cast<int>(run.pass)) + ")");
			Leave("out of time");
		}
		if (status.step == Step::Idle) {
			if (run.pass != Pass::Over) Say(false, "takeover", "the replay ended at pass " + std::to_string(static_cast<int>(run.pass)));
			run.Enter(Stage::Done);
			Finish();
		}
		break;
	}
	case Stage::Done:
		break;
	}
}

} }
