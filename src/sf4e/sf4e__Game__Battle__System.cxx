#include "sf4e__Game__Battle__System__Internal.hxx"
#include "../common/BattlePause.hxx"
#include "../common/RematchInput.hxx"
#include "../common/TaskHold.hxx"
#include "../Dimps/Dimps.hxx"
#include "../Dimps/Dimps__GameEvents.hxx"
#include "../platform/ReplayFiles.hxx"
#include "sf4e__ReplayPlayback.hxx"
#include "sf4e__BattleLoad.hxx"
#include "sf4e__RenderStream.hxx"
#include "sf4e__InputLag.hxx"
#include "../common/SpectatorCatchUp.hxx"
#include "sf4e__MementoGuards.hxx"
#include "../common/MementoGuards.hxx"
#include "sf4e__CustomContent.hxx"
#include "sf4e__Music.hxx"
#include "sf4e__GameThemes.hxx"
#include "../training/CameraHook.hxx"

static_assert(sf4e::NativePauseOrHoldFlag == rSystem::SSF_PAUSE_OR_HOLD, "BattlePause.hxx flag differs from the native one");
static_assert(sf4e::NativeTaskHoldFlags == (rSystem::SSF_PAUSE_OR_HOLD | rSystem::SSF_NATIVE_ONLINE_WAIT | rSystem::SSF_REPLAY_FREEZE), "TaskHold.hxx: the flags the pause state holds tasks for");

// Emits the complete diagnostics summary through the normal log. Called at
// match end / abort, before battle state is torn down.
void EmitRollbackDiagSummary(const char* label) {
    if (!diag::Enabled()) {
        return;
    }
    static char s_diagBuf[16384];
    size_t n = diag::G().FormatSummary(s_diagBuf, sizeof(s_diagBuf), label);
    if (n) {
        spdlog::info("\n{}", s_diagBuf);
    }
}

bool fSystem::bHaltAfterNext = false;
bool fSystem::bUpdateAllowed = true;

int fSystem::nExtraFramesToSimulate = 0;
int fSystem::nNextBattleStartFlowTarget = -1;
int fSystem::nRandomizeLocalInputsEveryXFramesInGGPO = 0;

GGPOPlayerHandle fSystem::localPlayerHandle = GGPO_INVALID_HANDLE;
fSystem::SessionRole fSystem::sessionRole = fSystem::SessionRole::None;
bool fSystem::drainingSpectators = false;
sf4e::statehash::GgpoTimeline fSystem::ggpoTimeline;
GGPOSession* fSystem::ggpo = nullptr;
sf4e::gate::GgpoGateModel fSystem::simGate = { sf4e::gate::PHASE_NO_SESSION };
// Zeroed (so disabled) until ResetPacerForSession initializes it.
sf4e::pacing::PacingController fSystem::pacer;

bool fSystem::MayAdvanceDeterministicFrame() {
    // bUpdateAllowed is the developer's manual gate; the model owns the
    // session lifecycle and terminal state. Connection warnings and
    // prediction stalls intentionally remain absent.
    return simGate.MayAdvance(ggpo != nullptr, bUpdateAllowed);
}
fSystem::PlayerConnectionInfo fSystem::players[sf4e::room::MaxMatchParticipants];
fSystem::SaveState fSystem::saveStates[NUM_SAVE_STATES];

rKey::MementoID GGPO_MEMENTO_ID = { 1, 1 };

bool fSystem::extendedLoadRequest = false;
bool fSystem::extendedSaveRequest = false;
GameMementoKey::MementoID fSystem::mementoLoadRequest = { 0xffffffff, 0xffffffff };
GameMementoKey::MementoID fSystem::mementoSaveRequest = { 0xffffffff, 0xffffffff };

unsigned fSystem::rematchChoices = 0;
// The GGPO frame that last restarted the match: a resimulated frame does not
// count again. Games in one battle restart their own frame count; GGPO's runs on.
static int rematchFrame = -1;
static_assert(sf4e::rematch::Bits == sf4e::training::ReservedInputBits, "the prompt's bits are the retired Training bits");

