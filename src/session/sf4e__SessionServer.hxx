#pragma once

#include <map>
#include <array>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "SessionTransport.hxx"
#include "MatchAuthority.hxx"
#include "SessionRecovery.hxx"
#include <nlohmann/json.hpp>

#include "../common/MatchWireTypes.hxx"
#include "sf4e__SessionProtocol.hxx"
#include "RoomModel.hxx"

namespace sf4e {
	extern const int SESSION_SERVER_MAX_MESSAGES_PER_POLL;

	class SessionServer
	{
	private:
		// A binary blob usable by any host for routing messages to this
		// server. This is most likely an IP address and port, a hostname
		// and port, or in extreme cases an overlay network's concept of
		// addressing (ex. an index in a service discovery protocol).
		// Identities of clients connected to the server are prefixed with
		// this identity. This allows all servers in a cluster to forward
		// messages to any user connected to any server in the cluster-
		// just send it to the prefixed identity, and that host will take
		// care of the rest.
		std::string _identity;

		// Connection related data
		std::string _sidecarHash;
		std::unique_ptr<session::ServerTransport> _transport;
		bool _transportFailed = false;
		std::array<std::unique_ptr<session::MatchAuthority>, room::TableCount> _roomMatchAuthorities{};
		std::array<std::uint8_t, 16> _matchAuthorizationRoom{};
		session::MatchAuthority::Identity _matchAuthorizationIdentity;
		std::function<std::uint64_t(session::Connection)> _memberIncarnation;
		bool _matchAuthorizationConfigured = false;
		std::vector<std::pair<session::Connection, nlohmann::json>> _afterDataMessages;
		session::MatchAuthority::Send MatchSender();
		bool BeginAuthorizedTable(std::uint8_t table, std::uint64_t generation);
		// Begins the match on every table a MatchReady event names and returns
		// the resulting room events.
		std::vector<room::Event> StartReadyTables(const std::vector<room::Event>& events);
		session::MatchAuthority* RoomMatchAuthority(std::uint8_t table);
		const session::MatchAuthority* RoomMatchAuthority(std::uint8_t table) const;
		std::uint8_t RoomTableForGeneration(std::uint64_t generation) const;
		void SendRoomTable(std::uint8_t table, const nlohmann::json& message);
		// Whether the connection is in the live native roster of the table's
		// generation. Table members outside it (a spectator still retiring the last
		// game, or one left out of the start) are not.
		bool IsRoomTableParticipant(session::Connection connection, std::uint8_t table) const;
		// One of the table's two fighters in its current match.
		bool IsRoomTableFighter(session::Connection connection, std::uint8_t table) const;
		// A fighter's verification message as the table's other participants get it: at a table of pairs stamped
		// with the sender's fighter slot ("fromSlot"), so each receiver keys three senders' hashes apart; in a match
		// of two exactly as it came.
		std::string StampedVerification(session::Connection sender, std::uint8_t table, const std::string& payload) const;
		// A connection reaching a table's native barrier for its live generation:
		// the two fighters gate it, and the arrivals are reset with each grant. A
		// participant that arrives after the fighters is released at once.
		void ArriveAtRoomBarrier(session::Connection connection, bool loadBarrier, const nlohmann::json& release);

		// One handler per message type, called from Step().
		void HandleSessionHello(session::Connection conn, const nlohmann::json& msg, const session::Message& incoming);
		void HandleRoomAction(session::Connection conn, const nlohmann::json& msg, std::vector<room::Event>& deferredRoomEvents);
		// Why this server refuses a member's action before the room is asked,
		// None when it does not: what the room cannot know. Speech from an
		// account the bridge silenced (SetSilencedAccounts), and a table's
		// keeper readying over a fighter other than the one they won with.
		room::RejectReason ServerRefusal(session::Connection conn, room::MemberId member, const room::Action& action) const;
		// Answers an action ServerRefusal refused.
		void RefuseRoomAction(session::Connection conn, room::MemberId member, std::uint64_t actionId, room::RejectReason reason);
		void HandleMatchAcknowledgement(session::Connection conn, const nlohmann::json& msg,
			std::vector<room::Event>& events);
		void HandleJoinRequest(session::Connection conn, const nlohmann::json& msg, const session::Message& incoming, SessionProtocol::ConnectionID cid);
		void HandleSetChara(session::Connection conn, const nlohmann::json& msg);
		void HandleSetEnv(session::Connection conn, const nlohmann::json& msg);
		void HandleSetStage(session::Connection conn, const nlohmann::json& msg);
		void Respond(session::Connection client, const nlohmann::json& msg, bool retainPublicReplay = true);

