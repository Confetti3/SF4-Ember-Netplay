// SessionServer: custom-room tables, per-table match authorities, projections and room broadcasts.

#include <string>
#include <utility>
#include <vector>
#include <algorithm>
#include <exception>
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "sf4e__SessionProtocol.hxx"
#include "sf4e__SessionServer.hxx"
#include "RoomMessageQueue.hxx"
#include "../netplay/PlayerPreferences.hxx"
#include "../common/SelectionPick.hxx"
#include "../common/sf4e__RollbackDiagnostics.hxx"

using nlohmann::json;

namespace SessionProtocol = sf4e::SessionProtocol;
namespace session = sf4e::session;
namespace room = sf4e::room;
namespace diag = sf4e::diag;
using sf4e::wire::FixedPoint;
using sf4e::SessionServer;

void SessionServer::EnableCustomRooms(const std::string& name, std::uint8_t capacity,
	std::uint64_t roomEpoch, room::Rules defaults, room::Charter charter) {
	if (_roomAuthority || !name.size()) return;
	_roomAuthority.reset(new room::RoomAuthority(name, capacity, roomEpoch, defaults, charter));
	_roomMatchData.clear();
	for (auto& authority : _roomMatchAuthorities) authority.reset();
	if (_matchAuthorizationConfigured) {
		for (auto& authority : _roomMatchAuthorities) {
			authority.reset(new session::MatchAuthority(_matchAuthorizationRoom, _matchAuthorizationIdentity));
		}
	}
}

bool SessionServer::EnableServerOwnedRooms(const std::string& name, std::uint8_t capacity,
	std::uint64_t roomEpoch, room::Rules defaults, room::DelayPolicy delayPolicy) {
	if (_roomAuthority) return false;
	room::Charter charter;
	charter.delayPolicy = delayPolicy;
	EnableCustomRooms(name, capacity, roomEpoch, defaults, charter);
	if (_roomAuthority && _roomAuthority->SetServerOwned()) return true;
	_roomAuthority.reset();
	return false;
}

void SessionServer::SetConnectionAdmission(session::Connection connection, Admission admission) {
	if (admission.account.empty()) _connectionAdmissions.erase(connection);
	else _connectionAdmissions[connection] = std::move(admission);
}

bool SessionServer::CloseServerOwnedRoom() {
	if (!_roomAuthority || !_roomAuthority->ServerOwned()) return false;
	if (_roomAuthority->SnapshotView().closed) return true;
	if (_recovery.Enabled()) {
		if (!_recovery.Writable() || _recoveryCandidateReady || _recovery.PendingProposal()) return false;
		BeginRecoveryCandidate();
		if (!_recoveryCandidateReady) return false;
	}
	const auto closed = _roomAuthority->CloseServerOwned();
	if (!closed.accepted) return false;
	for (auto& authority : _roomMatchAuthorities)
		if (authority && !authority->End(MatchSender())) _transportFailed = true;
	BroadcastRoomState(closed.events);
	return true;
}

// Read once the Leave has committed: a candidate could still be discarded, and
// RoomSnapshot is the committed view while one is open.
bool SessionServer::ServerOwnedRoomLeftEmpty() const {
	if (!_serverOwnedLeftEmpty || !_roomAuthority || !_roomAuthority->ServerOwned()) return false;
	if (_recoveryCandidateReady || _recovery.PendingProposal()) return false;
	const auto* snapshot = RoomSnapshot();
	return snapshot && snapshot->members.empty() && !snapshot->closed;
}

SessionServer::ServerOwnedRecord SessionServer::CommittedServerOwned() const {
	if (!_roomAuthority) return {};
	if (_hasRecoveryProjection) return _recoveryServerOwned;
	return {_roomAuthority->KickedAccounts(), _roomAuthority->WonGames(), _roomAuthority->MemberAccounts()};
}

sf4e::session::MatchAuthority* SessionServer::RoomMatchAuthority(std::uint8_t table) {
	return table < room::TableCount ? _roomMatchAuthorities[table].get() : nullptr;
}