void fSystem::TakeRematchChoices(fPadSystem::Inputs inputs[2]) {
    namespace rematch = sf4e::rematch;
    rematchChoices = 0;
    for (int i = 0; i < 2; i++)
        if (inputs[i].rawOn & rematch::ChoiceBit) rematchChoices |= 1u << i;
    const auto win = rematch::Decide(inputs[0].rawOn, inputs[1].rawOn);
    for (int i = 0; i < 2; i++) inputs[i].rawOn &= ~rematch::Bits;
    // The WIN's last wait: MATCH_RESULT step 5 until its frame 300 (0x5DDDC0),
    // DRAW_RESULT step 2 until frame 30. It ends once the frame crosses that.
    const auto flow = *rSystem::staticVars.CurrentBattleFlow, step = *rSystem::staticVars.CurrentBattleFlowSubstate;
    const short last = flow == rSystem::BF__MATCH_RESULT && step == 5 ? 300 : flow == rSystem::BF__DRAW_RESULT && step == 2 ? 30 : 0;
    if (!last || win == rematch::Win::Run) return;
    auto* frame = rSystem::staticVars.CurrentBattleFlowSubstateFrame;
    // Both chose: it ends on this frame, as its own timeout ends it.
    if (win == rematch::Win::End) {
        if (frame->integral < last - 1)
            *frame = *rSystem::staticVars.PreviousBattleFlowSubstateFrame = { 0, static_cast<short>(last - 1) };
        return;
    }
    // A fighter is still being asked: the wait stays a frame short of its end,
    // and no press in it skips the rest (0x5DD100), until they answer or their
    // prompt's time is up.
    if (frame->integral >= last - 2)
        *frame = *rSystem::staticVars.PreviousBattleFlowSubstateFrame = { 0, static_cast<short>(last - 2) };
    for (int i = 0; i < 2; i++) inputs[i].mappedOn = inputs[i].rawOn = 0;
}

// The replay the recorder holds, serialized as the game's save would
// (0x63C410), when the player records replays (the setting sf4e__UserApp.cxx
// reads at match start). A round still being recorded is stopped first.
// Empty when the recording holds no round.
static std::vector<std::uint8_t> RecorderReplay() {
    using Dimps::Game::Battle::ReplaySystem;
    using Dimps::Game::ProgressData;
    std::vector<std::uint8_t> replay;
    auto* const root = Dimps::App::GetRootEvent();
    auto* const progress = root ? *Dimps::GameEvents::RootEvent::GetProgressData(root) : nullptr;
    if (!progress || !ProgressData::GetBattleTypeSettings(progress)[ProgressData::NBT_PVP].recordReplay) return replay;
    auto* recorder = ReplaySystem::staticMethods.GetSingleton();
    if (!recorder) return replay;
    if (recorder->mode == sf4e::replay::RecorderRecording) (recorder->*ReplaySystem::publicMethods.Stop)();
    std::uint8_t* built = (recorder->*ReplaySystem::publicMethods.BuildReplay)();
    if (!built) return replay;
    const std::uint32_t size = (recorder->*ReplaySystem::publicMethods.GetReplaySize)();
    // The round count at 0x18, as the game's loader (0x5D6250) checks it.
    const std::uint32_t rounds = size >= sf4e::replayslots::kReplayHeaderBytes ? sf4e::replayslots::ReadU32(built + 0x18) : 0;
    if (!rounds || size > sf4e::replayslots::kLargestReplay) spdlog::warn("Replays: the recorded replay holds no round ({} bytes)", size);
    else replay.assign(built, built + size);
    (recorder->*ReplaySystem::publicMethods.FreeReplay)(built);
    return replay;
}

// The replay of a netplay battle that ends without a result: the game saves a
// replay only from its result flow, so when the opponent leaves, the recorder
// still holds the rounds played and nothing writes them. Only with a round
// under way: a stopped recorder may hold a game that is kept already.
static std::vector<std::uint8_t> UnsavedReplay() {
    const auto* recorder = Dimps::Game::Battle::ReplaySystem::staticMethods.GetSingleton();
    return recorder && recorder->mode == sf4e::replay::RecorderRecording ? RecorderReplay() : std::vector<std::uint8_t>();
}

void HandOverInPlaceReplay() {
    sf4e::platform::replays::NoteGameRestarted(s_inPlaceReplays.Continued());
}

