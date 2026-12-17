#include "IrohMatchSession.hxx"
#include "RoomQueries.hxx"
#include "../common/RoomLimits.hxx"
#include <algorithm>
#include <set>
#include <spdlog/spdlog.h>

namespace sf4e { namespace session {
namespace {
// What IrohRoom::Game returns, read in place: these reads run for every link
// on every tick, and a copy of the snapshot carries two strings.
const IrohRoom::GameSnapshot& GameOf(const IrohRoom& room, const std::string& peer) {
	static const IrohRoom::GameSnapshot none;
	const auto* game = room.FindGame(peer);
	return game ? *game : none;
}
}
using nlohmann::json;

IrohMatchSession::IrohMatchSession(SessionClient& client, std::shared_ptr<IrohRoom> room, Clock clock)
	: client_(client), room_(std::move(room)), clock_(std::move(clock)) {
	client_.RequireMatchAuthorization();
	WSADATA data; winsock_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
}
IrohMatchSession::~IrohMatchSession() {
	ReleasePortToGgpo(); ClearLinks();
	if (winsock_) WSACleanup();
}
void IrohMatchSession::ClearLinks() {
	for (auto& link : links_) SecureZeroMemory(link.capability.data(), link.capability.size());
	links_.clear(); spectatorEnds_.clear();
}
ULONGLONG IrohMatchSession::Now() const {
	return clock_ ? clock_() : GetTickCount64();
}
void IrohMatchSession::ReleasePortToGgpo() {
	if (reservedPort_ != INVALID_SOCKET) { closesocket(reservedPort_); reservedPort_ = INVALID_SOCKET; }
}
bool IrohMatchSession::Fail(const char* error) {
	// Logged here because the runtime reports a generic, translated reason
	// and Abort() clears this one; without the line a field log cannot tell
	// a helper, route, IPC or peer failure apart (ledger N-005).
	if (phase_ != Phase::Failed) {
		spdlog::warn("Match session failed: {} generation={} phase={}", error, generation_, static_cast<int>(phase_));
		// What this side was waiting on, and each link's last state: a setup
		// that ran out names the side whose link never came up, and why this
		// one waited (a parked game_connect, an unsent game_ready, a paused room).
		spdlog::warn("Match session failed: slot={} ready_sent={} pending_connect={} pending_start={} deadline_suspended={} queued_acks={}",
			slot_, readySent_, pendingConnect_, pendingStart_, deadlineSuspended_, pendingAcks_.size());
		LogLinks("Match session failed");
	}
	error_ = lastFailure_ = error; phase_ = Phase::Failed; return false;
}
void IrohMatchSession::LogLinks(const char* stage) const {
	if (!room_) return;
	for (const auto& link : links_) {
		const auto& game = GameOf(*room_, link.peer);
		spdlog::warn("{}: link peer={} slot={} dial={} state={} generation={} route={} sent={} received={} error='{}'",
			stage, link.peer.substr(0, 8), link.slot, link.dial, static_cast<int>(game.state), game.generation,
			RouteLabel(ClassifyRoute(game.route)), game.sentPackets, game.receivedPackets, game.error);
	}
}
bool IrohMatchSession::Acknowledge(const char* type, json extra) {
	if (!type || generation_ == 0) return Fail("match_control_send_failed");
	const std::string name(type);
	for (const auto& pending : pendingAcks_)
		if (pending.generation == generation_ && pending.type == name) return true;
	json message = std::move(extra);
	message["type"] = name; message["generation"] = generation_;
	const auto result = client_.Send(message, nullptr);
	if (result == SendResult::Queued) return true;
	// A temporary control outage is recoverable. Keep the logical
	// acknowledgement generation-bound and let Tick flush it once the room
	// stream is writable again; phase advancement remains valid because the
	// authority may already have committed the corresponding preparation.
	if (result == SendResult::NotConnected || result == SendResult::QueueFull) {
		if (pendingAcks_.size() >= 8) return Fail("match_control_queue_full");
		pendingAcks_.push_back({name, generation_, std::move(message)});
		return true;
	}
	return Fail("match_control_send_failed");
}

bool IrohMatchSession::FlushPendingAcks() {
	for (auto it = pendingAcks_.begin(); it != pendingAcks_.end();) {
		if (it->generation != generation_) { it = pendingAcks_.erase(it); continue; }
		const auto result = client_.Send(it->message, nullptr);
		if (result == SendResult::Queued) { it = pendingAcks_.erase(it); continue; }
		if (result == SendResult::NotConnected || result == SendResult::QueueFull) return true;
		return Fail("match_control_send_failed");
	}
	return true;
}

bool IrohMatchSession::ControlReadyForSetup() const {
    return room_ && room_->ReadyForMatch();
}

bool IrohMatchSession::StartConnecting() {
    if (phase_ != Phase::Prepared || !ControlReadyForSetup()) return false;
    for (const auto& link : links_) if (link.dial) {
        if (!room_->PrepareGame(link.peer, generation_, link.capability, client_._ggpoPort,
            GgpoMaximumPacket, true, RoleOf(link))) return Fail("match_connection_failed");
        mappingsPrepared_ = true;
    }
    phase_ = Phase::Connecting;
    // The committed connect instruction starts a new bounded phase. Waiting
    // for every participant to prepare listeners must not consume the time
    // allowed to establish those connections and commit their ready replies.
    // Duplicate instructions cannot renew this window: only Prepared enters.
    deadlineRemaining_ = 30000;
    deadline_ = Now() + deadlineRemaining_;
    deadlineSuspended_ = false;
    return true;
}

bool IrohMatchSession::StartQueuedSetup() {
	if (replacementRetiring_) {
		pendingGrant_ = nullptr;
		pendingGrantTerm_ = 0;
		waitingForProjection_ = false;
		pendingConnect_ = pendingStart_ = false;
		return true;
	}
    if (room_ && pendingGrantTerm_ &&
        room_->Coordination().term != pendingGrantTerm_) {
        // A private grant which has not been accepted belongs to the old
        // authority term and must not be replayed by a newly rebound room.
        // Once AcceptGrant has established helper mappings, however, the
        // native socket and those mappings remain owned by this generation
        // until the committed game_end path retires them.  Clearing them here
        // would lose the close bookkeeping (and can strand a live GGPO port).
        if (phase_ == Phase::Idle || phase_ == Phase::Ending) {
            pendingGrant_ = nullptr;
            pendingGrantTerm_ = 0;
			waitingForProjection_ = false;
            pendingConnect_ = pendingStart_ = false;
        } else {
            // This is an admitted generation.  Keep all setup state and let a
            // committed game_end drive normal Ending/native socket retirement;
            // avoid reapplying the term fence on every Tick meanwhile.
            pendingGrantTerm_ = 0;
        }
    }
    if (!ControlReadyForSetup()) return true;
    if (phase_ == Phase::Idle && !pendingGrant_.is_null()) {
		try { if (!AcceptGrant(pendingGrant_)) return false; }
        catch (const json::exception&) { return Fail("invalid_match_message"); }
		// A private grant and its separately committed public projection may
		// occupy different transport polls. Keep the exact grant staged until the
		// generation projection arrives or a term/cancel/timeout fence retires it.
		if (phase_ == Phase::Idle) return true;
		pendingGrant_=nullptr;
		pendingGrantTerm_=0;
		waitingForProjection_=false;
    }
    if (pendingConnect_ && phase_ == Phase::Prepared) {
        pendingConnect_=false;
        if (!StartConnecting()) return false;
    }
    // game_start can outrun this spectator's own ready report; it starts once
    // its link to P1 is up and that report has gone out.
    if (pendingStart_ && phase_ == Phase::Connecting && readySent_) {
        pendingStart_=false;
        EnterStarted();
    }
    return true;
}

// Every way into Started: the links are up, and the start's own window opens
// for the game to load the battle and run (StartTimeoutMs). It needs no room,
// so a control outage does not suspend it.
void IrohMatchSession::EnterStarted() {
	phase_ = Phase::Started;
	gameRunning_ = false;
	deadlineSuspended_ = false;
	deadline_ = Now() + StartTimeoutMs;
}

bool IrohMatchSession::AcceptGrant(const json& message) {
	const auto generation = message.at("generation").get<std::uint64_t>();
	if (generation <= generation_) return true; // A stale room message cannot reopen a match.
	lastFailure_.clear();
	if (phase_ != Phase::Idle || !winsock_ || message.at("version") != 1 ||
		message.at("room").get<std::array<std::uint8_t, 16>>() != room_->RoomId() ||
		message.at("local_identity").get<std::string>() != room_->LocalIdentity() ||
		message.at("max_packet").get<std::size_t>() != GgpoMaximumPacket) return Fail("invalid_match_permission");
	// The grant is this room's, for this PC: whatever fails from here on fails
	// this generation, which the abort must name.
	attempted_ = (std::max)(attempted_, generation);
	auto roster = message.at("roster").get<std::vector<SessionProtocol::ConnectionID>>();
	const auto slot = message.at("slot").get<std::size_t>();
	if (roster.size() < 2 || roster.size() > room::MaxMatchParticipants || slot >= roster.size() ||
		!(roster[slot] == client_._cid)) return Fail("invalid_match_roster");
	// Freeze first, then apply the separately committed projection for this
	// generation. Recovery delivery may place game_prepare before data_update;
	// comparing against the preceding Waiting roster would reject queued members
	// which BeginMatch has just promoted to native spectators.
	client_.FreezeRoomProjection();
	if (client_.GetRoomSnapshot().roomEpoch && !client_.ApplyPendingRoomProjection(generation)) {
		if (!waitingForProjection_) {
			waitingForProjection_ = true;
			deadlineRemaining_ = 30000;
			deadline_ = Now() + deadlineRemaining_;
			deadlineSuspended_ = false;
		}
		return true;
	}
	waitingForProjection_ = false;
	// _lobbyData is the local table projection. Room membership can be sixteen
	// members, while this native session contains two fighters and admitted
	// spectators for its selected table.
	if (roster.size() != client_._lobbyData.members.size()) return Fail("invalid_match_roster");
	for (std::size_t i = 0; i < roster.size(); ++i) if (!(roster[i] == client_._lobbyData.members[i].connId)) return Fail("stale_match_roster");
	// The grant's links must be exactly this slot's ends of the roster's links (match_topology: the fighters each to each,
	// P1 to each spectator), each to a distinct peer with a real capability.
	const auto fighters = match_topology::ReadFighters(message, roster.size());
	if (!fighters) return Fail("invalid_match_roster");
	const auto& edges = message.at("links");
	const std::vector<match_topology::End> expected = match_topology::EndsOf(slot, *fighters, roster.size());
	if (!edges.is_array() || edges.size() != expected.size()) return Fail("invalid_match_links");
	ClearLinks();
	std::vector<match_topology::End> ends;
	std::set<std::string> peers;
	for (const auto& edge : edges) {
		Link link{edge.at("slot").get<std::size_t>(), edge.at("peer").get<std::string>(),
			edge.at("capability").get<std::array<std::uint8_t, 32>>(), edge.at("dial").get<bool>()};
		if (!peers.insert(link.peer).second || link.peer == room_->LocalIdentity() || link.peer.size() != 64 ||
			std::all_of(link.capability.begin(), link.capability.end(), [](std::uint8_t b) { return b == 0; })) return Fail("invalid_match_link");
		ends.push_back({link.slot, link.dial});
		links_.push_back(std::move(link));
	}
	std::sort(ends.begin(), ends.end());
	if (ends != expected) return Fail("invalid_match_link");
	// A reservation from a generation that never reached GGPO is still open.
	ReleasePortToGgpo();
	if (failPortReservation_) return Fail("local_port_unavailable");
	reservedPort_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (reservedPort_ == INVALID_SOCKET) return Fail("local_port_unavailable");
	sockaddr_in address = {}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if (bind(reservedPort_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) return Fail("local_port_unavailable");
	int size = sizeof(address);
	if (getsockname(reservedPort_, reinterpret_cast<sockaddr*>(&address), &size) != 0) return Fail("local_port_unavailable");
	client_._ggpoPort = ntohs(address.sin_port);
	generation_ = generation; slot_ = slot; fighters_ = *fighters; roster_ = std::move(roster);
	// Remember the opponent from the frozen projection. Two links to the same
	// team in a drill must never feed an opponent's Auto delay history.
	const auto* table = room::LocalTable(client_.GetRoomSnapshot());
	const auto layout = table ? room::LayoutOf(*table) : room::LayoutOf(room::Teams::Singles, room::PairPlay::Scramble);
	const int across = layout.Opponent(static_cast<int>(slot));
	opponentPeer_.clear();
	if (across >= 0 && !LocalSpectating()) {
		for (const auto& link : links_) if (link.slot == static_cast<std::size_t>(across)) opponentPeer_ = link.peer;
	}
	pendingGrantTerm_ = room_ ? room_->Coordination().term : 0;
	readySent_ = mappingsPrepared_ = endSent_ = false;
	roomEndReceived_ = false;
	spectatorEnds_.clear();
	spectatorsOptional_ = message.value("spectators_optional", false);
	fighterReadyAt_ = 0;
	fighterClosedAt_ = 0;
	pendingAcks_.clear();
	pendingConnect_ = earlyConnectGeneration_ == generation;
	pendingStart_ = false;
	deadlineSuspended_ = false;
	deadlineRemaining_ = 30000;
	phase_ = Phase::Preparing; deadline_ = Now() + deadlineRemaining_;
	for (const auto& link : links_) if (!link.dial) {
		if (!room_->PrepareGame(link.peer, generation_, link.capability, client_._ggpoPort, GgpoMaximumPacket, false,
			RoleOf(link))) return Fail("match_listener_failed");
		mappingsPrepared_ = true;
	}
	return true;
}

void IrohMatchSession::End() {
	// The match's own teardown ends every link that is left.
	spectatorEnds_.clear();
	if (phase_ != Phase::Idle && phase_ != Phase::Failed) {
		pendingAcks_.clear();
		phase_ = Phase::Ending;
		teardown_.RequestEnd();
	}
}

bool IrohMatchSession::Abort() {
	if (phase_ == Phase::Idle) {
		pendingGrant_ = nullptr;
		pendingGrantTerm_ = 0;
		waitingForProjection_ = false;
		pendingConnect_ = pendingStart_ = false;
		pendingAcks_.clear();
		return true;
	}
	// A helper close timeout is terminal for this room epoch. Keep the failed
	// fence in place until the application closes the room; re-entering Ending
	// would permit a later match to reuse a port while the old bridge is still
	// alive.
	if (phase_ == Phase::Failed && error_ == "match_teardown_timeout") {
		if (room_) room_->Leave();
		return false;
	}
	// The native caller owns the socket retirement boundary. Once it calls
	// Abort, use the normal helper teardown path but do not wait for a room
	// authority game_end that may never arrive after a failed preparation.
	phase_ = Phase::Ending;
	teardown_.RequestEnd();
	roomEndReceived_ = true;
	spectatorEnds_.clear();
	pendingGrant_ = nullptr;
	waitingForProjection_ = false;
	pendingAcks_.clear();
	error_.clear();
	return true;
}

bool IrohMatchSession::BeginReplacement() {
	replacementRetiring_ = true;
	return Abort();
}

bool IrohMatchSession::CanReplace(bool ggpoOwnsSocket) const {
	if (ggpoOwnsSocket || reservedPort_ != INVALID_SOCKET) return false;
	if (!generation_) return true;
	if (!endSent_) return false;
	if (!mappingsPrepared_) return true;
	return room_ && std::all_of(links_.begin(), links_.end(), [&](const Link& link) {
		const auto& game = GameOf(*room_, link.peer);
		return game.generation == generation_ && game.state == IrohRoom::GameState::Closed;
	});
}

bool IrohMatchSession::CanBeginReplacement(bool ggpoOwnsSocket) const {
	return !ggpoOwnsSocket && phase_ != Phase::Started && phase_ != Phase::Failed;
}

bool IrohMatchSession::Tick(bool ggpoOwnsSocket) {
	if (phase_ == Phase::Failed) return false;
	json message;
		while (client_.TakeGameplayMessage(message)) {
		try {
			const auto type = message.at("type").get<std::string>();
			// Every gameplay message carries the generation it was issued for.
			// A grant staged by game_prepare has not been applied yet, so
			// instructions addressed to that generation arrive before the native
			// projection does and must be read against the staged value. A grant
			// generation is never zero, so zero stands for "nothing staged".
			const auto messageGeneration = message.at("generation").get<std::uint64_t>();
			const std::uint64_t staged = pendingGrant_.is_null()
				? 0 : pendingGrant_.at("generation").get<std::uint64_t>();
			if (replacementRetiring_ &&
				(type == "game_prepare" || type == "game_connect" || type == "game_start")) continue;
			if (type == "game_prepare") {
				if (messageGeneration <= generation_) continue;
				if (phase_ == Phase::Ending || phase_ == Phase::Idle) {
					if (!pendingGrant_.is_null() && pendingGrant_.at("generation") != message.at("generation")) return Fail("overlapping_match_permission");
					if (pendingGrant_.is_null()) {
						pendingGrant_ = std::move(message);
						pendingGrantTerm_ = room_ ? room_->Coordination().term : 0;
						waitingForProjection_ = false;
					}
				} else {
					return Fail("overlapping_match_permission");
				}
				continue;
			}
			// A committed cancellation may arrive for a future grant while the
			// previous generation is still closing. Consume it before the generic
			// generation fence so the stale private permission cannot reopen.
			if (staged && type == "game_end" && messageGeneration == staged) {
				pendingGrant_=nullptr; pendingGrantTerm_=0; waitingForProjection_=false; pendingConnect_=pendingStart_=false;
				continue;
			}
			// The fighters' barrier can release game_connect in the same poll as
			// this member's grant. Remember it for that exact staged generation;
			// a cancellation or term fence drops the grant and with it this note.
			if (staged && type == "game_connect" && messageGeneration == staged) {
				earlyConnectGeneration_ = messageGeneration;
				continue;
			}
			if (messageGeneration != generation_) continue;
			if (type == "game_peer_end") {
				const auto peerSlot = message.at("slot").get<std::size_t>();
				if (phase_ == Phase::Ending) continue;
				// Only local P1 owns spectator edges. A peer-end for a fighter or
				// a non-P1 recipient is an authority/protocol mismatch. Before the
				// native session is Started, the fixed GGPO roster cannot shrink;
				// fail setup so the authority can issue a fresh reduced grant.
				if (slot_ != 0 || !SpectatorSlot(peerSlot) || peerSlot >= roster_.size()) return Fail("invalid_match_peer_end");
				// Without the authority's optional-spectator offer a pre-start
				// peer end cannot be absorbed: the older authority still waits
				// for that spectator.
				if (phase_ != Phase::Started && !spectatorsOptional_) return Fail("spectator_peer_ended_before_start");
				auto link = std::find_if(links_.begin(), links_.end(), [&](const Link& candidate) {
					return candidate.slot == peerSlot;
				});
				if (link == links_.end()) continue; // Tolerate a late duplicate event.
				// A started match ends it with P1's own drops (EndSpectatorStream),
				// later this Tick: a full helper queue waits instead of failing the room.
				if (phase_ == Phase::Started) { QueueSpectatorEnd(peerSlot); continue; }
				if (!DropSpectatorLink(link)) return false;
				continue;
			}
			if (type == "game_end") { roomEndReceived_ = true; End(); continue; }
			if (type == "game_connect" && phase_ == Phase::Prepared) {
				if (!ControlReadyForSetup()) pendingConnect_=true;
				else if (!StartConnecting()) return false;
			} else if (type == "game_connect" && phase_ == Phase::Preparing) {
				// The fighters may be told to connect before this spectator has
				// prepared; connect as soon as it has.
				pendingConnect_=true;
			} else if (type == "game_start" && phase_ == Phase::Connecting) {
				if (!ControlReadyForSetup() || !readySent_) pendingStart_=true;
				else EnterStarted();
			}
		} catch (const json::exception&) { return Fail("invalid_match_message"); }
	}
	// A coordinated control outage is not a setup failure. Preserve the
	// remaining relative deadline while the room is non-writable, then rebase
	// it on the first healthy clock value. Committed game_end messages above
	// are still processed, so native ownership is retained until teardown.
	const auto now = Now();
	const bool coordinatedPause = room_ && !ControlReadyForSetup();
	if (coordinatedPause && phase_ != Phase::Started && phase_ != Phase::Ending &&
		(phase_ != Phase::Idle || waitingForProjection_) && !deadlineSuspended_) {
		deadlineRemaining_ = now < deadline_ ? deadline_ - now : 0;
		deadlineSuspended_ = true;
	} else if (!coordinatedPause && deadlineSuspended_) {
		deadline_ = now + deadlineRemaining_;
		deadlineSuspended_ = false;
	}
	if (!FlushPendingAcks()) return false;
	if (phase_ == Phase::Ending) {
		if (ggpoOwnsSocket) return true;
		ReleasePortToGgpo();
		if (!endSent_) {
			if (mappingsPrepared_ && !room_->EndMatch(generation_)) {
				// A failed first dispatch cannot establish a safe helper-close
				// boundary. Fail closed while native ownership is already gone;
				// no later match may reuse a stale helper mapping.
				return Fail("match_teardown_failed");
			}
			endSent_ = true;
			// The helper timer starts only after native GGPO has released the
			// socket and this game generation has dispatched its close command.
			if (mappingsPrepared_) teardown_.DispatchHelperClose(now);
		}
		const bool closed = std::all_of(links_.begin(), links_.end(), [&](const Link& link) {
			return GameOf(*room_, link.peer).state == IrohRoom::GameState::Closed;
		});
		// A spectator owns one inbound edge and no seat, so an unconfirmed helper
		// close is not worth its room membership: stop waiting and return to the
		// room. Fighters keep the fail-closed branch below. The mapping is
		// released too, or PrepareGame would refuse every later match.
		// A spectator whose helper links all closed before the room's game_end
		// has lost its stream: the host dropped it, or the fight went on without
		// it. It has no result to report, so it goes back to the room at once.
		// Only fighters wait for game_end, because their result report depends
		// on it. With every helper edge closed the port is safe, so a fighter's
		// missing game_end fails after a bounded wait through the ordinary
		// recoverable abort, which stays in the room.
		const bool spectator = SpectatorSlot(slot_);
		if (!spectator && closed && !roomEndReceived_) {
			teardown_.ArmRoomEnd(now);
			if (teardown_.RoomEndTimedOut(now)) return Fail("match_room_end_timeout");
		}
		const bool spectatorAbandon = spectator && (closed ? !roomEndReceived_ : teardown_.HelperTimedOut(now, closed));
		if (spectatorAbandon) room_->AbandonMatch(generation_);
		if ((closed && roomEndReceived_) || spectatorAbandon) {
			phase_ = Phase::Idle; ClearLinks(); teardown_ = MatchTeardownTiming();
			// The helper mappings and native socket are both retired here. Keep
			// projection release at the coordinator boundary so direct session
			// users cannot observe the prior table as a fresh match roster.
			client_.ReleaseRoomProjection();
			// A next generation may already be committed while the old helper
			// links close.  Keep it staged until the room is writable and its
			// checkpoint effects have been activated.
			if (!StartQueuedSetup()) return false;
		} else if (teardown_.HelperTimedOut(now, closed)) {
			// A missing close acknowledgement means the helper may still forward
			// packets. Fail closed and tear down the room epoch instead of clearing
			// bookkeeping and allowing a fresh match to reuse this local port.
			pendingGrant_ = nullptr;
			waitingForProjection_ = false;
			roomEndReceived_ = true;
			// Name every link's last known state and the helper's load, so a
			// field log shows which close never arrived (F-008).
			LogLinks("Match teardown");
			if (room_) {
				const auto& load = room_->HelperLoad();
				spdlog::warn("Match teardown: helper load samples={} actor_lag_max_us={} actor_body_max_us={} event_queue_free_min={} last_event={} last_event_age_ms={}",
					load.samples, load.actorTickLagMaxUs, load.actorTickBodyMaxUs, load.eventQueueFreeMin,
					load.lastEventType, load.lastEventMs ? GetTickCount64() - load.lastEventMs : 0);
			}
			if (room_) room_->Leave();
			return Fail("match_teardown_timeout");
		}
		return true;
	}
	if (!StartQueuedSetup()) return false;
	if (phase_ == Phase::Idle) {
		if (waitingForProjection_ && !deadlineSuspended_ && now > deadline_) return Fail("match_setup_timeout");
		return true;
	}
	const bool started = phase_ == Phase::Started;
	if ((!started || !gameRunning_) && !deadlineSuspended_ && now > deadline_)
		return Fail(started ? "match_start_timeout" : "match_setup_timeout");
	if (phase_ == Phase::Preparing) {
		const bool waiting = std::all_of(links_.begin(), links_.end(), [&](const Link& link) {
			const auto state = GameOf(*room_, link.peer).state;
			return link.dial || state == IrohRoom::GameState::Waiting || state == IrohRoom::GameState::Ready;
		});
		if (waiting) {
			// P1 accepts the authority's offer, which switches the start barrier
			// to the two fighters.
			json extra = json::object();
			if (slot_ == 0 && spectatorsOptional_) extra["spectators_optional"] = true;
			if (!Acknowledge("game_prepared", std::move(extra))) return false;
			phase_ = Phase::Prepared;
		}
	}
	if (phase_ == Phase::Started) FlushSpectatorEnds();
	if (phase_ == Phase::Connecting || phase_ == Phase::Started) {
		const bool optionalSpectators = slot_ == 0 && (phase_ == Phase::Started || spectatorsOptional_);
		bool fighterReady = true, spectatorsReady = true;
		for (auto link = links_.begin(); link != links_.end();) {
			const auto state = GameOf(*room_, link->peer).state;
			const bool closed = state == IrohRoom::GameState::Closed || state == IrohRoom::GameState::Closing;
			if (closed && optionalSpectators && SpectatorSlot(link->slot)) {
				// Started: through the pending ends, on the next Tick's flush.
				if (phase_ == Phase::Started) { QueueSpectatorEnd(link->slot); ++link; continue; }
				if (!DropSpectatorLink(link)) return false;
				continue;
			}
			if (closed) {
				if (!fighterClosedAt_) fighterClosedAt_ = now;
				if (now - fighterClosedAt_ < PeerCloseGraceMs) { fighterReady = false; ++link; continue; }
                const auto failure=GameOf(*room_, link->peer).error;
                return Fail(failure.empty()?"gameplay_connection_lost":failure.c_str());
            }
			const bool up = state == IrohRoom::GameState::Ready;
			if (slot_ == 0 && SpectatorSlot(link->slot)) spectatorsReady = spectatorsReady && up;
			else fighterReady = fighterReady && up;
			++link;
		}
		if (!readySent_ && fighterReady && !ReportReady(now, spectatorsReady)) return false;
	}
	return true;
}

// Sends game_ready once this client's links allow it. False only on failure.
bool IrohMatchSession::ReportReady(ULONGLONG now, bool spectatorsReady) {
	json extra = json::object();
	if (slot_ == 0 && spectatorsOptional_) {
		if (!fighterReadyAt_) fighterReadyAt_ = now;
		if (!spectatorsReady) {
			if (now - fighterReadyAt_ < SpectatorGraceMs) return true;
			// Late spectators sit this generation out.
			for (auto link = links_.begin(); link != links_.end();) {
				if (SpectatorSlot(link->slot) && GameOf(*room_, link->peer).state != IrohRoom::GameState::Ready) {
					if (!DropSpectatorLink(link)) return false;
				} else ++link;
			}
		}
		// P1 owns the spectator links, so it reports which of them came up.
		json slots = json::array();
		for (const auto& link : links_) if (SpectatorSlot(link.slot)) slots.push_back(link.slot);
		extra["slots"] = std::move(slots);
	} else if (!spectatorsReady) return true;
	if (!Acknowledge("game_ready", std::move(extra))) return false;
	readySent_ = true;
	return true;
}

// All four fighters in a pair match can wait for a direct path. A link
// involving a spectator must start immediately, from either endpoint.
IrohRoom::GameRole IrohMatchSession::RoleOf(const Link& link) const {
	return SpectatorSlot(link.slot) || SpectatorSlot(slot_) ? IrohRoom::GameRole::Spectator : IrohRoom::GameRole::Fighter;
}

bool IrohMatchSession::DropSpectatorLink(std::vector<Link>::iterator& link) {
	if (!room_->EndPeer(link->peer, generation_)) return Fail("spectator_teardown_failed");
	SecureZeroMemory(link->capability.data(), link->capability.size());
	link = links_.erase(link);
	return true;
}

bool IrohMatchSession::EndSpectatorStream(std::size_t slot) {
	if (slot_ != 0 || !SpectatorSlot(slot) || phase_ != Phase::Started || !room_) return false;
	const bool live = std::any_of(links_.begin(), links_.end(), [&](const Link& link) { return link.slot == slot; });
	if (!live) return false;
	QueueSpectatorEnd(slot);
	FlushSpectatorEnds();
	if (std::find(spectatorEnds_.begin(), spectatorEnds_.end(), slot) != spectatorEnds_.end())
		spdlog::info("Match: helper queue full; ending spectator slot {} generation={} on a later tick", slot, generation_);
	return true;
}

void IrohMatchSession::QueueSpectatorEnd(std::size_t slot) {
	if (std::find(spectatorEnds_.begin(), spectatorEnds_.end(), slot) == spectatorEnds_.end()) spectatorEnds_.push_back(slot);
}

void IrohMatchSession::FlushSpectatorEnds() {
	for (auto pending = spectatorEnds_.begin(); pending != spectatorEnds_.end();) {
		const auto slot = *pending;
		const auto link = std::find_if(links_.begin(), links_.end(), [&](const Link& candidate) { return candidate.slot == slot; });
		const auto result = link == links_.end() ? IrohRoom::PeerEnd::Ended : room_->TryEndPeer(link->peer, generation_);
		// The helper's queue is full this tick; the next one tries again.
		if (result == IrohRoom::PeerEnd::Busy) { ++pending; continue; }
		// Unlike DropSpectatorLink, a refusal does not fail this match. The
		// room is not Ready, and the spectator's own handling ends its wait.
		if (result == IrohRoom::PeerEnd::Refused)
			spdlog::warn("Match: the room refused to end spectator slot {} generation={}", slot, generation_);
		else if (link != links_.end()) {
			SecureZeroMemory(link->capability.data(), link->capability.size());
			links_.erase(link);
		}
		pending = spectatorEnds_.erase(pending);
	}
}

bool IrohMatchSession::StreamSourceClosed() const {
	if (!SpectatorSlot(slot_) || !room_) return false;
	return std::any_of(links_.begin(), links_.end(), [&](const Link& link) {
		if (link.slot != 0) return false;
		const auto& game = GameOf(*room_, link.peer);
		return game.generation != generation_ || game.state == IrohRoom::GameState::Closing ||
			game.state == IrohRoom::GameState::Closed;
	});
}

std::uint16_t IrohMatchSession::RemotePort(const SessionProtocol::ConnectionID& member) const {
	if (phase_ != Phase::Started && phase_ != Phase::Ending) return 0;
	for (const auto& link : links_) if (roster_[link.slot] == member) {
		const auto& game = GameOf(*room_, link.peer);
		return game.state == IrohRoom::GameState::Ready && game.generation == generation_ ? game.virtualPort : 0;
	}
	return 0;
}

} }
