// sf4e::Game::Battle::System: the System memento detours and the record and
// restore passes over every unit's internal memento key. Split from
// sf4e__Game__Battle__System.cxx.
#include "sf4e__Game__Battle__System__Internal.hxx"
#include "sf4e__MementoGuards.hxx"
#include "../common/MementoGuards.hxx"

// The notice view keeps one player per simulated fighter and the memento room
// for two. A frame simulating more cannot be recorded or restored whole.
static int NoticePlayers(rSystem* system, bool& failure) {
    const int simulated = (system->*rSystem::publicMethods.GetNumCharasToSimulateThisFrame)();
    constexpr int slots = sizeof(fSystem::AdditionalMemento::playerNotices) / sizeof(fSystem::AdditionalMemento::playerNotices[0]);
    if (simulated > slots) failure = true;
    return simulated < slots ? simulated : slots;
}

static bool s_systemMementoLayoutValid = true;

namespace {
constexpr uint64_t kSystemMementoFixedBytes = sizeof(fSystem::Memento) + sizeof(fSystem::AdditionalMemento);
static_assert(kSystemMementoFixedBytes % alignof(sf4e::Platform::GFxApp::ActionMemento) == 0 &&
    kSystemMementoFixedBytes % alignof(sf4e::Eva::TaskCore::TaskEntry) == 0,
    "the tail starts aligned for both of its arrays");
// The tail entry sizes the tests and docs use (MementoTail.hxx, GfxActionPoolState.hxx).
static_assert(sizeof(sf4e::Platform::GFxApp::ActionMemento) == sf4e::gfx::ActionBytes, "an action in the tail");
static_assert(sizeof(sf4e::Eva::Task::AdditionalMemento) == sf4e::memento::kTaskMementoBytes, "a task's memento");
static_assert(sizeof(sf4e::Eva::TaskCore::TaskEntry) == sf4e::memento::kTaskEntryBytes, "a task in the tail");

// The tail the live battle needs now: one action per GFx pool slot in use and
// one entry per update task. Reads the live game only, once per record pass
// (RecordAllToInternalMementos). A GFx app or update core that does not
// exist yet counts as empty.
fSystem::MementoTail LiveTail(rSystem* system) {
    Dimps::Platform::GFxApp* gfx = Dimps::Platform::GFxApp::staticMethods.GetSingleton();
    Dimps::Eva::TaskCore* updateCore = (system->*rSystem::publicMethods.GetTaskCore)(rSystem::TCI_UPDATE);
    fSystem::MementoTail tail;
    tail.firstCount = gfx ? sf4e::Platform::GFxApp::LiveActions(gfx) : 0;
    tail.secondCount = updateCore ? sf4e::Eva::TaskCore::LiveTasks(updateCore) : 0;
    return tail;
}

// The slot of the battle's own key that starts at `m`: the fixed part, then
// the tail. Zero bytes when `m` is not one of its slots.
sf4e::memento::TailSlot BattleSlot(rSystem* system, const void* m) {
    return { sf4e::memento::SlotBytes(*rSystem::GetMementoKey(system), m), kSystemMementoFixedBytes };
}

// One record pass over the battle's mementos, active for its lifetime.
// RecordAllToInternalMementos opens it, and it counts the live battle once:
// Initialize sizes the key's slot from that count (GetMementoSize), and the
// record lays the tail out and packs the entries by it (RecordToMemento), so
// the three cannot disagree. Nothing runs between the count and the record
// but Initialize, all on the game thread; the GFx and task records still
// refuse a live count that differs. Outside a pass the engine sizing the key
// counts live, and a record is refused: it would have no count to lay out.
class RecordPass {
public:
    explicit RecordPass(rSystem* system) : tail(LiveTail(system)), reusedPayload(Reuses(system, tail)), previous_(active_) {
        active_ = this;
    }
    ~RecordPass() { active_ = previous_; }
    static const RecordPass* Active() { return active_; }

