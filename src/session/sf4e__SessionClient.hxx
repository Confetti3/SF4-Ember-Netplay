#pragma once

#include <algorithm>
#include <string>
#include <vector>
#include <deque>
#include <functional>
#include <map>
#include <optional>

#include <nlohmann/json.hpp>
#include "SessionTransport.hxx"

#include "sf4e__SessionProtocol.hxx"
#include "RoomModel.hxx"
#include "../common/SpectatorPolicy.hxx"

namespace sf4e {
	extern const int SESSION_CLIENT_MAX_MESSAGES_PER_POLL;

	class SessionClient
	{

	public:
		static bool bVerboseLogging;

		enum ErrorType {
			SCE_UNKNOWN,
			SCE_JOIN_REJECTED_HASH_INVALID,
			SCE_JOIN_REJECTED_LOBBY_FULL,
			SCE_JOIN_REJECTED_NAME_TAKEN,
			SCE_JOIN_REJECTED_REQUEST_INVALID,
		};

		struct Callbacks {
			void* data;
			void (*OnError)(ErrorType errorType, SessionClient* const client, const Callbacks& callbacks);
			void (*OnReady)(SessionClient* const client, const Callbacks& callbacks);
			void (*OnBattleSynced)(SessionClient* const client, const Callbacks& callbacks);
			void (*OnRoomSnapshot)(SessionClient* const client, const room::Snapshot& snapshot, const Callbacks& callbacks);
			void (*OnRoomEvent)(SessionClient* const client, const room::Event& event, const Callbacks& callbacks);
		};

		using Clock = std::function<std::uint64_t()>;
		SessionClient(
			const Callbacks& callbacks,
			std::string sidecarHash,
			uint16_t ggpoPort,
			std::string& name,
			Clock clock = {}
		);
		~SessionClient();