// The match end (BF__BTL_OVER, 0x5de1d0) reads the game mode to choose what
// follows. Online it leaves the battle; offline Versus (mode 4) starts the
// next match in this battle (requestRoundStart(1)). When both fighters chose
// Rematch over the WIN it reads 4: no main menu and no VS load.
int fSystem::GetGameMode() {
    const int mode = (this->*rSystem::publicMethods.GetGameMode)();
    if (!ggpo || rematchChoices != 3 || *rSystem::staticVars.CurrentBattleFlow != rSystem::BF__BTL_OVER) return mode;
    // A spectator saves no states, so its timeline never moves and the frame
    // check below cannot tell one restart from the next; the game it watched
    // end is counted here once (CountWatchedInPlaceGame takes the WIN it read).
    if (!LocalFighter()) CountWatchedInPlaceGame();
    const int frame = ggpoTimeline.Held();
    if (frame != rematchFrame) {
        rematchFrame = frame;
        spdlog::info("Rematch: both chose it over the WIN, the next game starts in this battle (frame {})", frame);
        // The game saves only the battle's first game, and the next game's
        // first round records over this one.
        s_inPlaceReplays.Restarting(RecorderReplay);
        // A spectator plays confirmed frames only, so its restart is final; a
        // fighter's is once the next game's fight is confirmed (NativeResult).
        if (!LocalFighter()) HandOverInPlaceReplay();
    }
    return 4;
}

void fSystem::Install() {
    void (fSystem:: * _fBattleUpdate)() = &fSystem::BattleUpdate;
    int (fSystem:: * _fGetGameMode)() = &fSystem::GetGameMode;
    void (fSystem:: * _fCloseBattle)() = &fSystem::CloseBattle;
    void (fSystem:: * _fSysMain_HandleTrainingModeFeatures)() = &fSystem::SysMain_HandleTrainingModeFeatures;
    void (fSystem:: * _fSysMain_UpdatePauseState)() = &fSystem::SysMain_UpdatePauseState;
    int (fSystem:: * _fGetMementoSize)() = &fSystem::GetMementoSize;
    int (fSystem:: * _fRecordToMemento)(Memento * m, GameMementoKey::MementoID * id) = &fSystem::RecordToMemento;
    int (fSystem:: * _fRestoreFromMemento)(Memento * m, GameMementoKey::MementoID * id) = &fSystem::RestoreFromMemento;

    DetourAttach((PVOID*)&rSystem::mementoableMethods.GetMementoSize, *(PVOID*)&_fGetMementoSize);
    DetourAttach((PVOID*)&rSystem::mementoableMethods.RecordToMemento, *(PVOID*)&_fRecordToMemento);
    DetourAttach((PVOID*)&rSystem::mementoableMethods.RestoreFromMemento, *(PVOID*)&_fRestoreFromMemento);

    DetourAttach((PVOID*)&rSystem::publicMethods.BattleUpdate, *(PVOID*)&_fBattleUpdate);
    DetourAttach((PVOID*)&rSystem::publicMethods.CloseBattle, *(PVOID*)&_fCloseBattle);
    DetourAttach((PVOID*)&rSystem::publicMethods.SysMain_HandleTrainingModeFeatures, *(PVOID*)&_fSysMain_HandleTrainingModeFeatures);
    DetourAttach((PVOID*)&rSystem::publicMethods.SysMain_UpdatePauseState, *(PVOID*)&_fSysMain_UpdatePauseState);
    DetourAttach((PVOID*)&rSystem::staticMethods.OnBattleFlow_BattleStart, OnBattleFlow_BattleStart);
    DetourAttach((PVOID*)&rSystem::publicMethods.GetGameMode, *(PVOID*)&_fGetGameMode);
}


// It is important that this calls the _original_, undetoured method: the
// detoured fSystem::BattleUpdate is restricted to the same update-halting
// that a frame of the present is, and a re-simulated frame must not be.
void fSystem::StepEngine(rSystem* system, const fPadSystem::Inputs inputs[2], bool syncSoundBeforeStep) {
    // Playback mode ends with the engine update, on every exit: the sample,
    // ggpo_advance_frame's save and any nested GGPO work must not read the
    // stale playback inputs, nor may it leak into later engine work.
    PlaybackFrameScopeGuard _playbackGuard;
    fPadSystem::playbackFrame = 0;
    fPadSystem::playbackData[0][0] = inputs[0];
    fPadSystem::playbackData[0][1] = inputs[1];
    if (syncSoundBeforeStep && fSoundPlayerManager::bUsePureSounds) {
        fSoundPlayerManager::SyncState();
    }
    diag::ScopedTimer _t(diag::OP_ENGINE_BATTLE_UPDATE);
    (system->*rSystem::publicMethods.BattleUpdate)();
}

GGPOErrorCode fSystem::ReadGgpoInputs(fPadSystem::Inputs inputs[2], int* disconnectFlags, FramePass pass) {
    GGPOErrorCode result;
    if (pass == FramePass::Live) {
        diag::ScopedTimer _t(diag::OP_SYNC_INPUT);
        result = ggpo_synchronize_input(ggpo, (void*)inputs, sizeof(fPadSystem::Inputs) * 2, disconnectFlags);
    }
    else {
        result = ggpo_synchronize_input(ggpo, (void*)inputs, sizeof(fPadSystem::Inputs) * 2, disconnectFlags);
    }
    if (diag::Enabled()) {
        diag::G().RecordGgpoResult(diag::CALL_SYNC_INPUT, (int)result);
    }
    return result;
}