const sf4e::session::MatchAuthority* SessionServer::RoomMatchAuthority(std::uint8_t table) const {
	return table < room::TableCount ? _roomMatchAuthorities[table].get() : nullptr;
}

std::uint8_t SessionServer::RoomTableForGeneration(std::uint64_t generation) const {
	if (_roomAuthority) {
		for (std::uint8_t table = 0; table < room::TableCount; ++table) {
			if (_roomAuthority->SnapshotView().tables[table].matchGeneration == generation &&
				_roomAuthority->SnapshotView().tables[table].phase == room::TablePhase::Playing) return table;
		}
	}
	for (std::uint8_t table = 0; table < room::TableCount; ++table) {
		if (_roomMatchAuthorities[table] && _roomMatchAuthorities[table]->Generation() == generation &&
			_roomMatchAuthorities[table]->GetPhase() != session::MatchAuthority::Phase::Idle) return table;
	}
	return static_cast<std::uint8_t>(room::TableCount);
}

bool SessionServer::IsRoomTableParticipant(session::Connection connection, std::uint8_t tableId) const {
	if (!_roomAuthority || tableId >= room::TableCount || roomMembers.find(connection) == roomMembers.end()) return false;
	const auto* authority = RoomMatchAuthority(tableId);
	return authority && authority->IsLiveParticipant(connection);
}

bool SessionServer::IsRoomTableFighter(session::Connection connection, std::uint8_t tableId) const {
	if (!IsRoomTableParticipant(connection, tableId)) return false;
	const auto* authority = RoomMatchAuthority(tableId);
	if (!connection) return false;
	for (std::size_t slot = 0; slot < authority->Fighters(); ++slot) if (authority->Fighter(slot) == connection) return true;
	return false;
}

void SessionServer::SendRoomTable(std::uint8_t tableId, const json& message) {
	if (!_roomAuthority || tableId >= room::TableCount) return;
	const auto* authority = RoomMatchAuthority(tableId);
	if (!authority) return;
	for (const auto connection : authority->LiveParticipants()) Respond(connection, message);
}

void SessionServer::ArriveAtRoomBarrier(session::Connection connection, bool loadBarrier, const json& release) {
	if (!_roomAuthority) return;
	for (std::uint8_t tableId = 0; tableId < room::TableCount; ++tableId) {
		const auto* authority = RoomMatchAuthority(tableId);
		if (!authority || authority->GetPhase() != session::MatchAuthority::Phase::Started ||
			!IsRoomTableParticipant(connection, tableId)) continue;
		auto& arrived = loadBarrier ? _roomBattleLoaded[tableId] : _roomPunchReady[tableId];
		const auto fightersHere = [&] {
			for (std::size_t slot = 0; slot < authority->Fighters(); ++slot) {
				const auto fighter = authority->Fighter(slot);
				if (!fighter || !arrived.count(fighter)) return false;
			}
			return true;
		};
		const bool open = fightersHere();
		arrived.insert(connection);
		if (open) Respond(connection, release);
		else if (fightersHere())
			for (const auto peer : authority->LiveParticipants()) if (arrived.count(peer)) Respond(peer, release);
		return;
	}
}

