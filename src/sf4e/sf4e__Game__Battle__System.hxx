#pragma once
#include <cstddef>
#include <utility>
#include <vector>


#include <ggponet.h>

#include "../Dimps/Dimps__Game.hxx"
#include "../Dimps/Dimps__Game__Battle.hxx"
#include "../Dimps/Dimps__Game__Battle__System.hxx"
#include "../Dimps/Dimps__Math.hxx"

#include "../common/sf4e__GgpoGate.hxx"
#include "../common/NoticeSeverity.hxx"
#include "../common/ConfirmedCheckpoint.hxx"
#include "../common/MementoGuards.hxx"
#include "../common/MementoTail.hxx"
#include "../common/GgpoTimeline.hxx"
#include "../common/MatchResult.hxx"
#include "../common/MatchTelemetry.hxx"
#include "../common/ReusableRecords.hxx"
#include "../common/RoomLimits.hxx"
#include "../common/SpectatorPolicy.hxx"
#include "../common/sf4e__PacingController.hxx"
#include "../session/sf4e__SessionProtocol.hxx"

#include "sf4e__Platform.hxx"
#include "sf4e__Game__Battle.hxx"
#include "sf4e__Game__Battle__Hud.hxx"
#include "sf4e__Pad.hxx"

constexpr int NUM_SAVE_STATES = GGPO_MAX_PREDICTION_FRAMES + 2;

namespace sf4e {
	namespace Game {
		namespace Battle {
			using Dimps::Game::GameMementoKey;
			using Dimps::Math::FixedPoint;

			struct System : Dimps::Game::Battle::System
			{
				// The live GFx actions and update tasks, packed after the
				// additional memento: the System memento is the engine's
				// Memento, AdditionalMemento, then this tail, sized for the
				// live battle when its key is initialized (GetMementoSize).
				typedef sf4e::memento::PackedPair<Platform::GFxApp::ActionMemento, Eva::TaskCore::TaskEntry> MementoTail;

				typedef struct AdditionalMemento {
					int nFirstCharaToSimulate;
					DWORD skipRelatedFlags_0xd8c;
					DWORD simulationFlags;
					FixedPoint transitionProgress;
					FixedPoint transitionSpeed;
					int transitionType;

					Dimps::Game::Battle::Network::Unit network;
					Hud::Announce::Unit::AdditionalMemento announce;
					Hud::Notice::Player::AdditionalMemento playerNotices[2];
					Platform::GFxApp::AdditionalMemento gfxApp;
					Eva::TaskCore::AdditionalMemento updateCore;
					// The counts the tail was laid out for.
					MementoTail tail;
				} AdditionalMemento;

				struct PlayerConnectionInfo {
					GGPOPlayerType       type;
					GGPOPlayerHandle     handle;
				};

				static bool bHaltAfterNext;
				static bool bUpdateAllowed;

				// Explicit gate model (Phase 2). Tracks session phase,
				// connection warnings, prediction stalls and who owns the
				// native battle. bUpdateAllowed carries only the manual or
				// developer pause; nothing in the session lifecycle writes it.
				static sf4e::gate::GgpoGateModel simGate;

				// The one central answer to "may the next deterministic
				// frame advance?". Connection warnings and prediction
				// stalls intentionally do not gate here.
				static bool MayAdvanceDeterministicFrame();

				// Time-sync pacing: rift samples (or, in coarse mode, the
				// timesync event) set a bounded correction; StepPacing repays
				// it in small slices through the frame limiter.
				static sf4e::pacing::PacingController pacer;
				static int nExtraFramesToSimulate;
				static int nNextBattleStartFlowTarget;
				// Each fighter's Rematch over the WIN in the frame being played
				// (bit 0 P1, bit 1 P2), from GGPO's inputs; and how many games
				// this battle restarted in place because both chose it.
				static unsigned rematchChoices;
				static void TakeRematchChoices(sf4e::Pad::System::Inputs inputs[2]);
				// A result waits over the WIN for the rematch that may follow it in place.
				static bool ResultHeld();
				// The confirmed result of the game whose WIN this battle shows,
				// held or reported; Abort before it and once the next game is on.
				static sf4e::room::MatchResult GameResult();
				// Games of this battle that went on to a rematch in place, once confirmed.
				static unsigned GamesPlayedInPlace();
				static int nRandomizeLocalInputsEveryXFramesInGGPO;

