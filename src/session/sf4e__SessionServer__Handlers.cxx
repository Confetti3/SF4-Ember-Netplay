// SessionServer: one handler per inbound message type, called from Step().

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
#include "../common/JsonDump.hxx"
#include "../netplay/PlayerPreferences.hxx"
#include "../common/SelectionPick.hxx"
#include "../common/GameCatalog.hxx"
#include "../common/sf4e__RollbackDiagnostics.hxx"

using nlohmann::json;

namespace SessionProtocol = sf4e::SessionProtocol;
namespace session = sf4e::session;
namespace room = sf4e::room;
namespace diag = sf4e::diag;
using sf4e::wire::FixedPoint;
using sf4e::SessionServer;

void SessionServer::HandleSessionHello(session::Connection conn, const json& msg, const session::Message& incoming) {
	SessionProtocol::SessionHelloMsg hello;
	try { msg.get_to(hello); }
	catch (const std::exception&) { spdlog::warn("Server: malformed session hello"); return; }
	SessionProtocol::SessionHelloResp cidMsg;
	cidMsg.cid.host = _identity;
	cidMsg.cid.user = std::to_string(conn);
	// Native room CIDs must survive transport-handle churn.  The
	// helper-backed authorization resolver already has the fresh
	// authenticated endpoint for this connection, while the numeric
	// handle is only a local socket slot and can be reused after a
	// takeover.
	if (_matchAuthorizationConfigured && _matchAuthorizationIdentity) {
		const auto stable = _matchAuthorizationIdentity(conn);
		if (!stable.empty()) cidMsg.cid.user = stable;
	}
	cidMap[conn] = cidMsg.cid;
	SessionProtocol::JoinResult admissionResult = SessionProtocol::JOIN_OK;
	bool admitted = false;
	if (!hello.admission.is_null() && !hello.admission.empty()) {
		try {
			SessionProtocol::SessionJoinRequest admission = hello.admission.get<SessionProtocol::SessionJoinRequest>();
			if (!admission.customRooms || admission.roomProtocol != room::ProtocolVersion) admissionResult = SessionProtocol::JR_REQUEST_INVALID;
			else admissionResult = RegisterToWait(conn, cidMsg.cid, admission.Admission(incoming.peerAddress));
			admitted = admissionResult == SessionProtocol::JOIN_OK;
			if (admitted) EnableChatDelta(conn, admission.roomChatDelta);
		} catch (const std::exception&) { admissionResult = SessionProtocol::JR_REQUEST_INVALID; }
	}
	if (admitted) {
		cidMsg.roomMember = roomMembers[conn];
		cidMsg.authenticatedEndpoint = roomPeerIdentities[cidMsg.roomMember];
		cidMsg.incarnation = roomIncarnations[cidMsg.roomMember];
		// The bootstrap hello is the complete custom-room admission.
		// Journal its initial room projection in this same candidate so
		// the client never needs the legacy join_req round trip.
		_dataDirty = true;
	}
	// A bare hello and an admission rejection are transport handshakes,
	// not room effects. An admitted hello is journaled with the room
	// member so it cannot expose a provisional roster before commit.
	if (admitted) Respond(conn, json(cidMsg));
	else if (!_transport || !_transport->Send(conn, DumpJson(json(cidMsg)))) _transportFailed = true;
	if (!admitted && !hello.admission.is_null() && !hello.admission.empty()) {
		SessionProtocol::SessionJoinReject reject; reject.result = admissionResult;
		if (!_transport || !_transport->Send(conn, DumpJson(json(reject)))) _transportFailed = true;
	}
}

void SessionServer::RefuseRoomAction(session::Connection conn, room::MemberId member, std::uint64_t actionId, room::RejectReason reason) {
	SessionProtocol::RoomResultMessage refused;
	refused.result.accepted = false;
	refused.result.reason = reason;
	refused.actionId = actionId;
	refused.result.snapshot = _roomAuthority->SnapshotFor(member);
	Respond(conn, json(refused));
}

