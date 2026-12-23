#pragma once
// Rows and look-ups the Ember ID screens share.
#include "ApplicationShell.hxx"
#include "MenuRows.hxx"
#include "../common/Localization.hxx"
#include <algorithm>

namespace sf4e { namespace ui {
// A trusted service by its bridge ID, or null.
inline const netplay::IdentityBridge* FindBridge(const ShellView& v, const std::string& id) {
    const auto it = std::find_if(v.identity.bridges.begin(), v.identity.bridges.end(),
        [&](const netplay::IdentityBridge& bridge) { return bridge.id == id; });
    return it == v.identity.bridges.end() ? nullptr : &*it;
}
// A trusted service by its address, or null.
inline const netplay::IdentityBridge* FindOrigin(const ShellView& v, const std::string& origin) {
    const auto it = std::find_if(v.identity.bridges.begin(), v.identity.bridges.end(),
        [&](const netplay::IdentityBridge& bridge) { return bridge.origin == origin; });
    return it == v.identity.bridges.end() ? nullptr : &*it;
}
// One of the player's services: one they trusted, or a built-in one they
// used. A dormant built-in is trusted, so links naming it work, but it is no
// default, no Home guide and no background read until then.
inline bool CountsAsService(const netplay::IdentityBridge& bridge) { return !bridge.builtin || bridge.active; }
// The player's first service, or null.
inline const netplay::IdentityBridge* FirstService(const ShellView& v) {
    const auto it = std::find_if(v.identity.bridges.begin(), v.identity.bridges.end(), CountsAsService);
    return it == v.identity.bridges.end() ? nullptr : &*it;
}
// Why the runtime would not pass an identity request to the helper, in words.
inline std::string RefusalText(const ShellView& v) {
    return v.identityRefusal.empty() ? std::string(loc::T("identity.refused.helper")) : std::string(loc::T(v.identityRefusal.c_str()));
}
// A service's address, saying when it is built into this version of Ember.
inline std::string ServiceDetail(const netplay::IdentityBridge& bridge) {
    return bridge.builtin ? loc::Tf("identity.service_builtin", bridge.origin) : bridge.origin;
}
// Only the services offered on this screen can make a name ambiguous.
inline std::string ServiceLabel(const ShellView& v, const netplay::IdentityBridge& bridge, const netplay::IdentityBridge& selected) {
    for (const auto& other : v.identity.bridges)
        if (other.id != bridge.id && (CountsAsService(other) || other.id == selected.id) && other.name == bridge.name)
            return bridge.origin;
    return bridge.name.empty() ? bridge.origin : bridge.name;
}
inline MenuEntry ServiceRow(const ShellView& v, const netplay::IdentityBridge& selected) {
    auto row = Row("id-bridge", loc::T("identity.service"), ServiceDetail(selected));
    row.chosen = selected.id;
    row.userText = true;
    for (const auto& choice : v.identity.bridges) {
        if (!CountsAsService(choice) && choice.id != selected.id) continue;
        row.choices.push_back({choice.id, ServiceLabel(v, choice, selected), choice.origin});
        if (choice.id == selected.id) row.value = row.choices.back().label;
    }
    row.info = row.choices.size() < 2;
    return row;
}
// The confirmation dialog shows the action's detail without the service row.
inline std::string UnlinkDetail(const netplay::IdentityBridge& bridge, const char* message) {
    return bridge.origin + "\n" + loc::T(message);
}
} }
