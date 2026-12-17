#include "MatchAuthority.hxx"
#include "MatchTopology.hxx"
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <sys/random.h>
#endif
#include <algorithm>
#include <limits>

namespace sf4e { namespace session {
using nlohmann::json;


json MatchAuthority::Checkpoint() const {
    json participants = json::array();
    for (const auto& participant : participants_)
        participants.push_back({{"connection", participant.connection}, {"member", participant.member}});
    // Existing pair capabilities belong to the endpoint helpers, not to the
    // replicated authority. Recovery must never generate replacements for them.
    json checkpoint = {{"version", 1}, {"room", room_}, {"phase", static_cast<int>(phase_)},
        {"generation", generation_}, {"participants", participants},
        {"acknowledgments", acknowledgments_}, {"departed", departed_},
        {"cap_digest", capabilityDigest_}, {"spectators_optional", spectatorsOptional_},
        {"start_reported", startReported_}, {"start_spectators", startSpectators_}};
    match_topology::WriteFighters(checkpoint, fighters_);
    return checkpoint;
}

json MatchAuthority::PortableCheckpoint() const {
    json participants = json::array();
    for (const auto& participant : participants_)
        participants.push_back({{"endpoint", participant.member}});
    const auto endpoints = [&](const std::set<Connection>& connections) {
        json rows = json::array();
        for (const auto connection : connections) {
            for (const auto& participant : participants_)
                if (participant.connection == connection) { rows.push_back(participant.member); break; }
        }
        return rows;
    };
    json checkpoint = {{"version", 1}, {"room", room_}, {"phase", static_cast<int>(phase_)},
        {"generation", generation_}, {"participants", participants},
        {"acknowledgments", endpoints(acknowledgments_)}, {"departed", endpoints(departed_)},
        {"cap_digest", capabilityDigest_}, {"spectators_optional", spectatorsOptional_},
        {"start_reported", startReported_}, {"start_spectators", endpoints(startSpectators_)}};
    match_topology::WriteFighters(checkpoint, fighters_);
    return checkpoint;
}

bool MatchAuthority::RestorePortableCheckpoint(const json& value, const Rebind& rebind) {
    try {
        if (!rebind || value.at("version") != 1 || value.at("room").get<decltype(room_)>() != room_ ||
            !value.at("phase").is_number_integer() || !value.at("generation").is_number_unsigned()) return false;
        const auto phase = value.at("phase").get<long long>();
        const auto generation = value.at("generation").get<std::uint64_t>();
        if (phase < 0 || phase > static_cast<int>(Phase::Started) ||
            generation > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())) return false;
        const auto& rows = value.at("participants");
        if (!rows.is_array() || rows.size() > room::MaxMatchParticipants ||
            (phase != 0 && (rows.size() < 2 || !generation))) return false;
        std::vector<Participant> participants; std::set<Connection> seen;
        std::set<std::pair<std::string, std::string>> identities;
        for (const auto& row : rows) {
            const auto member = row.at("endpoint").get<SessionProtocol::ConnectionID>();
            const auto connection = rebind(member);
            if (!connection || member.host.empty() || member.host.size() > 256 || member.user.empty() || member.user.size() > 256 ||
                !seen.insert(connection).second || !identities.emplace(member.host, member.user).second) return false;
            participants.push_back({connection, member});
        }
        std::set<Connection> acknowledgments, departed;
        const auto readSet = [&](const char* key, std::set<Connection>& target) {
            const auto& rows = value.at(key);
            if (!rows.is_array() || rows.size() > participants.size()) return false;
            for (const auto& row : rows) {
                const auto member = row.get<SessionProtocol::ConnectionID>();
                const auto iter = std::find_if(participants.begin(), participants.end(), [&](const Participant& p) { return p.member == member; });
                if (iter == participants.end() || !target.insert(iter->connection).second) return false;
            }
            return true;
        };
        std::set<Connection> startSpectators;
        if (!readSet("acknowledgments", acknowledgments) || !readSet("departed", departed) ||
            (value.contains("start_spectators") && !readSet("start_spectators", startSpectators))) return false;
        const auto digest = value.value("cap_digest", std::string());
        if (!digest.empty() && !recovery_detail::IsSha256(digest)) return false;
        // An idle authority keeps no roster: its count is the default it wrote.
        const auto fighters = match_topology::ReadFighters(value, phase != 0 ? participants.size() : room::MaxFighterSeats);
        if (!fighters) return false;
        fighters_ = *fighters;
        phase_ = static_cast<Phase>(phase); generation_ = generation; participants_ = std::move(participants);
        acknowledgments_ = std::move(acknowledgments); departed_ = std::move(departed); capabilityDigest_ = digest;
        spectatorsOptional_ = value.value("spectators_optional", false);
        startReported_ = value.value("start_reported", false);
        startSpectators_ = std::move(startSpectators);
        KeepGrantsNamedByDigest();
        return true;
    } catch (const std::exception&) { return false; }
}

bool MatchAuthority::RestoreCheckpoint(const json& value) {
    try {
        if (value.at("version") != 1 || value.at("room").get<decltype(room_)>() != room_ ||
            !value.at("phase").is_number_integer() || !value.at("generation").is_number_unsigned()) return false;
        const auto phase = value.at("phase").get<long long>();
        const auto generation = value.at("generation").get<std::uint64_t>();
        if (phase < 0 || phase > static_cast<int>(Phase::Started) ||
            generation > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())) return false;
        const auto& rows = value.at("participants");
        if (!rows.is_array() || rows.size() > room::MaxMatchParticipants ||
            (phase != 0 && (rows.size() < 2 || !generation))) return false;
        std::vector<Participant> participants; std::set<Connection> seen;
        std::set<std::pair<std::string, std::string>> identities;
        for (const auto& row : rows) {
            if (!row.at("connection").is_number_unsigned()) return false;
            const auto connection = row.at("connection").get<Connection>();
            const auto member = row.at("member").get<SessionProtocol::ConnectionID>();
            if (!connection || member.host.empty() || member.host.size() > 256 || member.user.empty() || member.user.size() > 256 ||
                !seen.insert(connection).second || !identities.emplace(member.host, member.user).second) return false;
            participants.push_back({connection, member});
        }
        std::set<Connection> acknowledgments, departed;
        const auto readSet = [&](const char* key, std::set<Connection>& target) {
            const auto& rows = value.at(key);
            if (!rows.is_array() || rows.size() > participants.size()) return false;
            for (const auto& row : rows) {
                if (!row.is_number_unsigned()) return false;
                const auto connection = row.get<Connection>();
                if (!seen.count(connection) || !target.insert(connection).second) return false;
            }
            return true;
        };
        std::set<Connection> startSpectators;
        if (!readSet("acknowledgments", acknowledgments) || !readSet("departed", departed) ||
            (value.contains("start_spectators") && !readSet("start_spectators", startSpectators))) return false;
        const auto digest = value.value("cap_digest", std::string());
        if (!digest.empty() && !recovery_detail::IsSha256(digest)) return false;
        // An idle authority keeps no roster: its count is the default it wrote.
        const auto fighters = match_topology::ReadFighters(value, phase != 0 ? participants.size() : room::MaxFighterSeats);
        if (!fighters) return false;
        fighters_ = *fighters;
        phase_ = static_cast<Phase>(phase); generation_ = generation;
        participants_ = std::move(participants); acknowledgments_ = std::move(acknowledgments); departed_ = std::move(departed);
        capabilityDigest_ = digest;
        spectatorsOptional_ = value.value("spectators_optional", false);
        startReported_ = value.value("start_reported", false);
        startSpectators_ = std::move(startSpectators);
        KeepGrantsNamedByDigest();
        return true;
    } catch (const std::exception&) { return false; }
}

