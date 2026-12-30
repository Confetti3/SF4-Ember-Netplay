#include "TrainingRuntime.hxx"
#include <optional>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include "TrainingCapture.hxx"
#include "FighterPlacement.hxx"
#include "BacFile.hxx"
#include "FighterData.hxx"
#include "GameFiles.hxx"
#include "ConfirmedSamples.hxx"
#include "DummyReply.hxx"
#include "RightStickDummy.hxx"
#include "TrainingCommands.hxx"
#include <atomic>
#include "../common/BattlePause.hxx"
#include "../common/FighterCatalog.hxx"
#include "../Dimps/Dimps__Game__Battle__Camera.hxx"
#include "../Dimps/Dimps__Game__Battle__Command.hxx"
#include "../Dimps/Dimps__Game__Battle__Effect.hxx"
#include "../Dimps/Dimps__Game__Battle__System.hxx"
#include "../Dimps/Dimps__Game__Battle__Training.hxx"
#include "../Dimps/Dimps__Pad.hxx"
#include "../Dimps/Dimps__Platform.hxx"
#include "../Dimps/Dimps__Sound.hxx"
#include "../sf4e/sf4e__BattleFighters.hxx"
#include "../sf4e/sf4e__GameEvents.hxx"
#include "../sf4e/sf4e__Game__Battle__System.hxx"
#include "../sf4e/sf4e__InputDevices.hxx"
#include "../sf4e/sf4e__InputLag.hxx"
#include "../sf4e/sf4e__Overlay.hxx"
#include "../sf4e/sf4e__Pad.hxx"
#include <mutex>
#include <random>
#include <spdlog/spdlog.h>