GGPOErrorCode fSystem::SimulateGgpoFrame(rSystem* system, fPadSystem::Inputs inputs[2], FramePass pass) {
    // The game is never shown the reserved bits (TrainingRuntime.hxx) or a
    // Rematch, in a frame of the present or its re-simulation alike.
    TakeRematchChoices(inputs);
    inputs[0].rawOn = sf4e::training::ClearReservedInputBits(inputs[0].rawOn);
    inputs[1].rawOn = sf4e::training::ClearReservedInputBits(inputs[1].rawOn);
    const bool live = pass == FramePass::Live;
    const GGPOErrorCode err = sf4e::statehash::GgpoTimeline::Simulate(
        [&] { StepEngine(system, inputs, live); },
        [&] { CaptureSimulatedFrame(system, inputs); },
        [&]() -> GGPOErrorCode {
            // The live advance is timed on its own; inside a rollback it is
            // already part of the enclosing advance.
            if (!live) {
                return ggpo_advance_frame(ggpo);
            }
            diag::ScopedTimer _t(diag::OP_ADVANCE_FRAME_API);
            return ggpo_advance_frame(ggpo);
        });
    if (diag::Enabled()) {
        diag::G().RecordGgpoResult(diag::CALL_ADVANCE_FRAME, (int)err);
    }
    return err;
}

// One deterministic frame from GGPO's inputs: synchronize, run the engine
// update, advance. False when no frame was played: a transient refusal, or an
// abort that retired the session.
static bool PlayGgpoFrame(rSystem* system) {
    fPadSystem::Inputs ggpoInputs[2] = { {0, 0}, {0, 0} };
    int disconnect_flags = 0;
    const GGPOErrorCode result = fSystem::ReadGgpoInputs(ggpoInputs, &disconnect_flags, fSystem::FramePass::Live);
    if (fSystem::DrainPendingAbort()) {
        return false;
    }
    switch (sf4e::gate::ClassifyGgpoResult((int)result)) {
    case sf4e::gate::POLICY_CONTINUE:
        break;
    case sf4e::gate::POLICY_FATAL:
        if (!fSystem::LocalFighter()) {
            EndSpectatorStream((int)result);
            return false;
        }
        spdlog::error("GGPO: synchronize_input returned irrecoverable {}", (int)result);
        fSystem::AbortGgpoMatch(sf4e::loc::T("runtime.netplay_sync_failed"));
        return false;
    default:
        // NOT_SYNCHRONIZED during startup/resync, or another
        // transient refusal: skip this frame without simulating.
        if (diag::Enabled()) {
            diag::G().RecordSkip(diag::SKIP_SYNC_INPUT_ERROR, diag::NowMs());
        }
        return false;
    }
    NoteDisconnectFlags(disconnect_flags);
    const GGPOErrorCode err = fSystem::SimulateGgpoFrame(system, ggpoInputs, fSystem::FramePass::Live);
    if (fSystem::DrainPendingAbort()) {
        return false;
    }
    if (!GGPO_SUCCEEDED(err)) {
        spdlog::error("GGPO: advance_frame returned {}", (int)err);
        fSystem::AbortGgpoMatch(sf4e::loc::T("runtime.netplay_sync_failed"));
        return false;
    }
    fSystem::simGate.OnFrameAccepted();
    if (diag::Enabled()) {
        diag::G().OnFrameAdvanced(diag::NowMs());
    }
    if (fSoundPlayerManager::bUsePureSounds) {
        fSoundPlayerManager::SyncState();
    }
    fSystem::CaptureSnapshot(system);
    fSystem::CaptureMeterSample(system, true);
    PublishConfirmedNativeMatchResult();
    return true;
}

// The host never waits for a spectator, so a spectator that fell behind its
// stream plays a few extra frames per update until it is back within its
// reserve (SpectatorCatchUp). Called after the update's own frame.
static void CatchUpSpectator(rSystem* system) {
    int backlog = 0;
    if (!GGPO_SUCCEEDED(ggpo_get_spectator_backlog(fSystem::ggpo, &backlog))) return;
    const int extra = sf4e::SpectatorCatchUp::ExtraFrames(backlog);
    int played = 0;
    while (played < extra && fSystem::ggpo && fSystem::MayAdvanceDeterministicFrame() &&
        PlayGgpoFrame(system)) {
        ++played;
    }
    NoteSpectatorBacklog(backlog, played);
}

