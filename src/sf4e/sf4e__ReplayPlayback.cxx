#include "sf4e__ReplayPlayback.hxx"

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <string>
#include <memory>
#include <vector>
#include <windows.h>
#include <detours/detours.h>
#include <spdlog/spdlog.h>

#include "../Dimps/Dimps__Game__Battle.hxx"
#include "../Dimps/Dimps__Game__Battle__System.hxx"
#include "../Dimps/Dimps__Pad.hxx"
#include "../platform/ReplayFiles.hxx"
#include "../common/BattlePause.hxx"
#include "../common/ReplaySnapshotRing.hxx"
#include "../common/TaskHold.hxx"
#include "sf4e__Game__Battle__System.hxx"
#include "sf4e__MementoGuards.hxx"
#include "sf4e__ReplayCapture.hxx"
#include "sf4e__ReplayStore.hxx"
#include "sf4e__ReplayTakeover.hxx"
#include "../training/CameraControl.hxx"

namespace {

using rSystem = Dimps::Game::Battle::System;
using Dimps::Game::Battle::ReplaySystem;
namespace transport = sf4e::replaytransport;
using transport::Command;
using transport::Device;

static_assert(sf4e::takeover::kFlowReady == rSystem::BF__READY && sf4e::takeover::kFlowFight == rSystem::BF__FIGHT &&
	sf4e::takeover::kFlowBattleStart == rSystem::BF__BTL_START && sf4e::takeover::kFlowMatchStart == rSystem::BF__MATCH_START &&
	sf4e::takeover::kFlowRoundStart == rSystem::BF__ROUND_START, "ReplayTakeover.hxx flows differ from the native ones");
static_assert(transport::kPauseOrHold == rSystem::SSF_PAUSE_OR_HOLD && transport::kReplayFreeze == rSystem::SSF_REPLAY_FREEZE,
	"ReplayTransport.hxx simulation flags differ from the native ones");
static_assert(transport::kRecorderPlaying == sf4e::replay::RecorderPlaying && transport::kRounds == sf4e::replay::kStreams &&
	transport::kRounds == sf4e::replay::ExportClock::kRounds, "ReplayTransport.hxx recorder fields differ from ReplayRecorder.hxx");

// Commands from any thread, with the session each was made under.
transport::CommandQueue s_queue;

// The rest is the game thread's. The session's own state, all of it dropped
// by BeginSession:
transport::Transport s_transport;
transport::View s_view;
transport::AdvanceGate s_meterGate;
transport::ReplayPad s_pad;
transport::Picker s_picker;
// The route the last cadence call took: Select is read only on a call that follows one of Ember's (SelectPressed).
transport::Route s_lastRoute = transport::Route::Original;
bool s_padActive = false, s_deviceKnown = false;
// The pad's buttons the last tick, for its fresh presses.
std::uint32_t s_padHeld = 0;
// F5 turns the replay's own meter choice the other way.
bool s_meterFlipped = false;
// The round and the takeover phase the transport was last reset for, and
// whether the fight was reached in this battle (the strip then shows itself once).
int s_round = -1;
sf4e::takeover::Phase s_takeoverSeen = sf4e::takeover::Phase::Off;
sf4e::takeover::Resume s_resume;
bool s_reachedFight = false;
// The ways the detour went this battle, each logged the first time (in-game check 7).
unsigned s_loggedRoutes = 0;
// Kept for the game's run: the lanes and the bar stay as the player last left them.
bool s_lanesOn = false, s_barHidden = false;
// When the last command was taken, in seconds (-1: none this playback): snapshots are taken while the controls are in use.
double s_commandAt = -1;
double Now() { return GetTickCount64() / 1000.0; }
// The lanes: the file asked for, the request's revision, the lanes.
std::string s_laneFile;
std::uint64_t s_laneRevision = 0;
bool s_laneSettled = false;
std::shared_ptr<const sf4e::replaylane::Lanes> s_lanes;

namespace camera = sf4e::training::camera;
using fSystem = sf4e::Game::Battle::System;

// Snapshots of the replay, one each s_snaps.Every() frames while they are wanted (ReplayTransport.hxx: SnapshotWanted:
// the video editor open, each round's start, the controls in use), so a jump back loads the nearest one before the
// frame and plays on from it. The memento guard's ownership table holds
// about 2000 payloads and a state takes 86 to 90 (the 24th snapshot ran it out, 52 seconds into a fight), so the ring is
// judged by the claims it holds, not by a count (ReplaySnapshotRing.hxx); when it is full every other one of a round is
// freed and the spacing doubles, which covers the round more coarsely instead of failing. A new round frees the other rounds'
// snapshots but each one's earliest, where the replay's start and the previous round go. The recorder's cursor is part of a state (SaveState::Save takes the
// recorder), so loading one puts the playback back with the fighters. A state never outlives its battle: CloseBattle
// frees them all. A snapshot is optional to the match (Stake::Optional): when its save or release fails it is lost alone,
// no netplay abort follows, and the replay plays on.
struct Snap : sf4e::replaysnaps::Entry {
	fSystem::SaveState state;
	// Whether the game held its tasks as it was taken, put back with it (TaskHold.hxx: HeldTasks).
	sf4e::HeldTasks held;
	Snap() { state.stake = sf4e::memento::Stake::Optional; }
	std::size_t Claims() const { return state.guardClaims; }
	// A state whose claim was taken away is refused by Load before it changes anything.
	bool Usable() const { return state.used && !state.keyFailure; }
};
sf4e::replaysnaps::Ring<Snap> s_snaps;
bool s_snapsBroken = false;

// How a snapshot the ring drops is given back: its payloads freed, or, once the engine is gone, only its records.
void FreeSnap(Snap& snap) { if (snap.state.used) fSystem::SaveState::Free(&snap.state); }
void ReclaimSnap(Snap& snap) { fSystem::SaveState::Reclaim(&snap.state, "replay_snapshots", snap.frame); }

void FreeSnaps(bool engineAlive) {
	if (engineAlive) s_snaps.Clear(FreeSnap); else s_snaps.Clear(ReclaimSnap);
}
void Leave() {
	s_view.playback = s_view.armed = s_view.exporting = false;
	s_picker.Shut(s_transport); s_view.picker = false;
	s_lastRoute = transport::Route::Original;
}

// A playback starts or ends: a new session, and nothing the last one left
// behind acts in it. Its commands still waiting go; one posted later under
// its number is refused when it is taken.
void BeginSession() {
	// A "Play again" starts a battle without a close; its old states point into the battle that went.
	FreeSnaps(false); s_snapsBroken = false;
	// A jump belongs to the battle it was asked in.
	camera::Phone().ClearGoal();
	s_queue.Clear();
	++s_view.session;
	s_transport.Reset();
	s_meterGate.Reset();
	s_pad.Reset(); s_padActive = false; s_deviceKnown = false;
	s_picker.Reset();
	sf4e::replaytakeover::End(false);
	s_meterFlipped = false; s_commandAt = -1; s_round = -1; s_takeoverSeen = sf4e::takeover::Phase::Off; s_reachedFight = false; s_resume = {}; s_loggedRoutes = 0;
	Leave();
}

const char* RouteName(transport::Route route) {
	switch (route) {
	case transport::Route::Transport: return "Ember's controls";
	case transport::Route::FullSpeed: return "the game's, at 1x for an export";
	case transport::Route::Takeover: return "a takeover's";
	case transport::Route::Original: break;
	}
	return "the game's";
}

void NoteRoute(int route, const char* what) {
	const unsigned bit = 1u << (route + 1);
	if (s_loggedRoutes & bit) return;
	s_loggedRoutes |= bit;
	spdlog::info("Replay controls: the cadence is {}", what);
}

// Game ticks a jump has been playing forward; it gives up after twenty seconds.
int s_seekTicks = 0;
constexpr int kSeekGiveUp = 1200;


// A jump to a place: one ahead is played to at speed (Forward); one behind waits for the nearest snapshot at or before
// it to load in BeforeUpdate (Back), then is played to. SeekMore (below) does the playing.
void SeekTo(const sf4e::replay::Recorder& recorder, int now, transport::Place to, bool play) {
	camera::Control& phone = camera::Phone();
	if (to.round > recorder.round || (to.round == recorder.round && to.frame >= now)) {
		phone.SetGoal(to.round, to.frame, play); phone.SetSeek(camera::Seek::Forward); s_seekTicks = 0;
	}
	else if (const Snap* best = s_snaps.Best(to.round, transport::SnapshotFor(to.frame))) {
		phone.SetGoal(to.round, to.frame, play); phone.SetSeek(camera::Seek::Back); s_seekTicks = 0;
		spdlog::info("Camera: jumping back to frame {} of round {} from the snapshot at {} (from frame {})", to.frame, to.round + 1, best->frame, now);
	}
	else spdlog::info("Camera: no snapshot reaches back to frame {} of round {}", to.frame, to.round + 1);
}

// The bar's jumps (ReplayTransport.hxx: Jump), from where the battle stands or where a jump is already going, so quick
// presses add up. A frame back pauses first, as a step does.
void JumpBy(Command command, const sf4e::replay::Recorder& recorder, int now) {
	camera::Control& phone = camera::Phone();
	transport::JumpFrom from;
	int goalRound = 0, goalFrame = 0;
	from.at = phone.Goal(goalRound, goalFrame) ? transport::Place{goalRound, goalFrame} : transport::Place{recorder.round, now};
	from.paused = s_transport.Paused();
	for (int r = 0; r < transport::kRounds; ++r) {
		from.roundFrames[r] = recorder.streams[r].frames;
		const Snap* first = s_snaps.Earliest(r);
		from.earliest[r] = transport::Reachable(first ? first->frame : -1);
	}
	transport::JumpGoal goal;
	if (!transport::Jump(command, from, goal)) return;
	if (!goal.play && !s_transport.Paused()) s_transport.Apply(Command::TogglePause);
	SeekTo(recorder, now, goal.to, goal.play);
}

struct Cadence : rSystem {
	void Run();
};

void Cadence::Run() {
	rSystem* system = this;
	transport::Context context;
	context.netplay = sf4e::Game::Battle::System::ggpo != nullptr;
	const sf4e::replay::Recorder* recorder = sf4e::replayplayback::OfflineRecorder();
	context.recorderMode = recorder ? recorder->mode : sf4e::replay::RecorderStopped;
	context.takeover = sf4e::replaytakeover::GetPhase();
	// A takeover that ended (Back to the replay, the game's Restart) leaves the hold at its round's end behind.
	// After the game's Restart the recorder plays nothing until the round's call, so this comes before the playback check.
	if (context.takeover == sf4e::takeover::Phase::Off && s_takeoverSeen != sf4e::takeover::Phase::Off) *rSystem::GetSimulationFlags(system) &= ~static_cast<DWORD>(transport::kReplayFreeze);
	if (!context.netplay && context.recorderMode == transport::kRecorderPlaying)
		context.training = (system->*rSystem::publicMethods.GetGameMode)() == Dimps::Game::Battle::GAMEMODE_TRAINING;
	if (!transport::Playback(context)) {
		// Netplay, Versus, Training: the game's function and nothing else.
		if (s_view.playback) Leave();
		s_takeoverSeen = context.takeover;
		camera::Phone().SetTotal(0);
		if (camera::Phone().GetSeek() != camera::Seek::None) camera::Phone().ClearGoal();
		NoteRoute(-1, "the game's (no replay playing)");
		(this->*rSystem::publicMethods.ReplayCadence)();
		return;
	}
	DWORD* const flags = rSystem::GetSimulationFlags(system);
	int* const slow = rSystem::GetSlowMotion(system);
	context.exporting = sf4e::replaystore::ExportPlaying() || sf4e::replaycapture::GetState() == sf4e::replaycapture::State::Recording;
	context.fight = (system->*rSystem::publicMethods.IsFight)();
	context.pauseMenu = (*flags & transport::kPauseOrHold) != 0;
	const transport::Route route = transport::Decide(context);
	NoteRoute(static_cast<int>(route), RouteName(route));

	// Each round starts playing at 1x, the game's half speed flag cleared,
	// so its legend reads normal speed when the round is introduced; so does
	// each takeover, its Retry and the replay it goes back to.
	if (transport::RoundBoundary(static_cast<int>(*rSystem::staticVars.CurrentBattleFlow)) || recorder->round != s_round || context.takeover != s_takeoverSeen) {
		if (recorder->round != s_round) s_snaps.DropOtherRounds(recorder->round, FreeSnap);
		// A take remembers whether the replay was paused and its speed; Back to the replay puts them back.
		if (s_takeoverSeen == sf4e::takeover::Phase::Off && context.takeover != sf4e::takeover::Phase::Off) {
			s_resume.Remember({s_transport.Paused(), s_transport.Divisor()});
		}
		const bool takeoverEnded = s_takeoverSeen != sf4e::takeover::Phase::Off && context.takeover == sf4e::takeover::Phase::Off;
		s_round = recorder->round; s_takeoverSeen = context.takeover;
		s_transport.Reset();
		*slow = 0; s_transport.Wrote(false);
		sf4e::takeover::Resume::State before;
		if (takeoverEnded && s_resume.Restore(before)) {
			if (before.paused) s_transport.Apply(Command::TogglePause);
			for (int d = 1; d < before.divisor; d *= 2) s_transport.Apply(Command::Slower);
		}
	}

	// Only the commands of this session; one made under another is not its.
	const auto pending = s_queue.Take(s_view.session);
	const auto act = [&](Command command) {
		command = transport::Meaning(command, context.takeover);
		const transport::Fate fate = transport::FateOf(command, route, context);
		if (fate == transport::Fate::Drop) return false;
		if (fate == transport::Fate::Refuse) { ++s_view.refused; return false; }
		switch (transport::KindOf(command)) {
		case transport::Kind::Takeover: {
			const sf4e::takeover::Step step = transport::StepOf(command, context.takeover);
			if (step == sf4e::takeover::Step::BackToReplay) s_resume.BackToReplay();
			// A side taken by its own key shuts the picker.
			if (step == sf4e::takeover::Step::TakePlayer1 || step == sf4e::takeover::Step::TakePlayer2) s_picker.Shut(s_transport);
			sf4e::replaytakeover::Ask(step);
			break;
		}
		case transport::Kind::Picker: {
			sf4e::takeover::Step step;
			if (s_picker.Apply(command, s_transport, step)) sf4e::replaytakeover::Ask(step);
			break;
		}
		case transport::Kind::Transport:
			switch (command) {
			case Command::StepBack: case Command::ToStart: case Command::ToEnd: case Command::PreviousRound: case Command::NextRound:
				if (recorder) JumpBy(command, *recorder, static_cast<int>(recorder->cursor));
				break;
			default: s_transport.Apply(command); break;
			}
			break;
		case transport::Kind::Layer:
			if (command == Command::Meter) s_meterFlipped = !s_meterFlipped;
			else if (command == Command::HideBar) s_barHidden = !s_barHidden;
			else s_lanesOn = !s_lanesOn;
			break;
		}
		++s_view.taken; s_commandAt = Now();
		return true;
	};
	// The game's Select, pressed before this call, comes first. It is read under Ember's controls only, and not on the
	// call they resume on, where a changed flag is a half speed set under the game's cadence.
	const bool resumed = s_lastRoute != transport::Route::Transport;
	s_lastRoute = route;
	if (route == transport::Route::Transport && s_transport.SelectPressed(*slow != 0, resumed)) act(Command::Select);
	for (const auto& queued : pending) if (act(queued.command)) s_view.device = transport::ShownDevice(s_view.device, queued.device);
	// Away from Ember's controls (the pause menu, the round's end, a takeover, an export) the picker shuts.
	if (route != transport::Route::Transport) s_picker.Shut(s_transport);
	// The timeline's jump (training/CameraControl.hxx: Seek): a frame ahead is played to at speed (Forward); a frame
	// behind waits for its snapshot to load in BeforeUpdate (Back), then is played to. SeekMore (below) does the playing.
	camera::Control& phone = camera::Phone();
	phone.SetTotal(recorder ? static_cast<int>(recorder->streams[recorder->round].frames) : 0);
	// A takeover owns the battle: a jump asked for during one is dropped, and one under way or waiting to load ends.
	if (route == transport::Route::Takeover) { int dropped = 0; phone.TakeSeek(dropped); phone.ClearGoal(); }
	// A loop plays the span from the picked key to the next over and over: at its end the playback jumps to its start.
	if (route == transport::Route::Transport && !context.exporting && recorder && phone.GetSeek() == camera::Seek::None && !s_transport.Paused()) {
		phone.AskLoop(phone.Frame());
	}
	// The video editor counts the battle's frames simulated (phone.Frame()); the jumps count the replay's own frames, its
	// recorder's cursor, which is what a snapshot puts back and what the clock shows. The two drift apart by a frame
	// where the game holds one but not the other (a pause), so the editor's frame is turned into the replay's here.
	const int toReplay = recorder ? static_cast<int>(recorder->cursor) - rSystem::GetNumFramesSimulated_FixedPoint(system)->integral : 0;
	{ const Snap* first = recorder ? s_snaps.Earliest(recorder->round) : nullptr; phone.SetFloor(first ? transport::Reachable(first->frame) - toReplay : 0); }
	int want = 0; bool play = false;
	if (route == transport::Route::Transport && !context.exporting && recorder && phone.TakeSeek(want, play)) {
		// Before the first snapshot there is nowhere to go back to: the nearest place is the first one.
		if (want < phone.Frame() && phone.Floor() > want) want = phone.Floor();
		want = (std::max)(0, (std::min)(want + toReplay, phone.Total() - 1));
		SeekTo(*recorder, static_cast<int>(recorder->cursor), {recorder->round, want}, play);
	}
	if (phone.GetSeek() != camera::Seek::None && ++s_seekTicks > kSeekGiveUp) { spdlog::warn("Camera: the jump did not reach its frame"); phone.ClearGoal(); }
	// Reaching the fight shows the strip once, so the controls are seen.
	if (route == transport::Route::Transport && !s_reachedFight) { s_reachedFight = true; ++s_view.taken; }

	switch (route) {
	case transport::Route::FullSpeed:
		*slow = 0; s_transport.Wrote(false);
		(this->*rSystem::publicMethods.ReplayCadence)();
		break;
	case transport::Route::Original:
		// The pause menu, the knockout, the round's end: the game's own
		// cadence, without the half speed Ember wrote, so it clears the
		// freeze bit rather than toggling it. The transport keeps its speed.
		transport::Relinquish(s_transport, *slow);
		(this->*rSystem::publicMethods.ReplayCadence)();
		break;
	case transport::Route::Takeover:
		// Always 1x; held during the count-in (replaytakeover::CountingIn) and once the takeover's round is over, until
		// Retry or Back to the replay.
		*slow = 0; s_transport.Wrote(false);
		if (context.takeover == sf4e::takeover::Phase::RoundOver || sf4e::replaytakeover::CountingIn()) *flags |= transport::kReplayFreeze;
		else *flags &= ~static_cast<DWORD>(transport::kReplayFreeze);
		break;
	case transport::Route::Transport:
		if (s_transport.Hold() && phone.GetSeek() == camera::Seek::None) *flags |= transport::kReplayFreeze;
		else *flags &= ~static_cast<DWORD>(transport::kReplayFreeze);
		*slow = s_transport.SlowFlag() && phone.GetSeek() == camera::Seek::None ? 1 : 0;
		break;
	}

	s_view.playback = true;
	s_view.armed = route == transport::Route::Transport;
	s_view.exporting = context.exporting;
	s_view.paused = s_transport.Paused();
	s_view.divisor = s_transport.Divisor();
	s_view.meter = sf4e::replaystore::MeterWanted() != s_meterFlipped;
	s_view.lanes = s_lanesOn;
	s_view.barHidden = s_barHidden;
	s_view.takeover = context.takeover;
	s_view.plan = sf4e::replaytakeover::GetPlan();
	s_view.countInLeft = sf4e::replaytakeover::CountInLeft(); s_view.countInTotal = sf4e::replaytakeover::CountInTotal();
	s_view.picker = s_picker.Shown();
	s_view.pickerSide = s_picker.Side();
}

}

