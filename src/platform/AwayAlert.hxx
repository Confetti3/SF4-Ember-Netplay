#pragma once

// A call back from Training or a ready challenge, told to a player whose game
// window is behind another or minimized (common/AwayAlert.hxx). Every game
// tells it the same way; only the window is the game's.
struct HWND__;

namespace sf4e { namespace platform {

// Game thread, from the transition that decides the call or the challenge,
// once for each, so it comes whether or not frames are drawn. While `window`
// is away the taskbar button flashes until the window comes forward, and
// with sound on a chime plays through Windows at volumePercent. Nothing
// without a window. Never waits on either.
void AnnounceAway(HWND__* window, bool sound, int volumePercent, const char* what);

} }