void MatchAuthority::KeepGrantsNamedByDigest() {
	if (!grants_.empty() && (phase_ != Phase::Preparing || PayloadDigest(json(grants_)) != capabilityDigest_)) grants_.clear();
}

json MatchAuthority::LocalCheckpoint(const json& portable, const Rebind& rebind) {
    json local = portable;
    json rows = json::array();
    for (const auto& row : portable.at("participants")) {
        const auto endpoint = row.at("endpoint").get<SessionProtocol::ConnectionID>();
        const auto connection = rebind(endpoint);
        if (!connection) return json();
        rows.push_back({{"connection", connection}, {"member", endpoint}});
    }
    local["participants"] = std::move(rows);
    // The endpoint sets PortableCheckpoint writes; start_spectators is absent
    // from older owners.
    for (const char* key : {"acknowledgments", "departed", "start_spectators"}) {
        if (!portable.contains(key)) continue;
        json mapped = json::array();
        for (const auto& value : portable.at(key)) {
            const auto connection = rebind(value.get<SessionProtocol::ConnectionID>());
            if (!connection) return json();
            mapped.push_back(connection);
        }
        local[key] = std::move(mapped);
    }
    return local;
}

bool MatchAuthority::Broadcast(const json& message, const Send& send) {
	bool sent = true;
	for (const auto& participant : participants_) sent = send(participant.connection, message) && sent;
	return sent;
}