    const fSystem::MementoTail tail;
    // The key already holds a payload whose slot fits the count, so the
    // record goes into it. Otherwise the key is initialized again, and
    // Initialize zeroes the new payload whole (0x8C5A40, before any
    // constructor runs).
    const bool reusedPayload;

private:
    RecordPass(const RecordPass&) = delete;
    RecordPass& operator=(const RecordPass&) = delete;
    static bool Reuses(rSystem* system, const fSystem::MementoTail& tail) {
        const rKey* key = rSystem::GetMementoKey(system);
        return key->mementoableObject && tail.FitsIn(BattleSlot(system, key->mementos));
    }

    const RecordPass* previous_;
    static const RecordPass* active_;
};
const RecordPass* RecordPass::active_ = nullptr;

void ReportRefused(const char* operation, uint64_t slot, uint64_t tailBytes) {
    static unsigned noted = 0;
    if (noted >= 8) return;
    ++noted;
    spdlog::error("System memento: {} refused, its slot of the battle's key holds {} bytes, not {:#x} plus a {}-byte tail",
        operation, slot, kSystemMementoFixedBytes, tailBytes);
}

// Places `tail` after the fixed part of the memento slot `m` of the battle's
// own key. The counts a restore places lie in that slot, so `tail` is read
// only once the slot is known to hold the fixed part. False, logging why,
// when `m` is not one of the key's slots or the slot cannot hold the tail.
template <class Byte, class Actions, class Tasks>
bool PlaceTail(rSystem* system, Byte* m, const fSystem::MementoTail& tail, const char* operation,
    Actions& actions, Tasks& tasks) {
    const sf4e::memento::TailSlot slot = BattleSlot(system, m);
    if (slot.HoldsFixed() && tail.Place(m, slot, actions, tasks)) return true;
    ReportRefused(operation, slot.bytes, slot.HoldsFixed() ? tail.Bytes() : 0);
    return false;
}
}

int fSystem::GetMementoSize() {
    const int native = (this->*rSystem::mementoableMethods.GetMementoSize)();
    s_systemMementoLayoutValid = native == static_cast<int>(sizeof(Memento));
    if (!s_systemMementoLayoutValid) sf4e::Game::MementoFailure::record = true;
    // The additional memento is placed right after sizeof(Memento) bytes. A
    // native memento of another size would put it past the allocation (smaller)
    // or over the engine's own data (larger). Reject that layout before record.
    static bool noted = false;
    static bool notedMismatch = false;
    if (!s_systemMementoLayoutValid && !notedMismatch) {
        notedMismatch = true;
        spdlog::error("System memento: the engine's is {:#x} bytes, but the additional memento is placed after {:#x}; record refused",
            native, sizeof(Memento));
    } else if (s_systemMementoLayoutValid && !noted) {
        noted = true;
        spdlog::info("System memento: {:#x} bytes plus {:#x} additional, then {:#x} per live GFx action and {:#x} per task",
            native, sizeof(AdditionalMemento), sizeof(Platform::GFxApp::ActionMemento), sizeof(Eva::TaskCore::TaskEntry));
    }
    // A pass sizes the slot for the count it records; the engine sizing the
    // key anywhere else gets the live count.
    const RecordPass* pass = RecordPass::Active();
    const MementoTail tail = pass ? pass->tail : LiveTail(rSystem::FromMementoable(this));
    const int size = static_cast<int>(tail.SlotBytesFor(native + sizeof(AdditionalMemento)));
    if (diag::Enabled()) diag::G().systemMementoBytes.Update(static_cast<uint32_t>(size));
    return size;
}