		// Direct lobby data manipulation utilities
		SessionProtocol::JoinResult RegisterToWait(
			const session::Connection& conn,
			SessionProtocol::ConnectionID& cid,
			const SessionProtocol::AdmissionRequest& request
		);

	public:
		SessionServer(std::string identity, std::string sidecarHash,
			std::unique_ptr<session::ServerTransport> transport);
		~SessionServer();

		int Listen(uint16_t nPort);
		// Serves the room's members. Until a room is enabled or restored
		// (EnableCustomRooms, EnableServerOwnedRooms, RestoreCheckpoint) there
		// is nothing to serve and the transport is not polled.
		int Step();
		int Close();
		void EnableMatchAuthorization(std::array<std::uint8_t, 16> room, session::MatchAuthority::Identity identity,
			std::function<std::uint64_t(session::Connection)> incarnation = {});
		// Creates the room this server serves, as `charter` says (room::Charter).
		void EnableCustomRooms(const std::string& name = "Private room",
			std::uint8_t capacity = static_cast<std::uint8_t>(room::MaximumMembers),
			std::uint64_t roomEpoch = 1, room::Rules defaults = room::Rules(), room::Charter charter = room::Charter());
		// Server-owned mode, for a room host process with no player host: no
		// connection is the local host, and every join names an account (the
		// player's Ember ID) that the embedding process supplied for that
		// connection with SetConnectionAdmission before the join arrives. Kicks ban
		// the account. False when the room could not be created in that mode.
		bool EnableServerOwnedRooms(const std::string& name = "Public room",
			std::uint8_t capacity = static_cast<std::uint8_t>(room::MaximumMembers),
			std::uint64_t roomEpoch = 1, room::Rules defaults = room::Rules(),
			room::DelayPolicy delayPolicy = room::DelayPolicy::Shared);
		// What the room's ticket admitted `connection` as; an empty account forgets it.
		void SetConnectionAdmission(session::Connection connection, Admission admission);
		// The accounts a server-owned room takes no speech from (room::IsSpeech,
		// RejectReason::Silenced): the whole set as the embedding process last
		// had it from the bridge, in place of the one before. The room does not
		// decide it and no checkpoint carries it, so it holds through a recovery.
		void SetSilencedAccounts(std::set<std::string> accounts) { _silencedAccounts = std::move(accounts); }
		// What a server-owned room has done that leaves the process, as of the
		// last committed state: the accounts banned and the games won between two
		// accounts. A kick or a game still in an uncommitted recovery candidate is
		// not in it, so what is reported or forwarded can never be taken back.
		struct ServerOwnedRecord {
			std::vector<std::string> banned;
			std::vector<WonGame> wonGames;
			// The accounts of the members, sorted (RoomAuthority::MemberAccounts).
			std::vector<std::string> members;
		};
		ServerOwnedRecord CommittedServerOwned() const;
		std::vector<std::string> BannedAccounts() const { return CommittedServerOwned().banned; }
		// Closes a server-owned room in the model, as a private room's host does
		// with the Close action: every member's snapshot shows it closed. False
		// while the authority cannot take a mutation (retry next tick).
		bool CloseServerOwnedRoom();
		// True when a server-owned room is empty in the committed view because its
		// last member left with a Leave action. A member who dropped may come back,
		// so a room emptied that way is false and waits out the supervisor's grace.
		bool ServerOwnedRoomLeftEmpty() const;
		bool CustomRoomsEnabled() const { return static_cast<bool>(_roomAuthority); }
		const room::Snapshot* RoomSnapshot() const { return !_roomAuthority ? nullptr : (_hasRecoveryProjection ? &_recoveryProjection : &_roomAuthority->SnapshotView()); }
		void AdvanceCustomRoom(std::uint64_t nowMs);
		// Applies the tournament binding this server's own helper checked to
		// the room it leads, broadcasts the room and proposes the change. False
		// when the room cannot take it now (not the writable owner, a quorum
		// round in progress) or refuses it; the caller tries again later.
		bool BindTournament(const room::TournamentBinding& binding);
		// Private recovery state, never a player-facing room snapshot. Import is
		// atomic and does not send messages, create capabilities, or touch sockets.
		nlohmann::json Checkpoint() const;
		bool RestoreCheckpoint(const nlohmann::json& checkpoint);
		nlohmann::json RecoveryCheckpoint() const;
		std::uint64_t RecoveryCheckpointBuilds() const { return _recoveryCheckpointBuilds; }
		bool RestoreRecoveryCheckpoint(const nlohmann::json& checkpoint);
		// Replicated import. journal and authority replace the checkpoint's own
		// "effect_journal" and "authority", which are then neither copied nor
		// re-encoded. journal must already be compacted (CompactEffectJournal),
		// which is what bounds its encoded size.
		bool RestoreRecoveryCheckpoint(const nlohmann::json& checkpoint,
			std::vector<session::EffectEnvelope> journal, const session::AuthorityStamp& authority);
		// Which part of the checkpoint the last refused restore stopped at.
		const std::string& RestoreRefusal() const { return _restoreRefusal; }

