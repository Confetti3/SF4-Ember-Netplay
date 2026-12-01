# SF4 Ember Netplay v1.7.0

v1.7.0 lets you take over a fighter at any moment of a replay and play on from there, type to your opponent during a match, and play your own music in menus and fights. Public rooms get a code of conduct with moderators behind it, a Report button, a Steam account as a way in for players who cannot reach Discord, a Max ping rule and a Quick join that looks for players near you and near your class.

Experimental unofficial rollback netplay for Ultra Street Fighter IV, based on [sf4e by Anthony Danducci and contributors](https://codeberg.org/adanducci/sf4e). Preserve upstream attribution and bundled licenses.

## Updating

- **From 1.6.5, update in Ember.** Ember offers the update at launch. Your settings, recordings and replays are kept.
- **The zip and setup.exe are on the [release page](https://github.com/Confetti3/SF4-Ember-Netplay/releases/tag/v1.7.0)** with their `.sha256` files.
- **Everyone in a room needs 1.7.0,** spectators included.
- **The code of conduct, Report and the Steam check switch on with the public room service's own update,** which follows this release. Nothing needs doing on your side, and private rooms are not affected.

## Changes

### Replay takeover

- **Play on from any moment of a replay.** During the fight, press **F6** (pad **L3**) to take player 1 or **F7** (**R3**) to take player 2, and play from that moment with your own controller. The other fighter follows the replay, or stands, blocks or blocks low as a training dummy: **F8** (pad **Up**, before you take over) changes which.
- **Retry and go back.** While you play, **F6** or a tap of the pad's **Back** returns to the moment you took over, and **F7** or holding **Back** returns to the replay, which plays on as recorded. When the round ends the fight holds there until you pick one.
- **Your button layout comes with you.** A button set to Focus attack, Red Focus, 3P or 3K works for the fighter you take, on either side.
- **A set's own screen lists its games,** so you can watch any one of them, and each game's round score shows in the archive list.
- **Jumping back in a replay plays on from the right frame.** (FRaccie)
- **F12 in a replay and the editor timeline** draw their text at the panel's own size, so labels are no longer cut off or squashed in full screen.

### Chat during a match

- **Type to your opponent mid-match.** Press **Enter** during a fight you play or watch and a message box opens over the fight with the last few messages, who is typing and a text field. Enter sends and closes it; Esc closes it and keeps what you wrote. Your fighter stands still while the box is open, and the box says so.
- **A feed over the fight** shows the room's chat as it arrives, says when someone at your table is typing and reminds you that Enter opens the box. It sits below the game's own name and Ultra badge.
- **Quick lines.** Back and a direction on a pad, or F1 to F4, send one of four short lines without opening anything.
- **Settings > Interface > Room layout > Chat in matches** turns the feed, the box and the quick lines on or off.
- **Typing needs a keyboard.** On a pad you have the quick lines during the fight and the room's chat between games.

### Music (FRaccie)

- **Your own music.** MP3s from your music folder play alongside the game's tracks.
- **Choose what plays** at the menus (the game's track, Endless lobby music or My mix) and in battle (the stage, your fighter's theme, your opponent's, My mix or random), plus rematch and stage-mod music. An Endless lobby music setting you already had carries over.
- **Controls in F12, in Settings and from Y on Home;** the volume you set there is saved.
- **Training:** change the battle's track straight away, a Music tab in the phone remote, and an option to keep the stage track while Ultras are ready.

### Public rooms

- **A code of conduct.** When the service asks for it, Public rooms show it once and ask you to accept it. It is one page: respect, fair play, no spam, and what happens if you break it.
- **Moderators.** Ember's moderators can warn, mute, time out or ban a player from public rooms and close a room. If a case is opened on you, Ember shows it as one page with the moderator's reason, when it ends and how to appeal. Private rooms and invitations are never affected.
- **A mute silences chat.** A muted player can still join and play, but the room takes no chat or quick lines from them, and they cannot create a public room.
- **Report.** A member's page in a public room has Report, with a reason to pick. Moderators see how many players reported someone and why, never who.
- **Steam as your way in.** Where a public room asks for an account, your Steam account now does as well as Discord. The game shows it to the service by itself when you open Public rooms; there is nothing to click, and it works where Discord cannot be reached.
- **Max ping.** A room rule set at Create and in Room settings. It shows on the board and in each seat and is checked for every player who takes a seat.
- **Quick join looks for a fit.** It prefers rooms with players near you and near your class, and waits for your standing before it picks.
- **Invite from a public room's bar:** your friends, and the room's page link.
- **The filter and the Rooms page take any set of areas.**
- **The room's closing line says why it closed.** (FRaccie)

### Rankings and cards

- **Points boards and your own rating details** in the game, the same as on the website.
- **Classes are 125 points apart.** D+ now starts at 1025, and the 1500 every player starts at sits inside B.
- **A supporter heart on player cards.**

### Training

- **Quick stand's Quick and Normal** use the game's own names. (FRaccie)
- **Rolento's EX Mekong Delta Attack** is in the Reply moves list. (FRaccie)
- **Training notices, the replay strip and the camera pause** survive a display reset.

### Menus and interface

- **One line per menu row,** with the focused row's details at the bottom. (FRaccie)
- **A row the pointer points at no longer scrolls its list.** (FRaccie)
- **The mouse pointer hides while a pad is played** and comes back when the mouse moves. It stays free while you watch a room game. (FRaccie)
- **Interface size** lists every size from 0.70x.
- **The HUD editor keeps the game's own HUD** as the theme "Original". (FRaccie)
- **"How classes work":** LB and RB step through the tabs.

### Fixes

- If the network socket cannot open or send, the match ends instead of the game. (FRaccie)
- Fewer crashes while a fight is drawn: the battle command buffer is wider. (FRaccie)
- The game's audio library stays loaded for the whole session. (FRaccie)
- A setting changed while an earlier change was still saving no longer snaps back, and one wrong setting no longer resets every setting saved after it.
- A button layout save that cannot be sent ends in "Save failed" instead of waiting forever. (FRaccie)
- A damaged MP3 no longer stalls the music folder scan.
- Relay host names are looked up through Windows. (FRaccie)
- The updater works over read-only files, and another program's background updater no longer blocks an upgrade. (FRaccie)
- Under Proton, the game's replay saves are found through the Steam client that launched it.

## Known issues

- **Typing during a match has had little play on real keyboards.** If Enter is bound to a game button, or you fight on a keyboard, and the message box misbehaves, turn it off under Settings > Interface > Room layout > Chat in matches and send a report.
- **Ember's dummy recording does not reproduce kara cancels.** The game's own Record does.
- **A timeout or ban opened while a player is seated silences them at once but does not take their seat.** A moderator can close the room.
- **A busy room can drop you if your connection to it stalls.** Join the room again from Public rooms.
- **A fight can fail to load after a long session,** in Training or online: the game keeps drawing but the fight never starts. Restarting the game after a long session may avoid it. If it happens to you, send your `sf4e.log` from that session.
- **Linux: replays can be listed but fail to load** for some Steam setups.
- **Players in South-East Asia may be connected through a farther relay.** There is no Ember relay in Asia yet.