room::RejectReason SessionServer::ServerRefusal(session::Connection conn, room::MemberId member, const room::Action& action) const {
	// Who is silenced is the bridge's word, not the room's.
	if (room::IsSpeech(action.kind)) {
		const auto admission = _connectionAdmissions.find(conn);
		if (admission != _connectionAdmissions.end() && _silencedAccounts.count(admission->second.account)) return room::RejectReason::Silenced;
	}
	// A table's keeper readies only over the fighter and edition they won with,
	// as the match data the game starts from holds them: a pick the host
	// refused (HandleSetChara) or a pairing's cleared data would start them
	// as someone else.
	if (action.kind == room::ActionKind::Ready && action.table < room::TableCount) {
		// A table with no match data yet reads as the empty data it starts from.
		const auto data = _roomMatchData.find(action.table);
		const auto chara = data == _roomMatchData.end() ? SessionProtocol::MatchData().chara : data->second.chara;
		const int seat = RoomSeatFor(conn, action.table);
		if (seat >= 0 && seat < 2 && !_roomAuthority->FighterAllowed(member, chara[seat].charaID, selection::FromNative(chara[seat]).edition))
			return room::RejectReason::Unauthorized;
	}
	return room::RejectReason::None;
}

void SessionServer::HandleRoomAction(session::Connection conn, const json& msg, std::vector<room::Event>& deferredRoomEvents) {
	SessionProtocol::RoomActionMessage actionMessage;
	try { msg.get_to(actionMessage); }
	catch (const std::exception&) {
		SessionProtocol::RoomResultMessage invalid;
		invalid.result.accepted = false;
		invalid.result.reason = room::RejectReason::StaleRoom;
		Respond(conn, json(invalid));
		return;
	}
	const auto roomMember = roomMembers.find(conn);
	if (roomMember == roomMembers.end()) return;
	const auto refusal = ServerRefusal(conn, roomMember->second, actionMessage.action);
	if (refusal != room::RejectReason::None) {
		RefuseRoomAction(conn, roomMember->second, actionMessage.action.actionId, refusal);
		return;
	}
	const auto priorSnapshot = _roomAuthority->SnapshotCopy();
	if (actionMessage.action.kind == room::ActionKind::Leave) CaptureFrozenMember(roomMember->second, priorSnapshot);
	else if (actionMessage.action.kind == room::ActionKind::Kick) CaptureFrozenMember(actionMessage.action.target, priorSnapshot);
	SessionProtocol::RoomResultMessage response;
	response.actionId = actionMessage.action.actionId;
	auto& result = response.result;
	result = _roomAuthority->Apply(roomMember->second, actionMessage.action);
	const bool acknowledgment = actionMessage.action.kind == room::ActionKind::AcknowledgeTerminal;
	const bool receiptReplay = result.terminalReplay && _recovery.Enabled();
	const auto reply = [&] {
		result.snapshot = _roomAuthority->SnapshotFor(roomMember->second);
		if (result.accepted) {
			for (const auto& local : result.snapshot.members) {
				if (local.id == roomMember->second && local.table >= 0 && local.table < static_cast<std::int8_t>(room::TableCount))
					roomSelectedTables[conn] = static_cast<std::uint8_t>(local.table);
			}
		}
		// The receipt or tombstone can answer these again. Commit the digest
		// and deliver the full reply, but don't replicate another whole room.
		Respond(conn, json(response), !acknowledgment && !receiptReplay);
	};
	// A retry needs its own committed reply, not another table-wide game_end,
	// MatchEnded and projection burst. Replicas already replay both terminal
	// notifications from the committed receipt for every member still owed.
	// Non-replicated rooms rely on the explicit replay below.
	// Even a retry can release a held start. Then the new revision and its
	// MatchReady must still reach StartReadyTables and the normal broadcast.
	const bool duplicateAck = acknowledgment && result.accepted && result.events.empty();
	if ((duplicateAck || receiptReplay) && result.snapshot.revision == priorSnapshot.revision) {
		reply();
		return;
	}
	std::vector<room::Event> events = result.events;
	if (result.accepted && (actionMessage.action.kind == room::ActionKind::Leave ||
		actionMessage.action.kind == room::ActionKind::Unwatch ||
		actionMessage.action.kind == room::ActionKind::Watch || actionMessage.action.kind == room::ActionKind::Kick ||
		actionMessage.action.kind == room::ActionKind::Queue)) {
		const room::MemberId departedMember = actionMessage.action.kind == room::ActionKind::Kick
			? actionMessage.action.target : roomMember->second;
		const auto connectionFor = [&](room::MemberId id) -> session::Connection {
			for (const auto& mapping : roomMembers) if (mapping.second == id) return mapping.first;
			return 0;
		};
		const auto oldWasInTable = [&](const room::Table& table) {
			return room::SeatedAt(table, departedMember) ||
				std::find(table.spectators.begin(), table.spectators.end(), departedMember) != table.spectators.end() ||
				std::find(table.watchingNext.begin(), table.watchingNext.end(), departedMember) != table.watchingNext.end();
		};
		for (std::uint8_t tableId = 0; tableId < room::TableCount; ++tableId) {
			const auto& oldTable = priorSnapshot.tables[tableId];
			if (!oldWasInTable(oldTable) || (actionMessage.action.kind == room::ActionKind::Watch && tableId == actionMessage.action.table)) continue;
			auto* authority = RoomMatchAuthority(tableId);
			if (!authority || authority->GetPhase() == session::MatchAuthority::Phase::Idle) continue;
			const auto departing = connectionFor(departedMember);
			if (!departing || !authority->MemberDeparted(departing, MatchSender())) { _transportFailed = true; continue; }
			// A pre-start link or a fighter departure aborts the room
			// generation so the next grant is built from a fresh roster.
			const bool fighter = room::SeatedAt(oldTable, departedMember);
			if (fighter || authority->GetPhase() == session::MatchAuthority::Phase::Idle) {
				const auto current = _roomAuthority->SnapshotView().tables[tableId];
				if (current.phase == room::TablePhase::Playing || current.phase == room::TablePhase::Paused) {
					auto aborted = _roomAuthority->EndMatch(tableId, current.matchGeneration, room::MatchResult::Abort);
					if (aborted.accepted) events.insert(events.end(), aborted.events.begin(), aborted.events.end());
				}
			}
		}
	}
	const auto started = StartReadyTables(result.events);
	events.insert(events.end(), started.begin(), started.end());
	for (const auto& event : result.events) {
		if (event.kind == room::Event::Kind::MatchEnded) {
			auto* authority = RoomMatchAuthority(event.table);
			bool nativeEndSent = false;
			if (authority && authority->Generation() == event.matchGeneration &&
				authority->GetPhase() != session::MatchAuthority::Phase::Idle) {
				nativeEndSent = true;
				if (!authority->End(MatchSender())) _transportFailed = true;
			}
			// A terminal receipt can outlive MatchAuthority and the generic
			// effect journal. Replay the exact fighter generation directly
			// from the durable room ledger when native teardown was already
			// retired, so Ending cannot wait forever for an evicted game_end.
			if (event.terminalReplay && !nativeEndSent) {
				bool sent = true;
				for (const auto member : _roomAuthority->TerminalMembers(event.table, event.matchGeneration)) {
					for (const auto& mapping : roomMembers) {
						if (mapping.second != member) continue;
						sent = MatchSender()(mapping.first, json{{"type", "game_end"}, {"generation", event.matchGeneration}}) && sent;
						break;
					}
				}
				if (!sent) _transportFailed = true;
			}
		}
		else if (event.kind == room::Event::Kind::RoomClosed) {
			for (auto& authority : _roomMatchAuthorities) {
				if (authority && !authority->End(MatchSender())) _transportFailed = true;
			}
		}
		if (event.kind == room::Event::Kind::MemberRemoved && event.member != roomMember->second) {
			if (actionMessage.action.kind == room::ActionKind::Kick) {
				// A server-owned room bans the account inside the authority.
				auto identity = roomPeerIdentities.find(event.member);
				if (identity != roomPeerIdentities.end() && !priorSnapshot.serverOwned) roomBannedIdentities.insert(identity->second);
				for (const auto& kicked : roomMembers) {
					if (kicked.second != event.member) continue;
					SessionProtocol::RoomResultMessage kickedResponse;
					kickedResponse.result.accepted = false;
					kickedResponse.result.reason = room::RejectReason::MemberKicked;
					kickedResponse.result.snapshot = _roomAuthority->SnapshotCopy();
					kickedResponse.result.snapshot.localMember = 0;
					Respond(kicked.first, json(kickedResponse));
					break;
				}
			}
			ForgetRoomMember(event.member);
		}
	}
	reply();
	// An acknowledgement for a generation the ledger does not hold
	// means the client is acting on a stale MatchEnded. Send it the
	// receipts it actually owes so it can acknowledge those instead.
	if (!result.accepted && acknowledgment && result.reason == room::RejectReason::WrongGeneration)
		ReplayPendingTerminalEvents(conn, roomMember->second);
	if (result.accepted && actionMessage.action.kind == room::ActionKind::Leave) {
		_serverOwnedLeftEmpty = _roomAuthority->ServerOwned() && _roomAuthority->SnapshotView().members.empty();
		const auto leavingMember = roomMember->second;
		ForgetRoomMember(leavingMember);
	}
	if (result.accepted) {
		ForgetReseatedMatchData(SeatedFightersOf(priorSnapshot));
		_dataDirty = true;
		// Coalesce all room actions observed in this poll into one
		// snapshot/projection burst. Each action still receives its own
		// result, but 16-member rooms must not enqueue one full snapshot
		// per participant per action.
		deferredRoomEvents.insert(deferredRoomEvents.end(), events.begin(), events.end());
	}
}