namespace sf4e { namespace training {
namespace {
using Native = Dimps::Game::Battle::System;
using Battle = sf4e::Game::Battle::System;
using Pad = Dimps::Pad::System;
// The meter's own copy of the native status values must stay the game's.
using NativeActor = Dimps::Game::Battle::Chara::Actor;
static_assert(ActorStatus::Stand == NativeActor::AS_STAND && ActorStatus::Crouch == NativeActor::AS_CROUCH &&
    ActorStatus::Jump == NativeActor::AS_JUMP && ActorStatus::StandToCrouch == NativeActor::AS_STAND_TO_CROUCH &&
    ActorStatus::CrouchToStand == NativeActor::AS_CROUCH_TO_STAND && ActorStatus::StandToJump == NativeActor::AS_STAND_TO_JUMP &&
    ActorStatus::JumpToStand == NativeActor::AS_JUMP_TO_STAND && ActorStatus::TurnStand == NativeActor::AS_TURN__STAND &&
    ActorStatus::TurnCrouch == NativeActor::AS_TURN__CROUCH && ActorStatus::TurnWalk == NativeActor::AS_TURN__WALK &&
    ActorStatus::Forward == NativeActor::AS_FORWARD && ActorStatus::Backward == NativeActor::AS_BACKWARD &&
    ActorStatus::FrontDash == NativeActor::AS_FRONTDASH && ActorStatus::BackDash == NativeActor::AS_BACKDASH &&
    ActorStatus::GuardStand == NativeActor::AS_GUARD__STAND && ActorStatus::GuardCrouch == NativeActor::AS_GUARD__CROUCH &&
    ActorStatus::Skill == NativeActor::AS_SKILL && ActorStatus::Stun == NativeActor::AS_STUN &&
    ActorStatus::Bound == NativeActor::AS_BOUND && ActorStatus::Down == NativeActor::AS_DOWN &&
    ActorStatus::Rise == NativeActor::AS_RISE && ActorStatus::Damage == NativeActor::AS_DAMAGE &&
    ActorStatus::DamageGuard == NativeActor::AS_DAMAGE__GUARD && ActorStatus::DamageBlow == NativeActor::AS_DAMAGE__BLOW &&
    ActorStatus::Sequence == NativeActor::AS_SEQUENCE, "FrameMeter.hxx ActorStatus differs from Actor::Status");
Session session;
// The dummy fighters' slots, kept between battles (RecordingBanks).
RecordingBanks banks;
// Combo check: hits on the dummy, Player 1's recording and the last one made.
combo_check::HitTally comboTally;
combo_check::Recorder comboRecorder;
combo_check::FightView comboView;
// Combo check's runs, kept across the battles it loads, and the dummy's
// settings from before it, put back when it ends (EndCheck).
combo_check::Runner comboRunner;
std::optional<DummyState> comboKept;
FrameMeter meter;
std::uint64_t exportId = 0;
int exportedSlot = -1;
std::vector<Input> exported;
// Frames until the battle is sent to the main menu, 0 when it is not.
// The announcer's call and the banner play first, as the game's own fight
// request lets its banner play before it takes the battle away; go now cuts
// the banner short.
constexpr int LeaveFrames = 120;
LeaveCountdown leaving;
// The call that stands for this battle, as the room's call owner last set it (SetCall).
CallControl callControl;
// Each fighter's own files: its scripts, for the moves whose native header
// names no attack frames (a fireball's hitbox is in the effect the move
// spawns) and for the Data panel; and its charges' names, read only once the
// Data panel asks. fighter, namesFor: whose files are held, -1 none, and
// edition, namesEdition: the edition they were read for. Kept across battles.
struct HeldFiles {
    int fighter = -1, namesFor = -1, edition = -1, namesEdition = -1;
    SharedScripts scripts = std::make_shared<bac::File>();
    SharedNames names = std::make_shared<std::vector<std::string>>();
};
HeldFiles heldFiles[2];
// Each side's last juggle numbers, shown until an attack has its own; cleared with the battle.
std::array<Juggle, 2> keptJuggle;
// The meter in a rollback match: asked for by the player, and fed only
// frames whose inputs are confirmed. watching is read on the game thread
// and set from the overlay's.
std::atomic<bool> watching{false};
// The frames the meter keeps, as the Frame data page chose (SetMeterHistory).
std::atomic<int> meterHistory{static_cast<int>(MeterHistory)};
std::atomic<bool> meterContinuous{false};
// Whether Hitboxes is on (ShowHitBoxes): the boxes are read only then, since
// reading them walks the game's box lists every frame.
std::atomic<bool> hitBoxesShown{false};
// Whether the Data panel is shown (ShowData): its readings are taken only then.
std::atomic<bool> dataShown{false};
// Hakan's oil kept at its most (the Data page's Oil always full), and right-stick dummy control.
std::atomic<bool> oilFull{false}, rightStickDummy{true};
// The reply trace, one log line per frame a reply waits or the dummy is held (ReplyFrameTrace):
// off unless SF4E_TRAINING_TRACE=1 is in the game's environment, read once.
bool ReplyTraceOn() {
    static const bool on = [] { const char* env = std::getenv("SF4E_TRAINING_TRACE"); return env && env[0] == '1'; }();
    return on;
}
// Training and the match meter both feed the one meter, so each applies the player's choice before it observes.
void ApplyMeterSettings() {
    meter.SetHistory(static_cast<std::size_t>(meterHistory.load())); meter.SetContinuous(meterContinuous);
}
#ifdef SF4E_SELFTEST
// The in-game self-test's: the lab also runs in an offline Versus battle.
bool versusForTest = false;
// The self-test's: the boxes and the Data panel's values are read whatever
// Hitboxes and Data say.
bool boxesForTest = false, dataForTest = false;
#endif
// Where the lab runs: a Training battle (and the self-test's Versus battle,
// in a self-test build), not while the battle is being left. The one rule for
// the lab and its controls; LabMode is its battle without the leaving check.
bool LabMode(Native* system) {
    const int gameMode = (system->*Native::publicMethods.GetGameMode)();
#ifdef SF4E_SELFTEST
    return gameMode == Dimps::Game::Battle::GAMEMODE_TRAINING || (versusForTest && gameMode == Dimps::Game::Battle::GAMEMODE_VERSUS);
#else
    return gameMode == Dimps::Game::Battle::GAMEMODE_TRAINING;
#endif
}
bool LabBattle(Native* system) { return LabMode(system) && !(system->*Native::publicMethods.IsLeavingBattle)(); }
// Whether the fighters' boxes are read this frame: while Hitboxes is on, and
// always in a self-test that checks them.
bool BoxesWanted() {
#ifdef SF4E_SELFTEST
    if (boxesForTest) return true;
#endif
    return hitBoxesShown;
}
// Whether the Data panel's values are read this frame: while it shows, and
// always in a self-test that checks them.
bool DataWanted() {
#ifdef SF4E_SELFTEST
    if (dataForTest) return true;
#endif
    return dataShown;
}
bool matchShown = false;
ConfirmedSamples confirmed;
// A Practice room's match. It has no shared checkpoint: the
// offline checkpoint is not part of the rollback state.
std::atomic<bool> matchPractice{false};
// The dummy's own behaviour. The plan is the player's and outlives a battle;
// offline practice only, so the random numbers need not be reproducible.
DummyPlan dummyPlan;
DummyWatch dummyWatch;
ReplyDecision replies;
ReplyTrace replyTrace;
std::minstd_rand dummyRandom{std::random_device{}()};
DummyControl dummyControl; RightStickDriver rightStick;
// Both fighters as the last update left them, which a playback's waits read
// a hit against (AfterUpdate); a reset reseeds them from the restored state.
std::array<FighterSample, 2> playbackSeen;
// Normal shutdown owns this worker. Never join a thread from a DLL destructor
// while Windows holds the loader lock.
TrainingCapture* capture = nullptr;
std::mutex mutex;
View published;
// Combo check's last recorded combo, apart from the view so it is not copied each frame.
combo_check::Combo lastCombo;
CommandQueue commands;
// Separate ownership from the GGPO pool and the developer save slot.
Battle::SaveState checkpoint;
Frame output;
thread_local std::uint8_t overrideMask = 0; // bit 0: P1, bit 1: P2
bool sampling = false;
bool commitInput = false;
// The battle's frame before this update, once the update's commands ran; set
// when the update is Training's (following).
int beforeFrame = 0;
bool following = false;
Acks acks;
// Updates that advanced more than one frame, each of which resets the frame
// meter. Logged per battle: a large count explains a missing frame-advantage
// readout (ledger F-006).
std::uint64_t gapResets = 0;
// Updates since the meter last took a frame that simulated frames all the
// same: not ready (no fight running), or more than one frame each. A field
// report of a meter that stopped moving then shows whether it was fed and
// holding, or not fed at all; logged once a stretch, at MeterUnfedLogUpdates.
constexpr std::uint64_t MeterUnfedLogUpdates = 600;
std::uint64_t unfedUpdates = 0, unfedNotReady = 0, unfedMultiFrame = 0;
// The root position the engine keeps for each fighter, which a Place moves
// (MoveFighters: only x, on the ground; add y and facing if they are ever
// needed) and the session's facing is read from.
using battle::ReadRoots;
// Where the fighters stand (x) for the session, which turns what it plays by them.
void FollowPositions(Native* system) {
    const FighterRoots roots = ReadRoots(system);
    session.SetPositions(roots[0] ? roots[0][0] : 0, roots[1] ? roots[1][0] : 0);
}
// The game's Training menu settings live in Training::Manager; the dummy
// driver reads them every frame, so a write there is the whole change.
using Manager = Dimps::Game::Battle::Training::Manager;
Manager* TrainingManager() { return Manager::staticMethods.GetSingleton ? Manager::staticMethods.GetSingleton() : nullptr; }
int* DummyOptions() {
    Manager* manager = TrainingManager();
    static bool warned = false;
    if (!manager && !warned) { warned = true; spdlog::warn("Training: the game's training options are not reachable; dummy settings stay as they are"); }
    return manager ? Manager::GetOptions(manager) : nullptr;
}
// Player 2's control back to the one the Training menu set, as the game puts
// it when the pause menu closes.
void ReturnDummyControl(Native* system, bool quiet = false) {
    int* control = Native::GetPlayerControl(system, 1);
    if (!control) return;
    const int was = *control;
    *control = *Native::GetMenuPlayerControl(system, 1);
    spdlog::log(quiet ? spdlog::level::debug : spdlog::level::info, "Training: Player 2's control back to {} from {}", *control, was);
}
// Back to the checkpoint; false when the engine did not come back whole,
// after which the battle is left rather than played on. The checkpoint puts
// back the dummy action it was saved with, and the dummy's control is not in
// it: the action found before it stands, so the two still agree. The input
// the game holds for the next frame is the checkpoint's, so Player 2 takes
// its own control back and plays from the pad again only from what Ember
// plays after the reset (FollowDummy).
bool RestoreCheckpoint(Native* system) {
    int* options = DummyOptions();
    const int action = options ? options[Manager::OPT_ACTION] : -1;
    // The pause menu's Record and Playback keep their recording in the replay
    // recorder, which the game's own restore (0x5DAB30) leaves alone: the
    // load takes the live one, and a running playback starts again from its
    // first frame.
    sf4e::replay::Capture(*Dimps::Game::Battle::ReplaySystem::staticMethods.GetSingleton(), checkpoint.d.replayRecorder);
    const bool restored = Battle::SaveState::Load(&checkpoint);
    if (options) options[Manager::OPT_ACTION] = action;
    Manager* manager = TrainingManager();
    Manager::RecorderState* recorderState = manager ? Manager::GetRecorderState(manager) : nullptr;
    if (recorderState && *recorderState == Manager::REC_PLAYING) *recorderState = Manager::REC_PLAYBACK_ARMED;
    if (dummyControl.Rewind()) ReturnDummyControl(system);
    meter.Reset(); keptJuggle = {}; ForgetStun(dummyWatch, session, replies); replyTrace.Reset(); rightStick.Reset();
    if (!restored) {
        spdlog::error("Training: the checkpoint did not fully restore; leaving the battle");
        *Native::GetReadyState(system) = Native::RS_ISLEAVING;
    }
    return restored;
}
// What Ember plays on the fighters, as the log names it.
struct Playing {
    Mode mode = Mode::Idle; int slot = -1, side = 1; bool reply = false;
    bool operator==(const Playing& other) const { return mode == other.mode && slot == other.slot && side == other.side && reply == other.reply; }
};
Playing playing;
void LogPlaying(const Playing& what, const char* change) {
    if (what.mode == Mode::Idle) return;
    const char* kind = what.mode == Mode::Standby ? "standby" : what.mode == Mode::Recording ? "recording" : what.reply ? "reply" : "playback";
    // The extra slot plays the dummy's typed reply, or on Player 1 Combo check's combo (Action::ComboPlay).
    if (what.slot == ReplySlot) spdlog::info("Training: {} of {} {}", kind, what.side == 0 ? "Combo check's combo" : "typed moves", change);
    else spdlog::info("Training: {} of slot {} on Player {} {}", kind, what.slot + 1, what.side + 1, change);
}
// At the start of each update, before its commands can reset the battle: a
// different action picked in the pause menu while Ember plays Player 2
// stands, and what Ember plays stops.
void ReconcileDummy(Native* system) {
    int* options = DummyOptions();
    if (!options || !dummyControl.Reconcile(options[Manager::OPT_ACTION])) return;
    spdlog::info("Training: dummy action set to {} in the pause menu; it stands and Ember stops playing Player 2", options[Manager::OPT_ACTION]);
    ReturnDummyControl(system);
    rightStick.Reset(); session.Apply({Action::Stop, session.GetView().generation});
}
// Each update, once its input is planned: Player 2 plays from the pad while
// the game reads what Ember plays there and the fighters act on it
// (DummyControl), from the update that reads its first input to the one that
// acts on its last, and the dummy's own control is put back after.
// supplies: InputPlan::suppliesDummy or right-stick dummy driving.
void FollowDummy(Native* system, bool supplies) {
    const auto& view = session.GetView();
    const Playing now{view.mode, PadPlaysDummy(view.mode) ? view.selected : view.active, view.playbackSide, session.Replying()};
    if (!(now == playing)) { LogPlaying(playing, "ended"); LogPlaying(now, "started"); playing = now; }
    int* options = DummyOptions();
    int* control = Native::GetPlayerControl(system, 1);
    if (!options || !control) return;
    const int action = options[Manager::OPT_ACTION];
    const auto level = view.mode == Mode::Idle ? spdlog::level::debug : spdlog::level::info;
    switch (dummyControl.Follow(supplies, action)) {
    case DummyControl::Step::Begin:
        spdlog::log(level, "Training: Player 2 plays from the pad (control {} to {}, action {})", *control, static_cast<int>(Native::PC_PAD), action);
        *control = Native::PC_PAD; break;
    // The pause menu closing puts the menu's control back over it.
    case DummyControl::Step::Keep:
        if (*control != Native::PC_PAD) spdlog::log(level, "Training: Player 2's control {} set again to {}", *control, static_cast<int>(Native::PC_PAD));
        *control = Native::PC_PAD; break;
    case DummyControl::Step::End: ReturnDummyControl(system, view.mode == Mode::Idle); break;
    case DummyControl::Step::None: break;
    }
}
}
void WriteDummyState(const DummyState& state) {
    int* options = DummyOptions();
    if (!options) return;
    if (state.action >= 0) dummyControl.Set(options[Manager::OPT_ACTION], state.action);
    if (state.guard >= 0) options[Manager::OPT_GUARD] = state.guard;
    if (state.quickStand >= 0) options[Manager::OPT_QUICK_STAND] = state.quickStand;
    if (state.counterHit >= 0) options[Manager::OPT_COUNTER_HIT] = state.counterHit;
    if (state.stun >= 0) options[Manager::OPT_STUN] = state.stun;
    if (state.super >= 0) options[Manager::OPT_SC_GAUGE] = state.super;
    if (state.revenge >= 0) options[Manager::OPT_REVENGE_GAUGE] = state.revenge;
}
DummyState ReadDummyState(const DummyState& fallback) {
    const int* options = DummyOptions();
    if (!options) return fallback;
    DummyState state;
    state.action = options[Manager::OPT_ACTION]; state.guard = options[Manager::OPT_GUARD];
    state.quickStand = options[Manager::OPT_QUICK_STAND]; state.counterHit = options[Manager::OPT_COUNTER_HIT];
    state.stun = options[Manager::OPT_STUN];
    state.super = options[Manager::OPT_SC_GAUGE]; state.revenge = options[Manager::OPT_REVENGE_GAUGE];
    return state;
}
View ReadView() { std::lock_guard<std::mutex> lock(mutex); return published; }
combo_check::Combo LastCombo() { std::lock_guard<std::mutex> lock(mutex); return lastCombo; }
void SetCall(const CallControl& call) { std::lock_guard<std::mutex> lock(mutex); callControl = call; }
Place ReadPlace() {
    std::lock_guard<std::mutex> lock(mutex);
    Place place; place.generation = published.generation; place.x[0] = published.x[0]; place.x[1] = published.x[1];
    return place;
}
bool ChordStartsRecording() { std::lock_guard<std::mutex> lock(mutex); return ChordStartsRecording(published.mode); }
bool ControlsAvailable() {
    if(!session.GetView().available || Battle::ggpo) return false;
    auto* system=Native::staticMethods.GetSingleton();
    return system && LabBattle(system);
}
bool Submit(Command command) {
    std::lock_guard<std::mutex> lock(mutex);
    if (!published.available || command.generation != published.generation) return false;
    return commands.Push(command);
}
bool ReadOverride(int side, Input& result) {
    if (side < 0 || side >= 2 || !(overrideMask & (1u << side))) return false;
    result = output[side]; return true;
}
// Applies one command from the panel or the hotkeys; whether it took effect.
// The session checks every command once, for its battle and whether it can
// apply now; only then is the game touched.
std::array<FighterSample, 2> ReadFighters(Native* system, bool files);
int BattleFighter(Native* system, int side);
void KeepDummyCharged(Native* system);
void FillOil(Native* system);
void EndCheck();
void EndRecording();
static bool Dispatch(Native* system, const Command& command) {
    if (!session.Apply(command)) {
        // A position that was asked for and not saved or put back is the
        // one refusal a player notices without being told.
        if (command.action == Action::Save || command.action == Action::Restore)
            spdlog::info("Training: {} position refused (fight ready={}, saved={}, command for battle {} in battle {})",
                command.action == Action::Save ? "save" : "reset", session.GetView().ready, session.GetView().checkpoint,
                command.generation, session.GetView().generation);
        return false;
    }
    switch (command.action) {
    case Action::Place: return MoveFighters(session, ReadRoots(system), command.place);
    case Action::DummyPlan: dummyPlan = command.plan; return true;
    case Action::ExportSlot:
        exportedSlot = session.GetView().selected; exported = session.Slot(exportedSlot); ++exportId; return true;
    case Action::Save: {
        if (checkpoint.used) Battle::SaveState::Free(&checkpoint);
        // A state the memento cannot represent is refused, not kept
        // without its task functors (ledger A-001).
        const bool saved = Battle::SaveState::Save(&checkpoint);
        // The checkpoint is loaded long after: a voice that had ended by then must not come back with it.
        if (saved) Battle::SaveState::ForgetFinishedSounds(&checkpoint);
        session.SetCheckpoint(checkpoint.used);
        spdlog::info("Training: position {}", saved ? "saved" : "not saved, the game's state could not be taken");
        return saved;
    }
    case Action::Restore: {
        const bool restored = RestoreCheckpoint(system);
        playbackSeen = ReadFighters(system, false);
        // The playback starting again plays for the sides the reset put back.
        FollowPositions(system);
        spdlog::info("Training: position {}", restored ? "reset to the saved one" : "not reset");
        return restored;
    }
    case Action::ClearHistory: meter.Reset(); return true;
    case Action::LeaveToRoom: return leaving.LeaveNow();
    case Action::DummyState: WriteDummyState(command.dummy); return true;
    case Action::ComboRecord: comboRecorder.Begin(); comboTally.Reset(); return true;
    case Action::ComboStart: {
        combo_check::Combo combo;
        { std::lock_guard<std::mutex> lock(mutex); combo = lastCombo; }
        if (combo.frames.empty() || command.check.fighters.empty()) return false;
        comboRunner.Begin(command.check, std::move(combo));
        comboKept = published.dummy;
        spdlog::info("Training: Combo check, {} runs", comboRunner.Runs().size());
        return true;
    }
    // An interruption ends what Combo check does as it ends what the session does.
    case Action::Interrupt: EndRecording(); EndCheck(); return true;
    case Action::ComboStop: EndCheck(); return true;
    default: return true;
    }
}
// The dummy stands or crouches, never blocks, is never dizzied and takes no
// counter hits, and the Training menu's Super and Revenge gauges stay full
// (taken to be both sides', as the combo creator takes them for Player 1's
// combos; not yet checked in the game), so a combo that spends them plays
// the same on every run.
DummyState CheckDummy(bool crouching) {
    DummyState dummy; dummy.action = crouching ? 1 : 0; dummy.guard = 0; dummy.counterHit = 0; dummy.stun = 2;
    dummy.super = dummy.revenge = 7;
    return dummy;
}
// Combo check's end, however it comes (combo_check::Runner): the run under
// way is dropped, the dummy's settings from before it come back, and the
// runs done are logged. Once a check; nothing when none runs.
void EndCheck() {
    comboRunner.Stop();
    if (!comboKept) return;
    WriteDummyState(*comboKept); comboKept.reset();
    for (const auto& run : comboRunner.Runs())
        spdlog::info("Training: Combo check, fighter {} {}: {} of {} hits", run.fighter, run.crouching ? "crouching" : "standing", run.hits, comboRunner.GetCombo().hits);
}
// A recording that ends, by its idle frames or now: its combo is the last one.
void KeepCombo() {
    combo_check::Combo combo = comboRecorder.Result();
    combo.fighter = comboView.p1;
    { std::lock_guard<std::mutex> lock(mutex); lastCombo = combo; }
    ++comboView.comboId; comboView.hits = combo.hits; comboView.frames = static_cast<int>(combo.frames.size());
    spdlog::info("Training: Combo check recorded {} frames, {} hits", combo.frames.size(), combo.hits);
}
void EndRecording() { if (comboRecorder.End(comboTally)) KeepCombo(); }
// Combo check's next step, once an update while it runs (combo_check::Runner).
void StepCheck(Native* system) {
    const View& view = session.GetView();
    combo_check::Seen seen;
    seen.generation = view.generation; seen.ready = view.ready; seen.dummy = comboView.dummy;
    seen.playing = view.mode == Mode::Playback; seen.free = comboView.free; seen.best = comboTally.Best();
    const combo_check::Step step = comboRunner.Next(seen);
    if (step.what == combo_check::Do::Finished) EndCheck();
    // Training's own Character Select from the pause menu, with the dummy
    // changed on the way (GameEvents::TrainingMode::ChangeDummy).
    else if (step.what == combo_check::Do::Load) {
        if (!selection::FindFighter(step.fighter) || !sf4e::GameEvents::TrainingMode::ChangeDummy(step.fighter)) {
            spdlog::warn("Training: Combo check stopped, fighter {} cannot be loaded", step.fighter);
            EndCheck(); return;
        }
        *Native::GetBattleExitType(system) = Native::BET_PAUSE_TOCHARACTER;
        *Native::GetReadyState(system) = Native::RS_ISLEAVING;
        spdlog::info("Training: Combo check loads fighter {} as the dummy", step.fighter);
    }
    // The dummy set and both placed before the frame the combo starts on.
    else if (step.what == combo_check::Do::Play) {
        Command dummy; dummy.action = Action::DummyState; dummy.generation = view.generation; dummy.dummy = CheckDummy(step.crouching);
        Command place = dummy; place.action = Action::Place; combo_check::StartAt(comboRunner.GetCombo(), comboRunner.GetStart(), place.place);
        Command play = dummy; play.action = Action::ComboPlay; play.frames = comboRunner.GetCombo().frames;
        comboTally.Reset();
        if (!Dispatch(system, dummy) || !Dispatch(system, place) || !Dispatch(system, play)) {
            spdlog::warn("Training: Combo check, fighter {} not started", step.fighter);
            comboRunner.NotStarted();
        }
    }
}
void BeforeUpdate(Native* system, bool networkOwned) {
    overrideMask = 0; sampling = false; commitInput = false; following = false;
    const bool available = !networkOwned && LabBattle(system);
    if (!available) {
        if (session.GetView().available) CloseBattle();
        return;
    }
    // The dummy fighter's slots from its last battle (CloseBattle keeps them).
    if (!session.GetView().available) {
        const int fighter = BattleFighter(system, 1);
        session.Enter(banks.Attach(fighter)); session.Seed(dummyRandom()); replies.Seed(dummyRandom());
        comboView.dummy = fighter; comboView.p1 = BattleFighter(system, 0);
        if (fighter < 0) spdlog::info("Training: the dummy's fighter is not known; its slots last this battle only");
    }
    session.SetReady((system->*Native::publicMethods.IsFight)() &&
        *Native::GetReadyState(system) == Native::RS_FIGHT);
    ReconcileDummy(system);
    std::deque<Command> taken; std::vector<std::uint64_t> replaced;
    { std::lock_guard<std::mutex> lock(mutex); commands.Take(taken, replaced); }
    RunBatch(PrepareBatch(taken, replaced, session.GetView().generation), acks, [system](const Command& command) { return Dispatch(system, command); });
    if (comboRunner.Running()) StepCheck(system);
    // The countdown follows the call that stands for this battle, before it
    // ticks, so a call that has ended can never take the battle away and a
    // go now taken for the call is never lost (TrainingSession.hxx).
    CallControl call;
    { std::lock_guard<std::mutex> lock(mutex); call = callControl; }
    if (leaving.Follow(call, session.GetView().generation, LeaveFrames)) {
        const bool called = call.volume > 0 && Dimps::Sound::PlaySystemCue(Dimps::Sound::SystemCue::HereComesChallenger,
            Dimps::Sound::SystemChannel::Voice, call.volume / 100.f);
        spdlog::info("Training: leaving for the main menu in {} frames for call {}; challenger call {}", LeaveFrames, call.call, called ? "played" : "not played");
    }
    // The pause menu's "exit to main menu", asked for by Ember instead of the
    // player. Only out of a fight that is running: a battle still loading or
    // in its intro is waited for, as that menu cannot be opened there either.
    if (leaving.Tick(session.GetView().ready)) {
        *Native::GetBattleExitType(system) = Native::BET_PAUSE_TOMAINMENU;
        *Native::GetReadyState(system) = Native::RS_ISLEAVING;
        spdlog::info("Training: battle told to leave for the main menu");
    }
    beforeFrame = Native::GetNumFramesSimulated_FixedPoint(system)->integral;
    following = true;
    // Opening either overlay suspends recording; native pause frames are
    // also excluded by the before/after simulation counter check.
    const bool menu = session.GetView().ready && (sf4e::Overlay::CapturesMenuInput() || sf4e::Pad::MenuInputBlocked());
    const InputPlan plan = PlanInput(session.GetView(), menu);
    sampling = plan.sample;
    RightStickDriver::Drive rightDrive;
    if (plan.read) {
        Pad* pad = Pad::staticMethods.GetSingleton();
        Frame physical;
        for (int side = 0; side < 2 && !menu; ++side) {
            physical[side].mapped = (pad->*Pad::publicMethods.GetButtons_MappedOn)(side);
            physical[side].raw = (pad->*Pad::publicMethods.GetButtons_RawOn)(side);
        }
        // A second side the game holds no assignment for reads every device, so
        // its presses are Player 1's: after a match as Player 2 it still names the
        // pad given back to Player 1. Two players on one keyboard are both assigned.
        const bool p2Assigned = sf4e::input::SideAssigned(1);
        if (!menu && !p2Assigned) physical[1] = Input{};
        output = session.Prepare(physical);
        std::int16_t rx = 0, ry = 0; const int* opts = DummyOptions();
        const bool rightOn = RightStickAllowed(rightStickDummy, session.GetView(), menu, sf4e::battlePause.Paused(), comboRunner.Running(), opts ? opts[Manager::OPT_ACTION] : -1, p2Assigned);
        rightDrive = rightStick.Update(rightOn, rightOn && sf4e::input::ReadPlayerRightStick(rx, ry) ? RightStickDirection(rx, ry) : 0u);
        if (rightDrive.active) output[1] = Input{rightDrive.bits, rightDrive.bits, 0, 0};
        commitInput = true;
        if (session.Holding()) KeepDummyCharged(system);
        if (oilFull) FillOil(system);
    } else rightStick.Reset();
    overrideMask = plan.override ? 3u : rightDrive.active ? 2u : 0u;
    FollowDummy(system, plan.suppliesDummy || rightDrive.active);
}
// Chara::Actor +0x6ed0, Hakan's oil: frames left in 16.16, added to by the Oil Shower scripts (ETC 25: frames, then
// the cap, MaxOil) and counted down each frame; found in the game's code. Null for any other fighter.
int* OilOf(Native* system, int side) {
    using Unit = Dimps::Game::Battle::Chara::Unit;
    const auto* who = selection::FindFighter(BattleFighter(system, side));
    Unit* unit = who && std::strcmp(who->code, "HKN") == 0 ? (system->*Native::publicMethods.GetCharaUnit)() : nullptr;
    auto* actor = unit ? (unit->*Unit::publicMethods.GetActorByIndex)(side) : nullptr;
    return actor ? reinterpret_cast<int*>(reinterpret_cast<char*>(actor) + 0x6ed0) : nullptr;
}
// Hakan's oil at its most before the game counts this frame, whichever side he is on.
void FillOil(Native* system) {
    for (int side = 0; side < 2; ++side)
        if (int* oil = OilOf(system, side)) *oil = MaxOil << 16;
}
// A side's charges as the game counts them; null, count 0, when it has none.
Dimps::Game::Battle::Command::CommandImpl::ChargeState* ChargeStates(Native* system, int side, int& count) {
    namespace Command = Dimps::Game::Battle::Command;
    auto* commands = (Command::Unit*)(system->*Native::publicMethods.GetUnitByIndex)(Native::U_COMMAND);
    auto* impl = commands ? (commands->*Command::Unit::publicMethods.GetCommandImplForEntry)(side) : nullptr;
    count = 0;
    return impl ? Command::CommandImpl::GetChargeStates(impl, count) : nullptr;
}
// A charge as good as held: each of the dummy's charges reads full before
// the game counts this frame, so a reply's charge move comes out the frame the
// dummy is free, however short its stun (Session::Holding).
void KeepDummyCharged(Native* system) {
    int count = 0;
    auto* states = ChargeStates(system, 1, count);
    for (int i = 0; states && i < count; ++i)
        if (states[i].record) { states[i].held = (std::max)(states[i].held, static_cast<int>(states[i].record[3])); states[i].released = 0; }
}
// The fighter a player brought into this battle; -1 when the request holds
// no fighter the catalog knows.
int BattleFighter(Native* system, int side) {
    auto** request = Native::GetRequest(system);
    if (!request || !*request) return -1;
    const int id = Dimps::Game::Request::GetFighterId(*request, side);
    return selection::FindFighter(id) ? id : -1;
}
// The edition that fighter plays (Omega reads other files than Ultra); -1 with no request.
int BattleEdition(Native* system, int side) {
    auto** request = Native::GetRequest(system);
    return request && *request ? Dimps::Game::Request::GetFighterEdition(*request, side) : -1;
}
// A fighter's own file (".bac", ".bcm") for its edition from the game folder;
// false with a reason when there is no fighter or it cannot be read.
bool ReadFighterFile(int id, int edition, const char* extension, std::vector<std::uint8_t>& bytes, std::string& code, std::string& error) {
    const auto* fighter = selection::FindFighter(id);
    if (!fighter) { error = "no fighter"; return false; }
    wchar_t program[32768] = {};
    GetModuleFileNameW(nullptr, program, 32768);
    code = fighter->code;
    const std::filesystem::path game = std::filesystem::path(program).parent_path();
    const auto folder = CommandFolder(game, code, id, edition);
    spdlog::info("Training: {}{} of edition {} from {}", code, extension, edition, std::filesystem::relative(folder, game).generic_string());
    return ReadFile(folder / (code + extension), bac::MaxBytes, bytes, error);
}
// Two files under a megabyte, read in the battle's first sampled frame; move
// the read to a worker if that frame is ever seen to stutter.
const SharedScripts& FighterScripts(Native* system, unsigned side) {
    HeldFiles& held = heldFiles[side];
    const int id = BattleFighter(system, static_cast<int>(side)), edition = BattleEdition(system, static_cast<int>(side));
    if (id == held.fighter && edition == held.edition) return held.scripts;
    held.fighter = id; held.edition = edition;
    auto scripts = std::make_shared<bac::File>();
    std::vector<std::uint8_t> bytes;
    std::string code, error;
    if (id >= 0 && (!ReadFighterFile(id, edition, ".bac", bytes, code, error) || !bac::Read(bytes.data(), bytes.size(), *scripts, error)))
        spdlog::warn("Training: no projectile frames for {}: {}", code, error);
    held.scripts = std::move(scripts);
    return held.scripts;
}
const SharedNames& ChargeNames(Native* system, unsigned side) {
    HeldFiles& held = heldFiles[side];
    const int id = BattleFighter(system, static_cast<int>(side)), edition = BattleEdition(system, static_cast<int>(side));
    if (id == held.namesFor && edition == held.namesEdition) return held.names;
    held.namesFor = id; held.namesEdition = edition;
    std::vector<std::uint8_t> bytes;
    std::string code, error;
    held.names = std::make_shared<std::vector<std::string>>(id >= 0 && ReadFighterFile(id, edition, ".bcm", bytes, code, error) ?
        ReadChargeNames(bytes.data(), bytes.size()) : std::vector<std::string>());
    return held.names;
}
// Frames until the dummy is free, by its script, -1 when it does not tell:
// getting up, which plays its script alone, and a hit or block on the ground,
// once its reaction moves after hitstop (before: the frame before). The
// script reaches its end on the dummy's last held frame.
int ScriptedFrames(Native* system, const FighterSample& dummy, const FighterSample& before) {
    const auto& scripts = FighterScripts(system, 1)->scripts;
    if (!dummy.valid || dummy.action < 0 || dummy.action >= static_cast<int>(scripts.size())) return -1;
    const bac::Script& script = scripts[dummy.action];
    int frames = -1;
    if (dummy.status == ActorStatus::Rise) frames = bac::GameFrames(script, dummy.actionFrame, script.interruptible > 0 ? script.interruptible : script.total);
    else if ((dummy.status == ActorStatus::Damage || dummy.status == ActorStatus::DamageGuard) && (dummy.posture == 0 || dummy.posture == 1) &&
        before.valid && before.status == dummy.status && before.action == dummy.action)
        frames = bac::StunFrames(script, dummy.actionFrame, dummy.actionFrame - before.actionFrame);
    return frames < 0 ? -1 : frames + 1;
}
// Both fighters as the game holds them after an update. Only reads.
// files: whether a move without attack frames may take them from the
// fighter's script file.
std::array<FighterSample, 2> ReadFighters(Native* system, bool files) {
    using Actor = Dimps::Game::Battle::Chara::Actor;
    using Unit = Dimps::Game::Battle::Chara::Unit;
    Unit* unit = (system->*Native::publicMethods.GetCharaUnit)();
    std::array<FighterSample, 2> fighters;
    for (unsigned side = 0; side < 2 && unit; ++side) {
        Actor* actor = (unit->*Unit::publicMethods.GetActorByIndex)(side);
        if (!actor) continue;
        auto& sample = fighters[side];
        sample.status = (actor->*Actor::publicMethods.GetStatus)();
        sample.action = (actor->*Actor::publicMethods.GetActionID)();
        sample.posture = (actor->*Actor::publicMethods.GetActionPosture)();
        sample.basicActionInhibited = (actor->*Actor::publicMethods.GetBasicActionInhibit)() != 0;
        Dimps::Math::FixedPoint value{};
        (system->*Native::publicMethods.GetUnitTimeScale_Fixed)(&value, side);
        sample.timeScale = Dimps::Math::FixedToFloat(&value);
        (actor->*Actor::publicMethods.GetActionFrame)(&value);
        sample.actionFrame = Dimps::Math::FixedToFloat(&value);
        if (sample.status == Actor::AS_SKILL && sample.action >= 0) {
            const auto* script = (actor->*Actor::publicMethods.GetActionScript)(sample.action);
            // Native BAC action header: first/last attack boundary,
            // interruptible frame, total animation frames. Zero/zero is
            // common on recovery-only actions and is not 0f startup.
            // A fireball's script has no hit of its own and its header can lag the spawn
            // (Dee Jay's Air Slasher: header 27, spawn 14), so there the spawn decides.
            const bac::File* file = files ? FighterScripts(system, side).get() : nullptr;
            const bool owned = file && static_cast<std::size_t>(sample.action) < file->scripts.size();
            if (owned && file->scripts[sample.action].hits.empty() && script && script[3] <= 4096 &&
                bac::ProjectileBoundary(*file, sample.action, sample.firstActiveFrame, sample.lastActiveFrame, &sample.projectileDelay)) {
                if (sample.firstActiveFrame < script[3]) sample.boundaryProvenance = BoundaryProvenance::BacEffectSpawn;
                else sample.firstActiveFrame = sample.lastActiveFrame = -1;
            } else if (script && script[1] > script[0] && script[1] <= script[3] && script[3] <= 4096) {
                // An end past the script's own marks no attack (4000 on Elena's and Rolento's jumps).
                sample.firstActiveFrame = script[0];
                sample.lastActiveFrame = script[1];
                sample.boundaryProvenance = BoundaryProvenance::BacActionHeader;
            }
            // The hits as the game puts them out, from the edition's own file.
            if (owned) sample.hits = bac::PhaseAt(file->scripts[sample.action], sample.actionFrame);
            if (script && script[2] > 0 && script[2] <= script[3] && script[3] <= 4096) sample.interruptibleFrame = script[2];
            if (script && script[3] > 0 && script[3] <= 4096) sample.totalFrames = script[3];
        }
        // A focus or a dash, by the category of the command move the Skill plays,
        // as the game tells its own (docs/design/FOCUS_CANCEL_MARKER.md).
        const unsigned char* command = sample.status == Actor::AS_SKILL ? (actor->*Actor::publicMethods.GetCommandMove)() : nullptr;
        std::uint32_t category = 0;
        if (command) std::memcpy(&category, command + 0x28, sizeof category);
        sample.actionClass = ResolveActionClass(true, sample.status, command != nullptr, category);
        sample.commandMove = reinterpret_cast<std::uintptr_t>(command);
        (actor->*Actor::publicMethods.GetDamage)(&value);
        sample.damage = Dimps::Math::FixedToFloat(&value);
        (actor->*Actor::publicMethods.GetComboDamage)(&value);
        sample.comboDamage = Dimps::Math::FixedToFloat(&value);
        (actor->*Actor::publicMethods.GetVitalityAmt_FixedPoint)(&value);
        sample.health = Dimps::Math::FixedToFloat(&value);
        sample.untilActionable = (actor->*Actor::publicMethods.GetFramesUntilActionable)();
        sample.hitStop = (actor->*Actor::publicMethods.IsInHitStop)() != 0;
        if (!Actor::GetProjectileMask(actor))
            sample.invincibility = Actor::GetBodyMask(actor, Actor::BodyList::Strike) ? Invincibility::Projectile : Invincibility::Full;
        sample.valid = true;
    }
    return fighters;
}
// Chara::Actor +0x6ecc, Juri's Fuhajin stock: a bit to each kick (L, M, H), set by the scripts that charge it
// (409 to 411) and cleared by the ones that throw it (412 to 414); found in the game's code, read only here.
constexpr std::size_t FuhajinStockOffset = 0x6ecc;
// The Data panel's readings after an update, on top of the meter's own
// readings of the fighters (ReadFighters). Only reads.
DataView ReadData(Native* system, const std::array<FighterSample, 2>& samples) {
    using Actor = Dimps::Game::Battle::Chara::Actor;
    using Unit = Dimps::Game::Battle::Chara::Unit;
    namespace Command = Dimps::Game::Battle::Command;
    DataView data;
    Unit* unit = (system->*Native::publicMethods.GetCharaUnit)();
    if (!unit) return data;
    data.frame = Native::GetNumFramesSimulated_FixedPoint(system)->integral;
    const auto amount = [](Actor* actor, void (Actor::*method)(Dimps::Math::FixedPoint*)) {
        Dimps::Math::FixedPoint value{};
        (actor->*method)(&value);
        return static_cast<int>(std::lround(Dimps::Math::FixedToFloat(&value)));
    };
    for (unsigned side = 0; side < 2; ++side) {
        Actor* actor = (unit->*Unit::publicMethods.GetActorByIndex)(side);
        const FighterSample& sample = samples[side];
        if (!actor || !sample.valid) continue;
        auto& fighter = data.fighters[side];
        fighter.valid = true;
        fighter.status = sample.status; fighter.script = sample.action; fighter.scriptFrame = sample.actionFrame;
        fighter.scripts = FighterScripts(system, side); fighter.chargeNames = ChargeNames(system, side);
        if (const int* oil = OilOf(system, static_cast<int>(side))) fighter.oil = (*oil + 0xffff) >> 16;
        const float* root = (actor->*Actor::publicMethods.GetCurrentRootPosition)();
        fighter.x = root[0]; fighter.y = root[1];
        fighter.stance = fighter.status == ActorStatus::Down || fighter.status == ActorStatus::Rise ? Stance::Down :
            (actor->*Actor::publicMethods.IsAirborne)(0) ? Stance::Airborne : (actor->*Actor::publicMethods.IsCrouching)(0) ? Stance::Crouching : Stance::Standing;
        fighter.life = amount(actor, Actor::publicMethods.GetVitalityAmt_FixedPoint);
        fighter.lifeMax = amount(actor, Actor::publicMethods.GetVitalityMax_FixedPoint);
        fighter.recoverable = amount(actor, Actor::publicMethods.GetRecoverableVitalityAmt_FixedPoint);
        fighter.stun = amount(actor, Actor::publicMethods.GetStunAmt_FixedPoint);
        fighter.stunMax = amount(actor, Actor::publicMethods.GetStunMax_FixedPoint);
        fighter.super = amount(actor, Actor::publicMethods.GetSuperComboAmt_FixedPoint);
        fighter.superMax = amount(actor, Actor::publicMethods.GetSuperComboMax_FixedPoint);
        fighter.revenge = amount(actor, Actor::publicMethods.GetRevengeAmt_FixedPoint);
        fighter.revengeMax = amount(actor, Actor::publicMethods.GetRevengeMax_FixedPoint);
        fighter.juggled = Actor::GetJuggleCount(actor);
        fighter.juggle = JuggleOf(*fighter.scripts, fighter.script, fighter.scriptFrame);
        // The last attack's juggle numbers stay up until another attack has its own.
        if (fighter.juggle.start >= 0 || fighter.juggle.add >= 0 || fighter.juggle.limit >= 0) keptJuggle[side] = fighter.juggle;
        else fighter.juggle = keptJuggle[side];
        if (fighter.status == ActorStatus::Skill)
            if (const unsigned char* move = (actor->*Actor::publicMethods.GetCommandMove)()) {
                const unsigned short rule = Command::GetMoveRange(move, fighter.range);
                fighter.rangeRule = rule <= static_cast<unsigned short>(RangeRule::HeightWithin) ? static_cast<RangeRule>(rule) : RangeRule::None;
            }
        int count = 0;
        const auto* states = ChargeStates(system, static_cast<int>(side), count);
        // Juri's three charges only count a held button; her fireball stock is three bits of the fighter.
        if (HasFuhajinStock(fighter.chargeNames.get())) fighter.stock = *reinterpret_cast<const unsigned*>(reinterpret_cast<const char*>(actor) + FuhajinStockOffset) & 7u;
        else
        for (int i = 0; states && i < count && fighter.chargeCount < MaxCharges; ++i)
            if (const unsigned short* record = states[i].record)
                fighter.charges[fighter.chargeCount++] = {static_cast<std::size_t>(i), record[0], record[3], states[i].held};
    }
    data.valid = data.fighters[0].valid && data.fighters[1].valid;
    if (data.valid) data.distance = std::fabs(data.fighters[1].x - data.fighters[0].x);
    return data;
}
// The boxes and the camera as the game holds them now. Game thread, in a fight.
BoxView ReadBoxes(Native* system) {
    using Actor = Dimps::Game::Battle::Chara::Actor;
    using Unit = Dimps::Game::Battle::Chara::Unit;
    using Camera = Dimps::Game::Battle::Camera::Unit;
    using Effects = Dimps::Game::Battle::Effect::Unit;
    BoxView result;
    Unit* unit = (system->*Native::publicMethods.GetCharaUnit)();
    Camera* camera = (Camera*)(system->*Native::publicMethods.GetUnitByIndex)(Native::U_CAMERA);
    Effects* effects = (Effects*)(system->*Native::publicMethods.GetUnitByIndex)(Native::U_EFFECT);
    if (!unit || !camera) return result;
    std::memcpy(result.view, Camera::GetViewMatrix(camera), sizeof(result.view));
    std::memcpy(result.projection, Camera::GetProjectionMatrix(camera), sizeof(result.projection));
    Box box{};
    for (unsigned side = 0; side < 2; ++side) {
        Actor* actor = (unit->*Unit::publicMethods.GetActorByIndex)(side);
        if (!actor) continue;
        const auto add = [&](const unsigned char* record, BoxKind kind) { if (ReadBox(record, kind, box)) { box.side = static_cast<std::uint8_t>(side); result.boxes.push_back(box); } };
        // The boxes the game tests this frame, as its masks say.
        const unsigned strike = Actor::GetBodyMask(actor, Actor::BodyList::Strike), throwable = Actor::GetBodyMask(actor, Actor::BodyList::Throw);
        for (unsigned part = 0; part < Actor::BODY_STRIKE_COUNT; ++part) {
            if (strike >> part & 1) add(Actor::GetBodyBox(actor, Actor::BodyList::Strike, part), BoxKind::Hurt);
            const int end = Actor::staticMethods.GetLocatorPairEnd(part);
            // A part on one locator (the head, a hand) has no line to draw.
            if (end < 0 || end == static_cast<int>(part)) continue;
            const float* from = (actor->*Actor::publicMethods.GetCurrentBonePositionByID)(part);
            const float* to = (actor->*Actor::publicMethods.GetCurrentBonePositionByID)(end);
            if (from && to) result.bones.push_back({{from[0], to[0]}, {from[1], to[1]}, static_cast<std::uint8_t>(side)});
        }
        for (unsigned part = 0; part < Actor::BODY_THROW_COUNT; ++part)
            if (throwable >> part & 1) add(Actor::GetBodyBox(actor, Actor::BodyList::Throw, part), BoxKind::Throwable);
        const auto attack = [&](const void* from, unsigned list, BoxKind kind) {
            unsigned count = 0;
            const unsigned char* record = Actor::GetAttackBoxes(from, list, count);
            // The chain can close on itself, so the count ends it.
            for (unsigned n = 0; record && n < (std::min)(count, 32u); ++n, record = *(const unsigned char* const*)(record + Actor::BOX_NEXT))
                if (record[Actor::BOX_STATE] == Actor::BOX_LIVE) add(record, kind);
        };
        attack(actor, Actor::BOXES_HIT, BoxKind::Hit);
        attack(actor, Actor::BOXES_THROW, BoxKind::Throw);
        if (const void* effect = effects ? Effects::GetFirstEffect(effects, side) : nullptr) attack(effect, Effects::BOXES_HIT, BoxKind::Hit);
    }
    result.valid = true;
    return result;
}
void AfterUpdate(Native* system) {
    overrideMask = 0;
    // The native integral field wraps at 16 bits. Count only one accepted
    // step; native resets/time jumps must not become recorded input frames.
    const int afterFrame = following ? Native::GetNumFramesSimulated_FixedPoint(system)->integral : beforeFrame;
    const auto delta = static_cast<std::uint16_t>(afterFrame - beforeFrame);
    // The input this update read is the next simulated frame's.
    if (delta != 0) { dummyControl.Simulated(); rightStick.Simulated(); }
    // The fighters as this update left them, read once for the meter and the Data panel.
    std::array<FighterSample, 2> sampled;
    bool fightersRead = false;
    if (sampling && delta == 1) {
        std::array<FighterSample, 2> fighters = ReadFighters(system, true);
        sampled = fighters; fightersRead = true;
        if (commitInput) for (int side = 0; side < 2; ++side) fighters[side].input = output[side].raw & FightButtons;
        // The dummy as its stun is timed, for a reply's wait now and its decision below.
        const DummySeen seen = dummyWatch.Observe(fighters[1], fighters[0].action, ScriptedFrames(system, fighters[1], playbackSeen[1]));
        if (seen.held) rightStick.CancelTail();
        // A playback's waiting frames read the fight: the fighter playing it
        // in a neutral state, and a hit on the other one landing this frame.
        {
            const int side = session.GetView().playbackSide;
            const auto& own = fighters[side], & other = fighters[1 - side], & before = playbackSeen[1 - side];
            const auto hitOn = [](const FighterSample& now, const FighterSample& was) {
                return now.valid && ((ClassifyStatus(now.status) == Phase::Hit && ClassifyStatus(was.status) != Phase::Hit) ||
                    now.comboDamage > was.comboDamage);
            };
            // A cancel out of a dash (oiled Hakan's into a normal) waits for the dash's cancel window.
            const auto& scripts = FighterScripts(system, static_cast<unsigned>(side))->scripts;
            const bool cancelOpen = own.valid && own.action >= 0 && own.action < static_cast<int>(scripts.size()) &&
                bac::CancelOpen(scripts[own.action], own.actionFrame);
            // How soon the script says the fighter is free again, so a link's
            // press can land on that frame: its interruptible frame, else its end.
            const int boundary = MoveRecoveryEnd(own);
            const int until = own.valid && boundary > own.actionFrame ? static_cast<int>(std::ceil(boundary - own.actionFrame)) : -1;
            // A reply's leading hold gives way as its first move is due.
            session.Observe(own.valid && ClassifyStatus(own.status) == Phase::Neutral, hitOn(other, before), until,
                session.Replying() && ReplyFirstMoveDue(session.Schedule(), seen), cancelOpen);
            // Combo check: a hit on the dummy, and Player 1's combo as it is done.
            const auto& dummy = fighters[1];
            const auto free = [](const FighterSample& fighter) { return fighter.valid && ClassifyStatus(fighter.status) == Phase::Neutral; };
            comboTally.Observe(hitOn(dummy, playbackSeen[1]), free(dummy));
            comboView.free = free(fighters[0]) && free(dummy);
            const View& was = session.GetView();
            if (commitInput && comboRecorder.Feed(ForFacing(output[0], session.FacingRight(0)), was.x[0], was.x[1], comboTally)) KeepCombo();
            playbackSeen = fighters;
        }
        // Recorded for the facing the input was prepared with, then the new positions.
        if (commitInput) session.Commit(output);
        FollowPositions(system);
        ApplyMeterSettings();
        meter.Observe(Native::GetNumFramesSimulated_FixedPoint(system)->integral, fighters);
        // The dummy is free again: it may reply, and it may change its stance.
        // Its stun is timed, so the reply's motion can go in before the free
        // frame and its button land on it; a stun not seen before is replied
        // to as it ends.
        {
            int* options = DummyOptions();
            // Typed or recorded, the reply is played for the way the dummy
            // faces on each frame (Session::Prepare), from the next update.
            const ReplyStep step = replies.Observe(dummyPlan, seen, session, dummyRandom());
            if (step.none) spdlog::info("Training: no reply, no recording that is on can be one");
            if (ReplyTraceOn()) {
                const std::string line = ReplyFrameTrace(Native::GetNumFramesSimulated_FixedPoint(system)->integral, fighters[1], seen, step,
                    replies.Pending() != nullptr, session.Replying());
                if (!line.empty()) spdlog::info("Training: reply trace {}", line);
            }
            if (seen.freed && dummyPlan.varyStance && options) {
                const int action = options[Manager::OPT_ACTION];
                if (action == 0 || action == 1) dummyControl.Set(options[Manager::OPT_ACTION], dummyRandom() & 1);
            }
            // Where the reply's button met the dummy, once per reply, to check timing 0 in the game:
            // a reversal's move starts on the free frame, the update its button is acted on
            // (ReplyTiming::Acted), so both differences are timing.
            ReplyTiming timing;
            const bool pressed = playing.reply && commitInput && (output[1].raw & AttackButtons);
            if (replyTrace.Observe(session.Replies(), session.Replying(), pressed, seen, fighters[1].valid && fighters[1].status == ActorStatus::Skill,
                    session.Schedule().timing, timing))
                spdlog::info("Training: reply trace, frames after the reply was decided: button sent {}, dummy free {}, in its move {}; "
                    "Lower input lag {}, timing {}; move {} after free, {} after the button was acted on",
                    SeenAt(timing.sent), SeenAt(timing.freed), SeenAt(timing.move), sf4e::InputLag::BattleInputLowered() ? "on" : "off", timing.timing,
                    FramesBetween(timing.freed, timing.move), FramesBetween(timing.Acted(), timing.move));
        }
        if (!capture) capture = new TrainingCapture();
        capture->Record(Native::GetNumFramesSimulated_FixedPoint(system)->integral, fighters, meter.View());
    } else if (sampling && delta != 0) {
        if (ReplyTraceOn() && (replies.Pending() || session.Replying())) spdlog::info("Training: reply trace frames not consecutive, the stun watch and any pending reply forgotten");
        meter.Reset(); ForgetStun(dummyWatch, session, replies); replyTrace.Reset(); rightStick.Reset();
        ++gapResets;
    }
    if (sampling && delta == 1) unfedUpdates = unfedNotReady = unfedMultiFrame = 0;
    else if (delta != 0 && session.GetView().available) {
        ++unfedUpdates; ++(sampling ? unfedMultiFrame : unfedNotReady);
        if (unfedUpdates == MeterUnfedLogUpdates) {
            const auto& view = meter.View();
            spdlog::warn("Training: frame meter not fed for {} updates that simulated frames ({} not ready, {} more than one frame, "
                "last step {}); held={} frames={} resets this battle={}",
                unfedUpdates, unfedNotReady, unfedMultiFrame, delta, view.frozen, view.frames.size(), gapResets);
        }
    }
    sampling = false; following = false;
    const View view = session.GetView();
    BoxView boxes;
    if (view.available && view.ready && BoxesWanted()) boxes = ReadBoxes(system);
    DataView data;
    if (view.available && view.ready && DataWanted()) data = ReadData(system, fightersRead ? sampled : ReadFighters(system, false));
    std::lock_guard<std::mutex> lock(mutex);
    // Whether the match meter shows is ObserveMatch's: a replay's held frame (a slower speed, a pause) runs only
    // this, and must not hide the meter until the next played frame.
    const bool watching = published.watching, replayInputs = published.replayInputs;
    published = view; published.meter = meter.View(); published.boxes = std::move(boxes); published.data = std::move(data);
    published.watching = watching; published.replayInputs = replayInputs;
    if (published.available) published.dummy = ReadDummyState(published.dummy);
    published.exportId = exportId; published.exportedSlot = exportedSlot; published.exported = exported;
    published.leavingIn = leaving.Left(); published.leavingCall = leaving.Call();
    published.acks=acks;
    comboView.best = comboTally.Best(); comboView.recording = comboRecorder.Armed();
    comboView.running = comboRunner.Running(); comboView.runs = comboRunner.Runs();
    published.check = comboView;
}
void SetMatchPractice(bool enabled) { matchPractice = enabled; }
bool MatchPracticeActive() { return matchPractice; }
bool GaugesLikeTraining(Native* system) { return matchPractice || (system && LabMode(system)); }
unsigned ClearReservedInputBits(unsigned raw) {
    return matchPractice ? raw & ~ReservedInputBits : raw;
}
#ifdef SF4E_SELFTEST
void AllowOfflineVersusForTest() { versusForTest = true; }
void ReadHitBoxesForTest() { boxesForTest = true; }
void ReadDataForTest() { dataForTest = true; }
#endif
void WatchMatches(bool enabled) { watching = enabled; }
void SetMeterHistory(int frames, bool continuous) { meterHistory = frames; meterContinuous = continuous; }
void ShowHitBoxes(bool shown) { hitBoxesShown = shown; }
void ShowData(bool shown) { dataShown = shown; }
void KeepOilFull(bool on) { oilFull = on; }
void ControlDummyWithRightStick(bool on) { rightStickDummy = on; }
bool Fast() { return comboRunner.Fast() && session.GetView().available && session.GetView().ready; }
void ObserveMatch(Native* system, int stateFrame, int lastConfirmedInput, const unsigned* inputs) {
    if (!watching) {
        // Turned off mid-match: the meter goes, and starts clean if it is asked for again.
        if (!matchShown) return;
        matchShown = false; meter.Reset(); confirmed.Reset();
        std::lock_guard<std::mutex> lock(mutex); published.watching = false;
        return;
    }
    // No script-file fallback here, so a projectile move without attack
    // frames shows no startup in a match; the file read does not belong in a
    // rollback frame. Load it at battle start if it is missed.
    auto fighters = ReadFighters(system, false);
    ApplyMeterSettings();
    if (inputs) for (int side = 0; side < 2; ++side) fighters[side].input = inputs[side] & FightButtons;
    // A spectator plays confirmed inputs only and has no save frame to name one by.
    if (stateFrame <= 0) meter.Observe(Native::GetNumFramesSimulated_FixedPoint(system)->integral, fighters);
    else {
        confirmed.Capture(stateFrame, fighters);
        int frame = 0; std::array<FighterSample, 2> next;
        if (!confirmed.Next(lastConfirmedInput, frame, next)) return;
        do meter.Observe(frame, next); while (confirmed.Next(lastConfirmedInput, frame, next));
    }
    std::lock_guard<std::mutex> lock(mutex);
    published.meter = meter.View(); published.watching = matchShown = true; published.replayInputs = inputs != nullptr;
}
void StopCapture() { delete capture; capture = nullptr; }
void CloseBattle() {
    if (session.GetView().available) {
        spdlog::info("Training: frame meter reset {} times on multi-frame updates this battle", gapResets);
        // Combo check goes on only through the close its own load asked for;
        // ended, the dummy's settings are put back while the battle still holds them.
        if (!comboRunner.BattleClosed()) EndCheck();
    }
    gapResets = 0; unfedUpdates = unfedNotReady = unfedMultiFrame = 0; leaving.Reset(comboRunner.Running());
    overrideMask = 0; sampling = false; rightStick.Reset();
    if (checkpoint.used) Battle::SaveState::Free(&checkpoint);
    if (dummyControl.Release()) if (Native* system = Native::staticMethods.GetSingleton()) ReturnDummyControl(system);
    playing = {};
    // The slots stay with the dummy fighter for its next battle, a recording under way among them.
    if (session.GetView().available) banks.Detach(session.TakeBank());
    keptJuggle = {}; session.Reset(); meter.Reset(); confirmed.Reset(); matchShown = false;
    matchPractice = false; dummyWatch.Reset(); replies.Reset(); replyTrace.Reset(); playbackSeen = {};
    // The recording made stays for the next battle, where the check plays it.
    comboTally.Reset(); comboRecorder = {}; comboView.dummy = -1; comboView.p1 = -1; comboView.free = comboView.recording = false;
    std::lock_guard<std::mutex> lock(mutex); commands.Clear(); published = session.GetView();
}
} }