int fSystem::RecordToMemento(Memento* m, GameMementoKey::MementoID* id) {
    if (!s_systemMementoLayoutValid) {
        sf4e::Game::MementoFailure::record = true;
        return 0;
    }
    AdditionalMemento* additional = (AdditionalMemento*)((unsigned int)m + sizeof(Memento));
    rSystem* _this = rSystem::FromMementoable(this);
    // Lay the tail out from the pass's count, the one the key's slot was
    // sized for. Only RecordAllToInternalMementos records this key; without
    // its pass there is no count to lay out.
    const RecordPass* pass = RecordPass::Active();
    if (!pass) {
        static unsigned noted = 0;
        if (noted++ < 8) spdlog::error("System memento: record refused outside RecordAllToInternalMementos, which counts the tail");
        sf4e::Game::MementoFailure::record = true;
        return 0;
    }
    const MementoTail tail = pass->tail;
    sf4e::memento::Entries<Platform::GFxApp::ActionMemento> actions{};
    sf4e::memento::Entries<Eva::TaskCore::TaskEntry> tasks{};
    if (!PlaceTail(_this, (uint8_t*)m, tail, "record", actions, tasks)) {
        sf4e::Game::MementoFailure::record = true;
        return 0;
    }
    // Ember's part starts zeroed, as Initialize leaves a payload it allocates.
    // A reused payload holds its last record instead; zeroing it keeps every
    // byte the record skips (padding, unused task data, functor buffers left
    // out) the same as in a fresh one.
    if (pass->reusedPayload)
        memset(additional, 0, static_cast<size_t>(tail.SlotBytesFor(kSystemMementoFixedBytes) - sizeof(Memento)));
    additional->tail = tail;
    additional->nFirstCharaToSimulate = *rSystem::GetFirstCharaToSimulate(_this);
    additional->skipRelatedFlags_0xd8c = *rSystem::GetSkipRelatedFlags_0xd8c(_this);
    additional->simulationFlags = *rSystem::GetSimulationFlags(_this);
    additional->transitionProgress  = *rSystem::GetTransitionProgress(_this);
    additional->transitionSpeed = *rSystem::GetTransitionSpeed(_this);
    additional->transitionType = *rSystem::GetTransitionType(_this);
    additional->network = *(NetworkUnit*)(_this->*rSystem::publicMethods.GetUnitByIndex)(System::U_NETWORK);

    HudUnit* hud = (HudUnit*)(_this->*rSystem::publicMethods.GetUnitByIndex)(System::U_HUD);
    fHud::Announce::Unit::RecordToAdditionalMemento(*HudUnit::GetAnnounce(hud), additional->announce);

    rHud::Notice::View* noticeView = *rHud::Notice::Unit::GetView(*HudUnit::GetNotice(hud));
    WithReleaser<rHud::Notice::Player>* noticePlayers = rHud::Notice::View::GetPlayers(noticeView);
    const int noticeCount = NoticePlayers(_this, sf4e::Game::MementoFailure::record);
    for (int playerIdx = 0; playerIdx < noticeCount; playerIdx++) {
        fHud::Notice::Player::RecordToAdditionalMemento(
            noticePlayers[playerIdx].obj,
            additional->playerNotices[playerIdx]
        );
    }

    Platform::GFxApp::RecordToAdditionalMemento(
        Dimps::Platform::GFxApp::staticMethods.GetSingleton(),
        additional->gfxApp,
        actions
    );

    Eva::TaskCore::RecordToAdditionalMemento(
        (_this->*rSystem::publicMethods.GetTaskCore)(System::TCI_UPDATE),
        additional->updateCore,
        tasks
    );

    return (this->*rSystem::mementoableMethods.RecordToMemento)(m, id);
}

