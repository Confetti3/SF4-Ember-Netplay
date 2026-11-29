#include "sf4e__SelfTest__Online.hxx"

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include "sf4e__Steam.hxx"

// The Steam test: asks the game's own Steam client for the account and for
// its ticket for this game, the two things a service's Steam proof is made of
// (docs/design/STEAM_PROOF.md), then asks the player's service for its public
// rooms as the Public rooms screen does. The ticket goes to that service
// ahead of the list, and the log says what the service made of it ("Steam
// proof: ..."). The ticket names the account and its addresses, so it goes
// only to the file SF4E_SELFTEST_STEAM_TICKET names (in hex, for a check
// outside the game), never to the log or the result file.
namespace sf4e { namespace selftest {
namespace {

using online::Now;

// Done: the outcome is written (Finish).
enum class Stage { Setup, Listing, Settling, Done };

struct Steam : Steps<Stage> {
	// The public room lists the runtime had finished before this one was asked.
	std::uint64_t listed = 0;
} s_steam;

// The ticket as Steam gives it, to the file named for it.
void KeepTicket(const std::vector<std::uint8_t>& ticket) {
	const std::wstring path = Environment(L"SF4E_SELFTEST_STEAM_TICKET");
	if (ticket.empty() || path.empty()) return;
	static const char digits[] = "0123456789abcdef";
	std::ofstream out(path, std::ios::trunc);
	for (const std::uint8_t byte : ticket) out << digits[byte >> 4] << digits[byte & 15];
	out << '\n';
	out.flush();
	Say(static_cast<bool>(out), "steam ticket file");
}

// The player's service: the one in use, else the first they trust.
std::string Service(const netplay::IdentityView& identity) {
	for (const auto& bridge : identity.bridges) if (bridge.active) return bridge.id;
	return identity.bridges.empty() ? std::string() : identity.bridges.front().id;
}

}

bool StartSteam() {
	const SteamId account = steam::LocalSteamId();
	Say(account.Present(), "steam account", account.Present() ? "signed in" : "none");
	const std::vector<std::uint8_t> ticket = steam::SessionTicket();
	Say(!ticket.empty(), "steam ticket", std::to_string(ticket.size()) + " bytes");
	KeepTicket(ticket);
	s_steam.Enter(Stage::Setup);
	return true;
}

void TickSteam() {
	Steam& run = s_steam;
	run.waited++;
	const auto now = Now();
	switch (run.stage) {
	case Stage::Setup: {
		if (!online::SetupReady(run, *now)) break;
		const std::string service = Service(now->identity);
		if (service.empty()) {
			if (run.Late(30)) run.Fail("service", "the player trusts none");
			break;
		}
		run.listed = now->publicRooms.listed;
		commands::Tournament command;
		command.tournament.op = netplay::tournament::Command::Op::RoomList;
		command.tournament.bridgeId = service;
		NetplayFacade::SubmitRuntimeCommand(std::move(command));
		run.Enter(Stage::Listing);
		break;
	}
	case Stage::Listing:
		if (now->publicRooms.listed != run.listed) {
			Say(now->publicRooms.error.empty(), "public rooms list",
				now->publicRooms.error.empty() ? std::to_string(now->publicRooms.rooms.size()) + " rooms" : now->publicRooms.error);
			run.Enter(Stage::Settling);
		}
		else if (run.Late(90)) run.Fail("public rooms list", "never answered");
		break;
	case Stage::Settling:
		// The proof went beside the list; its answer is in the log by now or soon.
		if (run.Late(5)) { run.Enter(Stage::Done); Finish(); }
		break;
	case Stage::Done:
		break;
	}
}

} }
