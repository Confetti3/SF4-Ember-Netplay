#include "sf4e__SelfTest.hxx"

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include "sf4e__Steam.hxx"

// The Steam test: asks the game's own Steam client for the account and for
// its ticket for this game, the two things a service's Steam proof is made
// of. The ticket names the account and its addresses, so it goes only to the
// file SF4E_SELFTEST_STEAM_TICKET names (in hex, for a check outside the
// game), never to the log or the result file.
namespace sf4e { namespace selftest {

bool StartSteam() {
	const SteamId account = steam::LocalSteamId();
	Say(account.Present(), "steam account", account.Present() ? "signed in" : "none");
	const std::vector<std::uint8_t> ticket = steam::SessionTicket();
	Say(!ticket.empty(), "steam ticket", std::to_string(ticket.size()) + " bytes");
	const std::wstring path = Environment(L"SF4E_SELFTEST_STEAM_TICKET");
	if (!ticket.empty() && !path.empty()) {
		static const char digits[] = "0123456789abcdef";
		std::ofstream out(path, std::ios::trunc);
		for (const std::uint8_t byte : ticket) out << digits[byte >> 4] << digits[byte & 15];
		out << '\n';
		out.flush();
		Say(static_cast<bool>(out), "steam ticket file");
	}
	return true;
}

// Everything was asked at the start.
void TickSteam() { Finish(); }

} }