				static bool extendedLoadRequest;
				static bool extendedSaveRequest;
				static Dimps::Game::GameMementoKey::MementoID mementoLoadRequest;
				static Dimps::Game::GameMementoKey::MementoID mementoSaveRequest;

				static void Install();
				static void RestoreAllFromInternalMementos(Dimps::Game::Battle::System* system, GameMementoKey::MementoID* id);
				static void RecordAllToInternalMementos(Dimps::Game::Battle::System* system, GameMementoKey::MementoID* id);

				int GetMementoSize();
				int RecordToMemento(Memento* memento, GameMementoKey::MementoID* id);
				int RestoreFromMemento(Memento* memento, GameMementoKey::MementoID* id);

				void BattleUpdate();
				void CloseBattle();
				static void OnBattleFlow_BattleStart(System* s);
				void SysMain_HandleTrainingModeFeatures();
				void SysMain_UpdatePauseState();
				int GetGameMode();

				// Canonical semantic hashes (desync detection v2). One
				// overall hash plus subsystem hashes for mismatch
				// classification. Computed only from stable semantic
				// values via the canonical encoder; never from raw
				// struct bytes, pointers, or padding.
				struct SemanticHashes {
					uint64_t overall = 0;
					uint64_t flow = 0;
					uint64_t chara[2] = { 0, 0 };
				};

				// One character's hashed values, in hash order, as the raw
				// 32-bit words the encoder consumes: floats by bit pattern,
				// fixed-point as integral << 16 | fractional.
				struct CharaSemantics {
					static constexpr int kFields = 26;
					static constexpr int kAction = 20;
					static const char* const kFieldNames[kFields];
					uint32_t v[kFields] = {};
				};

				struct SaveState {
					bool used = false;

					// Whether the match goes on without this state (a replay's
					// snapshot) or ends with it (netplay's slots). A failed check
					// about only optional states raises no abort.
					sf4e::memento::Stake stake = sf4e::memento::Stake::Match;

					// Whether this state still owns the memento payloads
					// referenced by `keys`. `Save` transfers ownership in (it
					// zeroes the live key afterwards), so a payload is
					// reachable only through `keys` until something hands it
					// back. `FreeByRoundTrip` restores the live keys from its
					// scratch copy and must then drop that copy's claim WITHOUT
					// calling the engine's ClearKey, or it frees the payloads
					// out from under the keys that just took them back. The
					// swap release clears the payloads itself and then drops
					// the claim the same way. See fSystem::SaveState::Free.
					bool ownsKeys = true;
					bool keyFailure = false;
					// Payload claims this state holds in the memento guard's
					// ownership table (sf4e::memento::PayloadOwners).
					size_t guardClaims = 0;

					// Frame identity (v2). simulationFrame is the engine
					// frames-simulated count; ggpoFrame is GGPO's frame
					// argument to the save callback. Reset on slot reuse.
					int simulationFrame = -1;
					int ggpoFrame = -1;
					std::vector<std::pair<GameMementoKey*, GameMementoKey>> keys;
					// Flat, capacity-retaining records of the sound state. A
					// save runs once per simulated and once per re-simulated
					// frame, so these must not allocate per save. Entries are
					// appended in shadowManagerMap order and looked up by a
					// linear scan on restore; an adapter or manager that was
					// not recorded is left untouched (never zeroed). Each
					// manager record holds two vectors of its own, so those
					// records are reused rather than cleared (ledger A-003).
					std::vector<std::pair<
						Dimps::Game::Battle::Sound::SoundPlayerManager::CriPlayerAdapter*,
						Sound::SoundPlayerManager::DeferredSoundRequest
					>> criPlayerState;
					ReusableRecords<std::pair<
						Dimps::Game::Battle::Sound::SoundPlayerManager*,
						Platform::SoundObjectPool<4>::SaveState
					>> managerState;

