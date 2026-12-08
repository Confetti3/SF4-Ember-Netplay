# SF4 Ember Netplay v1.7.3

v1.7.3 is a patch for 1.7.2 for players who lost inputs at the start of a fight. A direction you were already holding when you left Ember's menu, or through the loading screen, now reaches your fighter at once. Fight chat no longer has quick lines, so Back with a direction is the game's again. Typed match chat stays.

Experimental unofficial rollback netplay for Ultra Street Fighter IV, based on [sf4e by Anthony Danducci and contributors](https://codeberg.org/adanducci/sf4e). Preserve upstream attribution and bundled licenses.

## Updating

- **From 1.7.0 to 1.7.2, update in Ember.** Ember offers the update at launch. Your settings, recordings and replays are kept.
- **The zip and setup.exe are on the [release page](https://github.com/Confetti3/SF4-Ember-Netplay/releases/tag/v1.7.3)** with their `.sha256` files.
- **Everyone in a room needs 1.7.3,** spectators included.

## Changes

### Inputs

- **A held direction reaches your fighter at once.** When Ember's menu closed, every button still held was kept from the game until you let it go, so the menu's last press would not also act in the fight. That included directions: a down-back held through the loading screen, or a charge started while the menu was closing, did nothing until it was released and pressed again. In a fight only the buttons are kept back now; directions go to your fighter straight away.
- **Practice matches: a moment behind another window no longer drops what you hold.** If the game window lost the focus for even one frame in a Practice match (a notification, an overlay, a click on another screen), Ember kept everything you were holding from your fighter until you let it go, so a held down-back stopped blocking. The game only misses the frames it is behind now, as it does without Ember. Other matches were not affected.
- **Back with a direction is the game's again.** Holding Back in a fight no longer takes the directions for quick lines, so your fighter no longer stands still while Back is held.

### Fight chat

- **Quick lines are gone.** The preset lines on Back with a direction and on F1 to F4, and their rows in Settings, are removed. F1 to F4 are the game's again. The message box, the feed over the fight and the room's chat between games are unchanged.
- **Quick lines from players on older builds** still show in the room's chat in your language.

### Logs and problem reports

- **`sf4e.log` records when the game window goes behind another window during a fight**, and for how many frames the pad went unread, **and how long buttons held from Ember's menu were kept from the fight, and why that ended**, so a report of lost inputs shows whether either happened.
- **Problem reports keep ordinary log words** that were mistaken for invite codes, such as the rollback counters in `sf4e.log`.

## Known issues

- **Ember's dummy recording does not reproduce kara cancels.** The game's own Record does.
- **A timeout or ban opened while a player is seated does not take their seat.** A moderator can close the room.
- **A busy room can drop you if your connection to it stalls.** Join the room again from Public rooms.
- **A fight can fail to load after a long session,** in Training or online: the game keeps drawing but the fight never starts. Restarting the game after a long session may avoid it. If it happens to you, send your `sf4e.log` from that session.
- **Linux: replays can be listed but fail to load** for some Steam setups.
- **Players in South-East Asia may be connected through a farther relay.** There is no Ember relay in Asia yet.