int fSystem::RestoreFromMemento(Memento* m, GameMementoKey::MementoID* id) {
    if (!s_systemMementoLayoutValid) {
        sf4e::Game::MementoFailure::restore = true;
        return 0;
    }
    AdditionalMemento* additional = (AdditionalMemento*)((unsigned int)m + sizeof(Memento));
    rSystem* _this = rSystem::FromMementoable(this);
    // Place the tail from the counts the record wrote, before anything live
    // is written: a slot that cannot hold them restores nothing.
    sf4e::memento::Entries<const Platform::GFxApp::ActionMemento> actions{};
    sf4e::memento::Entries<const Eva::TaskCore::TaskEntry> tasks{};
    if (!PlaceTail(_this, (const uint8_t*)m, additional->tail, "restore", actions, tasks)) {
        sf4e::Game::MementoFailure::restore = true;
        return 0;
    }
    *rSystem::GetFirstCharaToSimulate(_this) = additional->nFirstCharaToSimulate;
    *rSystem::GetSkipRelatedFlags_0xd8c(_this) = additional->skipRelatedFlags_0xd8c;
    *rSystem::GetSimulationFlags(_this) = additional->simulationFlags;
    *rSystem::GetTransitionProgress(_this) = additional->transitionProgress;
    *rSystem::GetTransitionSpeed(_this) = additional->transitionSpeed;
    *rSystem::GetTransitionType(_this) = additional->transitionType;
    *(NetworkUnit*)(_this->*rSystem::publicMethods.GetUnitByIndex)(System::U_NETWORK) = additional->network;

    HudUnit* hud = (HudUnit*)(_this->*rSystem::publicMethods.GetUnitByIndex)(System::U_HUD);
    rHud::Announce::Unit* announce = *HudUnit::GetAnnounce(hud);
    fHud::Announce::Unit::RestoreFromAdditionalMemento(announce, additional->announce);

    rHud::Notice::View* noticeView = *rHud::Notice::Unit::GetView(*HudUnit::GetNotice(hud));
    WithReleaser<rHud::Notice::Player>* noticePlayers = rHud::Notice::View::GetPlayers(noticeView);
    const int noticeCount = NoticePlayers(_this, sf4e::Game::MementoFailure::restore);
    for (int playerIdx = 0; playerIdx < noticeCount; playerIdx++) {
        fHud::Notice::Player::RestoreFromAdditionalMemento(
            noticePlayers[playerIdx].obj,
            additional->playerNotices[playerIdx]
        );
    }

    Platform::GFxApp::RestoreFromAdditionalMemento(
        Dimps::Platform::GFxApp::staticMethods.GetSingleton(),
        additional->gfxApp,
        actions
    );

    Dimps::Eva::TaskCore* updateCore = (_this->*rSystem::publicMethods.GetTaskCore)(System::TCI_UPDATE);
    Eva::TaskCore::RestoreFromAdditionalMemento(updateCore, additional->updateCore, tasks);

    // Now that the task core is restored, update all the handles.
    CameraUnit* cam = (CameraUnit*)(_this->*rSystem::publicMethods.GetUnitByIndex)(U_CAMERA);
    PauseUnit* pause = (PauseUnit*)(_this->*rSystem::publicMethods.GetUnitByIndex)(U_PAUSE);
    *PauseUnit::GetPauseTask(pause) = nullptr;
    *CameraUnit::GetCamShakeTask(cam) = nullptr;
    *rHud::Announce::Unit::GetHudAnnounceUpdateTask(announce) = nullptr;
    *rHud::Cockpit::Unit::GetHudCockpitUpdateTask(*HudUnit::GetCockpit(hud)) = nullptr;
    if (*HudUnit::GetContinue(hud)) {
        *rHud::Continue::Unit::GetHudContinueUpdateTask(*HudUnit::GetContinue(hud)) = nullptr;
    }
    *rHud::Cursor::Unit::GetHudCursorUpdateTask(*HudUnit::GetCursor(hud)) = nullptr;
    *rHud::Notice::Unit::GetHudNoticeUpdateTask(*HudUnit::GetNotice(hud)) = nullptr;
    if (*HudUnit::GetResult(hud)) {
        *rHud::Result::Unit::GetHudResultUpdateTask(*HudUnit::GetResult(hud)) = nullptr;
    }
    if (*HudUnit::GetSubtitle(hud)) {
        *rHud::Subtitle::Unit::GetHudSubtitleUpdateTask(*HudUnit::GetSubtitle(hud)) = nullptr;
    }
    if (*HudUnit::GetTraining(hud)) {
        *rHud::Training::Unit::GetHudTrainingUpdateTask(*HudUnit::GetTraining(hud)) = nullptr;
    }

    Dimps::Eva::Task* cursor;
    for (
        cursor = Dimps::Eva::TaskCore::GetTaskHead(updateCore);
        cursor != nullptr;
        cursor = *Dimps::Eva::Task::GetNext(cursor)
    ) {
        char* name = (updateCore->*Dimps::Eva::TaskCore::publicMethods.GetTaskName)(&cursor);
        if (strcmp(name, "PAUSE") == 0) {
            *PauseUnit::GetPauseTask(pause) = cursor;
        } else if (strcmp(name, "CAM SHAKE") == 0) {
            *CameraUnit::GetCamShakeTask(cam) = cursor;
        }
        else if (strcmp(name, "HUD ANNOUNCE") == 0) {
            *rHud::Announce::Unit::GetHudAnnounceUpdateTask(announce) = cursor;
        }
        else if (strcmp(name, "HUD COCKPIT") == 0) {
            *rHud::Cockpit::Unit::GetHudCockpitUpdateTask(*HudUnit::GetCockpit(hud)) = cursor;
        }
        else if (strcmp(name, "HUD CONTINUE") == 0) {
            *rHud::Continue::Unit::GetHudContinueUpdateTask(*HudUnit::GetContinue(hud)) = cursor;
        }
        else if (strcmp(name, "HUD CURSOR") == 0) {
            *rHud::Cursor::Unit::GetHudCursorUpdateTask(*HudUnit::GetCursor(hud)) = cursor;
        }
        else if (strcmp(name, "HUD NOTICE") == 0) {
            *rHud::Notice::Unit::GetHudNoticeUpdateTask(*HudUnit::GetNotice(hud)) = cursor;
        }
        else if (strcmp(name, "HUD RESULT") == 0) {
            *rHud::Result::Unit::GetHudResultUpdateTask(*HudUnit::GetResult(hud)) = cursor;
        }
        else if (strcmp(name, "HUD SUBTITLE") == 0) {
            *rHud::Subtitle::Unit::GetHudSubtitleUpdateTask(*HudUnit::GetSubtitle(hud)) = cursor;
        }
        else if (strcmp(name, "HUD TRAINING") == 0) {
            if (*HudUnit::GetTraining(hud)) {
                *rHud::Training::Unit::GetHudTrainingUpdateTask(*HudUnit::GetTraining(hud)) = cursor;
            }
        }
    }

    const int result = (this->*rSystem::mementoableMethods.RestoreFromMemento)(m, id);
    return result;
}

