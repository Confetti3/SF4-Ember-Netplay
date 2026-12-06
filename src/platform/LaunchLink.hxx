#pragma once

// A browser link's way from a launcher to the game (common/LaunchLink.hxx), the same for every product, both ends here:
// to a game that is already running, through the link mailboxes (JoinLinkMailbox.hxx), and to a game the launcher is
// about to start, through the environment, which the game takes once at its start (TakeLaunchLink, called by the
// runtime, sf4e__NetplayRuntime.cxx). The environment holds at most one kind, in a variable of its own:
//   SF4E_JOIN_LINK         the room's code
//   SF4E_MATCH_LINK        "<bridge id> <match id>"
//   SF4E_PUBLIC_ROOM_LINK  "<bridge id> <room id>"
//   SF4E_CONNECT_LINK      the service's ID
//   SF4E_REPLAY_LINK       the replay file's path, as wide text (a path need not be ASCII)

#include "../common/LaunchLink.hxx"

namespace sf4e {
namespace platform {

// Hands `link` to the running game; the name of what was handed over (launch_link::Describe) when the game took it,
// nullptr when the link is empty or no game is listening.
const char* DeliverLaunchLink(const launch_link::Link& link);

// Names `link` in the environment the game inherits. Any kind the link does not hold is cleared, so a stale one never
// reaches the game.
void PassLaunchLink(const launch_link::Link& link);

// The game's side: the link its launcher named, each variable read and cleared (so the helper never inherits a code),
// and checked as a link handed over later is; none when no variable holds a valid one. Should several hold one (a
// launcher never names two), the first in launch_link::Parse's order is taken.
launch_link::Link TakeLaunchLink();

} // namespace platform
} // namespace sf4e