bool SessionServer::BeginAuthorizedTable(std::uint8_t tableId, std::uint64_t generation) {
	if (!_roomAuthority || !_matchAuthorizationConfigured || tableId >= room::TableCount) return false;
	auto* authority = RoomMatchAuthority(tableId);
	if (!authority) return false;
	const auto& snapshot = _roomAuthority->SnapshotView();
	const auto& table = snapshot.tables[tableId];
	if (table.phase != room::TablePhase::Playing || table.matchGeneration != generation || !room::SeatsFilled(table)) return false;
	const auto findMember = [&](room::MemberId id) -> const room::Member* {
		for (const auto& member : snapshot.members) if (member.id == id) return &member;
		return nullptr;
	};
	const auto connectionFor = [&](room::MemberId id) -> session::Connection {
		for (const auto& pair : roomMembers) if (pair.second == id) return pair.first;
		return 0;
	};
	std::vector<session::MatchAuthority::Participant> participants;
	std::set<room::MemberId> seen;
	const auto add = [&](room::MemberId id) {
		if (!id || !seen.insert(id).second) return false;
		const auto* member = findMember(id);
		if (!member) return false;
		const auto connection = connectionFor(id);
		const auto cid = cidMap.find(connection);
		if (!connection || cid == cidMap.end()) return false;
		participants.push_back({connection, cid->second});
		return true;
	};
	// The roster RoomAuthority froze for this generation: the fighters in seat
	// order, then every spectator not still retiring an earlier generation.
	const auto fighters = static_cast<std::size_t>(room::SeatCount(table));
	const auto roster = _roomAuthority->LiveMatchRoster(tableId);
	if (roster.size() < fighters) return false;
	for (const auto member : roster) if (!add(member)) return false;
	// Send the immutable native projection before any prepare grant. Clients
	// freeze their legacy game buffers when that grant arrives.
	for (const auto& participant : participants) ProjectRoomTable(participant.connection, tableId);
	// The native barriers belong to this generation alone.
	_roomBattleLoaded[tableId].clear();
	_roomPunchReady[tableId].clear();
	return authority->BeginAtGeneration(participants, generation, MatchSender(), fighters);
}

std::vector<room::Event> SessionServer::StartReadyTables(const std::vector<room::Event>& events) {
	std::vector<room::Event> started;
	for (const auto& event : events) {
		if (event.kind != room::Event::Kind::MatchReady) continue;
		const auto& table = _roomAuthority->SnapshotView().tables[event.table];
		// The stage P1 sent before its Ready; BeginMatch judges it.
		const auto stored = _roomMatchData.find(event.table);
		const auto stage = stored == _roomMatchData.end() || stored->second.stageID == SessionProtocol::MatchData::NoStage ?
			room::MatchStage::Unsent() : room::MatchStage::Sent(stored->second.stageID);
		const auto begun = _roomAuthority->BeginMatch(event.table, table.p1, table.p2, stage);
		if (!begun.accepted) continue;
		for (const auto& value : begun.events) {
			if (value.kind == room::Event::Kind::MatchStarted && !BeginAuthorizedTable(value.table, value.matchGeneration))
				_transportFailed = true;
			if (value.kind == room::Event::Kind::StageNotShared)
				spdlog::info("Server: table {} refused stage {}; P1's Ready was taken back", value.table, stage.id);
		}
		started.insert(started.end(), begun.events.begin(), begun.events.end());
	}
	return started;
}