namespace {
// Sums the memento work of each unit group across one Record/RestoreAll pass
// and records one sample per group, so a character whose effects are costly
// shows up as a larger effect/VFX share. Reads no clock when diagnostics are
// off.
class MementoUnitTimer {
public:
    enum Group { CHARA = 0, EFFECT, VFX, OTHER, GROUP_COUNT };
    explicit MementoUnitTimer(const int* ops) : ops_(ops), timed_(diag::Enabled()) {}
    ~MementoUnitTimer() {
        if (!timed_) return;
        for (int group = 0; group < GROUP_COUNT; group++) {
            diag::G().RecordOp(ops_[group], ms_[group]);
        }
    }
    template <class Call> void Time(Group group, Call&& call) {
        if (!timed_) {
            call();
            return;
        }
        const double t0 = diag::NowMs();
        call();
        ms_[group] += diag::NowMs() - t0;
    }
private:
    MementoUnitTimer(const MementoUnitTimer&) = delete;
    MementoUnitTimer& operator=(const MementoUnitTimer&) = delete;
    const int* ops_;
    bool timed_;
    double ms_[GROUP_COUNT] = {};
};

const int kRecordOps[MementoUnitTimer::GROUP_COUNT] = {
    diag::OP_RECORD_CHARA, diag::OP_RECORD_EFFECT, diag::OP_RECORD_VFX, diag::OP_RECORD_OTHER
};
const int kRestoreOps[MementoUnitTimer::GROUP_COUNT] = {
    diag::OP_RESTORE_CHARA, diag::OP_RESTORE_EFFECT, diag::OP_RESTORE_VFX, diag::OP_RESTORE_OTHER
};
}