		int Connect(std::unique_ptr<session::ClientTransport> transport,
			bool snapshotsEnabled = true, bool sendHello = true);
		std::string ServerAddress() const;
		void Disconnect();
		int Step();
		void PrepareForCallbacks();
		bool IsConnected() const { return _connected; }
		// Why the host refused this connection's join, if it did. A refusal is
		// an answer, not a lost connection.
		std::optional<ErrorType> JoinRejection() const { return _joinRejection; }
		// Catalog key for the player-facing reason a host refused a join. A
		// refusal for another build cannot say which build is older, but a PC
		// that knows of an update (`updateAvailable`) is the older one.
		static const char* JoinRejectionKey(ErrorType type, bool updateAvailable = false);
		// The same for a join of a public room, whose host's refusals read differently.
		static const char* PublicJoinRejectionKey(ErrorType type, bool updateAvailable = false);
		void RequireMatchAuthorization() { _matchAuthorizationRequired = true; }
		bool TakeGameplayMessage(nlohmann::json& message);
		void NotifyAuthorizedReady() { if (_callbacks.OnReady) _callbacks.OnReady(this, _callbacks); }
		const room::Snapshot& GetRoomSnapshot() const { return _roomSnapshot; }
		// The one choice of how long a game's spectators have to synchronize: P1
		// waits this long for them, and a spectator away from the main menu gives
		// up its entry after it. Shorter at a tournament match's bound table.
		std::uint64_t SpectatorSyncDeadlineMs() const { return SpectatorPolicy::SyncDeadlineFor(_roomSnapshot.tournament.Active()); }
		// Monotonic milliseconds when the room snapshot last arrived; members' idle
		// times count on from it.
		std::uint64_t RoomSnapshotReceivedMs() const { return _roomSnapshotReceivedMs; }
		// Changes with every whole replacement of the room snapshot, the only way it
		// changes, and is never repeated by any client in this process (0 is the
		// empty room a client starts with). Readers that keep something derived from
		// the room rebuild it when this moves.
		std::uint64_t RoomSnapshotSequence() const { return _roomSnapshotSequence; }
		// Menu readiness uses live room authority, not the immutable projection
		// retained by native gameplay while the previous match drains.
		bool LocalSelectionLocked(int slot) const;
		session::SendResult SendRoomAction(room::Action action, std::uint64_t* actionId = nullptr);
		// Retry only a previously allocated RecordResult action ID. The caller
		// retains the first queued revision fields so the control bytes remain
		// identical and exact retries can be coalesced safely.
		session::SendResult RetryRoomResult(room::Action action, std::uint64_t actionId);
		// MatchFinished uses the same bounded exact-retry contract as RecordResult,
		// but remains a separately typed API so unrelated room actions cannot reuse
		// an old action ID.
		session::SendResult RetryMatchFinished(room::Action action, std::uint64_t actionId);
		// Queue the authenticated terminal receipt acknowledgement only after the
		// native owner has reached Idle and the local profile outcome is durable.
		// The queue is retried by Step() and remains live until the server accepts
		// the exact room/table/generation action.
		session::SendResult AcknowledgeTerminal(std::uint8_t table, std::uint64_t generation);
		struct ActionReply { std::uint64_t actionId=0; bool accepted=false; room::RejectReason reason=room::RejectReason::None;
			room::ActionKind kind=room::ActionKind::Queue; bool kindKnown=false;
			// A later press for the same table replaced this one; its outcome is stale.
			bool superseded=false; };
        bool TakeActionReply(ActionReply& reply);
        void SetSelectedDelay(unsigned delay) { _selectedDelay=static_cast<std::uint8_t>((std::min)(delay,static_cast<unsigned>(MaximumInputDelay))); }
        void SetSelectedLowerLag(bool on) { _selectedLowerLag=on; }
        // The least delay Ready asks the opponent to play at, or Safe; anything else is Safe.
        void SetSelectedOpponentDelay(int delay) {
            _selectedOpponentDelay=static_cast<std::int8_t>(delay>=MinimumInputDelay&&delay<=MaximumInputDelay?delay:SafeOpponentDelayChoice); }
		void RequireCustomRooms() { _customRoomsRequired = true; }
		// Set before the hello/join exchange; profile editing is offline-only.
		void SetProfileMain(int fighter) { _profile.mainFighter = fighter >= 0 && fighter < 44 ? fighter : -1; }
		void SetProfileLink(NetworkLink link) { _profile.link = link; }
		void SetProfileNat(NatClass nat) { _profile.nat = nat; }
		// None sends no profile at all.
		void SetProfileSteam(const SteamId& id) { _profile.steamId = id; }
		// None sends no country.
		void SetProfileCountry(const CountryCode& country) { _profile.country = country; }
		void SetProfileArea(Area area) { _profile.area = area; }
		// The join watches a tournament match, which admits only its named watchers.
		void SetProfileObserver(bool observer) { _profile.observer = observer; }
		const std::string& RoomError() const { return _roomError; }
		bool TakeRoomEvent(room::Event& event);
		// Release the room-table projection after the native match owner has
		// retired GGPO and the match coordinator has reached Idle. This is
		// idempotent so the game-thread owner can call it on every tick.
		bool ReleaseRoomProjection();
		// Freeze the selected room-table projection at the native match grant
		// boundary. The gameplay message path does this for the first grant; the
		// coordinator also calls it after accepting a queued grant that arrived
		// while the previous match was ending.
		void FreezeRoomProjection() { _projectionFrozen = true; }
		// Apply the buffered projection belonging to this exact room-wide
		// generation while frozen so the grant can validate its native roster.
		bool ApplyPendingRoomProjection(std::uint64_t generation);

		// Lobby data
		std::string _name;
		SessionProtocol::LobbyData _lobbyData;
		SessionProtocol::MatchData _matchData;
		int64_t _outstandingReadyRequestNumber = -1;
		bool _snapshotsEnabled = false;

		session::SendResult Lobby_Ready();
		session::SendResult Lobby_ReportResults(int loserSide);

		session::SendResult Lobby_SetSettings(
			bool editionSelect,
			int roundCount,
			Dimps::Math::FixedPoint roundTime
		);