void fSystem::BattleUpdate() {
    sf4e::memento::DrainAbort();
    rSystem* _this = (rSystem*)this;
    // The phone's camera is taken off before the update and laid over after it.
    sf4e::training::camera::Scope cameraScope(_this);
    rSystem::__publicMethods& sysMethods = rSystem::publicMethods;
    rPadSystem* p = rPadSystem::staticMethods.GetSingleton();
    rPadSystem::__publicMethods& padMethods = rPadSystem::publicMethods;
    static int nLastRandomInputFrame = -1;
    static fPadSystem::Inputs randomInputs = { 0, 0 };

    diag::ScopedTimer _updateTimer(diag::OP_DETOURED_BATTLE_UPDATE);
    sf4e::InputLag::BeforeBattleFrame(sf4e::NetplayFacade::GetRuntimeSnapshotShared()->preferences.lowerInputLag);
    sf4e::battleload::FirstFrame();

    if (!MayAdvanceDeterministicFrame()) {
        if (ggpo && diag::Enabled()) {
            diag::G().RecordSkip(diag::SKIP_UPDATE_GATE, diag::NowMs());
        }
        return;
    }

    // Bootstrap idle is allowed before the first deterministic frame only.
    // Round-transition idle must use the same inputs/frame accounting as
    // ggpo_advance_frame_callback, which also replays those engine updates.
    if (simGate.UsesGgpoTimeline(ggpo != nullptr, *rSystem::staticVars.CurrentBattleFlow == BF__IDLE)) {
        // Pump the network right before the inputs are needed. The outer
        // tick's poll runs after this frame was rendered, so without this
        // pump any remote input that arrived since then is used one frame
        // late and predicted for one frame more than the link requires. A
        // rollback triggered here is the same rollback the outer poll would
        // have run, just before the frame that needs it.
        {
            diag::ScopedTimer _t(diag::OP_GGPO_IDLE_PRE_SIM);
            ggpo_idle(ggpo, 0);
        }
        if (DrainPendingAbort() || !ggpo || !MayAdvanceDeterministicFrame()) {
            return;
        }
        GGPOErrorCode result = GGPO_OK;
        if (LocalFighter()) {
            for (int i = 0; i < 2; i++) {
                if (players[i].type == GGPO_PLAYERTYPE_LOCAL) {
                    fPadSystem::Inputs inputs;
                    if (nRandomizeLocalInputsEveryXFramesInGGPO != 0) {
                        int currentFrame = rSystem::GetNumFramesSimulated_FixedPoint(_this)->integral;
                        if (
                            nLastRandomInputFrame < 0 ||
                            (currentFrame - nLastRandomInputFrame) > nRandomizeLocalInputsEveryXFramesInGGPO
                        ) {
                            randomInputs = { localRand(), localRand() };
                            nLastRandomInputFrame = currentFrame;
                        }
                        inputs = randomInputs;
                    }
                    else {
                        if(sf4e::NetplayFacade::IsRuntimeRoomActive()) {
                            // Not this side's device, or not connected as bound: GGPO gets nothing this frame.
                            if(!sf4e::NetplayFacade::ReadRuntimeMatchInput(i,inputs.mappedOn,inputs.rawOn)) ++s_window.inputFaults;
                        }
                        else inputs = { (p->*padMethods.GetButtons_MappedOn)(i), (p->*padMethods.GetButtons_RawOn)(i) };
                        inputs.rawOn = sf4e::training::ClearReservedInputBits(inputs.rawOn);
                    }
                    // A press made while GGPO refuses the local input rides on
                    // the next accepted frame (StallPresses.hxx).
                    const sf4e::StallPresses::Word sampled{inputs.mappedOn, inputs.rawOn};
                    const sf4e::StallPresses::Word sent = s_stallPresses.Send(sampled);
                    inputs.mappedOn = sent.mapped;
                    inputs.rawOn = sent.raw;
                    {
                        diag::ScopedTimer _t(diag::OP_ADD_LOCAL_INPUT);
                        result = ggpo_add_local_input(ggpo, players[i].handle, &inputs, sizeof(fPadSystem::Inputs));
                    }
                    if (GGPO_SUCCEEDED(result)) s_window.stallPresses += s_stallPresses.Accepted(sampled, sent);
                    // Every refusal drops the sample; a fatal one ends the match.
                    else if (sf4e::gate::ClassifyGgpoResult((int)result) != sf4e::gate::POLICY_FATAL) s_stallPresses.Refused(sampled);
                    if (diag::Enabled()) {
                        diag::G().RecordGgpoResult(diag::CALL_ADD_LOCAL_INPUT, (int)result);
                    }
                    break;
                }
            }
        }
        if (DrainPendingAbort()) {
            return;
        }

        switch (sf4e::gate::ClassifyGgpoResult((int)result)) {
        case sf4e::gate::POLICY_CONTINUE:
            break;
        case sf4e::gate::POLICY_STALL_PREDICTION:
            // GGPO refuses further prediction. Do not synchronize, do not
            // run the engine update, do not advance for this outer frame.
            simGate.OnPredictionThreshold();
            if (diag::Enabled()) {
                diag::G().RecordSkip(diag::SKIP_PREDICTION_THRESHOLD, diag::NowMs());
            }
            return;
        case sf4e::gate::POLICY_SKIP_NOT_SYNCED:
            if (diag::Enabled()) {
                diag::G().RecordSkip(diag::SKIP_NOT_SYNCHRONIZED, diag::NowMs());
            }
            return;
        case sf4e::gate::POLICY_SKIP_OTHER:
            spdlog::warn("GGPO: add_local_input returned {}; skipping frame", (int)result);
            if (diag::Enabled()) {
                diag::G().RecordSkip(diag::SKIP_ADD_INPUT_ERROR, diag::NowMs());
            }
            return;
        case sf4e::gate::POLICY_FATAL:
        default:
            spdlog::error("GGPO: add_local_input returned irrecoverable {}", (int)result);
            AbortGgpoMatch(sf4e::loc::T("runtime.netplay_input_failed"));
            return;
        }

        if (!PlayGgpoFrame(_this)) {
            return;
        }
        if (!LocalFighter()) {
            CatchUpSpectator(_this);
        }
    }
    else if (simGate.NativeExitRequired()) {
        LeaveOrphanedNetplayBattle(_this);
    }
    else {
        if (fSoundPlayerManager::bUsePureSounds) {
            fSoundPlayerManager::SyncState();
        }
        // Combo check's Fast plays several Training updates in one frame, as a
        // rollback replays frames (training::FastUpdates).
        int updates = 0;
        do {
            sf4e::replayplayback::BeforeUpdate(_this);
            sf4e::training::BeforeUpdate(_this, ggpo != nullptr);
            // The stress harness owns the memento keys while it runs. This branch
            // is also taken with a live session during initial bootstrap, so it
            // must never run alongside GGPO's own pool.
            if (ggpo || !StressStep(_this)) {
                (_this->*rSystem::publicMethods.BattleUpdate)();
            }
            sf4e::training::AfterUpdate(_this);
            // Without GGPO every frame is final.
            if (!ggpo) sf4e::Music::ObserveFrame(_this, 0, -1);
        } while ((++updates < sf4e::training::FastUpdates && sf4e::training::Fast()) || sf4e::replayplayback::SeekMore(_this, updates));
        // A replay's playback observes the recorder as this update left it
        // (the strip, the lanes and an export's progress read it). Shown with
        // the frame meter, the frame just played goes to the meter as a
        // watched match's does, with no input to confirm. A
        // frame the replay controls (or the game's half speed) held is not
        // one: the meter would take the repeated frame as a gap and start over.
        if (sf4e::replayplayback::AfterUpdate(_this)) {
            unsigned inputs[2] = {0, 0};
            sf4e::training::ObserveMatch(_this, 0, -1, sf4e::replayplayback::PlayedInputs(inputs) ? inputs : nullptr);
        }
    }

    if (nExtraFramesToSimulate > 0) {
        for (int i = 0; i < nExtraFramesToSimulate; i++) {
            fPadSystem::playbackFrame = i;
            (_this->*sysMethods.BattleUpdate)();
        }
        fPadSystem::playbackFrame = -1;
        nExtraFramesToSimulate = 0;
    }

    if (bHaltAfterNext) {
        bHaltAfterNext = false;
        bUpdateAllowed = false;
        simGate.SetManualPause(true);
    }
}