// A unit whose restore is refused sets MementoFailure::restore, and the units
// after it still restore: the engine's chain has no way to stop part way, and
// a battle with some units restored is not playable either way. A System
// memento refused by PlaceTail restores nothing of its own, so the characters
// and the rest come back over a System left at the abandoned frame. That is
// safe only because no battle plays on from a failed restore. CopyIntoPlace
// is the only Ember path here: SaveState::Load reports the flag through its
// [[nodiscard]] result, and every caller ends the battle on false (the GGPO
// load callback aborts the match; replay snapshots, takeover, the training
// checkpoint and the developer extended load leave the battle; the rollback
// stress counts a divergence and replays nothing), and the legacy round-trip
// release leaves the battle itself. A new caller must do the same. The
// developer overlay's memento requests call this directly and keep the
// engine's own behaviour (sf4e__Game.hxx).
void fSystem::RestoreAllFromInternalMementos(rSystem* system, rKey::MementoID * id) {
    void* (rSystem:: * GetUnitByIndex)(unsigned int) = rSystem::publicMethods.GetUnitByIndex;
    CharaUnit* charaUnit = (CharaUnit*)(system->*GetUnitByIndex)(rSystem::U_CHARA);
    MementoUnitTimer timer(kRestoreOps);

    timer.Time(MementoUnitTimer::OTHER, [&] {
        (system->*rSystem::publicMethods.RestoreFromInternalMementoKey)(id);
    });
    timer.Time(MementoUnitTimer::CHARA, [&] {
        (charaUnit->*CharaUnit::publicMethods.RestoreFromInternalMementoKey)(id);
    });
    timer.Time(MementoUnitTimer::EFFECT, [&] {
        (
            ((EffectUnit*)(system->*GetUnitByIndex)(rSystem::U_EFFECT))->*
            EffectUnit::publicMethods.RestoreFromInternalMementoKey
            )(id);
    });
    timer.Time(MementoUnitTimer::VFX, [&] {
        (
            ((VfxUnit*)(system->*GetUnitByIndex)(rSystem::U_VFX))->*
            VfxUnit::publicMethods.RestoreFromInternalMementoKey
            )(id);
    });

    timer.Time(MementoUnitTimer::OTHER, [&] {
        (
            ((CommandUnit*)(system->*GetUnitByIndex)(rSystem::U_COMMAND))->*
            CommandUnit::publicMethods.RestoreFromInternalMementoKey
            )(id);

        (
            ((HudUnit*)(system->*GetUnitByIndex)(rSystem::U_HUD))->*
            HudUnit::publicMethods.RestoreFromInternalMementoKey
            )(id);

        (
            ((CameraUnit*)(system->*GetUnitByIndex)(rSystem::U_CAMERA))->*
            CameraUnit::publicMethods.RestoreFromInternalMementoKey
            )(id);

        (
            TrainingManager::staticMethods.GetSingleton()->*
            TrainingManager::publicMethods.RestoreFromInternalMementoKey
            )(id);
    });

    timer.Time(MementoUnitTimer::CHARA, [&] {
        CharaActor::staticMethods.ResetAfterMemento((charaUnit->*CharaUnit::publicMethods.GetActorByIndex)(0));
        CharaActor::staticMethods.ResetAfterMemento((charaUnit->*CharaUnit::publicMethods.GetActorByIndex)(1));
    });

    // Intentionally omit the reset of the Network unit. All in-game inputs
    // are passed into and read back out of the network unit, regardless
    // of whether or not the match is local or network. The network unit's
    // reset is used to zero the inputs of the first frame after a memento
    // is loaded in training mode, for no real practical reason.
}

// The battle's own key with an object but no metadata would be written
// through null by the record below (common/MementoGuards.hxx). What leaves it
// that way is not known yet, so say what the key held before emptying it.
static void RepairSystemMementoKey(rSystem* system) {
    rKey* key = rSystem::GetMementoKey(system);
    const rKey before = *key;
    const auto repair = sf4e::memento::RepairUnrecordableKey(*key);
    if (repair == sf4e::memento::KeyRepair::None) return;
    static unsigned noted = 0;
    if (noted >= 8) return;
    ++noted;
    spdlog::error("System memento: the battle's key names its object but no metadata (object={} count={} payload={} size={} next={} tracked={}); "
        "emptied so the record starts it again{}",
        before.mementoableObject, before.numMementos, before.mementos, before.sizeAllocated, before.nextMementoIndex,
        fKey::trackedKeys.count(key) != 0,
        repair == sf4e::memento::KeyRepair::ResetLeavingPayload ? ", leaving its payload behind" : "");
}

