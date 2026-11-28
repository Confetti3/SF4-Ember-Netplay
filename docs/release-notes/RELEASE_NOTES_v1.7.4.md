# SF4 Ember Netplay v1.7.4

v1.7.4 improves connection stability in busy rooms and gives spectators more time to reconnect to a fight. Private 1v1 games can now earn FP and BP. There are also new Training button bindings and fullscreen options.

Experimental unofficial rollback netplay for Ultra Street Fighter IV, based on [sf4e by Anthony Danducci and contributors](https://codeberg.org/adanducci/sf4e). Preserve upstream attribution and bundled licenses.

## Updating

- **From 1.7.3, update in Ember.** Your settings, recordings and replays are kept.
- **The zip and setup.exe are on the [release page](https://github.com/Confetti3/SF4-Ember-Netplay/releases/tag/v1.7.4)** with their `.sha256` files.
- **Everyone in a room needs 1.7.4,** spectators included.

## Changes

### Connections and rooms

- **Less waiting at Ready in busy rooms.** When several spectators answer at once, fighters no longer have to wait for a separate room update for each reply.
- **Fewer repeated connection attempts.** When several connections to the same player are waiting for a route, Ember no longer queues more copies of the same retry each time it tries again.
- **A late room update is less likely to drop you.** A repeated message that the room has already retired no longer ends a healthy session. Ember also spreads incoming room updates across frames during a fight.
- **Spectators can ride out a brief interruption.** Once you're watching, Ember gives the stream up to eight seconds to recover if it stops making progress. This doesn't extend the wait for a spectator before a fight starts.
- **Auto delay** no longer counts the extra frame spent waiting for the game to check the ping. A button tapped during a stall is less likely to combine with a different button pressed as play resumes.

### Private room points

- **Earn fighter points (FP) and account points (BP) in private 1v1 games.** Both players need separate Discord-linked Ember IDs. Both copies of Ember must report the same result. If neither knows both fighter picks, only BP counts.
- **The same win bonus and eight-game limit apply across public and private rooms.** You each get a point per counted game. A win against your class or higher earns another point, as does a win when either player is unplaced. The limit resets after three hours without playing each other.
- Private games don't change your rating or class. Practice, draws and spectating don't earn points.

### Training and display

- **Training reset** and **Training save** can each have their own button in Button layout. The buttons keep their usual attacks outside Training. Existing layouts are unchanged.
- **Training controls width** (Settings > Matches > Training and replays) sets how wide the F6 controls open, Auto or 40% to 80%. Auto now opens them wide enough to show every tab on a screen 1600 units wide or more, which is most 1080p displays; below that they stay as they were. Music settings opened with F12 follows the same width. A small dot at a strip's end marks tabs out of sight.
- **Tab strip on the pad and keyboard.** On a screen with tabs, Up from the top row now goes to the tab strip instead of round to the last row. Left and Right step the tabs there, and Down or Select go back to the rows.
- **Fullscreen on ultrawide displays** keeps the picture in proportion, centred with black bars on the sides instead of stretching it.
- **Player > Actual size** centres the picture at the resolution you choose in the game instead of scaling it up. It takes effect on the next launch and doesn't affect Borderless or windowed play.

### Public rooms

- SF4 Ember and SFV Ember share a code of conduct and moderation team for public rooms.

## Known issues

- **Connections can still fail.** If Ready stalls, a player drops or a spectator misses a start, please use **Help & About > Report a problem** before restarting. Include which game it was and whether you were playing or watching. Reports from both players and the affected spectator help us match up what happened. [Saving logs](https://github.com/Confetti3/SF4-Ember-Netplay/blob/v1.7.4/docs/guides/SAVING_LOGS.md).
- **Ember's dummy recording does not reproduce kara cancels.** The game's own Record does.
- **A timeout or ban opened while a player is seated does not take their seat.** A moderator can close the room.
- **A fight can fail to load after a long session,** in Training or online. Restarting the game after a long session may avoid it.
- **Linux: replays can be listed but fail to load** for some Steam setups.
- **Players in South-East Asia may be connected through a farther relay.** There is no Ember relay in Asia yet.