void SessionServer::HandleMatchAcknowledgement(session::Connection conn, const json& msg,
	std::vector<room::Event>& events) {
	try {
		const auto generation = msg.value("generation", std::uint64_t(0));
		const auto table = RoomTableForGeneration(generation);
		auto* authority = RoomMatchAuthority(table);
		if (!authority) return;
		// A bound game whose permit window ran out during its preparation
		// is called off at the next step toward its start, so game_start
		// never goes out for it. A bound room seats its two fighters only,
		// so no departure can start the game instead. A game_start proposed
		// inside the window can still be committed after a same-term outage
		// and start then: that delay is bounded only by the commit latency
		// of its proposal. If no report arrives by start_by plus SILENT_SECS
		// (30 minutes), the bridge's maintenance moves the attempt to
		// review; reports after that are kept as evidence rather than
		// reconciled automatically.
		if (_roomAuthority->NativeStartExpired(table, generation) &&
			authority->Expects(conn, msg.at("type").get_ref<const std::string&>(), generation)) {
			if (!authority->End(MatchSender())) _transportFailed = true;
			const auto ended = _roomAuthority->EndMatch(table, generation, room::MatchResult::Cancel);
			if (!ended.accepted) { _transportFailed = true; return; }
			_roomBattleLoaded[table].clear();
			_roomPunchReady[table].clear();
			_roomMatchData[table].Clear();
			_dataDirty = true;
			events.insert(events.end(), ended.events.begin(), ended.events.end());
			return;
		}
		if (!authority->Acknowledge(conn, msg, MatchSender())) _transportFailed = true;
		if (authority->GetPhase() == session::MatchAuthority::Phase::Started)
			_roomAuthority->NativeStarted(table, generation);
	} catch (const json::exception&) { /* Malformed acknowledgment has no authority. */ }
}

