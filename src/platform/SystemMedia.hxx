#pragma once
#include <memory>
#include "../common/SystemMediaModel.hxx"

// The Windows media controls as the music player's System media source
// (docs/design/MUSIC_PLAYER.md): the current media session of any app, read
// and pressed on a thread of this service's own, which starts at the first
// Read or Ask and lives as long as the process. It reads every half second
// while a screen reads, and waits for the next Read or Ask otherwise.
// Nothing here runs on the game or the drawing thread, and every system call
// is looked up at run time, so the sidecar loads where Windows has no media
// controls (Wine and Proton, older Windows): there it reads Unavailable with why.
namespace sf4e { namespace platform { namespace system_media {
// What plays now; a screen that shows it reads it, which starts the service
// and keeps it reading. Any thread.
std::shared_ptr<const media::Snapshot> Read();
// What the service read last, without starting it or keeping it reading. Any thread.
std::shared_ptr<const media::Snapshot> Peek();
// One of the session's buttons; false when it does not take it now. Any thread.
bool Ask(media::Order order);
} } }
