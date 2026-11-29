// The Steam proof (docs/design/STEAM_PROOF.md, "The game"): the account's
// ticket goes to a bridge ahead of the first public room request to it each
// run, and a create or ticket waits while it is in flight.
// netplay::steamproof::Proofs decides; this file asks Steam for the ticket (on
// the game thread, where the runtime ticks) and the helper to send it. The
// ticket names the account and its addresses: it is never logged.
#include "sf4e__NetplayRuntime.hxx"
#include "sf4e__Steam.hxx"
#include "../common/CoordinationBytes.hxx"
#include "../session/TournamentAnswers.hxx"

namespace sf4e { namespace NetplayFacade {
namespace {
using netplay::steamproof::End;
using netplay::steamproof::Key;

Key KeyOf(const std::string& bridge) {
	return {bridge, runtime->room ? runtime->room->Identity().emberId : std::string()};
}

void TakeProof(const Key& key, const session::TournamentAnswer& answer) {
	const auto decoded = answer.ok ? session::DecodeSteamProof(answer.data) : std::nullopt;
	const std::string failure = !answer.ok ? netplay::BridgeFlights::Reason(answer) : decoded ? std::string() : "bridge_invalid_response";
	const End end = netplay::steamproof::EndOf(failure, decoded);
	switch (end) {
	case End::Held: spdlog::info("Steam proof: service {} holds the player's Steam account until {}", key.bridge, decoded->expiresAt); break;
	case End::NotTaken: spdlog::info("Steam proof: service {} takes no Steam account", key.bridge); break;
	case End::Refused: spdlog::warn("Steam proof: service {} refused the Steam ticket", key.bridge); break;
	case End::Failed:
		spdlog::info("Steam proof: not settled with service {} ({}); sent again after {} s", key.bridge, failure,
			netplay::steamproof::Proofs::HoldMs / 1000);
		break;
	}
	runtime->steamProofs.Answered(key, end, GetTickCount64());
}
}

namespace internal {
void ProveSteam(const std::string& bridgeId, bool helperReady) {
	auto& proofs = runtime->steamProofs;
	const Key key = KeyOf(bridgeId);
	// Without the helper nothing can go; the next room request asks again.
	if (bridgeId.empty() || !helperReady || !proofs.Due(key, GetTickCount64())) return;
	const std::vector<std::uint8_t> ticket = steam::SessionTicket();
	if (ticket.empty()) {
		spdlog::info("Steam proof: Steam gave no ticket; none is sent this run");
		proofs.NoTicket();
		return;
	}
	const nlohmann::json request = {{"op", "steam_proof"}, {"bridge_id", bridgeId},
		{"ticket", coordination::Encode(reinterpret_cast<const char*>(ticket.data()), ticket.size())}};
	// Before the send, which answers at once when the helper cannot take it.
	proofs.Sending(key);
	SendFlight(request, helperReady, [key](const session::TournamentAnswer& answer) { TakeProof(key, answer); });
}

void AfterSteamProof(const std::string& bridgeId, bool helperReady, std::function<void()> then) {
	ProveSteam(bridgeId, helperReady);
	runtime->steamProofs.After(KeyOf(bridgeId), std::move(then));
}
} // namespace internal
} } // namespace sf4e::NetplayFacade