		// Root/helper authority bridge. A proposal is made only after the owner
		// has privately applied a poll/timer command and journaled its effects.
		void SetAuthority(std::uint64_t term, std::uint64_t revision, bool writable,
			bool coordinationHealthy = false);
		bool RecoveryEnabled() const { return _recovery.Enabled(); }
		bool RecoveryWritable() const { return _recovery.Writable(); }
		bool HasRecoveryCandidate() const { return _recoveryCandidateReady; }
		// Milliseconds from nowMs until the room's next timer transition is due
		// (RoomAuthority::NextDueMs); the largest value without a custom room.
		std::uint64_t NextRoomDueMs(std::uint64_t nowMs) const;
		bool RecoveryCandidateOverflowed() const { return _candidate.overflow; }
		bool ProposeCheckpoint(std::uint64_t request, std::uint64_t term, std::uint64_t baseRevision,
			const nlohmann::json& checkpoint);
		std::shared_ptr<const session::SessionProposal> PendingProposal() const { return _recovery.PendingProposal(); }
		bool ApplyCommit(std::uint64_t request, std::uint64_t term, std::uint64_t revision,
			const nlohmann::json& committedCheckpoint, const session::EffectDigest& effectsDigest);
		void DiscardProposal();
		// After a term transition, the new writable owner calls this once after
		// its stable control handles have been rebound. It creates a normal
		// private candidate that tears down committed-but-not-Started native
		// preparations and publishes the ordered game_end/room effects.
		bool CancelInterruptedPreparations();
		const std::vector<session::EffectEnvelope>& CommittedEffectHistory() const { return _committedEffectHistory; }
		using StableRebind = std::tuple<room::MemberId, session::Connection, SessionProtocol::ConnectionID, std::uint64_t>;
		// Rebind the complete stable roster in one operation. Numeric handles
		// may be a permutation of the prior process; all native authorities and
		// readiness sets are updated only after every endpoint validates.
		bool RebindMembers(const std::vector<StableRebind>& bindings);
		// Re-delivers every MatchEnded receipt this member has not yet
		// acknowledged (lost while disconnected or compacted). Returns the
		// number of events sent. Without this a recipient that missed its
		// MatchEnded could never acknowledge, and the table stayed fenced.
		std::size_t ReplayPendingTerminalEvents(session::Connection connection, room::MemberId member);

		size_t ConnectedClientCount() const { return clients.size(); }

		// Identifies the room chat a recipient already holds: its last sequence
		// and length (a departed sender's lines are pruned without a new one).
		struct ChatVersion {
			std::uint64_t last = 0; std::size_t count = 0;
			bool operator==(const ChatVersion& other) const { return last == other.last && count == other.count; }
		};
		typedef struct SessionMember {
			SessionProtocol::MemberData data;
			session::Connection conn;
			// Local to this owner, never checkpointed: a successor starts from
			// false and sends every member the full chat again.
			bool chatDelta = false;        // the client accepts snapshots without unchanged chat
			bool chatSent = false;         // chatVersion was committed to this client
			ChatVersion chatVersion;
		} SessionMember;
		ChatVersion CurrentChatVersion() const;
		// What the room's members are known by outside this server: a member's
		// authenticated endpoint (empty when none is recorded) and its process
		// incarnation (0 when none is recorded).
		std::string PeerIdentity(room::MemberId member) const {
			const auto identity = roomPeerIdentities.find(member);
			return identity == roomPeerIdentities.end() ? std::string() : identity->second;
		}
		std::uint64_t MemberIncarnation(room::MemberId member) const {
			const auto incarnation = roomIncarnations.find(member);
			return incarnation == roomIncarnations.end() ? 0 : incarnation->second;
		}
		void EnableChatDelta(session::Connection connection, bool enabled);