					// The ten battle-flow globals, two contiguous engine blocks
					// (0x664994..0x6649A3 and 0x6A9254..0x6A926B), listed once:
					// Save captures them, CopyIntoPlace restores them and Clear
					// zeroes them.
					struct BattleFlowGlobals {
						DWORD CurrentBattleFlow = 0;
						DWORD PreviousBattleFlow = 0;
						DWORD CurrentBattleFlowSubstate = 0;
						DWORD PreviousBattleFlowSubstate = 0;
						FixedPoint CurrentBattleFlowFrame = { 0, 0 };
						FixedPoint CurrentBattleFlowSubstateFrame = { 0, 0 };
						FixedPoint PreviousBattleFlowFrame = { 0, 0 };
						FixedPoint PreviousBattleFlowSubstateFrame = { 0, 0 };
						void (*BattleFlowSubstateCallable_aa9258)(Dimps::Game::Battle::System * s) = nullptr;
						void (*BattleFlowCallback_CallEveryFrame_aa9254)(Dimps::Game::Battle::System * s) = nullptr;

						// Reads the live globals.
						static BattleFlowGlobals Capture();
						// Writes these values into the live globals.
						void Restore() const;
					};

					struct GlobalData {
						BattleFlowGlobals flow;

						Dimps::Game::Battle::GameManager gameManager = { 0 };
						sf4e::replay::Snapshot replayRecorder = {};
					};
					GlobalData d;

					SaveState();

					// Copying would duplicate the `keys` ownership records
					// and hand two objects a claim on the same memento
					// payloads, the exact aliasing this type exists to
					// prevent. Slots are referenced by pointer everywhere.
					SaveState(const SaveState&) = delete;
					SaveState& operator=(const SaveState&) = delete;

					// Releases a state's memento payloads without changing
					// the live game. Swap-and-clear by default; see
					// docs/design/SAVESTATE_FREE.md.
					static void Free(SaveState* dst);
					// The v0.8.5 release (install victim, clear, restore live),
					// selected with SF4E_LEGACY_SAVESTATE_FREE=1.
					static void FreeByRoundTrip(SaveState* dst);
					// False when the engine held state the memento cannot
					// represent (ledger A-001). A failed Save has already
					// released dst, so no caller can publish or load a
					// partial snapshot. A failed Load has restored what it
					// could; the caller must abandon the timeline.
					[[nodiscard]] static bool Save(SaveState* dst, bool temporary = false);
					[[nodiscard]] static bool Load(SaveState* src);
					// For a state kept longer than a rollback's few frames (the
					// training lab's checkpoint). A sound counts as live until
					// something stops it, so a voice that ended by itself is still
					// recorded as playing; loading the state after its player went
					// to another sound would start it again from the beginning.
					// This marks the recorded sounds no real player is still
					// playing as over. Rollback states must not be passed here: a
					// sound that ended a frame ago may be one the corrected
					// timeline never starts.
					static void ForgetFinishedSounds(SaveState* state);

					// Returns a slot to the clean, unowned, unused state
					// without touching engine memento data. Only safe when
					// the payloads are known to be owned elsewhere (or gone,
					// as after a battle teardown); otherwise use Free.
					static void Reclaim(SaveState* victim, const char* reason, int slotIndex);
				};

				struct StateSnapshotMeta {
					bool sent;
					bool confirmed;
				};

				static void CaptureSnapshot(Dimps::Game::Battle::System* src);
				static std::map<int, std::pair<SessionProtocol::StateSnapshot, StateSnapshotMeta>> snapshotMap;

