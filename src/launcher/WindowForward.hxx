#pragma once

// A running game's window brought in front of the browser that handed a link to a second launcher, whichever product's
// launcher it is: how each finds the window differs (SF4 reads the window its game published, RunningGameFocus.hxx;
// SFxT looks among the game process's windows), bringing it forward does not. Win32 only, no logging.

#include <windows.h>

namespace sf4e {
namespace launcher {

// How BringForward ended: the window is in front, or Windows kept another in front and the taskbar button flashes.
enum class Forward { InFront, Flashed };

// `window` of process `pid` restored when minimized and brought forward. The browser that took the click started this
// process, which is why Windows lets it change the foreground window; when it does not, the taskbar button flashes.
inline Forward BringForward(HWND window, DWORD pid) {
	AllowSetForegroundWindow(pid);
	if (IsIconic(window)) {
		// What the taskbar sends to a minimized window. The game restores itself from its device reset as it does after
		// an alt-tab. The wait is bounded: a game that does not answer must not hold the launcher.
		DWORD_PTR ignored = 0;
		SendMessageTimeoutW(window, WM_SYSCOMMAND, SC_RESTORE, 0, SMTO_ABORTIFHUNG, 1000, &ignored);
	}
	SetForegroundWindow(window);
	if (GetForegroundWindow() == window) return Forward::InFront;
	FLASHWINFO flash{sizeof(flash), window, FLASHW_ALL | FLASHW_TIMERNOFG, 0, 0};
	FlashWindowEx(&flash);
	return Forward::Flashed;
}

} // namespace launcher
} // namespace sf4e