void SessionServer::HandleJoinRequest(session::Connection conn, const json& msg, const session::Message& incoming, SessionProtocol::ConnectionID cid) {
	SessionProtocol::SessionJoinRequest request;
	const auto main=msg.find("mainFighter");
	// A fighter of the game, or -1 for none: an unsigned value at or past the
	// catalog's count is invalid, and so is a signed one that is neither -1 nor
	// a fighter.
	const auto validMain=[](const json& value) {
		if(!value.is_number_integer())return false;
		const int fighters=ember::Catalog().fighterCount;
		if(value.is_number_unsigned())return value.get<std::uint64_t>()<static_cast<std::uint64_t>(fighters);
		const auto id=value.get<std::int64_t>();
		return id==-1||(id>=0&&id<fighters);
	};
	const bool invalidMain=main!=msg.end()&&!validMain(*main);
	if(invalidMain) {
		SessionProtocol::SessionJoinReject reject;reject.result=SessionProtocol::JR_REQUEST_INVALID;
		Respond(conn,json(reject));return;
	}
	try {
		msg.get_to(request);
	}
	catch (const json::exception&) {
		spdlog::info("Server: could not deserialize join request");
		SessionProtocol::SessionJoinReject reject;
		reject.result = SessionProtocol::JR_REQUEST_INVALID;
		json rejectMsg = reject;
		Respond(conn, rejectMsg);
		return;
	}
	if (!request.customRooms || request.roomProtocol != room::ProtocolVersion) {
		SessionProtocol::SessionJoinReject reject;
		reject.result = SessionProtocol::JR_REQUEST_INVALID;
		Respond(conn, json(reject));
		return;
	}

	SessionProtocol::JoinResult joinResult = RegisterToWait(conn, cid, request.Admission(incoming.peerAddress));
	if (joinResult != SessionProtocol::JOIN_OK) {
		spdlog::info("Server: rejecting registration for reason {}", (int)joinResult);
		SessionProtocol::SessionJoinReject reject;
		reject.result = joinResult;
		json rejectMsg = reject;
		Respond(conn, rejectMsg);
		return;
	}
	EnableChatDelta(conn, request.roomChatDelta);

	_dataDirty = true;
}