		std::map<session::Connection, SessionProtocol::ConnectionID> cidMap;
		std::map<session::Connection, room::MemberId> roomMembers;
		std::map<session::Connection, std::uint8_t> roomSelectedTables;
		// RoomModel keeps the native ConnectionID in Member.connection. The
		// authorization identity used to prevent a kicked peer from reconnecting
		// is tracked separately so UI/native projections remain CID-compatible.
		std::map<room::MemberId, std::string> roomPeerIdentities;
		std::map<room::MemberId, std::uint64_t> roomIncarnations;
		// The member's data as admitted or as the last canonical restore validated it.
		// Client rows are projections of it for one connection handle.
		std::map<room::MemberId, SessionProtocol::MemberData> roomMemberRecords;
		// A member can leave while a match authority still names it: a Started
		// spectator keeps its frozen slot, and one that left before the start stays
		// a departed participant until the generation ends. Keep that stable
		// tombstone outside the public RoomModel roster so portable recovery can
		// restore the authority without treating the departed peer as a live room
		// member.
		struct FrozenMember {
			room::ConnectionRef endpoint;
			SessionProtocol::MemberData data;
			std::uint64_t incarnation = 1;
		};
		std::map<room::MemberId, FrozenMember> roomFrozenMembers;
		std::map<room::MemberId, std::uint8_t> _recoveryPendingSelected;
		std::array<std::set<room::MemberId>, room::TableCount> _recoveryPendingBattleLoaded{};
		std::array<std::set<room::MemberId>, room::TableCount> _recoveryPendingPunchReady{};
		std::set<std::string> roomBannedIdentities;
		std::set<session::Connection> _departingConnections;
		// Server-owned rooms: the account and class the embedding process vouched
		// for per connection. Local to this process and dropped when the
		// connection closes.
		std::map<session::Connection, Admission> _connectionAdmissions;
		std::set<std::string> _silencedAccounts;
		std::uint64_t _incarnation = 1;
		session::SessionRecoveryGate _recovery;
		mutable std::uint64_t _recoveryCheckpointBuilds = 0;
		std::string _restoreRefusal;
		bool RefuseRestore(std::string part) { _restoreRefusal = std::move(part); return false; }
		bool _recoveryCandidateReady = false;
		bool _recoveryFlushing = false;
		nlohmann::json _recoveryBaseline;
		// The baseline's permit timers on this process's clock, taken with it.
		// A rollback ages the committed reservations from these, whatever the
		// candidate did to them, and never takes the candidate's own.
		room::RoomAuthority::PermitTimers _recoveryBaselinePermits;
		// What the open recovery candidate has journaled. Reset as a whole.
		struct RecoveryCandidate {
			// envelope is the journal entry; encoded is the payload, dumped once
			// for its digest and reused for the live send; envelopeBytes is
			// json(envelope).dump().size(), the entry's share of bytes.
			struct Effect {
				session::EffectEnvelope envelope; session::Connection local = 0;
				std::string encoded; std::size_t envelopeBytes = 0;
			};
			std::vector<Effect> effects;
			std::size_t bytes = 2;   // of json(the envelopes).dump()
			bool overflow = false;
			// Chat versions sent in this candidate, committed by ApplyCommit.
			std::map<session::Connection, ChatVersion> chatSent;
			std::vector<session::EffectEnvelope> Envelopes() const {
				std::vector<session::EffectEnvelope> envelopes;
				envelopes.reserve(effects.size());
				for (const auto& effect : effects) envelopes.push_back(effect.envelope);
				return envelopes;
			}
		};
		RecoveryCandidate _candidate;
		std::vector<session::EffectEnvelope> _committedEffectHistory;
		// Encoded size of each _committedEffectHistory entry, or empty when not
		// yet known (after a restore); ApplyCommit fills it on first use.
		std::vector<std::size_t> _committedEffectSizes;
		// Captured before a private candidate mutates the authenticated maps. A
		// rejected term transition must rebind the exact prior handles, including
		// a join/leave permutation, rather than resolving from the candidate.
		std::vector<StableRebind> _recoveryBaselineBindings;
		struct InterruptedPreparation { std::uint8_t table = 0; std::uint64_t generation = 0; };
		std::vector<InterruptedPreparation> _pendingInterruptedPreparations;
		bool _preparationCancellationRequested = false;
		bool _cancellationCandidate = false;
		std::uint64_t _nextEffectSequence = 1;
		// Passive replicas retain relative timer ages. This local anchor advances
		// them only while the helper still reports a writable, rebound quorum.
		std::uint64_t _passiveTimerClock = 0;
		bool _coordinationHealthy = false;
		bool _hasRecoveryProjection = false;
		room::Snapshot _recoveryProjection;
		ServerOwnedRecord _recoveryServerOwned; // committed, beside _recoveryProjection
		void BeginRecoveryCandidate();
		void FinishRecoveryCandidate();
		void JournalEffect(session::Connection client, const nlohmann::json& payload, bool retainPublicReplay = true);
		bool ValidateEffectRecipient(const session::EffectEnvelope& effect, session::Connection candidate, session::Connection& local) const;
		void CancelPrecommittedGenerations();
		void RememberInterruptedPreparations();
		bool IsInterruptedPreparation(std::uint8_t table, std::uint64_t generation) const;
		// A game_prepared/game_ready its match authority no longer expects.
		bool IsStaleMatchAck(session::Connection connection, const session::MessageTag& tag) const;
		void DropRecoveryCandidate();
		bool RestoreRecoveryBaseline();
		// authority is null when the checkpoint carried none.
		bool RestoreRecoveryState(const nlohmann::json& checkpoint,
			std::vector<session::EffectEnvelope> journal, const session::AuthorityStamp* authority);
		void CaptureFrozenMember(room::MemberId member, const room::Snapshot& prior);
		// Stores the admitted row's data as the member's stable record. A latency
		// route whose endpoint ID another record, a frozen row or a peer identity
		// already holds is stored as none, in the row and in the record.
		void AdmitMemberRecord(room::MemberId member, SessionMember& row);
		// Whether any match authority still names this endpoint as a participant.
		bool MatchAuthorityNames(const SessionProtocol::ConnectionID& endpoint) const;
		// Forgets a member the room removed: its identity, incarnation and
		// record, and its connection when it still has one.
		void ForgetRoomMember(room::MemberId member);
		// Drops a connection's state: its CID, member mapping, selected table,
		// client row and barrier arrivals. True when it had a client row. The
		// member it carried, if any, is untouched (ForgetRoomMember).
		bool DropConnection(session::Connection connection);
		// DropConnection for every connection.
		void DropConnections();
		void PruneFrozenMembers();
		std::vector<SessionMember> clients;

