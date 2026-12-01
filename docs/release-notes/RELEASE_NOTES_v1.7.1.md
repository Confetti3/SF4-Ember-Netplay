# SF4 Ember Netplay v1.7.1

v1.7.1 is a patch for 1.7.0. Turning Chat in matches off now works during a match: Enter no longer opens the message box, which held your fighter still, and the quick lines are off with it. Players who fight on a keyboard can use Enter as a game button again, and can pick another key for the message box. Ember also asks about an update again at the next launch when you never got to answer it.

Experimental unofficial rollback netplay for Ultra Street Fighter IV, based on [sf4e by Anthony Danducci and contributors](https://codeberg.org/adanducci/sf4e). Preserve upstream attribution and bundled licenses.

## Updating

- **From 1.7.0, update in Ember.** Ember offers the update at launch. Your settings, recordings and replays are kept.
- **The zip and setup.exe are on the [release page](https://github.com/Confetti3/SF4-Ember-Netplay/releases/tag/v1.7.1)** with their `.sha256` files.
- **Everyone in a room needs 1.7.1,** spectators included.

## Changes

### Chat during a match

- **Chat in matches: Off is off.** In 1.7.0 the setting was saved but not read during a match: chat still showed over the fight, and Enter still opened the message box, which holds your fighter still while it is open. With Chat in matches off (Settings > Interface > Room layout) nothing shows and Enter does nothing but what you bound it to in the game.
- **Everyone means everyone.** For the same reason a match showed only your own table's chat when you had chosen the whole room.
- **A message key you can choose.** Settings > Interface > Room layout > Message key: Enter, T, Y, Tab or Off. If Enter is one of your game buttons, pick another key and keep typing in matches; Off keeps the chat showing with no box. The line over the fight names the key.
- **Off turns the quick lines off too.** With Chat in matches off, F1 to F4 and Back with a direction send no line, and Back with a direction is no longer held back from the game. The Quick lines row shows off until Chat in matches is back on.
- **Your quick lines and chat filter are used in a match.** In 1.7.0 a match sent the four default quick lines whatever you had chosen, and always filtered chat over the fight.
- **A setting changed just before Ember hides no longer ends in "Settings not saved".** It was saved all along; the menu never heard back.

### Updates

- **An update Ember found is asked about at the next launch if you never got to answer.** The question only opens on Home with no room or match. Before, a check that found an update still started a six-hour wait, so a player who went straight into a room and closed the game was not asked again for six hours. Now only **Later**, or a check that finds nothing new, starts that wait.
- **A question another notice covered comes back** once Home is free, instead of counting as Later.
- **`sf4e.log` says what each launch check came to** (lines starting "Updates:"), so a report shows why an update was or was not offered.

## Known issues

- **Ember's dummy recording does not reproduce kara cancels.** The game's own Record does.
- **A timeout or ban opened while a player is seated silences them at once but does not take their seat.** A moderator can close the room.
- **A busy room can drop you if your connection to it stalls.** Join the room again from Public rooms.
- **A fight can fail to load after a long session,** in Training or online: the game keeps drawing but the fight never starts. Restarting the game after a long session may avoid it. If it happens to you, send your `sf4e.log` from that session.
- **Linux: replays can be listed but fail to load** for some Steam setups.
- **Players in South-East Asia may be connected through a farther relay.** There is no Ember relay in Asia yet.
