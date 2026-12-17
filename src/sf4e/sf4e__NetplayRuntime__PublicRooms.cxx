// The bridge's public rooms: the list, and the admission (invitation and signed
// ticket) that creating or joining one returns. Requests go to the helper on
// the tournament channel and are answered by request id; the interface asks
// through DispatchPublicRooms, reads the result from the published status, and
// joins with the admission itself (a JoinInvite carrying the ticket). The
// moderation requests that keep their door (docs/design/MODERATION.md) and a
// player's report of another member answer into the same status. The first
// room request to a bridge each run sends the Steam proof ahead of it, and a
// create or ticket waits for that proof (sf4e__NetplayRuntime__SteamProof.cxx).
#include "sf4e__NetplayRuntime.hxx"
#include "../netplay/PlayerReports.hxx"
#include "../session/TournamentAnswers.hxx"
#include "../common/ProductIdentity.hxx"

namespace sf4e { namespace NetplayFacade {
namespace {
using netplay::tournament::Command;
using nlohmann::json;
using internal::SendBridgeRequest;
using netplay::BridgeFlights;

void FinishList(const std::string& error) {
	auto& rooms = runtime->publicRooms;
	rooms.loading = false;
	rooms.error = error;
	++rooms.listed;
}

void FinishAdmission(const std::string& failure, std::optional<netplay::publicrooms::Admission> admission = std::nullopt) {
	auto& rooms = runtime->publicRooms;
	runtime->admissionRequest = 0;
	rooms.answered = rooms.admitting;
	rooms.admitting = 0;
	rooms.failure = failure;
	rooms.admission = admission ? std::move(*admission) : netplay::publicrooms::Admission();
}

void TakeList(const session::TournamentAnswer& answer) {
	auto list = answer.ok ? session::DecodeRoomList(answer.data) : std::nullopt;
	if (list) {
		runtime->publicRooms.rooms = std::move(list->rooms);
		runtime->publicRooms.listedAt = list->listedAt;
		runtime->publicRooms.otherBuilds = list->otherBuilds;
	}
	FinishList(!answer.ok ? BridgeFlights::Reason(answer) : list ? std::string() : "bridge_invalid_response");
}

// Asks for a room_create or room_ticket and decodes what comes back, however it ended: what both a
// public room's Join and a friend's visit read (`failure` empty when `admission` is there). A refusal
// is also the Steam proof's to read: the door may no longer find the account it held.
std::uint64_t SendAdmission(const std::string& bridgeId, json request, bool helperReady, internal::AdmissionDone done) {
	// Sample at admission, not when listing rooms. A changed Steam user or a
	// client started since the last attempt takes effect without a restart.
	if (helperReady) {
		auto key = Game().services.SteamRoomKey(bridgeId);
		if (!key.empty()) request["steam_room_key"] = std::move(key);
	}
	return internal::SendFlight(request, helperReady, [bridgeId, done = std::move(done)](const session::TournamentAnswer& answer) {
		auto admission = answer.ok ? session::DecodeAdmission(answer.data) : std::nullopt;
		if (!answer.ok) {
			spdlog::info("Public rooms: refused: {}", BridgeFlights::Reason(answer));
			internal::NoteRoomRefusal(bridgeId, answer.reason);
		}
		done(!answer.ok ? BridgeFlights::Reason(answer) : admission ? std::string() : "bridge_invalid_response", std::move(admission));
	});
}

json TicketRequest(const std::string& bridgeId, const std::string& roomId) {
	return internal::WithGame({{"op", "room_ticket"}, {"bridge_id", bridgeId}, {"room_id", roomId}, {"build", Game().state.BuildId()}});
}

void DispatchList(const Command& command, bool helperReady) {
	auto& rooms = runtime->publicRooms;
	if (command.bridgeId.empty() || rooms.loading) return;
	if (rooms.bridge != command.bridgeId) {
		rooms.rooms.clear();
		rooms.otherBuilds = false;
	}
	rooms.bridge = command.bridgeId;
	rooms.loading = true;
	rooms.error.clear();
	// The list asks no account of anyone, so it goes beside the proof rather than after it.
	internal::ProveSteam(command.bridgeId, helperReady);
	// A request the helper cannot take ends at once, through the same handler.
	internal::SendFlight(internal::WithGame({{"op", "room_list"}, {"bridge_id", command.bridgeId}, {"build", Game().state.BuildId()}}), helperReady, TakeList);
}

// The one create or ticket request there is: a new one supersedes the one in
// flight, whose helper answer then names no request and is dropped, so an
// abandoned admission is never published. Every request is answered, if only
// with a refusal, under the identity the interface gave it.
void DispatchAdmission(const Command& command, bool helperReady) {
	if (!command.request) return;
	auto& rooms = runtime->publicRooms;
	// The flight it supersedes is forgotten, so its answer is dropped.
	runtime->flights.Forget(runtime->admissionRequest);
	runtime->admissionRequest = 0;
	rooms.admitting = command.request;
	const bool create = command.op == Command::Op::RoomCreate;
	if (command.bridgeId.empty()) { FinishAdmission("rooms_unavailable"); return; }
	if (create ? command.roomName.empty() || command.capacity < 2 : command.roomId.empty()) {
		FinishAdmission(create ? "invalid_name" : "room_not_found");
		return;
	}
	auto request = create ?
		internal::WithGame({{"op", "room_create"}, {"bridge_id", command.bridgeId}, {"name", command.roomName},
			{"capacity", command.capacity}, {"build", Game().state.BuildId()}}) :
		TicketRequest(command.bridgeId, command.roomId);
	// Only a room that asks for each player's own delay says so; the helper reads an absent key as the shared one.
	if (create && command.ownDelay) request["own_delay"] = true;
	// A new room shows where its creator plays from, unless they hid it or it is not set.
	if (const Area area = ShownArea(runtime->preferences.area, runtime->automaticArea); create && area != Area::None) request["area"] = AreaCode(area);
	// The door reads the Steam proof, so the request waits for one in flight.
	internal::AfterSteamProof(command.bridgeId, helperReady, [bridgeId = command.bridgeId, request = std::move(request), helperReady, create,
		admitting = command.request]() mutable {
		// A newer create or ticket took its place while it waited.
		if (runtime->publicRooms.admitting != admitting) return;
		runtime->admissionRequest = SendAdmission(bridgeId, std::move(request), helperReady, [](const std::string& failure, std::optional<netplay::publicrooms::Admission> admission) {
			FinishAdmission(failure, std::move(admission));
		});
		if (runtime->admissionRequest) spdlog::info("Public rooms: {} requested", create ? "create" : "ticket");
	});
}

void FinishModeration(std::uint64_t request, std::string failure, netplay::moderation::Standing standing = {}) {
	runtime->publicRooms.moderation = {request, std::move(failure), std::move(standing)};
}

// The code of conduct, a warning's acknowledgement or the standing read, each
// answered under the identity the interface gave it, if only with a refusal.
void DispatchModeration(const Command& command, bool helperReady) {
	const auto request = command.request;
	if (!request) return;
	if (command.bridgeId.empty()) { FinishModeration(request, "rooms_unavailable"); return; }
	json body = {{"bridge_id", command.bridgeId}};
	const bool reading = command.op == Command::Op::ModerationStanding;
	if (reading) body["op"] = "moderation_standing";
	else if (command.op == Command::Op::ConductAccept) {
		body["op"] = "conduct_accept";
		body["version"] = netplay::moderation::ConductVersion;
	} else {
		body["op"] = "warning_acknowledge";
		body["case"] = command.caseId;
	}
	internal::SendFlight(body, helperReady, [request, reading](const session::TournamentAnswer& answer) {
		if (!answer.ok) { FinishModeration(request, BridgeFlights::Reason(answer)); return; }
		if (!reading) { FinishModeration(request, {}); return; }
		auto standing = session::DecodeModerationStanding(answer.data);
		if (standing) FinishModeration(request, {}, std::move(*standing));
		else FinishModeration(request, "bridge_invalid_response");
	});
}

void FinishReport(std::uint64_t request, std::string failure) {
	runtime->publicRooms.report = {request, std::move(failure)};
}

// A report of another member of the public room this PC is in, answered under
// the identity the interface gave it, if only with a refusal.
void DispatchReport(const Command& command, bool helperReady) {
	const auto request = command.request;
	if (!request) return;
	if (command.bridgeId.empty()) { FinishReport(request, "rooms_unavailable"); return; }
	const json report = {{"room_id", command.roomId}, {"card", command.card},
		{"reason_code", netplay::reports::WordsOf(command.reason).wire}};
	internal::SendFlight({{"op", "player_report"}, {"bridge_id", command.bridgeId}, {"report", report}}, helperReady,
		[request](const session::TournamentAnswer& answer) {
			FinishReport(request, answer.ok ? std::string() : BridgeFlights::Reason(answer));
		});
}
}

namespace internal {
std::uint64_t SendBridgeRequest(const json& request) {
	std::uint64_t id = 0;
	std::string text;
	try { text = request.dump(); } catch (const json::exception&) { return 0; }
	return runtime->room && runtime->room->SendTournament(text, &id) ? id : 0;
}

json WithGame(json request) {
	const std::string game = ember::Product().roomGame ? ember::Product().roomGame : "";
	if (!game.empty() && game != "usf4") request["game"] = game;
	return request;
}

std::uint64_t SendFlight(const json& request, bool helperReady, netplay::BridgeFlights::Handler handler) {
	return runtime->flights.Begin(helperReady ? SendBridgeRequest(request) : 0, std::move(handler), GetTickCount64());
}

void DispatchPublicRooms(const Command& command, bool helperReady) {
	switch (command.op) {
	case Command::Op::RoomList: DispatchList(command, helperReady); return;
	case Command::Op::RoomCreate:
	case Command::Op::RoomTicket: DispatchAdmission(command, helperReady); return;
	case Command::Op::ModerationStanding:
	case Command::Op::ConductAccept:
	case Command::Op::WarningAcknowledge: DispatchModeration(command, helperReady); return;
	case Command::Op::PlayerReport: DispatchReport(command, helperReady); return;
	// The tournament dispatch sends no other op here.
	default: return;
	}
}

void RequestTicket(const std::string& bridgeId, const std::string& roomId, bool helperReady, AdmissionDone done) {
	// Not the interface's one admission: a visit's ticket neither replaces it nor is replaced by it.
	// It waits for a Steam proof in flight as a Join does.
	AfterSteamProof(bridgeId, helperReady, [bridgeId, roomId, helperReady, done = std::move(done)] {
		SendAdmission(bridgeId, TicketRequest(bridgeId, roomId), helperReady, done);
	});
}
} // namespace internal
} } // namespace sf4e::NetplayFacade
