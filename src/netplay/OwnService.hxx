#pragma once
// The product's own service: the bridge its build names (CMake EMBER_SERVICE in cmake/ember-library, SF4E_EMBER_SERVICE
// for a test build), which keeps its public rooms and its private rooms' points. A PC's Ember ID and trusted services are
// shared by every Ember product on it, so another product's service may be trusted too: what is the product's own goes
// to this one alone.
#ifndef SF4E_EMBER_SERVICE
#define SF4E_EMBER_SERVICE "https://bridge.embernetplay.link"
#endif
#include "AccountRoutes.hxx"
#include "IdentityView.hxx"

#include <algorithm>

namespace sf4e { namespace netplay {

inline constexpr const char* OwnServiceOrigin = SF4E_EMBER_SERVICE;

// The product's own service among the trusted ones in `identity`, while the Ember ID is ready; none otherwise.
inline const IdentityBridge* OwnService(const IdentityView& identity) {
    if (identity.state != "ready") return nullptr;
    const auto it = std::find_if(identity.bridges.begin(), identity.bridges.end(),
        [](const IdentityBridge& bridge) { return bridge.origin == OwnServiceOrigin; });
    return it == identity.bridges.end() ? nullptr : &*it;
}

// Where this product's game sends `ask` (AccountRoutes.hxx GameServiceFor, by ProductIdentity::gameService), given the
// service the caller has selected and its own in `identity`. Empty: none now.
inline std::string GameServiceFor(Ask ask, const IdentityView& identity, const std::string& selected) {
    const IdentityBridge* own = OwnService(identity);
    return GameServiceFor(ember::Product().gameService, ask, GameServices{selected, own ? own->id : std::string()});
}

} }
