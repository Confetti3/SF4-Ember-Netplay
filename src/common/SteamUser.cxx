#include "SteamUser.hxx"

namespace sf4e { namespace steam {
namespace {

// ISteamUser017 (isteamuser.h, Steamworks SDK v1.26 to v1.30): GetHSteamUser 0,
// BLoggedOn 1, GetSteamID 2, InitiateGameConnection 3, TerminateGameConnection 4,
// TrackAppUsageEvent 5, GetUserDataFolder 6, StartVoiceRecording 7,
// StopVoiceRecording 8, GetAvailableVoice 9, GetVoice 10, DecompressVoice 11,
// GetVoiceOptimalSampleRate 12, GetAuthSessionTicket 13, BeginAuthSession 14,
// EndAuthSession 15, CancelAuthTicket 16.
constexpr int UserGetSteamId = 2, UserGetAuthSessionTicket = 13, UserCancelAuthTicket = 16;
// HAuthTicket for "no ticket" (k_HAuthTicketInvalid).
constexpr std::uint32_t NoTicket = 0;
// Room for a ticket: the session part is 52 bytes and the ownership part
// grows by six bytes or more with each DLC the account owns.
constexpr int TicketCapacity = 8192;

// CSteamID is a class with constructors, so MSVC returns it through a hidden
// pointer the callee fills and hands back (on x86 and on x64 alike).
struct User {
	std::uint64_t* GetSteamID(std::uint64_t* result);
	std::uint32_t GetAuthSessionTicket(void* ticket, int capacity, std::uint32_t* length);
	void CancelAuthTicket(std::uint32_t ticket);
};

}

SteamId UserSteamId(void* interfacePointer) {
	User* const user = static_cast<User*>(interfacePointer);
	if (!user) return SteamId();
	std::uint64_t raw = 0;
	(user->*Slot<std::uint64_t* (User::*)(std::uint64_t*)>(user, UserGetSteamId))(&raw);
	SteamId id;
	return SteamId::FromValue(raw, id) ? id : SteamId();
}

std::vector<std::uint8_t> UserSessionTicket(void* interfacePointer) {
	User* const user = static_cast<User*>(interfacePointer);
	if (!user) return {};
	std::vector<std::uint8_t> ticket(TicketCapacity);
	std::uint32_t length = 0;
	const std::uint32_t handle = (user->*Slot<std::uint32_t (User::*)(void*, int, std::uint32_t*)>(user, UserGetAuthSessionTicket))(ticket.data(), TicketCapacity, &length);
	if (handle == NoTicket) return {};
	(user->*Slot<void (User::*)(std::uint32_t)>(user, UserCancelAuthTicket))(handle);
	if (length > ticket.size()) return {};
	ticket.resize(length);
	return ticket;
}

} }
