#pragma once
#include <winsock2.h>
#include <functional>
#include <deque>
#include "IrohRoom.hxx"
#include "sf4e__SessionClient.hxx"
#include "MatchAuthority.hxx"
#include "MatchTeardownTiming.hxx"
#include "MatchTopology.hxx"

namespace sf4e { namespace session {

// Game-thread owner of a single authorized match, including pre-GGPO port
// reservation. The helper moves packets independently of Tick and rendering.
class IrohMatchSession {
public:
	enum class Phase { Idle, Preparing, Prepared, Connecting, Started, Ending, Failed };
	using Clock = std::function<ULONGLONG()>;
	IrohMatchSession(SessionClient& client, std::shared_ptr<IrohRoom> room, Clock clock = Clock());
	~IrohMatchSession();
	bool Tick(bool ggpoOwnsSocket = false);
	// From Started the game has this long to enter the battle, load it and
	// reach GGPO's RUNNING (GameRunning); past it Tick fails the match with
	// match_start_timeout, and the runtime's abort ends the game for the whole
	// table. Measured on 8 November, a game started about 10 s after its links
	// were up: 6 to 9 s of loading on that PC, the slower peer's load and a
	// sync. A slow hard disk can take two or three times that load, a fighter
	// still leaving the last battle enters a second or two late, and P1 waits
	// up to SpectatorPolicy::SyncDeadlineMs more for its spectators, so a
	// healthy start stays well inside a minute while no stall lasts longer.
	static constexpr ULONGLONG StartTimeoutMs = 60000;
	// How long P1, offered optional spectators, holds its game_ready for
	// spectator links once its fighter link is up.
	static constexpr ULONGLONG SpectatorGraceMs = 1500;
	// The game's GGPO session for this generation reached RUNNING: the start is over.
	void GameRunning() { gameRunning_ = true; }
	void End();
	// Convert a failed setup into ordinary generation-scoped teardown. The
	// caller invokes this after native GGPO has released its socket; unlike End,
	// abort does not wait for a server game_end acknowledgment.
	bool Abort();
	bool BeginReplacement();
	void ReleasePortToGgpo();
	std::uint16_t RemotePort(const SessionProtocol::ConnectionID& member) const;
	Phase GetPhase() const { return phase_; }
	// A match is being prepared or played on this session: not idle, ending
	// or failed.
	bool Live() const {
		return phase_ == Phase::Preparing || phase_ == Phase::Prepared ||
			phase_ == Phase::Connecting || phase_ == Phase::Started;
	}
	std::uint64_t Generation() const { return generation_; }
	// The newest generation whose authenticated grant this session took up. It is
	// set before anything in preparing that grant can fail, while Generation() is
	// set only once preparation succeeded, so a failed setup reports its abort,
	// and retires, under this one.
	std::uint64_t AttemptedGeneration() const { return attempted_; }
	// That generation once this session has let go of it: idle, with no grant
	// staged. 0 while it is still being set up, played or torn down.
	std::uint64_t RetiredGeneration() const {
		return phase_ == Phase::Idle && pendingGrant_.is_null() && !waitingForProjection_ ? attempted_ : 0;
	}
	// Test seam: port reservations fail, as a socket error would.
	void FailPortReservationForTest(bool fail) { failPortReservation_ = fail; }
	std::size_t LocalSlot() const { return slot_; }
	// How many of the roster's slots, from the first, are fighters (the grant's; 2 unless a table of pairs plays).
	std::size_t Fighters() const { return fighters_; }
	// This PC watches the match: its slot is past the fighters'.
	bool LocalSpectating() const { return SpectatorSlot(slot_); }
	// The peer identity a fighter's match is played against, from the grant
	// that started it. It outlives the link, which closes when the match ends.
	// Empty for a spectator, a co-op drill, and until a grant is taken.
	const std::string& OpponentPeer() const { return opponentPeer_; }
	const std::vector<SessionProtocol::ConnectionID>& Roster() const { return roster_; }
	const std::string& Error() const { return error_; }
	// The last failure of the current generation. Unlike Error() it survives
	// Abort(), so the lifecycle trace can still name it (ledger N-005).
	const std::string& LastFailure() const { return lastFailure_; }
	// True only after native socket ownership and every locally prepared helper
	// mapping for this accepted generation have retired. Room authority state is
	// deliberately excluded because replacement is offered when it is unavailable.
	bool CanReplace(bool ggpoOwnsSocket) const;
	// Explicit replacement may begin teardown for a preparation that never
	// reached native GGPO. A started native session and failed close remain fenced.
	bool CanBeginReplacement(bool ggpoOwnsSocket) const;
	// Bounds a spectator's wait for the local GGPO close on the session clock.
	// The deadline retires with the rest of the teardown state at Idle.
	void ArmSpectatorExit(std::uint32_t outroMs = 0) { teardown_.ArmSpectatorExit(Now(), outroMs); }
	void ClearSpectatorExit() { teardown_.ClearSpectatorExit(); }
	bool SpectatorExitTimedOut() const { return teardown_.SpectatorExitTimedOut(Now()); }
	// A spectator's stream comes only from P1. True once P1's link for this
	// generation has closed, after which nothing more can arrive for it.
	// Always false for a fighter.
	bool StreamSourceClosed() const;
	// The armed spectator exit's next step (MatchTeardownTiming). streamDrained:
	// GGPO, polled after the room last updated its link states, has no frame
	// left to play.
	MatchTeardownTiming::SpectatorExit SpectatorExitStep(bool streamDrained) const {
		return MatchTeardownTiming::SpectatorExitStep(StreamSourceClosed(), streamDrained, SpectatorExitTimedOut());
	}
	// P1's GGPO stopped serving a spectator (SpectatorPolicy). Ends that
	// spectator's link for this generation, so its client fails within its
	// peer-close grace instead of waiting out its own stream timeout. False
	// when there is no such live link. While the helper's command queue is
	// full the end waits for a later Tick of this match; a room that refuses
	// it is logged. Neither fails this match.
	bool EndSpectatorStream(std::size_t slot);
private:
	struct Link {
		std::size_t slot;
		std::string peer;
		std::array<std::uint8_t, 32> capability;
		bool dial;
	};
	bool AcceptGrant(const nlohmann::json& message);
	bool ControlReadyForSetup() const;
	bool StartConnecting();
	void EnterStarted();
	bool StartQueuedSetup();
	bool Acknowledge(const char* type, nlohmann::json extra = nlohmann::json::object());
	bool FlushPendingAcks();
	bool Fail(const char* error);
	// Each link's peer, state, generation, route, packets and error, one line
	// each under `stage`, so a field log shows which link a failure waited on.
	void LogLinks(const char* stage) const;
	void ClearLinks();
	ULONGLONG Now() const;
	SessionClient& client_;
	std::shared_ptr<IrohRoom> room_;
	Clock clock_;
	MatchTeardownTiming teardown_;
	Phase phase_ = Phase::Idle;
	std::uint64_t generation_ = 0, attempted_ = 0;
	bool failPortReservation_ = false;
	std::size_t slot_ = 0;
	std::size_t fighters_ = room::FighterCount;
	bool SpectatorSlot(std::size_t slot) const { return match_topology::SpectatorSlot(slot, fighters_); }
	std::vector<SessionProtocol::ConnectionID> roster_;
	std::vector<Link> links_;
	std::string error_, lastFailure_, opponentPeer_;
	nlohmann::json pendingGrant_;
	std::uint64_t pendingGrantTerm_ = 0;
	bool waitingForProjection_ = false;
	bool pendingConnect_ = false;
	bool pendingStart_ = false;
	// Generation of a game_connect consumed while its grant was still staged.
	std::uint64_t earlyConnectGeneration_ = 0;
	// Until the game runs, the one deadline of whichever window is open: each
	// setup window's (30 s, suspended through a room control outage) and then
	// the start's (StartTimeoutMs).
	ULONGLONG deadline_ = 0;
	ULONGLONG deadlineRemaining_ = 0;
	bool deadlineSuspended_ = false;
	bool gameRunning_ = false;
	// message is the whole acknowledgement; type and generation identify it.
	struct PendingAck { std::string type; std::uint64_t generation = 0; nlohmann::json message; };
	// Set when the authority's grant offers it. P1 then starts once its fighter
	// link is up and either every spectator link is up or SpectatorGraceMs has
	// passed; a spectator link that is late or fails is dropped for this
	// generation.
	bool spectatorsOptional_ = false;
	ULONGLONG fighterReadyAt_ = 0;
	// A fighter closes its link when it processes the committed game_end, which
	// can reach this client a moment later. Wait this long for that game_end
	// before treating the closed link as a lost connection.
	static constexpr ULONGLONG PeerCloseGraceMs = 2000;
	ULONGLONG fighterClosedAt_ = 0;
	bool DropSpectatorLink(std::vector<Link>::iterator& link);
	IrohRoom::GameRole RoleOf(const Link& link) const;
	// Spectator slots of a started match whose link end the helper has not
	// taken yet, for this generation only: P1's own drops (EndSpectatorStream)
	// and the room's game_peer_end share them, so neither fails the room on a
	// full helper queue.
	std::vector<std::size_t> spectatorEnds_;
	void QueueSpectatorEnd(std::size_t slot);
	void FlushSpectatorEnds();
	bool ReportReady(ULONGLONG now, bool spectatorsReady);
	std::deque<PendingAck> pendingAcks_;
	SOCKET reservedPort_ = INVALID_SOCKET;
	bool winsock_ = false;
	bool readySent_ = false, mappingsPrepared_ = false, endSent_ = false;
	bool roomEndReceived_ = false;
	bool replacementRetiring_ = false;
};

} }