void SessionServer::HandleSetChara(session::Connection conn, const json& msg) {
	const std::uint8_t tableId = RoomTableFor(conn);
	if (tableId >= room::TableCount) return;
	if (RoomMatchAuthority(tableId) && RoomMatchAuthority(tableId)->GetPhase() != session::MatchAuthority::Phase::Idle) return;
	const auto table = _roomAuthority->SnapshotView().tables[tableId];
	const int seat = RoomSeatFor(conn, tableId);
	if (seat == -1) {
		spdlog::info("Server: sender {} tried to set chara, but is not playing", conn);
		return;
	}

	SessionProtocol::PreBattleSetChara request;
	try {
		msg.get_to(request);
	}
	catch (const json::exception&) {
		spdlog::info("Server: could not deserialize SetConditionsRequest");
		return;
	}
	auto& matchData = _roomMatchData[tableId];
	const room::SeatView held = room::Seat(table, seat);
	const auto pick = selection::FromNative(request.chara);
	if (!_roomAuthority->FighterAllowed(held.member, pick.fighter, pick.edition)) {
		spdlog::info("Server: table {} seat {} keeps the fighter it won with; refused fighter {}", tableId, seat, request.chara.charaID);
		return;
	}
	// A seat that is Ready keeps the pick and payload it readied with.
	if (held.ready || !ember::ValidSeatPick(pick, request.seatPayload, table.rules.editionSelect, table.rules.gameRule)) {
		spdlog::info("Server: rejected unavailable or locked character selection from {}", conn);
		return;
	}
	if (seat < 2) {
		matchData.chara[seat] = request.chara;
		matchData.seatPayload[seat] = request.seatPayload;
	} else {
		matchData.partners.resize(room::SeatCount(table) - 2);
		matchData.partners[seat - 2].chara = request.chara;
		matchData.partners[seat - 2].seatPayload = request.seatPayload;
	}
	bool withdrew = false;
	if (_roomAuthority->SetMemberChara(held.member, {pick.fighter, pick.edition, pick.costume, pick.color, pick.ultra, request.seatPayload}, &withdrew)) {
		if (withdrew) spdlog::info("Server: table {} seat {} changed fighter to {}; the other seats' Readys were taken back", tableId, seat, request.chara.charaID);
		BroadcastRoomState({});
	}
	_dataDirty = true;
}

void SessionServer::HandleSetEnv(session::Connection conn, const json& msg) {
	const std::uint8_t tableId = RoomTableFor(conn);
	if (RoomSeatFor(conn, tableId) != 0) {
		spdlog::info("Server: sender {} tried to set env, but is not P1", conn);
		return;
	}
	SessionProtocol::PreBattleSetEnv request;
	try {
		msg.get_to(request);
	}
	catch (const json::exception&) {
		spdlog::info("Server: could not deserialize SetConditionsRequest");
		return;
	}
	const auto& table = _roomAuthority->SnapshotView().tables[tableId];
	if (table.ready[0] || table.phase != room::TablePhase::Waiting) return;
	_roomMatchData[tableId].rngSeed = request.rngSeed;
	_dataDirty = true;
}

void SessionServer::HandleSetStage(session::Connection conn, const json& msg) {
	const std::uint8_t tableId = RoomTableFor(conn);
	if (RoomMatchAuthority(tableId) && RoomMatchAuthority(tableId)->GetPhase() != session::MatchAuthority::Phase::Idle) return;
	// P1 submits the stage before its Ready message. P2 may already be ready.
	if (_roomAuthority->SnapshotView().tables[tableId].ready[0]) return;
	if (RoomSeatFor(conn, tableId) != 0) {
		spdlog::info("Server: sender {} tried to set stage, but is not P1", conn);
		return;
	}
	SessionProtocol::PreBattleSetStage request;
	try {
		msg.get_to(request);
	}
	catch (const json::exception&) {
		spdlog::info("Server: could not deserialize SetConditionsRequest");
		return;
	}

	_roomMatchData[tableId].stageID = request.stageID;
	_dataDirty = true;
}
