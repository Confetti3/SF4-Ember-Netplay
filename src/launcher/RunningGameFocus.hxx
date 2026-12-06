#pragma once

// After a second launcher handed an ember: link to the running game, the
// player is still looking at the browser that started it. This brings the
// game's window forward so the match, room or replay can be seen.

#include <windows.h>

#include <spdlog/spdlog.h>

#include "../platform/GameWindowSection.hxx"
#include "WindowForward.hxx"

namespace sf4e {
namespace launcher {

// The window the game published, brought forward (BringForward).
inline void FocusRunningGame() {
	platform::GameWindowRecord game;
	if (!platform::ReadGameWindow(game)) {
		spdlog::info("No game window was published; nothing to bring forward");
		return;
	}
	// The record was written by the player's own process: only a window of
	// that process is touched.
	const HWND window = platform::PublishedWindow(game);
	if (!window) {
		spdlog::info("The published game window is gone; nothing to bring forward");
		return;
	}
	if (BringForward(window, game.pid) == Forward::InFront)
		spdlog::info("Brought the running game's window forward");
	else
		spdlog::info("Windows kept another window in front; flashed the running game's taskbar button");
}

} // namespace launcher
} // namespace sf4e