void sf4e::replayplayback::Install() {
	void (Cadence::* detour)() = &Cadence::Run;
	DetourAttach(reinterpret_cast<PVOID*>(&rSystem::publicMethods.ReplayCadence), *reinterpret_cast<PVOID*>(&detour));
}

void sf4e::replayplayback::Submit(Command command, Device device, std::uint32_t session) {
	s_queue.Submit(command, device, session);
}

void sf4e::replayplayback::StartBattle(Dimps::Game::Battle::System* system) {
	BeginSession();
	// "Play again" may start a battle without closing the last one; a half
	// speed Ember left in the game's flag must not carry over.
	const sf4e::replay::Recorder* recorder = sf4e::replayplayback::OfflineRecorder();
	if (system && recorder && recorder->mode == transport::kRecorderPlaying &&
		(system->*rSystem::publicMethods.GetGameMode)() != Dimps::Game::Battle::GAMEMODE_TRAINING) {
		*rSystem::GetSlowMotion(system) = 0;
		s_transport.Wrote(false);
	}
}

void sf4e::replayplayback::CloseBattle() {
	FreeSnaps(true);
	sf4e::replaytakeover::End(true);
	if (s_view.playback || s_reachedFight) spdlog::info("Replay controls: the battle closed ({} commands taken, {} refused outside the fight)", s_view.taken, s_view.refused);
	BeginSession();
	// The game zeroes its half speed flag as it closes (0x5DA5F0).
	s_transport.Wrote(false);
}