void SessionServer::AdvanceCustomRoom(std::uint64_t nowMs) {
	if (!_roomAuthority) return;
	if (_recovery.Enabled() && !_recovery.Writable()) {
		if (!_roomAuthority->RecoveryPaused()) _roomAuthority->PauseForRecovery();
		// A permit's start window is the bridge's: it runs on through an outage.
		// ResumeRecovery and AdvanceTime age the permits on the other paths.
		_roomAuthority->AgePermitHolds(nowMs);
		if (_coordinationHealthy) {
			if (_passiveTimerClock && nowMs >= _passiveTimerClock)
				_roomAuthority->AdvancePausedTimers(nowMs - _passiveTimerClock);
			_passiveTimerClock = nowMs;
		} else _passiveTimerClock = 0;
		return;
	}
	if (_recovery.Enabled() && _roomAuthority->RecoveryPaused()) {
		if (_coordinationHealthy && _passiveTimerClock && nowMs >= _passiveTimerClock)
			_roomAuthority->AdvancePausedTimers(nowMs - _passiveTimerClock);
		_roomAuthority->ResumeRecovery(nowMs);
	}
	_passiveTimerClock = 0;
	if (_recovery.Enabled() && (_recoveryCandidateReady || _recovery.PendingProposal())) return;
	// Before a result deadline, AdvanceTime can only advance the local clock.
	// Keep that clock current without serializing a full checkpoint merely to
	// rediscover the unchanged room. RoomAuthority owns the deadline rules so a
	// paused unresolved result does not masquerade as recurring timer work.
	if (_recovery.Enabled()) {
		if (!_roomAuthority->HasDueTimerTransition(nowMs)) {
			_roomAuthority->AdvanceTime(nowMs);
			return;
		}
	}
	if (_recovery.Enabled()) {
		BeginRecoveryCandidate();
		if (!_recoveryCandidateReady) return;
	}
	const auto seated = SeatedFightersOf(_roomAuthority->SnapshotView());
	auto events = _roomAuthority->AdvanceTime(nowMs);
	ForgetReseatedMatchData(seated);
	// An expired spectator hold reports its table ready here.
	const auto started = StartReadyTables(events);
	events.insert(events.end(), started.begin(), started.end());
	if (!events.empty()) BroadcastRoomState(events);
	// Timer-driven table transitions can end an authority without a control
	// action.  Drop frozen member records only after every authority has
	// released the native slot, so a rematch on another table remains able to
	// rebind the departed endpoint.
	PruneFrozenMembers();
	if (_recovery.Enabled() && _recoveryCandidateReady && events.empty() && _candidate.effects.empty()) {
		// AdvanceTime records a monotonic clock even when no deadline fired. It
		// is not a room mutation worth a quorum round; preserve relative result
		// ages, however, by retaining any candidate whose room state changed.
		try {
			const auto current = RecoveryCheckpoint();
			json beforeRoom = _recoveryBaseline.value("room", json::object());
			json currentRoom = current.value("room", json::object());
			beforeRoom["time"] = 0;
			currentRoom["time"] = 0;
			// The first owner tick rebases a paused checkpoint to its local
			// monotonic clock. That bookkeeping is not a room outcome; compare
			// the stable state and relative ages only.
			for (auto* roomState : {&beforeRoom, &currentRoom}) {
				(*roomState)["recovery_paused"] = false;
				(*roomState)["result_since"] = json::array();
				(*roomState)["chat_times"] = json::array();
			}
			if (beforeRoom == currentRoom) DropRecoveryCandidate();
		} catch (...) { /* retain the candidate and fail closed */ }
	}
	if (_recovery.Enabled()) FinishRecoveryCandidate();
}

std::uint64_t SessionServer::NextRoomDueMs(std::uint64_t nowMs) const {
	return _roomAuthority ? _roomAuthority->NextDueMs(nowMs) : (std::numeric_limits<std::uint64_t>::max)();
}

SessionServer::SeatedFighters SessionServer::SeatedFightersOf(const room::Snapshot& snapshot) {
	SeatedFighters seated;
	for (std::size_t i = 0; i < room::TableCount; ++i) seated[i] = room::SeatedMembers(snapshot.tables[i]);
	return seated;
}

void SessionServer::ForgetReseatedMatchData(const SeatedFighters& before) {
	const auto now = SeatedFightersOf(_roomAuthority->SnapshotView());
	for (std::uint8_t table = 0; table < room::TableCount; ++table)
		if (now[table] != before[table]) _roomMatchData[table].Clear();
}

void SessionServer::SendRoomProjection(session::Connection connection) {
	if (!_roomAuthority) return;
	const auto member = roomMembers.find(connection);
	if (member == roomMembers.end()) return;
	// The table the member sits at, else the one they last chose: another
	// member's action can seat them elsewhere, and the projection tells them
	// whether they are p1 (who sends the stage).
	ProjectRoomTable(connection, RoomTableFor(connection));
}

