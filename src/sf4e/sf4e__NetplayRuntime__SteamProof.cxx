// The Steam proof (docs/design/STEAM_PROOF.md, "The game"): the account's
// ticket goes to a bridge ahead of the first public room request to it each
// run, a create or ticket waits while it is in flight, and it goes again once
// the bridge's proof lapses or the door refuses a room request for it.
// netplay::steamproof::Proofs decides; this file asks the game for the ticket
// (Services::SteamSessionTicket, on the game thread, where the runtime ticks)
// and the helper to send it. The ticket names the account and its addresses:
// it is never logged.
#include "sf4e__NetplayRuntime.hxx"
#include "../common/CoordinationBytes.hxx"
#include "../session/TournamentAnswers.hxx"
#include <ctime>

namespace sf4e { namespace NetplayFacade {
namespace {
using netplay::steamproof::End;
using netplay::steamproof::Key;

// The proof a room request to `bridge` stands behind: the session player's on
// it. None without a service or a helper connection, where no request goes.
std::optional<Key> KeyOf(const std::string& bridge) {
	if (bridge.empty() || !runtime->room) return std::nullopt;
	return Key{bridge, runtime->room->Identity().emberId};
}

void TakeProof(const Key& key, const session::TournamentAnswer& answer) {
	const auto ending = session::SteamProofEnding(answer);
	const auto unixNow = static_cast<std::uint64_t>(std::time(nullptr));
	switch (ending.end) {
	case End::Held:
		spdlog::info("Steam proof: service {} holds the player's Steam account for {} more minutes", key.bridge,
			ending.expiresAt > unixNow ? (ending.expiresAt - unixNow) / 60 : 0);
		break;
	case End::NotTaken: spdlog::info("Steam proof: service {} takes no Steam account", key.bridge); break;
	case End::Refused: spdlog::warn("Steam proof: service {} refused the Steam ticket", key.bridge); break;
	case End::Failed:
		spdlog::info("Steam proof: not settled with service {} ({}); sent again after {} s", key.bridge,
			answer.ok ? std::string("bridge_invalid_response") : netplay::BridgeFlights::Reason(answer), netplay::steamproof::Proofs::HoldMs / 1000);
		break;
	}
	runtime->steamProofs.Answered(key, ending, GetTickCount64(), unixNow);
}

// Sends the ticket for `key` when it is due there.
void Prove(const Key& key, bool helperReady) {
	auto& proofs = runtime->steamProofs;
	// Without the helper nothing can go; the next room request asks again.
	if (!helperReady || !proofs.Due(key, GetTickCount64())) return;
	const std::vector<std::uint8_t> ticket = Game().services.SteamSessionTicket();
	if (ticket.empty()) {
		spdlog::info("Steam proof: Steam gave no ticket; none is sent this run");
		proofs.NoTicket();
		return;
	}
	// The ticket is for the product's own game (internal::WithGame), whose ownership the bridge checks.
	const nlohmann::json request = internal::WithGame({{"op", "steam_proof"}, {"bridge_id", key.bridge},
		{"ticket", coordination::Encode(reinterpret_cast<const char*>(ticket.data()), ticket.size())}});
	// Before the send, which answers at once when the helper cannot take it.
	proofs.Sending(key);
	SendFlight(request, helperReady, [key](const session::TournamentAnswer& answer) { TakeProof(key, answer); });
}
}

namespace internal {
void ProveSteam(const std::string& bridgeId, bool helperReady) {
	if (const auto key = KeyOf(bridgeId)) Prove(*key, helperReady);
}

void AfterSteamProof(const std::string& bridgeId, bool helperReady, std::function<void()> then) {
	const auto key = KeyOf(bridgeId);
	// No proof can stand behind it: the request goes, and fails on its own.
	if (!key) { then(); return; }
	Prove(*key, helperReady);
	runtime->steamProofs.After(*key, std::move(then));
}

void NoteRoomRefusal(const std::string& bridgeId, const std::string& failure) {
	if (const auto key = KeyOf(bridgeId)) runtime->steamProofs.RoomRefused(*key, failure, GetTickCount64());
}
} // namespace internal
} } // namespace sf4e::NetplayFacade
