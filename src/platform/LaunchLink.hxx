#pragma once

// A launcher's two ways to act on a link the browser handed it (common/LaunchLink.hxx), the same for every product:
// to a game that is already running, through the link mailboxes (JoinLinkMailbox.hxx), and to a game it is about to
// start, through the environment the game reads once at its start (the runtime, sf4e__NetplayRuntime.cxx).

#include "../common/LaunchLink.hxx"

namespace sf4e {
namespace platform {

// Hands `link` to the running game; the name of what was handed over ("room link", "tournament match link", ...) when
// the game took it, nullptr when the link is empty or no game is listening.
const char* DeliverLaunchLink(const launch_link::Link& link);

// Names `link` in the environment the game inherits, for it to read once at its start and clear. Any kind the link
// does not hold is cleared, so a stale one never reaches the game.
void PassLaunchLink(const launch_link::Link& link);

} // namespace platform
} // namespace sf4e