// Emits the occupancy of the savestate pool. Called on entry to every
// teardown/startup path so the log alone distinguishes "the pool was already
// corrupt when we got here" from "this teardown corrupted it", without
// needing a crash dump.
void fSystem::LogSaveSlotOccupancy(const char* label) {
    uint32_t occupied = 0;
    for (int i = 0; i < NUM_SAVE_STATES; i++) {
        if (saveStates[i].used || !saveStates[i].keys.empty()) {
            occupied++;
            spdlog::info(
                "SaveSlots [{}]: slot {} used={} keys={} ownsKeys={} simFrame={} ggpoFrame={}",
                label,
                i,
                saveStates[i].used,
                saveStates[i].keys.size(),
                saveStates[i].ownsKeys,
                saveStates[i].simulationFrame,
                saveStates[i].ggpoFrame
            );
        }
    }
    spdlog::info("SaveSlots [{}]: {}/{} occupied", label, occupied, NUM_SAVE_STATES);
}

// Rollback restores a particle's fields with a raw copy (0x5BF760), its name
// string included. A name longer than the 15 characters kept inline lives on
// the heap, and such a copy could bring back a freed buffer. Says once whether
// a netplay battle ever has one.
static void NoteHeapParticleNames(rSystem* system) {
    namespace rVfx = Dimps::Game::Battle::Vfx;
    static bool noted = false;
    if (noted || !system) return;
    auto* unit = (VfxUnit*)(system->*rSystem::publicMethods.GetUnitByIndex)(rSystem::U_VFX);
    if (!unit) return;
    auto* particles = (rVfx::ParticleContainer*)(unit->*VfxUnit::publicMethods.GetContainerByType)(VfxUnit::CT_PARTICLE);
    if (!particles) return;
    unsigned heapNames = 0;
    std::size_t longest = 0;
    for (unsigned int i = 0; i < rVfx::ParticleContainer::DEFAULT_PARTICLE_COUNT; i++) {
        rVfx::Particle* particle = (particles->*rVfx::ParticleContainer::publicMethods.GetParticleFromHandle)(
            rVfx::ParticleContainer::GenerateFakeHandle(i));
        if (!particle) continue;
        const std::size_t length = rVfx::Particle::GetNameTmp(particle)->size();
        if (length > 15) { ++heapNames; longest = (std::max)(longest, length); }
    }
    if (!heapNames) return;
    noted = true;
    spdlog::warn("VFX: {} live particles have names on the heap (longest {}); rollback copies them raw", heapNames, longest);
}