				// Desync detection v2: a bounded ring of per-frame hash
				// checkpoints captured every HASH_CHECKPOINT_INTERVAL
				// frames. `frameIdx` is the non-wrapping GGPO state frame, not
				// the signed 16-bit engine counter. Entries are exchanged only
				// after GGPO confirms all inputs contributing to the captured
				// state. The legacy snapshot system above stays fully operational
				// alongside.
				struct HashCheckpoint {
					int frameIdx = -1;
					int ggpoStateFrame = -1;
					int engineFrame = -1;
					unsigned flow = 0;
					unsigned substate = 0;
					bool valid = false;
					bool sent = false;
					SemanticHashes hashes;
				};
				static const int NUM_HASH_CHECKPOINTS = sf4e::statehash::CheckpointRingSize;
				static const int HASH_CHECKPOINT_INTERVAL = sf4e::statehash::CheckpointInterval;
				static HashCheckpoint hashCheckpoints[NUM_HASH_CHECKPOINTS];
				static SemanticHashes ComputeSemanticHashes(Dimps::Game::Battle::System* src);
				// The same hashes from both fighters' values already read.
				static SemanticHashes ComputeSemanticHashes(Dimps::Game::Battle::System* src, const CharaSemantics chara[2]);
				static CharaSemantics CaptureCharaSemantics(Dimps::Game::Battle::System* src, int side);
				// After every simulated and re-simulated frame, before
				// ggpo_advance_frame saves it: GGPO may poll there and roll
				// back, and the frames it re-simulates replace this sample.
				// One read of the fighters gives the frame's trace row
				// (inputs: what the frame played) and, on cadence frames, its
				// hash checkpoint, both under the state frame it reaches.
				static void CaptureSimulatedFrame(Dimps::Game::Battle::System* src, const sf4e::Pad::System::Inputs inputs[2]);
				// The traced frames from the checkpoint before frameIdx up to
				// it, logged on the battle's first v2 mismatch only.
				static void LogFrameTrace(int frameIdx);
				// The frame meter's sample of the frame just played. show: off
				// inside a rollback, where nothing new is confirmed.
				static void CaptureMeterSample(Dimps::Game::Battle::System* src, bool show);
				// The one frame step every pass that plays given inputs runs:
				// the played frame, a rollback's re-simulated frame, an
				// orphaned battle and the rollback stress harness. Both pads
				// read the inputs as playback for this engine update only; the
				// pure-sound state is synced first when syncSoundBeforeStep
				// (the played frame and the orphan, never a re-simulated frame
				// nor the stress harness); then the undetoured engine update
				// runs. Playback mode is off again when it returns.
				static void StepEngine(Dimps::Game::Battle::System* src, const sf4e::Pad::System::Inputs inputs[2], bool syncSoundBeforeStep);
				// A frame of the present, or one GGPO re-simulates inside a
				// rollback (ggpo_advance_frame_callback). Only diagnostics
				// timing and the pre-step sound sync differ between them.
				enum class FramePass { Live, Resim };
				// ggpo_synchronize_input and its diagnostics record, nothing
				// else: the caller classifies the code, drains, aborts or ends
				// a spectator stream, then notes the disconnect flags.
				static GGPOErrorCode ReadGgpoInputs(sf4e::Pad::System::Inputs inputs[2], int* disconnectFlags, FramePass pass);
				// A frame on GGPO's synchronized inputs, once the caller's
				// policy accepted them: strips the reserved bits from both
				// sides, StepEngine, samples the frame, then ggpo_advance_frame
				// saves it (and may poll and roll back over it). Returns the
				// advance result for the caller's policy. Never drains.
				static GGPOErrorCode SimulateGgpoFrame(Dimps::Game::Battle::System* src, sf4e::Pad::System::Inputs inputs[2], FramePass pass);
				static HashCheckpoint* FindHashCheckpoint(int frameIdx);
				static void ClearHashCheckpoints();
				static GGPOPlayerHandle localPlayerHandle;
				// The local side of the GGPO session. StartGGPO sets it where it
				// learns the local handle (None until then), StartSpectating where
				// it clears the handle, and RetireGgpoSession resets it. A session
				// concept only: the room seat (NetplayFacade's LocalIsSpectator,
				// UserApp::netplay->spectating) answers before and after a session.
				enum class SessionRole { None, Fighter, HostFighter, Spectator };
				static SessionRole sessionRole;
				// The session has a local fighter. Not so for a spectator, nor for a
				// fighter's session before StartGGPO has its local handle: what
				// `localPlayerHandle == GGPO_INVALID_HANDLE` answered. Read only
				// while a session is live or inside a callback.
				static bool LocalFighter() {
					return sessionRole == SessionRole::Fighter || sessionRole == SessionRole::HostFighter;
				}
				// P1 holds a closed battle's session open to drain its spectator
				// streams (NetplayFacade::NotifyMatchEnded). A flag on top of
				// PHASE_BATTLE_CLOSING, not a phase: free_buffer and the memento
				// guards still see that phase during the drain. Cleared when the
				// session is retired, and by CancelDeferredGgpoClose and
				// ShutdownNetplay.
				static bool drainingSpectators;
				// Inside a fatal or draining session the callbacks touch no engine
				// state but keep GGPO's frame count moving: advance is still
				// called and save hands out the inert token.
				static bool CallbacksInert() { return simGate.fatalError || drainingSpectators; }
				// The GGPO frame of the state the engine holds (each save, and
				// a rollback's load), and the order a frame is simulated,
				// sampled and saved in.
				static sf4e::statehash::GgpoTimeline ggpoTimeline;
				static PlayerConnectionInfo players[room::MaxMatchParticipants];
				static GGPOSession* ggpo;
				static SaveState saveStates[NUM_SAVE_STATES];