sf4e::replay::Recorder* sf4e::replayplayback::OfflineRecorder() {
	return Game::Battle::System::ggpo ? nullptr : ReplaySystem::staticMethods.GetSingleton();
}

bool sf4e::replayplayback::AfterUpdate(Dimps::Game::Battle::System* system) {
	if (!s_view.playback) { s_meterGate.Reset(); return false; }
	const sf4e::replay::Recorder* recorder = sf4e::replayplayback::OfflineRecorder();
	if (!recorder) return false;
	std::uint32_t frames[transport::kRounds];
	for (int round = 0; round < transport::kRounds; round++) frames[round] = recorder->streams[round].frames;
	const int simulated = rSystem::GetNumFramesSimulated_FixedPoint(system)->integral;
	const auto seen = transport::ObserveUpdate(s_meterGate, recorder->round, sf4e::replaytakeover::Cursor(*recorder, simulated), frames,
		static_cast<std::uint16_t>(simulated));
	s_view.round = seen.round; s_view.cursor = seen.cursor;
	for (int round = 0; round < transport::kRounds; round++) s_view.roundFrames[round] = seen.roundFrames[round];
	// A meter turned off starts over when it is turned on again.
	if (!s_view.meter) { s_meterGate.Reset(); return false; }
	return seen.advanced;
}