void fSystem::CloseBattle() {
    rSystem* _this = (rSystem*)this;
    // The engine is closing this battle, so a session retired from here on
    // (now, or later by the spectator drain) leaves no orphan behind.
    const bool netplayBattle = simGate.OnNativeBattleClosed();
    rematchFrame = -1; rematchChoices = 0;
    sf4e::battlePause.CloseBattle();
    sf4e::training::CloseBattle();
    sf4e::replayplayback::CloseBattle();
    sf4e::InputLag::CloseBattle();
    sf4e::GameThemes::BattleClosed();
    sf4e::custom::EndBattle();
    sf4e::Music::BattleClosed();
    bool summaryEmitted = false;
    LogSaveSlotOccupancy("battle_close_entry");
    sf4e::battleload::Closed();
    sf4e::RenderStream::BattleClosed();
    sf4e::crash::NoteMatchBoundary("battle_close");
    if (ggpo) NoteHeapParticleNames(_this);
    if (ggpo) {
        PublishConfirmedNativeMatchResult();
        FlushHeldNativeResult();
        int confirmedInput = -1;
        ggpo_get_last_confirmed_frame(ggpo, &confirmedInput);
        const auto candidate = s_nativeResultTimeline.Latest();
        spdlog::info(
            "Match result: native teardown outcome_emitted={} candidate={} candidate_frame={} confirmed_input={} last_save_frame={}",
            s_nativeResultEmitted,
            static_cast<int>(candidate.result),
            candidate.frame,
            confirmedInput,
            ggpoTimeline.Held()
        );
        simGate.OnBattleClosing();
        // Decide defer *before* close so a prior spectator defer flag cannot
        // leave this session open across rematch.
        sf4e::NetplayFacade::NotifyMatchEnded();
        if (!drainingSpectators) {
            RetireGgpoSession("battle_close");
            summaryEmitted = true;
        }
        else {
            if (diag::Enabled()) {
                diag::G().OnSessionEnded(diag::NowMs());
            }
            LogPacerSummary("battle_close_deferred");
            ResetPacing();
        }
    } else if (netplayBattle) {
        // The session was retired while the battle was alive (a lost spectator
        // stream, a failed start, a played-out view), so no match-ended notice
        // comes from above. The runtime still has to learn the battle is gone.
        spdlog::info("Match: netplay battle closed after its session was retired");
        sf4e::NetplayFacade::NotifyRuntimeBattleClosedWithoutSession();
    }
    for (int i = 0; i < NUM_SAVE_STATES; i++) {
        if (saveStates[i].used) {
            SaveState::Free(&saveStates[i]);
        }
    }
    // Anything still holding records after the free loop is leaked: Free
    // clears every slot it touches. Reclaim without engine calls, since the
    // battle those keys point into is being torn down right now.
    for (int i = 0; i < NUM_SAVE_STATES; i++) {
        SaveState::Reclaim(&saveStates[i], "battle_close_sweep", i);
    }
    StressCloseBattle();
    if (!summaryEmitted) {
        EmitRollbackDiagSummary("battle_close_deferred");
    }
    const bool unfinished = netplayBattle && !s_nativeResultEmitted && !sf4e::NetplayFacade::IsRuntimeSpectator();
    sf4e::platform::replays::NoteMatchEnd(s_nativeResultEmitted, unfinished ? UnsavedReplay() : s_inPlaceReplays.Closed(RecorderReplay));
    (_this->*rSystem::publicMethods.CloseBattle)();
    // After the native close, which puts back its own saved step setting.
    RestoreBattleStep();
    sf4e::memento::LogCounters("battle_close_exit");
    sf4e::memento::ResetCounters();
    ResetNativeResultMatch();
}