		// The room changed in a way every member's snapshot must show.
		bool _dataDirty = false;
		std::unique_ptr<room::RoomAuthority> _roomAuthority;
		// The last departure from a server-owned room was a Leave that emptied it.
		bool _serverOwnedLeftEmpty = false;
		std::map<std::uint8_t, SessionProtocol::MatchData> _roomMatchData;
		// Who sits at each table, P1 then P2. A table's native match data
		// (fighters, stage, seed) belongs to the pair that chose it, so after a
		// room action, a departure or a timer ForgetReseatedMatchData drops it
		// from every table whose pair is no longer the one in `before`.
		// Who sits in each table's seats (room::SeatedMembers): a table's match data belongs to them.
		using SeatedFighters = std::array<std::vector<room::MemberId>, room::TableCount>;
		static SeatedFighters SeatedFightersOf(const room::Snapshot& snapshot);
		void ForgetReseatedMatchData(const SeatedFighters& before);
		std::array<std::set<session::Connection>, room::TableCount> _roomBattleLoaded{};
		std::array<std::set<session::Connection>, room::TableCount> _roomPunchReady{};

		void BroadcastRoomState(const std::vector<room::Event>& events = {});
		void SendRoomProjection(session::Connection connection);
		void ProjectRoomTable(session::Connection connection, std::uint8_t table);
		std::uint8_t RoomTableFor(session::Connection connection) const;
		// The seat (room::TableSeats.hxx) the connection's member holds at the table, or -1.
		int RoomSeatFor(session::Connection connection, std::uint8_t table) const;
	};
}
