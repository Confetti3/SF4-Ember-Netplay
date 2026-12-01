#pragma once
// The keys the overlay's window procedure keeps from the game once Ember's menu
// has had them (HandleOverlayMessage): a replay's keys, Alt+Enter over a
// watched match, and Training's F5 to F8 and the player's bound F keys.
#include <windows.h>
#include "../common/ReplayTransport.hxx"

namespace sf4e { namespace overlay {
struct KeyOwners {
    // The replay's playback as the drawing thread last read it from the published View (replaytransport::KeysOf).
    replaytransport::KeyState replay;
    bool watchingStream = false, trainingAvailable = false;
};
bool KeepsKeyFromGame(UINT message, WPARAM w, LPARAM l, const KeyOwners& owners);
} }