		session::SendResult PreBattle_SetEnv(uint32_t rngSeed);
		session::SendResult PreBattle_SetChara(const Dimps::GameEvents::VsMode::ConfirmedCharaConditions& chara);
		session::SendResult PreBattle_SetStage(int32_t stageID);

		session::SendResult Battle_Loaded();

		// Public for testing
		session::SendResult Send(nlohmann::json& msg, int64_t* outMessageNum);
		// Send, logging a refused send as "Client: could not <what>!".
		session::SendResult SendLogged(nlohmann::json& msg, const char* what, int64_t* outMessageNum = nullptr);

		// Connection related data - public for testing
		std::string _sidecarHash;
		uint16_t _ggpoPort;

		std::map<int, SessionProtocol::StateSnapshot> pendingRemoteSnapshots;
		// Desync v2: remote hash checkpoints received before this client
		// simulated (or aged) the same frame. Bounded; see Step().
		std::map<int, SessionProtocol::BattleHashV2> pendingRemoteHashes;
		SessionProtocol::ConnectionID _cid;

		// True when this client occupies one of the two player slots of the
		// current lobby. Spectator hash mismatches are diagnostics only.
		bool IsLocalPlayer() const;
		// Ends the fight after a confirmed divergence and notifies the player.
		// A local spectator is never allowed to end the players' fight.
		void TerminateOnDesync(const char* stage, int frameIdx);
	private:

		// Connection related data
		Callbacks _callbacks;
		Clock _nowMs;
		bool _connected = false;
		std::unique_ptr<session::ClientTransport> _transport;
		bool _helloPending = false;
		// Polls aren't frames. Only local backpressure merits a short retry;
		// neither a missing reply nor a hard send error should flood the room.
		struct RequestRetry {
			std::uint64_t dueMs = 0;
			std::uint64_t waitMs = 500;
			void Sent(std::uint64_t now, session::SendResult result) {
				constexpr std::uint64_t UnsentMs = 100, MaxWaitMs = 2000;
				if (result == session::SendResult::QueueFull || result == session::SendResult::NotConnected) {
					dueMs = now + UnsentMs;
					return;
				}
				dueMs = now + waitMs;
				waitMs = (std::min)(waitMs * 2, MaxWaitMs);
			}
		};
		std::optional<RequestRetry> _pendingJoin;
		std::optional<ErrorType> _joinRejection;
		bool _matchAuthorizationRequired = false;
		std::deque<nlohmann::json> _gameplayMessages;
		std::deque<room::Event> _roomEvents;
		struct PendingTerminalAck {
			std::uint8_t table = 0;
			std::uint64_t generation = 0;
			std::uint64_t roomEpoch = 0;
			RequestRetry retry;
			std::uint64_t actionId = 0;
			room::MemberId member = 0;
			std::uint64_t incarnation = 0;
			// A later authenticated projection may confirm a lost action reply,
			// but only after this exact recipient/generation was observed pending.
			std::uint64_t observedPendingRevision = 0;
			// WrongGeneration replies so far; the ack is dropped after three.
			unsigned rejections = 0;
		};
		std::deque<PendingTerminalAck> _pendingTerminalAcks;
		room::Snapshot _roomSnapshot;
		std::uint64_t _roomSnapshotReceivedMs = 0;
		std::uint64_t _roomSnapshotSequence = 0;
		// The next RoomSnapshotSequence, shared by every client in the process.
		static std::uint64_t NextRoomSnapshotSequence();
		std::string _roomError;
		std::uint64_t _nextRoomActionId = 1;
		struct RetainedRoomRetry {
			std::uint64_t actionId = 0;
			std::string payload;
		};
		RetainedRoomRetry _resultRetry, _finishRetry;
        std::deque<ActionReply> _actionReplies;
		// Recently sent room actions, so a rejection reply can be logged with
		// the action it refused. Diagnostics only; bounded and overwritten.
		struct SentRoomAction {
			std::uint64_t actionId = 0;
			room::ActionKind kind = room::ActionKind::Queue;
			std::uint8_t table = 0;
			std::uint64_t generation = 0;
			std::uint8_t inputDelay = 0;
			bool lowerLag = false;
			// The seat a Queue asked for (-1: any); a resend asks for it again.
			std::int8_t seat = -1;
			// The id the caller was given. A stale-table resend goes out under a
			// new id; its reply is reported under the original one.
			std::uint64_t callerId = 0;
			// Stale-table resends of this one press, bounded so a real conflict
			// still surfaces.
			std::uint8_t staleRetries = 0;
			// For a Ready, the opponent and the fighter it showed when the
			// player pressed: a resend never carries the Ready to another
			// matchup.
			room::MemberId opponent = 0;
			int opponentFighter = -1;
			// A Queue's measured figures (room::Action::pings): a resend
			// carries them again for the room's Max ping.
			std::vector<room::PingFigure> pings;
			// A Ready's least delay for the opponent; a resend asks it again.
			std::int8_t opponentDelay = SafeOpponentDelayChoice;
		};
		std::deque<SentRoomAction> _sentRoomActions;
		// Retried actions keep their id; log each id/reason pair once.
		std::uint64_t _lastRejectedActionId = 0;
		room::RejectReason _lastRejectedReason = room::RejectReason::None;
		// Snapshot sends fail every check while the room is unreachable;
		// log the change, not each failure.
		bool _snapshotSendFailing = false;
		void RememberSentRoomAction(const room::Action& action);
		// A table action stamped with the current snapshot's revisions.
		room::Action TableAction(room::ActionKind kind, std::uint8_t table, std::uint8_t inputDelay, std::int8_t seat = -1) const;
		void LogRejectedRoomAction(std::uint64_t actionId, room::RejectReason reason);
        std::uint8_t _selectedDelay=2;
        bool _selectedLowerLag=false;
        std::int8_t _selectedOpponentDelay=SafeOpponentDelayChoice;
		bool _customRoomsRequired = false;
		room::MemberProfile _profile;
		bool _projectionFrozen = false;
		std::optional<SessionProtocol::SessionDataUpdate> _pendingRoomProjection;
		std::optional<SessionProtocol::SessionDataUpdate> _queuedGrantProjection;
		std::uint64_t _queuedGrantGeneration = 0;
		std::uint64_t _appliedRoomProjectionGeneration = 0;
		std::uint8_t _selectedRoomTable = 0;
		// One handler per message type, called from Step(). False aborts the step.
		bool HandleRoomSnapshot(nlohmann::json& msg);
		bool HandleRoomResult(nlohmann::json& msg);
		bool HandleRoomEvent(nlohmann::json& msg);
		bool HandleGameplayMessage(nlohmann::json& msg, const session::Message& message, SessionProtocol::MessageType type);
		bool HandleHelloResponse(nlohmann::json& msg);
		bool HandleJoinReject(nlohmann::json& msg);
		bool HandleDataUpdate(nlohmann::json& msg);
		bool HandleBattleSnapshot(nlohmann::json& msg);
		bool HandleBattleHash(nlohmann::json& msg);
		// Step's desync verification (sf4e__SessionClient__Verification.cxx):
		// publishes this player's aged snapshots and confirmed hashes, and
		// compares the remote ones buffered by the two handlers above.
		void StepBattleVerification();
		void ProjectSelectedRoomTable();
		void TrySendPendingJoinRequest();
		// The admission the hello and the fallback join_req both carry.
		SessionProtocol::SessionJoinRequest BuildJoinRequest() const;
		void AdoptRoomSnapshot(room::Snapshot&& snapshot);
		void ReconcileTerminalAcks();
		void SettleTerminalAck(const ActionReply& reply);
		// Step's retries of the pending terminal acknowledgements, one action
		// ID per table and generation.
		void PumpTerminalAcks();
		RetainedRoomRetry* RetryRecord(room::ActionKind kind);
		session::SendResult RetryRoomLifecycleAction(room::Action action,
			std::uint64_t actionId, room::ActionKind expectedKind);



	};
}