void SessionServer::ProjectRoomTable(session::Connection connection, std::uint8_t tableId) {
	if (!_roomAuthority || tableId >= room::TableCount) return;
	const auto member = roomMembers.find(connection);
	if (member == roomMembers.end()) return;
	const auto& snapshot = _roomAuthority->SnapshotView();
	const auto& table = snapshot.tables[tableId];
	SessionProtocol::SessionDataUpdate update;
	update.matchGeneration = table.matchGeneration;
	// One native lobby per room; the table's pair and rules fill it in.
	update.lobbyData.id = {_identity, "1"};
	update.lobbyData.editionSelect = table.rules.editionSelect;
	update.lobbyData.gameRule = table.rules.gameRule;
	update.lobbyData.pairPlay = table.rules.pairPlay;
	update.lobbyData.roundCount = table.rules.roundCount;
	update.lobbyData.roundTime.integral = room::MatchRoundTime(snapshot, table);
	update.lobbyData.roundTime.fractional = 0;
	update.lobbyData.trainingMode = snapshot.practice;
	const auto dataFor = [&](room::MemberId id) -> const room::Member* {
		for (const auto& item : snapshot.members) if (item.id == id) return &item;
		return nullptr;
	};
	const auto cidFor = [&](const room::Member& roomMember) -> SessionProtocol::ConnectionID {
		for (const auto& mapping : roomMembers) if (mapping.second == roomMember.id) {
			const auto cid = cidMap.find(mapping.first);
			if (cid != cidMap.end()) return cid->second;
		}
		return {roomMember.connection.host, roomMember.connection.user};
	};
	for (const auto id : room::SeatedMembers(table)) {
		if (!id) {
			update.lobbyData.members.push_back(SessionProtocol::MemberData{});
			continue;
		}
		const auto* roomMember = dataFor(id);
		if (!roomMember) continue;
		SessionProtocol::MemberData data;
		data.connId = cidFor(*roomMember);
		data.name = roomMember->name;
		data.ip.clear(); data.port = 0; data.flags = 0;
		update.lobbyData.members.push_back(data);
	}
	// While a generation is live its native roster is the one BeginMatch froze
	// and the grant carries. table.spectators can also hold a member still
	// retiring the previous generation, which AcceptGrant would reject.
	const auto live = _roomAuthority->LiveMatchRoster(tableId);
	const std::vector<room::MemberId> spectators = live.empty()
		? table.spectators : std::vector<room::MemberId>(live.begin() + room::SeatCount(table), live.end());
	for (const auto id : spectators) {
		const auto* roomMember = dataFor(id);
		if (!roomMember) continue;
		SessionProtocol::MemberData data;
		data.connId = cidFor(*roomMember);
		data.name = roomMember->name;
		data.ip.clear(); data.port = 0; data.flags = 0;
		update.lobbyData.members.push_back(data);
	}
	update.matchData = _roomMatchData[tableId];
	// The native protocol keeps one delay per seat, and each client applies the
	// entry for its own slot. A Shared room fills both with the match delay, so
	// every client plays at it; an Own room gives each seat the delay its fighter
	// chose at Ready. Neither needs a protocol change.
	update.matchData.inputDelay[0] = room::SeatMatchDelay(snapshot, table, 0);
	update.matchData.inputDelay[1] = room::SeatMatchDelay(snapshot, table, 1);
	// A table of pairs' match carries its partners (their picks as they sent them), a singles table's none.
	update.matchData.partners.resize(room::SeatCount(table) - 2);
	for (std::size_t side = 0; side < update.matchData.partners.size(); ++side)
		update.matchData.partners[side].inputDelay = room::SeatMatchDelay(snapshot, table, 2 + static_cast<int>(side));
	update.matchData.lowerInputLag = room::MatchLowerLag(table);
	update.authorityTerm = _recovery.Authority().term;
	update.authorityRevision = _recovery.Authority().revision;
	Respond(connection, json(update));
}