bool MatchAuthority::Begin(const std::vector<Participant>& participants, const Send& send, std::size_t fighters) {
	if (generation_ == (std::numeric_limits<std::uint64_t>::max)()) return false;
	return BeginAtGeneration(participants, generation_ + 1, send, fighters);
}

bool MatchAuthority::BeginAtGeneration(const std::vector<Participant>& participants,
	std::uint64_t generation, const Send& send, std::size_t fighters) {
	if (phase_ != Phase::Idle || fighters < room::FighterCount || fighters > room::MaxFighterSeats || participants.size() < fighters ||
		participants.size() > room::MaxMatchParticipants || generation == 0 ||
		generation <= generation_ ||
		generation > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)()) ||
		std::all_of(room_.begin(), room_.end(), [](std::uint8_t b) { return b == 0; })) return false;
	std::vector<std::string> endpoints;
	std::set<Connection> connections;
	for (const auto& participant : participants) {
		const auto endpoint = identity_(participant.connection);
		if (endpoint.size() != 64 || !std::all_of(endpoint.begin(), endpoint.end(), [](char c) {
			return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
		}) || !connections.insert(participant.connection).second ||
			std::find(endpoints.begin(), endpoints.end(), endpoint) != endpoints.end()) return false;
		endpoints.push_back(endpoint);
	}
	generation_ = generation;
	participants_ = participants;
	fighters_ = fighters;
	acknowledgments_.clear();
	departed_.clear();
	spectatorsOptional_ = startReported_ = false;
	startSpectators_.clear();
	std::vector<json> grants;
	std::vector<SessionProtocol::ConnectionID> roster;
	for (const auto& participant : participants) roster.push_back(participant.member);
	for (std::size_t slot = 0; slot < participants.size(); ++slot) {
		grants.push_back(json{{"type", "game_prepare"}, {"version", 1}, {"room", room_},
			{"generation", generation_}, {"slot", slot}, {"roster", roster}, {"max_packet", GgpoMaximumPacket},
			{"local_identity", endpoints[slot]}, {"links", json::array()},
			// An offer that spectators need not hold back the fighters. It takes
			// effect only once P1 echoes it; see Acknowledge.
			{"spectators_optional", true}});
		match_topology::WriteFighters(grants.back(), fighters);
	}
	// Each edge (match_topology::Edges) has a unique capability shared only with its two endpoints.
	const std::vector<match_topology::Edge> edges = match_topology::Edges(fighters, participants.size());
	for (const auto& [waits, dials] : edges) {
		std::array<std::uint8_t, 32> capability;
#ifdef _WIN32
		if (BCryptGenRandom(nullptr, capability.data(), static_cast<ULONG>(capability.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
			phase_ = Phase::Idle; return false;
		}
#else
		if (getrandom(capability.data(), capability.size(), 0) != static_cast<ssize_t>(capability.size())) {
			phase_ = Phase::Idle; return false;
		}
#endif
		grants[waits]["links"].push_back(json{{"slot", dials}, {"peer", endpoints[dials]}, {"capability", capability}, {"dial", false}});
		grants[dials]["links"].push_back(json{{"slot", waits}, {"peer", endpoints[waits]}, {"capability", capability}, {"dial", true}});
#ifdef _WIN32
		SecureZeroMemory(capability.data(), capability.size());
#else
		// A volatile write loop the optimizer may not drop.
		for (volatile std::uint8_t* p = capability.data(); p != capability.data() + capability.size(); ++p) *p = 0;
#endif
	}
	// The grant JSON stays local memory until the fighters are told to connect.
	// Only its digest is retained in replicated authority state.
	capabilityDigest_ = PayloadDigest(json(grants));
	phase_ = Phase::Preparing;
	for (std::size_t slot = 0; slot < participants.size(); ++slot) {
		if (!send(participants[slot].connection, grants[slot])) {
			phase_ = Phase::Idle;
			participants_.clear();
			acknowledgments_.clear();
			departed_.clear();
			return false;
		}
	}
	grants_ = std::move(grants);
	return true;
}

bool MatchAuthority::Expects(Connection connection, const std::string& type, std::uint64_t generation) const {
	if (generation != generation_ || (phase_ != Phase::Preparing && phase_ != Phase::Connecting)) return false;
	if (type != (phase_ == Phase::Preparing ? "game_prepared" : "game_ready")) return false;
	// Once P1 accepts optional spectators, only its slot list decides who
	// starts. A reconnect may repeat a grant or connect; both are idempotent.
	if (!connection) return false;
	for (std::size_t seat = 0; seat < fighters_; ++seat)
		if (connection == Fighter(seat)) return true;
	return !spectatorsOptional_ && !acknowledgments_.count(connection) && IsLiveParticipant(connection);
}

bool MatchAuthority::Acknowledge(Connection connection, const json& message, const Send& send) {
	if (!Expects(connection, message.value("type", std::string()), message.value("generation", std::uint64_t(0)))) return true;
	const bool fromP1 = participants_.front().connection == connection;
	if (fromP1 && phase_ == Phase::Preparing && message.value("spectators_optional", false)) spectatorsOptional_ = true;
	if (fromP1 && phase_ == Phase::Connecting && spectatorsOptional_) {
		// P1 owns the spectator links, so it alone knows which of them came up.
		const auto slots = message.value("slots", json::array());
		if (!slots.is_array()) return true;
		std::set<Connection> ready;
		for (const auto& value : slots) {
			if (!value.is_number_integer() || value.get<long long>() < static_cast<long long>(fighters_)) return true;
			const auto slot = value.get<std::size_t>();
			if (slot >= participants_.size()) return true;
			if (!departed_.count(participants_[slot].connection)) ready.insert(participants_[slot].connection);
		}
		startSpectators_ = std::move(ready);
		startReported_ = true;
	}
	bool sent = true;
	if (fromP1 && phase_ == Phase::Preparing && !Acked(0)) {
		// Spectators that left before P1 adopted the generation (MemberDeparted).
		// Only now can P1 absorb their peer end, and only if it takes optional
		// spectators; otherwise it needs every participant.
		for (std::size_t slot = fighters_; slot < participants_.size(); ++slot) { // the spectators
			if (!departed_.count(participants_[slot].connection)) continue;
			if (!spectatorsOptional_) return End(send);
			sent = send(connection, json{{"type", "game_peer_end"}, {"generation", generation_}, {"slot", slot}}) && sent;
		}
	}
	acknowledgments_.insert(connection);
	return TryAdvance(send) && sent;
}

bool MatchAuthority::Acked(std::size_t slot) const {
	return slot < participants_.size() && acknowledgments_.count(participants_[slot].connection) != 0;
}

bool MatchAuthority::TryAdvance(const Send& send) {
	if (phase_ != Phase::Preparing && phase_ != Phase::Connecting) return true;
	if (spectatorsOptional_) {
		for (std::size_t seat = 0; seat < fighters_; ++seat)
			if (!Acked(seat)) return true;
		if (phase_ == Phase::Connecting && !startReported_) return true;
	} else {
		for (const auto& participant : participants_)
			if (!acknowledgments_.count(participant.connection) && !departed_.count(participant.connection)) return true;
	}
	acknowledgments_.clear();
	const auto sendLive = [&](const json& message) {
		bool sent = true;
		for (const auto& participant : participants_)
			if (!departed_.count(participant.connection)) sent = send(participant.connection, message) && sent;
		return sent;
	};
	if (phase_ == Phase::Preparing) {
		phase_ = Phase::Connecting;
		grants_.clear();
		// A spectator still preparing keeps this and connects once it is ready.
		return sendLive(json{{"type", "game_connect"}, {"generation", generation_}});
	}
	bool sent = true;
	if (spectatorsOptional_) {
		// A spectator whose link to P1 did not come up sits this generation
		// out. P1 has already dropped that link and will not add it to GGPO.
		for (std::size_t slot = fighters_; slot < participants_.size(); ++slot) { // the spectators
			const auto connection = participants_[slot].connection;
			if (departed_.count(connection) || startSpectators_.count(connection)) continue;
			departed_.insert(connection);
			sent = send(connection, json{{"type", "game_end"}, {"generation", generation_}}) && sent;
		}
	}
	phase_ = Phase::Started;
	return sendLive(json{{"type", "game_start"}, {"generation", generation_}}) && sent;
}

bool MatchAuthority::End(const Send& send) {
	if (phase_ == Phase::Idle) return true;
	const bool sent = Broadcast(json{{"type", "game_end"}, {"generation", generation_}}, send);
	Reset();
	return sent;
}

void MatchAuthority::CancelPreparation() {
	if (phase_ != Phase::Started) Reset();
}

void MatchAuthority::Reset() {
	phase_ = Phase::Idle;
	fighters_ = room::FighterCount;
	acknowledgments_.clear();
	participants_.clear();
	departed_.clear();
	capabilityDigest_.clear();
	grants_.clear();
	spectatorsOptional_ = startReported_ = false;
	startSpectators_.clear();
}

bool MatchAuthority::RebindConnections(const std::vector<RebindEntry>& mapping) {
	std::vector<Participant> rebound;
	std::set<Connection> allHandles;
	std::set<std::pair<std::string, std::string>> allEndpoints;
	for (const auto& entry : mapping) {
		if (!entry.second || entry.first.host.empty() || entry.first.user.empty() ||
			!allHandles.insert(entry.second).second || !allEndpoints.emplace(entry.first.host, entry.first.user).second) return false;
	}
	std::set<Connection> handles;
	for (const auto& participant : participants_) {
		auto entry = std::find_if(mapping.begin(), mapping.end(), [&](const RebindEntry& value) {
			return value.first == participant.member;
		});
		if (entry != mapping.end()) {
			if (!handles.insert(entry->second).second) return false;
			rebound.push_back({entry->second, participant.member});
			continue;
		}
		// A Started spectator may have left the control roster while its native
		// slot remains in the frozen authority. Preserve that participant by
		// assigning a private non-transport handle; it will never be used for a
		// live send, but keeps the departed set and frozen slot addressable.
		if (!std::any_of(departed_.begin(), departed_.end(), [&](Connection value) {
			return value == participant.connection;
		})) return false;
		Connection preserved = participant.connection;
		while (allHandles.count(preserved) || handles.count(preserved)) {
			if (preserved == 1) return false;
			--preserved;
		}
		if (!handles.insert(preserved).second) return false;
		rebound.push_back({preserved, participant.member});
	}
	const auto remapSet = [&](const std::set<Connection>& source, std::set<Connection>& target) {
		for (const auto oldConnection : source) {
			auto prior = std::find_if(participants_.begin(), participants_.end(), [&](const Participant& participant) {
				return participant.connection == oldConnection;
			});
			if (prior == participants_.end()) return false;
			auto next = std::find_if(rebound.begin(), rebound.end(), [&](const Participant& participant) {
				return participant.member == prior->member;
			});
			if (next == rebound.end() || !target.insert(next->connection).second) return false;
		}
		return true;
	};
	std::set<Connection> reboundAcknowledgments, reboundDeparted, reboundStart;
	if (!remapSet(acknowledgments_, reboundAcknowledgments) || !remapSet(departed_, reboundDeparted) ||
		!remapSet(startSpectators_, reboundStart)) return false;
	participants_ = std::move(rebound);
	acknowledgments_ = std::move(reboundAcknowledgments);
	departed_ = std::move(reboundDeparted);
	startSpectators_ = std::move(reboundStart);
	return true;
}

bool MatchAuthority::RebindConnection(const SessionProtocol::ConnectionID& endpoint, Connection connection) {
	if (!connection) return false;
	std::vector<RebindEntry> mapping;
	mapping.reserve(participants_.size());
	for (const auto& participant : participants_)
		mapping.push_back({participant.member, participant.connection});
	const auto found = std::find_if(mapping.begin(), mapping.end(), [&](const RebindEntry& value) { return value.first == endpoint; });
	if (found == mapping.end()) return false;
	found->second = connection;
	return RebindConnections(mapping);
}

bool MatchAuthority::MemberDeparted(const Send& send) {
	// During a running fight the independent game connections own their lifetime.
	// Loss of a room member disables coordination but does not tear them down.
	return phase_ == Phase::Started || End(send);
}

bool MatchAuthority::MemberDeparted(Connection connection, const Send& send) {
	if (phase_ == Phase::Idle || std::none_of(participants_.begin(), participants_.end(),
		[&](const Participant& participant) { return participant.connection == connection; })) {
		return true;
	}
	if (!departed_.insert(connection).second) return true;
	const auto departed = std::find_if(participants_.begin(), participants_.end(),
		[&](const Participant& participant) { return participant.connection == connection; });
	const std::size_t slot = static_cast<std::size_t>(std::distance(participants_.begin(), departed));
	// Spectators are optional links on the P1 stream once the native fight has
	// started. Their departure must not tear down the two fighter sessions.
	// Preserve the original slot in the frozen roster and tell P1 to remove
	// only that link so future capabilities cannot be re-used for the peer.
	if (match_topology::SpectatorSlot(slot, fighters_) && (phase_ == Phase::Started || spectatorsOptional_)) {
		// Before the start this also retires the spectator from the barrier,
		// which may now be met.
		acknowledgments_.erase(connection);
		const bool sent = send(participants_.front().connection,
			json{{"type", "game_peer_end"}, {"generation", generation_}, {"slot", slot}});
		return TryAdvance(send) && sent;
	}
	// P1 drops a peer end for a generation it has not adopted yet, so a spectator
	// that leaves before P1's game_prepared waits: Acknowledge tells P1 then.
	if (match_topology::SpectatorSlot(slot, fighters_) && phase_ == Phase::Preparing && !Acked(0)) {
		acknowledgments_.erase(connection);
		return true;
	}
	return End(send);
}

bool MatchAuthority::Reconnected(Connection connection, const Send& send) const {
	if (!IsLiveParticipant(connection) || acknowledgments_.count(connection)) return true;
	if (phase_ == Phase::Connecting) return send(connection, json{{"type", "game_connect"}, {"generation", generation_}});
	if (phase_ != Phase::Preparing) return true;
	const auto participant = std::find_if(participants_.begin(), participants_.end(),
		[&](const Participant& value) { return value.connection == connection; });
	const auto slot = static_cast<std::size_t>(std::distance(participants_.begin(), participant));
	// An authority restored from a checkpoint holds no grants to repeat.
	return slot >= grants_.size() || send(connection, grants_[slot]);
}

std::vector<Connection> MatchAuthority::LiveParticipants() const {
	std::vector<Connection> live;
	if (phase_ == Phase::Idle) return live;
	for (const auto& participant : participants_)
		if (!departed_.count(participant.connection)) live.push_back(participant.connection);
	return live;
}

bool MatchAuthority::IsLiveParticipant(Connection connection) const {
	return phase_ != Phase::Idle && !departed_.count(connection) && std::any_of(participants_.begin(), participants_.end(),
		[&](const Participant& participant) { return participant.connection == connection; });
}

Connection MatchAuthority::Fighter(std::size_t seat) const {
	if (phase_ == Phase::Idle || seat >= fighters_ || seat >= participants_.size() || departed_.count(participants_[seat].connection)) return 0;
	return participants_[seat].connection;
}

bool MatchAuthority::HasParticipant(const SessionProtocol::ConnectionID& endpoint) const {
	return phase_ != Phase::Idle && std::any_of(participants_.begin(), participants_.end(),
		[&](const Participant& participant) { return participant.member == endpoint; });
}

} }