void fSystem::OnBattleFlow_BattleStart(System* s) {
    sf4e::battlePause.StartBattle();
    sf4e::replayplayback::StartBattle(s);
    StressOpenBattle();
    if (nNextBattleStartFlowTarget > -1) {
        rSystem::staticMethods.SetBattleFlow(s, nNextBattleStartFlowTarget);
        nNextBattleStartFlowTarget = -1;
        return;
    }

    return rSystem::staticMethods.OnBattleFlow_BattleStart(s);
}

void fSystem::SysMain_HandleTrainingModeFeatures() {
    rSystem* _this = (rSystem*)this;
    void* (rSystem:: * GetUnitByIndex)(unsigned int) = rSystem::publicMethods.GetUnitByIndex;
    CharaUnit* charaUnit = (CharaUnit*)(_this->*GetUnitByIndex)(rSystem::U_CHARA);

    if (mementoLoadRequest.lo != -1 && mementoLoadRequest.hi != -1) {
        fSystem::RestoreAllFromInternalMementos(_this, &mementoLoadRequest);
        mementoLoadRequest.lo = -1;
        mementoLoadRequest.hi = -1;
    }

    if (mementoSaveRequest.lo != -1 && mementoSaveRequest.hi != -1) {
        fSystem::RecordAllToInternalMementos(_this, &mementoSaveRequest);

        mementoSaveRequest.lo = -1;
        mementoSaveRequest.hi = -1;
    }

    // The developer extended save/load borrows GGPO ring slot 0. While a
    // session owns the pool that slot may be GGPO's, so the request is
    // dropped rather than stealing the slot out from under the ring.
    if (extendedLoadRequest) {
        if (!ggpo && saveStates[0].used && !fSystem::SaveState::Load(&saveStates[0])) {
            spdlog::error("Developer extended load: the state did not fully restore; leaving the battle");
            *rSystem::GetReadyState(_this) = rSystem::RS_ISLEAVING;
        }
        extendedLoadRequest = false;
    }

    if (extendedSaveRequest) {
        if (!ggpo) {
            if (saveStates[0].used) {
                fSystem::SaveState::Free(&saveStates[0]);
            }
            if (!fSystem::SaveState::Save(&saveStates[0])) {
                spdlog::error("Developer extended save: this state cannot be saved");
            }
        }
        extendedSaveRequest = false;
    }

    (_this->*rSystem::publicMethods.SysMain_HandleTrainingModeFeatures)();
}

void fSystem::SysMain_UpdatePauseState() {
    if (simGate.LocalControllerOwnsBattle(ggpo != nullptr)) {
        (this->*rSystem::publicMethods.SysMain_UpdatePauseState)();
        const bool paused = sf4e::NativePauseMenuOpen(*rSystem::GetSimulationFlags(this), *rSystem::GetPausingPlayer(this));
        // Each change, for the log: who opened the game's own pause menu, and when it went.
        if (paused != sf4e::battlePause.Paused())
            spdlog::info("Battle: the game's pause menu {}", paused ? "opened by player " + std::to_string(*rSystem::GetPausingPlayer(this) + 1) : std::string("closed"));
        sf4e::battlePause.Publish(paused);
    } else {
        sf4e::battlePause.Publish(false);
    }
}