std::uint8_t SessionServer::RoomTableFor(session::Connection connection) const {
	// A seated member acts at their seat's table. In an Arcade room someone
	// else's action can move them there (a set's end pairs the one waiting, a
	// seat left behind follows its waiter), which the table they last chose
	// does not know: their fighter, stage and seed would go to the old table.
	if (_roomAuthority) {
		if (const auto member = roomMembers.find(connection); member != roomMembers.end()) {
			const auto place = room::PlaceOf(_roomAuthority->SnapshotView(), member->second);
			if (place.kind == room::Place::Kind::Seat && place.table >= 0 && place.table < static_cast<int>(room::TableCount))
				return static_cast<std::uint8_t>(place.table);
		}
	}
	const auto selected = roomSelectedTables.find(connection);
	return selected == roomSelectedTables.end() || selected->second >= room::TableCount ? 0 : selected->second;
}

int SessionServer::RoomSeatFor(session::Connection connection, std::uint8_t tableId) const {
	if (!_roomAuthority || tableId >= room::TableCount) return -1;
	const auto roomMember = roomMembers.find(connection);
	if (roomMember == roomMembers.end()) return -1;
	return room::SeatOfMember(_roomAuthority->SnapshotView().tables[tableId], roomMember->second);
}

SessionServer::ChatVersion SessionServer::CurrentChatVersion() const {
	ChatVersion version;
	if (!_roomAuthority) return version;
	const auto& chat = _roomAuthority->SnapshotView().chat;
	version.count = chat.size();
	version.last = chat.empty() ? 0 : chat.back().sequence;
	return version;
}

void SessionServer::EnableChatDelta(session::Connection connection, bool enabled) {
	for (auto& client : clients) if (client.conn == connection) { client.chatDelta = enabled; client.chatSent = false; }
}

void SessionServer::BroadcastRoomState(const std::vector<room::Event>& events) {
	if (!_roomAuthority) return;
	diag::ScopedTimer timer(diag::OP_ROOM_BROADCAST);
	const auto chat = CurrentChatVersion();
	for (auto& client : clients) {
		const auto member = roomMembers.find(client.conn);
		if (member == roomMembers.end()) continue;
		SessionProtocol::RoomSnapshotMessage snapshot;
		// Room chat is most of a snapshot and rarely changes. A client that
		// accepts it gets the chat only when its committed copy is stale;
		// while that copy is current the chat is not copied at all.
		snapshot.chatUnchanged = client.chatDelta && client.chatSent && client.chatVersion == chat;
		snapshot.snapshot = _roomAuthority->SnapshotFor(member->second, !snapshot.chatUnchanged);
		if (!snapshot.chatUnchanged && client.chatDelta) {
			// Counts as held once it commits; until then a later snapshot in the
			// same candidate, which supersedes this one, carries the chat too.
			if (_recovery.Enabled() && !_recoveryFlushing) _candidate.chatSent[client.conn] = chat;
			else { client.chatSent = true; client.chatVersion = chat; }
		}
		Respond(client.conn, json(snapshot));
		for (const auto& event : events) {
			// The snapshot already carries roster/chat changes. Wire events are
			// reserved for lifecycle notifications and the Ready timeout's chat
			// line. Table notifications are scoped to the member's selected table
			// to keep 16-member bursts within the helper queue bound. A terminal
			// replay goes to the members its receipt names, and a closed room or
			// a Ready timeout to everyone: the timeout is a line in every
			// member's room chat, and a table has at most one per ReadyTimeoutMs.
			if (event.kind == room::Event::Kind::SnapshotChanged ||
				event.kind == room::Event::Kind::ChatMessage ||
				event.kind == room::Event::Kind::MemberRemoved) continue;
			if (event.kind == room::Event::Kind::MatchEnded && event.terminalReplay) {
				const auto recipients = _roomAuthority->TerminalMembers(event.table, event.matchGeneration);
				if (std::find(recipients.begin(), recipients.end(), member->second) == recipients.end()) continue;
			} else if (event.kind != room::Event::Kind::RoomClosed && event.kind != room::Event::Kind::ReadyTimeout &&
				RoomTableFor(client.conn) != event.table) continue;
			SessionProtocol::RoomEventMessage eventMessage;
			eventMessage.event = event;
			Respond(client.conn, json(eventMessage));
		}
		SendRoomProjection(client.conn);
	}
}