void sf4e::replayplayback::BeforeUpdate(Dimps::Game::Battle::System* system) {
	// The takeover first: it may stop the recorder, and the snapshots below are the replay's own.
	s_view.refused += sf4e::replaytakeover::BeforeUpdate(system);
	const sf4e::replay::Recorder* recorder = sf4e::replayplayback::OfflineRecorder();
	// The recorder plays on for the update that settles a take or a Retry; that is no longer the replay's to snapshot.
	if (!recorder || recorder->mode != transport::kRecorderPlaying || !s_view.playback || s_view.exporting ||
		sf4e::replaytakeover::GetPhase() != sf4e::takeover::Phase::Off) return;
	camera::Control& phone = camera::Phone();
	int goalRound = 0, goalFrame = 0;
	if (phone.GetSeek() == camera::Seek::Back && phone.Goal(goalRound, goalFrame)) {
		// The nearest snapshot at or before the goal that is still usable: a state whose claim was taken away is
		// refused by Load, so it is skipped and dropped, and the jump falls back.
		Snap* snap = s_snaps.Best(goalRound, transport::SnapshotFor(goalFrame));
		s_snaps.DropUnusable(FreeSnap);
		if (!snap) {
			spdlog::warn("Camera: no snapshot is left to jump back to");
			phone.ClearGoal();
			return;
		}
		if (!fSystem::SaveState::Load(&snap->state)) {
			spdlog::error("Camera: the snapshot at frame {} did not load; leaving the battle", snap->frame);
			phone.ClearGoal(); s_snapsBroken = true;
			*rSystem::GetReadyState(system) = rSystem::RS_ISLEAVING;
			return;
		}
		// Loaded: the update plays on from the snapshot to the goal.
		snap->held.Load(*rSystem::GetTasksHeld(system));
		phone.SetSeek(camera::Seek::Forward);
		return;
	}
	// Only under Ember's controls, and only while they are wanted: the game shows an icon at each save. An export plays
	// untouched; a jump back's snapshot is loading.
	if (!s_view.armed || s_snapsBroken || phone.GetSeek() == camera::Seek::Back) return;
	// A snapshot is placed by the replay's frame it puts back (the recorder's cursor), as the jumps count.
	const int frame = static_cast<int>(recorder->cursor);
	s_snaps.DropUnusable(FreeSnap);
	if (!s_snaps.Due(recorder->round, frame)) return;
	const bool going = phone.GetSeek() == camera::Seek::Forward && phone.Goal(goalRound, goalFrame) && goalRound == recorder->round;
	if (!transport::SnapshotWanted(phone.Editing(), !s_snaps.Best(recorder->round, frame), s_transport.Paused(), s_transport.Divisor(),
			s_commandAt < 0 ? -1 : Now() - s_commandAt, going ? goalFrame - frame : -1, s_snaps.Every()))
		return;
	if (s_snaps.NeedsThinning()) s_snaps.Thin(FreeSnap);
	auto snap = std::make_unique<Snap>();
	snap->round = recorder->round; snap->frame = frame;
	if (!fSystem::SaveState::Save(&snap->state)) {
		spdlog::warn("Camera: the replay could not be snapshotted at frame {}; jumps back reach only the snapshots taken", frame);
		s_snapsBroken = true; return;
	}
	fSystem::SaveState::ForgetFinishedSounds(&snap->state);
	snap->held.Save(*rSystem::GetTasksHeld(system));
	if (s_snaps.Empty()) spdlog::info("Camera: the replay is snapshotted from frame {} of {}", frame, recorder->streams[recorder->round].frames);
	s_snaps.Add(std::move(snap));
}

