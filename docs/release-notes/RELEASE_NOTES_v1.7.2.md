# SF4 Ember Netplay v1.7.2

v1.7.2 is a patch for 1.7.1 for tournament matches. Each fighter in a tournament room now plays at their own input delay, as in public rooms, instead of both at the higher of the two. A short drop in a fighter's link to the room no longer cancels the next game, and watchers join without an error. The room card no longer shows a relayed connection check as the opponent's ping, and the room says plainly what a dropped game, a wait or a match end means.

Experimental unofficial rollback netplay for Ultra Street Fighter IV, based on [sf4e by Anthony Danducci and contributors](https://codeberg.org/adanducci/sf4e). Preserve upstream attribution and bundled licenses.

## Updating

- **From 1.7.0 or 1.7.1, update in Ember.** Ember offers the update at launch. Your settings, recordings and replays are kept.
- **The zip and setup.exe are on the [release page](https://github.com/Confetti3/SF4-Ember-Netplay/releases/tag/v1.7.2)** with their `.sha256` files.
- **Everyone in a room needs 1.7.2,** spectators included.

## Changes

### Tournament matches

- **Each fighter plays at their own delay.** Tournament rooms played both fighters at the higher of their two input delays, so the player with the better connection was held at the other's. They now play each fighter at their own, as public rooms do.
- **A short drop no longer cancels the next game.** When a fighter's link to the room dropped for a moment while the next game was being set up, the step that tells them to connect was lost. The game was then called off after a minute for both players. The room now sends that step again when the link comes back.
- **The opponent's ping is no longer a relay figure.** The connection check runs a second after both fighters are seated, often before the direct connection opens. Its relayed figure replaced the direct ping on the room card, drawn in red or amber, so the room could show two or three times the ping the game then played at. A relayed check no longer hides a direct figure, and where it shows it reads "Relay N ms" in the neutral colour.
- **Games start on the direct path when they can.** A fighter's game waits up to 2.5 seconds for a direct connection before it starts on a relay. Spectators don't wait.
- **A slow relay no longer puts a game seconds behind.** Game packets that cannot leave at once no longer queue up behind it. At most 2 KiB waits, and older packets are dropped.
- **A match that becomes ready while you are in a room is announced** there, with how to play it: leave the room. Before, it was only announced once you were back on Home.
- **Plain words for what happened:**
  - A game that drops or never starts says it ends with no result and doesn't count, and that readying again replays it.
  - Waiting for your opponent says to tell your organizer if they don't come.
  - The end of a match says the final score is on the tournament site. A match the organizer closed is no longer called "complete" in the success colour.
  - Leave room says that it stops your tournament match.
  - A match the organizer is reviewing says so.
  - The matches list names your opponent's short Ember ID as such.
  - A tournament table shows the set's length, without the casual "Winner stays".
- **Tournament requests are sent again when an answer is lost.** A claim, Ready or result report whose answer never came used to wait forever.

### Watching a tournament match

- **Watchers join without an error.** A watcher could be sent to the match's room before the room knew them. The room turned them away, the watcher saw "Could not join the room...", and Ember tried again 10 seconds later. The tournament service now sends a watcher once both fighters' room knows them. If the room still turns them away, Ember joins again within 2 seconds without saying anything.
- **Watching no longer stops when one answer is lost.** Ember asks again.

### Custom stages

- **Custom stages play their own effects.** A custom stage with its own effects files (water splashes, dust and the like) played its fallback stage's effects. Thanks to oopswhats.

### Logs and problem reports

- **`sf4-net.log` is written beside the game's other logs.** A problem report attaches it only when this run wrote it.
- **`sf4e.log` records each connection check** (route, ping, jitter, loss) **and every link of a match that failed to set up,** so a report shows whether a check or a game ran on a relay.

### Tournament service

- **The tournament service answers faster during events.** The statements it runs on every maintenance pass and every replay upload no longer read whole tables.

## Known issues

- **Ember's dummy recording does not reproduce kara cancels.** The game's own Record does.
- **A timeout or ban opened while a player is seated does not take their seat.** A moderator can close the room.
- **A busy room can drop you if your connection to it stalls.** Join the room again from Public rooms.
- **A fight can fail to load after a long session,** in Training or online: the game keeps drawing but the fight never starts. Restarting the game after a long session may avoid it. If it happens to you, send your `sf4e.log` from that session.
- **Linux: replays can be listed but fail to load** for some Steam setups.
- **Players in South-East Asia may be connected through a farther relay.** There is no Ember relay in Asia yet.