void fSystem::RecordAllToInternalMementos(rSystem* system, GameMementoKey::MementoID* id) {
    // This method exists entirely to work around the check that actors are
    // movable before the training mode mementos are saveable. This could be
    // replaced just by no-oping the `jz` instruction at 0x5d7fa0, but this
    // is probably more legible.
    void* (rSystem:: * GetUnitByIndex)(unsigned int) = rSystem::publicMethods.GetUnitByIndex;
    RepairSystemMementoKey(system);
    // The record initializes an empty key and writes into it without checking
    // the allocation, and allocate (0x52FD40) leaves the key empty when malloc
    // fails. So initialize it here, and fail the save when that failed.
    // The pass counts the live battle once, and a key whose slot cannot hold
    // that count is initialized again; Initialize releases the old payload
    // first. Only a key that was not emptied by a save holds one: the legacy
    // release leaves the live keys its scratch save's payloads, and the
    // developer record writes into the live keys.
    rKey* key = rSystem::GetMementoKey(system);
    const RecordPass pass(system);
    if (!pass.reusedPayload)
        reinterpret_cast<fKey*>(key)->Initialize(rSystem::ToMementoable(system), 1);
    if (!key->metadata) {
        static unsigned noted = 0;
        if (noted++ < 8) {
            MEMORYSTATUSEX memory = {sizeof memory};
            GlobalMemoryStatusEx(&memory);
            spdlog::error("System memento: malloc of {} bytes failed (commit_free={}MB commit_limit={}MB virtual_free={}MB)",
                key->sizeAllocated, memory.ullAvailPageFile >> 20, memory.ullTotalPageFile >> 20, memory.ullAvailVirtual >> 20);
        }
        sf4e::Game::MementoFailure::record = true;
        return;
    }
    MementoUnitTimer timer(kRecordOps);
    timer.Time(MementoUnitTimer::OTHER, [&] {
        (system->*rSystem::publicMethods.RecordToInternalMementoKey)(id);
    });

    timer.Time(MementoUnitTimer::CHARA, [&] {
        (
            ((CharaUnit*)(system->*GetUnitByIndex)(rSystem::U_CHARA))->*
            CharaUnit::publicMethods.RecordToInternalMementoKey
            )(id);
    });

    timer.Time(MementoUnitTimer::EFFECT, [&] {
        (
            ((EffectUnit*)(system->*GetUnitByIndex)(rSystem::U_EFFECT))->*
            EffectUnit::publicMethods.RecordToInternalMementoKey
            )(id);
    });

    timer.Time(MementoUnitTimer::VFX, [&] {
        (
            ((VfxUnit*)(system->*GetUnitByIndex)(rSystem::U_VFX))->*
            VfxUnit::publicMethods.RecordToInternalMementoKey
            )(id);
    });

    timer.Time(MementoUnitTimer::OTHER, [&] {
        (
            ((CommandUnit*)(system->*GetUnitByIndex)(rSystem::U_COMMAND))->*
            CommandUnit::publicMethods.RecordToInternalMementoKey
            )(id);

        (
            ((HudUnit*)(system->*GetUnitByIndex)(rSystem::U_HUD))->*
            HudUnit::publicMethods.RecordToInternalMementoKey
            )(id);

        (
            ((CameraUnit*)(system->*GetUnitByIndex)(rSystem::U_CAMERA))->*
            CameraUnit::publicMethods.RecordToInternalMementoKey
            )(id);

        (
            TrainingManager::staticMethods.GetSingleton()->*
            TrainingManager::publicMethods.RecordToInternalMementoKey
            )(id);
    });
}