bool sf4e::replayplayback::SeekMore(Dimps::Game::Battle::System* system, int done) {
	camera::Control& phone = camera::Phone();
	const camera::Seek seek = phone.GetSeek();
	if (seek == camera::Seek::None) return false;
	int round = 0, frame = 0;
	const sf4e::replay::Recorder* recorder = sf4e::replayplayback::OfflineRecorder();
	if (!phone.Goal(round, frame) || !recorder || recorder->mode != transport::kRecorderPlaying) return false;
	const int at = static_cast<int>(recorder->cursor);
	// A jump back's snapshot loads in the next update (BeforeUpdate); the battle here is still the one it leaves.
	if (camera::JumpLanded(seek, recorder->round, at, round, frame)) {
		// Landed: the replay waits here, from the next update on (LandedFlags).
		const bool play = phone.GoalPlay();
		phone.ClearGoal();
		if (!play && !s_transport.Paused()) s_transport.Apply(Command::TogglePause);
		DWORD* const flags = rSystem::GetSimulationFlags(system);
		*flags = transport::LandedFlags(*flags, play);
		spdlog::info("Camera: the jump reached frame {}", at);
		return false;
	}
	return done < 60;
}

bool sf4e::replayplayback::PlayedInputs(unsigned (&inputs)[2]) {
	const auto lanes = s_lanes;
	std::uint32_t frame = 0;
	if (!lanes || !s_view.FileInputs() || !replaylane::PlayedFrame(s_view.cursor, frame)) return false;
	for (int side = 0; side < 2; side++) {
		replaylane::Row row;
		if (!replaylane::Rows(*lanes, side, s_view.round, frame, &row, 1)) return false;
		inputs[side] = replayinputs::PadWord(row.held);
	}
	return true;
}

