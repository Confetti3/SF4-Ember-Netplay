#pragma once
// ISteamUser017, the account interface both games' own Steam DLLs serve: SF4's
// steam_api.dll asks ISteamClient012 for it by version (sf4e__Steam.cxx), and
// SFV's steam_api64.dll (Steamworks 1.30) hands it out from its SteamUser()
// export. Neither DLL has a flat C API for it, so each call goes through the
// interface's vtable. Every call answers "not there" for a null interface.
// Game thread only.
#include <cstdint>
#include <vector>

#include "SteamId.hxx"

namespace sf4e { namespace steam {

// A method of an interface by its vtable position. The Steamworks classes
// overload none of the methods used, so MSVC and clang-cl keep declaration
// order (positions in SteamUser.cxx and sf4e__Steam.cxx).
template<class Method, class Object>
Method Slot(Object* object, int index) {
	Method method;
	*reinterpret_cast<void**>(&method) = (*reinterpret_cast<void***>(object))[index];
	return method;
}

// The signed-in account of `user` (an ISteamUser017), or none when there is no
// interface, Steam is offline, or the value names no individual.
SteamId UserSteamId(void* user);

// The account's ticket for this game (ISteamUser::GetAuthSessionTicket): it
// carries Steam's signed statement that the account owns the app, which a
// service checks without asking Steam. Empty without an interface or when Steam
// gave none. The ticket is cancelled as soon as it is copied: nothing asks
// Steam to vouch for a session with it.
std::vector<std::uint8_t> UserSessionTicket(void* user);

} }
