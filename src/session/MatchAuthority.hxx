#pragma once
#include "sf4e__SessionProtocol.hxx"
#include "SessionRecovery.hxx"
#include "SessionTransport.hxx"
#include <array>
#include <functional>
#include <set>

namespace sf4e { namespace session {

constexpr std::size_t GgpoInputBytes = 8;
// Conservative bound from the pinned GGPO fork: a 32-byte input prefix, 64
// frames, two players in a spectator stream, and at most one encoding flag
// plus the raw input bits per frame. GGPO fills a packet with at most 4,095
// bits of frames (544 bytes with the prefix), however many are pending, so
// every packet is inside it. Both ends of a link compare this value, so it
// stays as it is. The game asserts the input layout below at compile time.
// Path admission checks this entire bound.
constexpr std::size_t GgpoMaximumPacket = 32 + (64 * (2 * GgpoInputBytes * 8 + 1) + 7) / 8;

class MatchAuthority {
public:
	struct Participant { Connection connection; SessionProtocol::ConnectionID member; };
	using Identity = std::function<std::string(Connection)>;
	using Send = std::function<bool(Connection, const nlohmann::json&)>;
	enum class Phase { Idle, Preparing, Connecting, Started };
	MatchAuthority(std::array<std::uint8_t, 16> room, Identity identity) : room_(room), identity_(std::move(identity)) {}
	// `fighters`: how many of the participants, from the first, play (2: a 1v1; up to room::MaxFighterSeats at a table of
	// pairs, docs/design/PAIR_TABLES.md); the rest are spectators. Fighters are linked each to each (a full mesh, the lower
	// slot waiting for the higher one's dial), spectators each to P1, who owns the spectator stream.
	bool Begin(const std::vector<Participant>& participants, const Send& send, std::size_t fighters = room::FighterCount);
	bool BeginAtGeneration(const std::vector<Participant>& participants, std::uint64_t generation, const Send& send,
		std::size_t fighters = room::FighterCount);
	bool Acknowledge(Connection connection, const nlohmann::json& message, const Send& send);
	// Whether Acknowledge would act on this message. Stale acknowledgements,
	// such as a spectator's game_ready after the fighters started, are dropped
	// by the server before they open a recovery candidate.
	bool Expects(Connection connection, const std::string& type, std::uint64_t generation) const;
	bool End(const Send& send);
	// Leadership loss invalidates only pre-start mappings. A Started session
	// owns its capabilities and is intentionally left intact.
	void CancelPreparation();
	using RebindEntry = std::pair<SessionProtocol::ConnectionID, Connection>;
	// Atomically replace every process-local handle from stable endpoint
	// identities. This is required for a simultaneous permutation (old 1->2,
	// old 2->1); sequential RebindConnection calls would falsely collide.
	bool RebindConnections(const std::vector<RebindEntry>& mapping);
	bool RebindConnection(const SessionProtocol::ConnectionID& endpoint, Connection connection);
	bool MemberDeparted(const Send& send);
	bool MemberDeparted(Connection connection, const Send& send);
	// The participant's control link came back after an outage. Sends to it
	// meanwhile were dropped, and the journal never replays these private
	// instructions, so this sends again, live from the authority's own state,
	// the step it may still be waiting on: its grant while Preparing, or
	// game_connect while Connecting. Nothing once it has acknowledged that
	// step. A client ignores a repeat for a generation it already holds. A
	// spectator that missed its grant before the fighters moved on gets only a
	// game_connect it cannot use, and sits that generation out.
	bool Reconnected(Connection connection, const Send& send) const;
	// A participant stays in the native roster after its control member leaves
	// or switches tables, until the generation ends: a Started spectator keeps
	// its slot, and one that left before the start stays as departed. Resolve
	// this from the authority's authenticated endpoint list rather than the
	// mutable room projection.
	bool HasParticipant(const SessionProtocol::ConnectionID& endpoint) const;
	// The generation's native roster: the connections it was begun with, in slot
	// order, minus any that left or were left out of the start. Empty when Idle.
	std::vector<Connection> LiveParticipants() const;
	bool IsLiveParticipant(Connection connection) const;
	// The fighter in that seat (0 .. Fighters() - 1), or 0 when that seat left or the seat is not one.
	Connection Fighter(std::size_t seat) const;
	// How many of the generation's participants play (Begin's `fighters`).
	std::size_t Fighters() const { return fighters_; }
	Phase GetPhase() const { return phase_; }
	std::uint64_t Generation() const { return generation_; }
	nlohmann::json Checkpoint() const;
	bool RestoreCheckpoint(const nlohmann::json& value);
	// Portable form omits process-local Connection values. The resolver is
	// called only during rebind and must return a currently attached handle for
	// the authenticated endpoint.
	using Rebind = std::function<Connection(const SessionProtocol::ConnectionID&)>;
	nlohmann::json PortableCheckpoint() const;
	bool RestorePortableCheckpoint(const nlohmann::json& value, const Rebind& rebind);
	// PortableCheckpoint() rewritten into the Checkpoint() form, with every
	// endpoint replaced by rebind's handle. Null when rebind returns 0 for one.
	// Throws json::exception on a malformed value.
	static nlohmann::json LocalCheckpoint(const nlohmann::json& portable, const Rebind& rebind);
    const std::string& CapabilityDigest() const { return capabilityDigest_; }
private:
	bool Broadcast(const nlohmann::json& message, const Send& send);
	// Advances Preparing/Connecting once the barrier is met. With optional
	// spectators the barrier is the fighters; otherwise every participant.
	bool TryAdvance(const Send& send);
	bool Acked(std::size_t slot) const;
	// Back to Idle with no generation state. The generation counter is kept.
	void Reset();
	// After a restore, the grants stay only while the restored state is the
	// same preparation: Preparing, under the digest of exactly these grants.
	void KeepGrantsNamedByDigest();
	std::array<std::uint8_t, 16> room_;
	Identity identity_;
	Phase phase_ = Phase::Idle;
	std::uint64_t generation_ = 0;
	std::vector<Participant> participants_;
	std::size_t fighters_ = room::FighterCount;
	std::set<Connection> acknowledgments_;
	std::set<Connection> departed_;
	// Offered in every grant and enabled when P1 echoes it in game_prepared,
	// so an older P1 keeps the all-participant barrier.
	bool spectatorsOptional_ = false;
	// Spectators P1 reported ready in its game_ready. Only these start.
	std::set<Connection> startSpectators_;
	bool startReported_ = false;
	// Pair capabilities never cross the replicated checkpoint. This digest is
	// enough to detect an accidental regeneration while keeping the secret
	// material private to the two native endpoints.
	std::string capabilityDigest_;
	// Each slot's game_prepare, held in this process's memory only while
	// Preparing, so Reconnected can repeat a grant unchanged rather than mint
	// new capabilities. Never part of a checkpoint.
	std::vector<nlohmann::json> grants_;
};

} }