void sf4e::replayplayback::Tick(int deviceType, int deviceIndex, bool connected) {
	const bool listening = s_view.playback && !s_view.exporting;
	if (listening && !s_deviceKnown) {
		// Until a control is used, the strip shows the player's own device.
		s_deviceKnown = true;
		s_view.device = deviceType == input::PadXInput && connected ? Device::Pad : Device::Keyboard;
	}
	// DirectInput pads have no known button layout, so only XInput's are read.
	unsigned held = 0, physical = 0;
	const bool pad = listening && connected && deviceType == input::PadXInput &&
		Dimps::Pad::ReadController(deviceType, deviceIndex, held, &physical);
	// The left stick's Left and Right step too: the game's mapped word has them where the D-pad's are (PadKind.hxx).
	physical |= held & (input::PhysicalLeft | input::PhysicalRight);
	if (!pad) s_padActive = false;
	else if (!s_padActive) {
		// Buttons already down when the playback starts are not presses.
		s_padActive = true; s_pad.Reset(physical); s_padHeld = physical;
	}
	else {
		Command commands[transport::kMostPadCommands];
		// Under the game's pause menu the pad asks for nothing, so no press
		// made there waits to act once the menu closes. While the player has a
		// fighter its buttons are the fighter's, all but Back; the side picker has its own (ReplayPad).
		// With the video editor open the pad asks for nothing (the editor takes the mouse and the keyboard), nor with the
		// panel's Replay tab open, which takes the pad itself.
		const transport::PadMode mode = transport::PadModeOf(battlePause.Paused(), sf4e::replaytakeover::GetPhase(), s_view.picker,
			camera::Phone().Editing() || camera::Phone().PadTaken());
		const int count = s_pad.Sample(physical, Now(), mode, commands);
		for (int i = 0; i < count; i++) Submit(commands[i], Device::Pad, s_view.session);
		// Any fresh press, a control or not (the Replay tab and a takeover's fighter take the pad too): the strip shows
		// the pad's glyphs.
		if (physical & ~s_padHeld) s_view.device = Device::Pad;
		s_padHeld = physical;
	}

	// The lanes are the replay detail of the file a Watch request plays,
	// prepared with it by the worker that reads replay details, which the
	// playback asks as a requester of its own; the game thread only takes them.
	const std::string& file = replaystore::PlayingFile();
	if (file != s_laneFile) {
		s_laneFile = file; s_lanes.reset(); s_laneSettled = file.empty();
		if (!file.empty()) platform::replays::WantDetail(file, ++s_laneRevision, platform::replays::DetailFor::Playback);
	}
	if (s_laneSettled) return;
	const auto detail = platform::replays::LatestDetail(platform::replays::DetailFor::Playback);
	if (detail.revision != s_laneRevision || detail.state == replayinputs::DetailState::Pending) return;
	s_laneSettled = true;
	if (detail.state == replayinputs::DetailState::Ready && detail.value && detail.value->file == s_laneFile && detail.value->lanes) s_lanes = detail.value->lanes;
	else spdlog::warn("Replay controls: the inputs of {} could not be read; no input lanes for it", s_laneFile);
}

const sf4e::replaytransport::View& sf4e::replayplayback::GetView() { return s_view; }

std::shared_ptr<const sf4e::replaylane::Lanes> sf4e::replayplayback::GetLanes() { return s_lanes; }
