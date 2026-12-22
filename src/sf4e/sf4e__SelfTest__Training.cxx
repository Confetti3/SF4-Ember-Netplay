#include "sf4e__SelfTest.hxx"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "../Dimps/Dimps__Game__Battle.hxx"
#include "../Dimps/Dimps__GameEvents.hxx"
#include "../training/FighterPlacement.hxx"
#include "../training/MoveInputs.hxx"
#include "../training/TrainingRuntime.hxx"
#include "sf4e__GameEvents.hxx"

// The training test: the frame meter and the hitboxes against moves whose
// frame data is known, typed in numpad notation and played by the lab, a
// recording and its playback, the lab's saved position, and that position
// moved to each corner. An offline Versus battle of Ryu
// against Ryu is entered the way a room's match is, with no menu, and the lab
// is let into that battle. It uses only what the lab's own controls send
// (training::Submit) and reads.
namespace sf4e { namespace selftest {
namespace {

using training::Action;
using training::Mode;

// Frames the test records before it stops the recording.
constexpr int kRecorded = 8 * kSecond;
// Done: the outcome is written (Finish).
enum class Stage { ToBattle, Move, Starting, Settling, Measure, Hit, Struck, HeavyHit, HeavyStruck, BackDash, BackDashed, Record, Standby, Recording, Replaying, SavePosition, Dash, Dashed, Reset, Corner, Done };

// Ryu's crouching LP: startup 3, active 2, recovery 7. The numbers on the
// meter's line have to be these, and its cells 2, 2 and 7 (FrameMeter.hxx:
// ClassifyMeter): frame data counts the first active frame as startup.
constexpr int kStartup = 3, kActive = 2, kRecovery = 7;
// And +5 on hit, against a standing fighter.
constexpr int kHitAdvantage = 5;
// Crouching HP on hit, a move made to be cancelled (SSF4 AE frame data, and the BAC: interruptible on its 52nd of 53 frames).
constexpr int kHeavyHitAdvantage = -13;
// Ryu's back dash: nothing can hit him on its first 8 frames (RYU.bac's list 8).
constexpr int kBackDashInvincible = 8;

struct Lab : Steps<Stage> {
	// Where a played move goes once it has ended, and where it goes if it does not.
	Stage then = Stage::Done, otherwise = Stage::Done;
	std::string playing;
	// VS mode was not in front when the fighters were to be set.
	bool sidesMissed = false;
	// Frames recorded, and the furthest frame the playback was seen at.
	int recorded = 0, reached = 0;
	float saved = 0, dashed = 0, savedGap = 0;
	// The corner reset being checked (kCorners).
	int corner = 0;
	// While the crouching LP plays: the boxes were read, each fighter showed
	// where it can be hit, and on how many frames Player 1's attack box was live.
	bool boxesRead = false, hurt[2] = {};
	int hitFrames = 0;
	// And the Data panel's values: Player 1 was seen crouching in a named
	// script with its hit read from the .bac.
	bool dataRead = false, crouched = false, named = false, hitRead = false;
} s_lab;

void WatchBoxes(const training::BoxView& boxes) {
	if (!boxes.valid) return;
	s_lab.boxesRead = true;
	bool hit = false;
	for (const auto& box : boxes.boxes) {
		if (box.kind == training::BoxKind::Hurt) s_lab.hurt[box.side] = true;
		if (box.kind == training::BoxKind::Hit && box.side == 0) hit = true;
	}
	if (hit) s_lab.hitFrames++;
}

void WatchData(const training::DataView& data) {
	if (!data.valid || !data.fighters[0].valid) return;
	const auto& ryu = data.fighters[0];
	s_lab.dataRead = true;
	s_lab.crouched = s_lab.crouched || ryu.stance == training::Stance::Crouching;
	const bac::Script* script = ryu.Script();
	s_lab.named = s_lab.named || (script && !script->name.empty());
	s_lab.hitRead = s_lab.hitRead || (script && !script->hits.empty());
}

// Ryu against Ryu on the first stage.
void SetFighters() {
	Dimps::GameEvents::VsMode::ConfirmedCharaConditions ryu{};
	ryu.charaID = 0; ryu.unc_edition = Dimps::Game::Battle::ED_USF4;
	const Dimps::GameEvents::VsMode::ConfirmedCharaConditions sides[2] = { ryu, ryu };
	s_lab.sidesMissed = !GameEvents::VsPreBattle::SetSides(sides, 0);
}

// The pad's four corner resets, each from the saved position near the right
// wall (Select with Right, with Left and Down, with Right and Down, with
// Left): the camera has the most to scroll on the left.
struct CornerCase { int wall, cornered; const char* what; };
constexpr CornerCase kCorners[] = { {1, 1, "right corner"}, {-1, 0, "left corner, player cornered"},
	{1, 0, "right corner, player cornered"}, {-1, 1, "left corner"} };
constexpr int kCornerCount = sizeof(kCorners) / sizeof(kCorners[0]);

// The saved position moved to a wall (1 right, -1 left), cornered (0 or 1) with its back to it.
bool SubmitCorner(const CornerCase& corner) {
	training::Command command;
	command.action = Action::Corner; command.generation = training::ReadView().generation; command.wall = corner.wall; command.cornered = corner.cornered;
	return training::Submit(std::move(command));
}

// The fighters a second after a corner reset: the cornered one at the wall,
// the other in front of it at the saved gap.
void SayCorner(const training::View& view, const char* what, int wall, int cornered) {
	const float at = wall * training::StageWall, gap = std::fabs(view.x[1] - view.x[0]);
	const bool walled = std::fabs(view.x[cornered] - at) < .1f, inFront = wall > 0 ? view.x[1 - cornered] < view.x[cornered] : view.x[1 - cornered] > view.x[cornered];
	const bool right = walled && inFront && std::fabs(gap - s_lab.savedGap) < .1f;
	Say(right, what, "Player 1 at " + std::to_string(view.x[0]) + ", Player 2 at " + std::to_string(view.x[1]) + ", saved " +
		std::to_string(s_lab.savedGap) + " apart" + (right ? "" : ", expected Player " + std::to_string(cornered + 1) + " at " + std::to_string(at) + " and the other in front at the saved gap"));
}

// loop: for Action::Loop, whether playback repeats.
bool Submit(Action action, std::vector<training::Input> frames = {}, bool loop = false) {
	training::Command command;
	command.action = action; command.generation = training::ReadView().generation;
	command.frames = std::move(frames); command.side = 0; command.loop = loop;
	return training::Submit(std::move(command));
}

// Player 1 plays the typed moves through the selected slot, facing right.
// A test run is a game of its own, so that slot is the only one with
// anything in it and Play plays it. Once the playback has begun, ended, and
// the fighter has stood for half a second, the test goes on at `then`.
void Play(const char* moves, const std::string& what, Stage then, Stage otherwise) {
	s_lab.playing = what; s_lab.then = then; s_lab.otherwise = otherwise;
	std::vector<std::string> steps;
	combo::Compiled compiled;
	std::string error;
	if (!combo::ParseSteps(moves, steps, error) || !combo::Synthesize(steps, true, compiled, error)) { s_lab.Fail(what, std::string("'") + moves + "' is not moves: " + error, otherwise); return; }
	if (!Submit(Action::ClearHistory) || !Submit(Action::Load, std::move(compiled.frames)) || !Submit(Action::Play)) { s_lab.Fail(what, "the lab did not take the moves", otherwise); return; }
	s_lab.Enter(Stage::Starting);
}

void SayCells(const training::View& view, const char* what) {
	const Cells cells = CountCells(view.meter, 0);
	const bool cellsRight = cells.startup == kStartup - 1 && cells.active == kActive && cells.recovery == kRecovery;
	Say(cellsRight, what, std::to_string(cells.startup) + ", " + std::to_string(cells.active) + " and " +
		std::to_string(cells.recovery) + " cells" + (cellsRight ? "" : ", expected 2, 2 and 7"));
}

void Measure(const training::View& view) {
	const auto& move = view.meter.moves[0];
	const bool numbersRight = view.meter.startupFrames[0] == kStartup && move.active == kActive && move.recovery == kRecovery;
	Say(numbersRight, "Ryu crouching LP numbers", "startup " + std::to_string(view.meter.startupFrames[0]) + ", active " +
		std::to_string(move.active) + ", recovery " + std::to_string(move.recovery) + (numbersRight ? "" : ", expected 3/2/7"));
	SayCells(view, "Ryu crouching LP cells");
	const bool boxesRight = s_lab.boxesRead && s_lab.hurt[0] && s_lab.hurt[1] && s_lab.hitFrames == kActive;
	Say(boxesRight, "Ryu crouching LP hitboxes", !s_lab.boxesRead ? "no boxes were read" :
		std::string("hurt boxes ") + (s_lab.hurt[0] && s_lab.hurt[1] ? "on both" : "missing") + ", attack box live on " +
		std::to_string(s_lab.hitFrames) + " frames" + (boxesRight ? "" : ", expected hurt boxes on both and 2 frames"));
	// Back at rest: both stand apart, Ryu has full gauges' room and no charge moves.
	const auto& data = view.data;
	const auto& ryu = data.fighters[0];
	const bool restRight = data.valid && ryu.stance == training::Stance::Standing && data.fighters[1].stance == training::Stance::Standing &&
		ryu.superMax == 1000 && ryu.revengeMax > 0 && ryu.juggled < 0 && !ryu.chargeCount && data.distance > 0 && std::fabs(ryu.x - view.x[0]) < .001f;
	const bool dataRight = s_lab.dataRead && s_lab.crouched && s_lab.named && s_lab.hitRead && restRight;
	Say(dataRight, "Ryu crouching LP data", !s_lab.dataRead ? "nothing was read" :
		std::string(s_lab.crouched ? "crouched" : "never crouched") + ", script " + (s_lab.named ? "named" : "unnamed") + ", hit " + (s_lab.hitRead ? "read" : "not read") +
		", then " + (restRight ? "at rest" : "stances " + std::to_string(static_cast<int>(ryu.stance)) + " and " + std::to_string(static_cast<int>(data.fighters[1].stance)) + ", super max " + std::to_string(ryu.superMax) + ", revenge max " + std::to_string(ryu.revengeMax) + ", juggled " + std::to_string(ryu.juggled) +
		", " + std::to_string(ryu.chargeCount) + " charges, distance " + std::to_string(data.distance) + ", x " + std::to_string(ryu.x) + " against " + std::to_string(view.x[0])));
}

// The advantage measured once both recovered, and the hit's own
// (MeterCell::hitAdvantage), both have to be the frame data's.
void HitAdvantage(const training::View& view, const std::string& move, int expected) {
	const auto& measured = view.meter.advantage;
	const std::string wanted = ", expected " + std::to_string(expected);
	const bool measuredRight = measured.valid && !measured.blocked && measured.attacker == 0 && measured.frames[0] == expected;
	Say(measuredRight, move + " advantage", measured.valid ? (measured.blocked ? "blocked, " : "hit, ") + std::to_string(measured.frames[0]) +
		(measuredRight ? "" : wanted + " on hit") : "nothing measured");
	const auto& frames = view.meter.frames;
	const auto hit = std::find_if(frames.rbegin(), frames.rend(), [](const training::MeterFrame& frame) { return frame.cells[0].hitAdvantage != training::NoHitAdvantage; });
	const bool markRight = hit != frames.rend() && hit->cells[0].hitAdvantage == expected;
	Say(markRight, move + " hit mark", hit == frames.rend() ? "no hit marked" : std::to_string(hit->cells[0].hitAdvantage) + (markRight ? "" : wanted));
}

}

bool StartTraining() {
	GameEvents::VsPreBattle::VersusSettings settings;
	settings.editionSelect = TRUE;
	// The longest round the game offers: the test is done long before it.
	settings.timeLimit = { 0, 9999 };
	// No replay is saved, however the battle ends: the test writes nothing to the saves.
	settings.recordReplay = FALSE;
	// The lab runs in a Training battle only; a test run lets it into this one.
	training::AllowOfflineVersusForTest();
	// The crouching LP's boxes are checked whether or not Hitboxes is on.
	training::ReadHitBoxesForTest();
	training::ReadDataForTest();
	if (!GameEvents::VsPreBattle::GoToVersus(settings, SetFighters)) { Say(false, "battle", "the main menu was not in front"); return false; }
	s_lab.Enter(Stage::ToBattle);
	return true;
}

void TickTraining() {
	Lab& lab = s_lab;
	lab.waited++;
	const training::View view = training::ReadView();
	const bool neutral = view.meter.current[0].valid && training::ClassifyStatus(view.meter.current[0].status) == training::Phase::Neutral;
	// The crouching LP's boxes and Data panel values, while it plays.
	if ((lab.stage == Stage::Starting || lab.stage == Stage::Settling) && lab.then == Stage::Measure) { WatchBoxes(view.boxes); WatchData(view.data); }
	switch (lab.stage) {
	case Stage::ToBattle:
		// Fought with whatever fighters the save had, every number below would point the wrong way.
		if (lab.sidesMissed) { lab.Fail("battle", "VS mode was not in front, so Ryu against Ryu was not set"); break; }
		// The lab is up and the fighter has stood for a second, so the round is being fought.
		if (view.available && view.ready && neutral) lab.held++; else lab.held = 0;
		if (lab.held > kSecond) {
			Say(true, "battle", "Ryu against Ryu, the lab is in");
			// Playback repeats by default; every step here plays once.
			if (Submit(Action::Loop)) lab.Enter(Stage::Move); else lab.Fail("battle", "the lab did not take Loop off");
		}
		else if (lab.Late(120)) lab.Fail("battle", view.available ? "the round never began" : "the lab never came up in the battle");
		break;
	case Stage::Move:
		Play("2LP", "Ryu crouching LP", Stage::Measure, Stage::Record);
		break;
	case Stage::Starting:
		// The playback has to begin before its end can be waited for.
		if (view.mode == Mode::Playback) lab.Enter(Stage::Settling);
		else if (lab.Late(5)) lab.Fail(lab.playing, "the playback never started", lab.otherwise);
		break;
	case Stage::Settling:
		if (view.mode == Mode::Idle && neutral) lab.held++; else lab.held = 0;
		if (lab.held >= kSecond / 2) lab.Enter(lab.then);
		else if (lab.Late(20)) lab.Fail(lab.playing, "the move never ended", lab.otherwise);
		break;
	case Stage::Measure:
		Measure(view);
		lab.Enter(Stage::Hit);
		break;
	case Stage::Hit:
		// Walked up to the other Ryu, so the jab lands.
		Play("[6]120f > 2LP", "Ryu crouching LP hit advantage", Stage::Struck, Stage::Record);
		break;
	case Stage::Struck:
		HitAdvantage(view, "Ryu crouching LP", kHitAdvantage);
		{
			// The jab took life and added stun, and the Data panel read both.
			const auto& struck = view.data.fighters[1];
			const bool gaugesRight = view.data.valid && struck.lifeMax > 0 && struck.life < struck.lifeMax && struck.stunMax > 0 && struck.stun > 0 && struck.stun < struck.stunMax;
			Say(gaugesRight, "Ryu crouching LP life and stun", "life " + std::to_string(struck.life) + " / " + std::to_string(struck.lifeMax) +
				", stun " + std::to_string(struck.stun) + " / " + std::to_string(struck.stunMax));
		}
		// Hitstop is left out of the bars, so a hit draws the cells a whiff does.
		SayCells(view, "Ryu crouching LP cells on hit");
		lab.Enter(Stage::HeavyHit);
		break;
	case Stage::HeavyHit:
		Play("[6]120f > 2HP", "Ryu crouching HP hit advantage", Stage::HeavyStruck, Stage::Record);
		break;
	case Stage::HeavyStruck:
		HitAdvantage(view, "Ryu crouching HP", kHeavyHitAdvantage);
		lab.Enter(Stage::BackDash);
		break;
	case Stage::BackDash:
		Play("44", "Ryu back dash", Stage::BackDashed, Stage::Record);
		break;
	case Stage::BackDashed: {
		// Nothing hits Ryu on its first 8 frames (RYU.bac), strikes included.
		const Cells cells = CountCells(view.meter, 0);
		const int full = cells.invincible[static_cast<int>(training::Invincibility::Full)], projectile = cells.invincible[static_cast<int>(training::Invincibility::Projectile)];
		const bool right = full == kBackDashInvincible && !projectile;
		Say(right, "Ryu back dash invincible", std::to_string(full) + " cells fully invincible, " + std::to_string(projectile) +
			" projectile invincible only" + (right ? "" : ", expected 8 and none"));
		lab.Enter(Stage::Record);
		break;
	}
	case Stage::Record:
		// The lab's record control: standby first, then recording, then stop.
		// Eight seconds are recorded and played back for five, long enough for
		// the HUD's strip to be seen.
		if (Submit(Action::AdvanceRecording)) lab.Enter(Stage::Standby); else lab.Fail("record", "the lab did not take the command", Stage::SavePosition);
		break;
	case Stage::Standby:
		if (view.mode != Mode::Standby) { if (lab.Late(5)) lab.Fail("record", "standby never began", Stage::SavePosition); break; }
		if (Submit(Action::AdvanceRecording)) { lab.recorded = 0; lab.Enter(Stage::Recording); } else lab.Fail("record", "the lab did not take the command", Stage::SavePosition);
		break;
	case Stage::Recording:
		if (view.mode == Mode::Recording && lab.recorded < kRecorded && ++lab.recorded == kRecorded) Submit(Action::AdvanceRecording);
		else if (lab.recorded == kRecorded && view.mode == Mode::Idle) {
			const int length = view.lengths[view.selected];
			Say(length >= kRecorded - kSecond && length <= kRecorded + kSecond, "record", std::to_string(length) + " frames in slot " + std::to_string(view.selected + 1));
			if (Submit(Action::Play)) { lab.reached = 0; lab.Enter(Stage::Replaying); } else lab.Fail("play recording", "the lab did not take the command", Stage::SavePosition);
		}
		else if (lab.Late(20)) { Submit(Action::Stop); lab.Fail("record", "the recording never started or never stopped", Stage::SavePosition); }
		break;
	case Stage::Replaying:
		if (view.mode == Mode::Playback && view.cursor > lab.reached) lab.reached = view.cursor;
		if (!lab.Late(5)) break;
		Say(lab.reached > 2 * kSecond, "play recording", "reached frame " + std::to_string(lab.reached) + " of " + std::to_string(view.lengths[view.selected]));
		Submit(Action::Stop);
		lab.Enter(Stage::SavePosition);
		break;
	case Stage::SavePosition:
		// The playback just stopped has to be over before the position is saved.
		if (view.mode != Mode::Idle) { if (lab.Late(5)) lab.Fail("save position", "the playback never stopped"); break; }
		lab.saved = view.x[0]; lab.savedGap = std::fabs(view.x[1] - view.x[0]);
		if (Submit(Action::Save)) lab.Enter(Stage::Dash); else lab.Fail("save position", "the lab did not take the command");
		break;
	case Stage::Dash:
		// A forward dash moves Player 1 away from where the position was saved.
		if (view.checkpoint) Play("66", "reset position", Stage::Dashed, Stage::Done);
		else if (lab.Late(5)) lab.Fail("save position", "nothing was saved");
		break;
	case Stage::Dashed:
		lab.dashed = view.x[0];
		if (lab.dashed - lab.saved < 0.1f) lab.Fail("reset position", "the dash did not move the fighter, so the reset proves nothing");
		else if (Submit(Action::Restore)) lab.Enter(Stage::Reset);
		else lab.Fail("reset position", "the lab did not take the command");
		break;
	case Stage::Reset:
		if (!lab.Late(1)) break;
		Say(std::fabs(view.x[0] - lab.saved) < 0.01f, "reset position", "Player 1 at " + std::to_string(view.x[0]) +
			", saved at " + std::to_string(lab.saved) + ", dashed to " + std::to_string(lab.dashed));
		lab.corner = 0;
		if (SubmitCorner(kCorners[0])) lab.Enter(Stage::Corner);
		else lab.Fail(kCorners[0].what, "the lab did not take the command");
		break;
	case Stage::Corner: {
		if (!lab.Late(1)) break;
		const CornerCase& corner = kCorners[lab.corner];
		SayCorner(view, corner.what, corner.wall, corner.cornered);
		if (++lab.corner < kCornerCount) {
			if (SubmitCorner(kCorners[lab.corner])) lab.Enter(Stage::Corner);
			else lab.Fail(kCorners[lab.corner].what, "the lab did not take the command");
			break;
		}
		lab.Enter(Stage::Done);
		Finish();
		break;
	}
	case Stage::Done:
		break;
	}
}

} }