				// Logs savestate pool occupancy on teardown/startup paths so
				// the existing log files can localize pool corruption without
				// a crash dump.
				static void LogSaveSlotOccupancy(const char* label);

				static void RetireGgpoSession(const char* diagnosticsLabel);
				// Safe to call from anywhere, including GGPO callbacks: inside a
				// callback the abort is latched and completed by
				// DrainPendingAbort() once the top-level GGPO call returns, always
				// as an Error. A non-empty reason is logged (as an error only at
				// Error severity) and published after the session is retired,
				// with its severity's lifetime: an Error stays until a newer
				// notice replaces it or the next session starts, Info and Warning
				// expire on their own (NoticeSeverity). An empty reason ends
				// quietly. A spectator's session aborted for a Failure of its
				// own records a stream failure, whose lock release the room is
				// owed; one the player Left was already reported by the leave
				// itself, which ends the lock-in. A latched abort is a Failure.
				enum class AbortCause { Failure, Left };
				static void AbortGgpoMatch(const char* reason, NoticeSeverity severity = NoticeSeverity::Error,
					AbortCause cause = AbortCause::Failure);
				// Completes an abort latched inside a callback. Returns true
				// when a session was closed. Must be called after every
				// top-level GGPO API call that can run callbacks.
				static bool DrainPendingAbort();
				// Milliseconds until GGPO drops the interrupted peer, or -1
				// when no connection warning is active. HUD only.
				static int DisconnectCountdownMs();
				// `spectatorSyncDeadlineMs`: how long the fighters wait for a spectator to synchronize.
				// Both return false with the notice that says why in `failure`, and
				// abort nothing: the caller aborts once, with that notice. A session
				// that failed after it was created is still live until then.
				static bool StartGGPO(GGPOPlayer* players, int numPlayers, int port, int frameDelay,
					std::uint64_t spectatorSyncDeadlineMs, const char*& failure);
				static bool StartSpectating(unsigned short localport, int num_players, char* host_ip, unsigned short host_port,
					const char*& failure);
				// What both starts share, in one order (see the definition).
				static void BeginSession(const char* label, bool spectator);
				// A match steps the battle one frame at a time whatever the
				// player's FrameRate setting (BattleStep.hxx); the setting
				// comes back when the battle closes.
				static void FixBattleStepForMatch();
				static void RestoreBattleStep();
				static bool ggpo_on_event_callback(GGPOEvent* info);
				static bool ggpo_begin_game_callback(const char*);
				static unsigned RecentRollbackFrames();
				// Publishes a GGPO-confirmed native outcome if one is waiting.
				// Safe to call outside GGPO callbacks at any time.
				static void PollNativeMatchResult();
				// P1 drops a spectator that has not synchronized in time or has
				// fallen too far behind, and ends its link; a spectator client ends a stream that
				// never synchronized (SpectatorPolicy). Outside callbacks.
				static void PollSpectators();
				// Live spectator streams this client forwards inputs to. Only P1
				// has any, so this is also the test for owning spectator edges.
				static std::size_t SpectatorStreamCount();
				// Network stats of the remote fighter; false without one.
				static bool GetRemoteNetworkStats(GGPONetworkStats& stats);
				// Once per outer tick, outside callbacks: accounts for the
				// shift the frame limiter applied, samples the rift and
				// requests the next shift. Returns both for diagnostics.
				struct PacingTick { double requestedMs, appliedMs; };
				static PacingTick StepPacing();
				// Lifecycle reset of the pacer; drops any shift in flight.
				static void ResetPacing();
				// How long the room and control work of one frame took (NetplayFacade::TickRuntime),
				// kept for the netplay log while a session runs: roomWork=longest/slow.
				static void NoteRoomWork(double ms);
                static sf4e::MatchTelemetry matchTelemetry;
                static void PollMatchTelemetry();
                static bool ggpo_advance_frame_callback(int);
				static bool ggpo_load_game_state_callback(unsigned char*, int);
				static bool ggpo_save_game_state_callback(unsigned char** buffer, int* len, int* checksum, int);
				static void ggpo_free_buffer(void* buffer);
				static bool ggpo_log_game_state(char* filename, unsigned char* buffer, int);
			};
		}
	}
}
