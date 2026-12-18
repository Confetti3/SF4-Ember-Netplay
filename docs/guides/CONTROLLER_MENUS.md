# Ember controller-first menus

Ember's menus cover Home, rooms, fighter selection, settings and offline training.

## Navigate

Press F10 or Start at the native main menu to open Ember, or during a game you fight in a Practice room, where it opens on End practice (see [Training with another player](TRAINING_LAB.md#training-with-another-player)), or during a game you watch, where it opens on Stop watching (Leave this game for a queued member) and is translucent over the fight. Ember's menus select with the bottom face button and go back with the right one (A and B on Xbox) on an XInput controller, which every controller you set up in Ember is, whatever your fighting buttons are. On a DirectInput stick the game reads itself they use the buttons SF4's own menus use, its Light Kick and Medium Kick buttons, shown as LK and MK because its physical labels are not identifiable, and moving LK and MK in Game's button settings moves them in Ember's menus too. To use other buttons in Ember's menus only, choose Menu confirm and Menu back on the controller's Button layout screen and press the button you want; the two cannot share a button, and Start, View and the D-pad keep their jobs. Use the game's layout on that screen returns them to the bottom and right face buttons. DirectInput sticks the game reads itself have two shortcut buttons, Light punch and Heavy punch, which step tabs and the room board's areas as LB and RB do; the room's X, Y and View shortcuts have no stick button. On an XInput controller in a room, X, Y and View are shortcuts (see Play online). D-pad or keyboard arrows move the highlight; Left/Right adjusts value rows. A fresh Up at the top of a list goes round to its last row and a fresh Down at its foot to its first, so News is one Up from Online play on Home and Create room one Up from Visibility; a held direction stops at the end. Grids and the room board stop at their edges. Direction holds repeat, but actions and confirmations do not.

![Ember's Home](../images/ember-home.png)

Back cancels the current text draft, confirmation or open choice first, otherwise returns one level. On your own table card in a room, Back leaves your seat or queue place instead (see Play online); elsewhere on the room board it goes to Home. Back from Home hides Ember and returns to the game without leaving your room, and Home's Online play row returns to it. Use the explicit Leave room action to disconnect; its confirmation starts on Cancel.

Select a text row before typing or pasting with a physical keyboard. Enter accepts the draft; Escape or controller Back discards it. Chat is the exception: its message box is already open when the screen opens, so you just type and press Enter to send. Moving the mouse pointer moves the highlight over menu rows, dialog options and a table card's seats, while a resting pointer never undoes what the pad just chose; clicking selects. Click either end of a value row to adjust it with a mouse.

## Play online

Choose Online Play, then Create Room or Join Room. Create retains populated defaults. Join prioritizes Paste Invitation and Join. While connected, Online Play returns to your room.

![Online play with its Network status](../images/guides/controller_menus/online.webp)

The room overview follows SF6's Custom Room composition: four stacked battle slots on the left, members above chat on the right, and the room's actions (Members, Chat, Table options, Room settings, Copy invitation, Leave room) sharing the right column beneath them, with the focused entry's explanation on a line below. The board opens on Ready up (Rematch after a set) while you have a seat, on the table you queue at, on the action bar while you watch, otherwise on the first table or cabinet with a free seat. LB and RB (Page Up and Page Down, LP and HP on a stick) step between the tables, the action bar, Members and Chat, round at the ends, each time back on the row you last focused there. The D-pad moves to the row drawn nearest that way; Left and Right on the action bar go along it, from the end of one of its lines to the start of the next, and stop at its ends. Narrow layouts show the tables, Members and Chat one at a time under tabs, which LB and RB step instead, each tab also back on the row you last focused there.

With no seat or queue place, a table card offers its open seats, Play as P1 or Play as P2, otherwise Join queue, and Watch while anyone sits there. Moving onto a card lights the one nearest the side you came from; Left and Right light another and past the last go on to the next card, and A takes the lit one in one press. A card the menu moved you to lights nothing until your first A. While you watch a game, an offer that ends the view asks first, on the card. With the mouse, click the seat or button itself. On your own seat, A readies (Ready up, Ready for rematch) or takes Ready back (Unready / unlock fighter). On your queue place, or on another table when you already have a place, A opens that table's Table options, which is looking, not joining. B on your own card leaves your seat or queue place at once. It asks first only when leaving would end a set score or hand the seat to a queued member, with the question starting on keeping your seat. It explains why instead when a game or unresolved result holds the seat. While a start is held for a locked-in spectator, B (Cancel the start) takes Ready back, the same as A. On an Xbox pad, X opens Change fighter, Y opens Table options (the focused table's, otherwise your own) and View opens Chat; on the keyboard F, T and C do the same. On the keyboard Escape always goes back, even on your own card, and Delete leaves your seat or queue place. Pressing the same button again returns to the board, and all three work from every room screen, including fighter selection.

Player cards use native SF4 portraits. If the game's portrait cannot be loaded, the packaged original-outfit picture stands in where one exists. The Random stage card reads the game's character-select random tile at runtime and shows the usual preview-unavailable placeholder when that tile cannot be read. The members pane and Home profile card show each player's saved main, independently of battle selection. The main is validated and shared during room admission, including for spectators. Battle-slot portraits still show the current match fighter after the pre-battle exchange. Older snapshots without optional profile metadata show an unknown portrait instead of guessing from the match fighter. Portrait metadata does not change selection or readiness.

Members, room rules and host administration retain separate action menus. Chat (View, or C) shows the whole conversation, oldest at the top, with your own messages marked You and a line for each member joining or leaving, a new host and a finished game or set. Typing needs a keyboard: Enter sends, and the draft stays in the box, when you leave the screen too, until the room shows your message. Up and Down (or Page Up and Page Down) scroll; Escape or B goes back. While you type, F, T and C are letters, so the keyboard shortcuts wait until you leave the box. Messages from other members that arrive while you are elsewhere show as a count on the Chat row and above Recent chat until you open Chat; your own and muted members' messages never count. Table options (Y) opens Battle setup for a table: both players' Ready status stays visible. Change fighter (X) opens the roster at your fighter; picking one goes on to its Ultra, and picking the Ultra returns to the room. Then press A on your card for Ready up. Ready requires both seats, a connected assigned input device, valid choices and a healthy room. Missing requirements appear in the detail panel. Ready locks fighter changes; Unready / unlock fighter cancels Ready before the match begins. Rematch uses the saved selection. Host-only actions remain unavailable to other members, with an explanation. Battle setup has, in order: Ready, Change fighter, Ultra Combo (Left and Right step it; Select shows the Ultra cards), Input delay (Left and Right choose 0 to 5 frames or, below 0, Auto; Select applies the recommendation; the detail names the recommended and match delays), Check connection, then the table's rules. The host edits Rounds, Round time and Edition Select there and presses Apply rules; others see the rules on one line. Both fighters play at the higher of their two delays. See [custom rooms](CUSTOM_ROOMS.md).

Discord invitations use the same pending, cancellation and confirmed room-switch flow. Cancel does not leave your current room. Live table/member updates preserve focus by identity, and stale destructive confirmations are discarded.

## Choose a fighter

The arcade roster previews the highlighted fighter. Select commits it; merely moving the highlight does not. Saved choices are marked. Select on a fighter opens their page, with Costume and Color rows: Left and Right step either one in place, and Select shows them all as pictures. The costume grid has a card for every costume you own, each in the color you wear now. Select on a costume shows all of its colors at once, and Select on a color saves the costume and color together. The pad moves across the cards in every direction. Back steps out without changing anything. In a room, Select on Appearance opens the costume grid straight away and a pick returns to the room. Choices use native availability rather than asset counts, so a DLC costume you do not own has no card. The Ultra row steps the same way, and Select shows a card for each Ultra the edition allows: its picture with the game's I, II or W mark, its name, and its input as motion arrows and buttons over the same input in words that read the same on either side (QCF x2 + PPP, Charge B, F, B, F + KKK). Ultra Double shows a large W and both Ultras' inputs. Select on a card saves it; Back leaves the Ultra as it was. In a room, the Ultra button beside Ready up and the Ultra row in Table options open these cards, and a pick returns to the room. Stage and additional options remain separate; P1 retains stage authority.

![Fighter select's roster](../images/ember-fighter-selection.png)

![Color gallery](../images/guides/controller_menus/colors.webp)

![Stage, with each stage's preview](../images/guides/controller_menus/stage.webp)

## Change settings

Home also includes Profile:

1. On Home, choose **Profile**.

   ![Profile](../images/guides/controller_menus/profile.webp)

2. Select **Player name** to edit your name, or **Main character** to choose a main from the portrait roster: press A on Xbox (or click a portrait), then wait for Saving to finish.

   ![Choose your main](../images/guides/controller_menus/main-character.webp)

After the settings update is accepted, the menu returns to Profile and names the saved portrait. A failure stays visible with Retry. Merely highlighting a portrait does not save it. Your saved main supplies the player-card photo and name; it does not overwrite your next match's fighter. The card shows local confirmed online wins, losses and win percentage. Tracking started with v0.8.0, is local to this settings profile, and excludes offline/training, spectating, draws, cancellations, disconnects and unresolved results. It is not a Steam rank or historical record import. A native result must agree with the room's confirmed result, and repeated notifications are deduplicated. The profile persists through the existing asynchronous settings writer. Your name, main and personal settings cannot be changed while you are in a room; leave the room first.

Prompts name the buttons that select and go back: A and B by default on XInput, or the buttons you chose for Menu confirm and Menu back. None of this rewrites your SF4 attack mappings or the game's own menus. DirectInput uses a generic button sprite with LK/MK labels instead of guessing another controller's labels. The launcher's recovery window, which runs before the game, keeps buttons 1 and 2 on a stick and says so in its prompts; it does not follow the game's tables or your Menu confirm and Menu back. While you set up a controller's buttons, the summary selects with the button you just recorded as Light kick and goes back with Medium kick, and its prompts name those buttons, until you save. Controller, direction and keyboard sprites are unmodified assets from Kenney Input Prompts 1.5A (CC0), not custom-drawn shapes or font-dependent Unicode symbols.

![Button layout for an Xbox controller](../images/guides/controller_menus/button-layout.webp)

Settings' panels (Controls, Gameplay defaults, Interface, Account > Connections and the rest) use named value rows. Valid personal changes are coalesced and saved asynchronously. Saving/Saved/Error feedback is quiet; Retry saving resubmits after failure. Room rules still require Apply and host authority.

Ember automatically adopts SF4's connected controller, or the sole connected controller when the native menu still points to keyboard. Multiple unassigned controllers trigger release-all / press / release capture; simultaneous presses cannot choose an arbitrary device. With no controller, keyboard is provisional until explicitly chosen or used to join a room. You can explicitly choose a device under Settings > Controls > Controller. Disconnecting never silently replaces an established device.

Before starting a match, Ember rechecks the device and verifies native P1/P2 binding. Each local GGPO input sample is read only while that binding and device identity still match. A disconnect, replacement, or changed native slot produces neutral input and a visible warning, never another controller's buttons. Reconnect the original device; if its slot changed, return to the room to reassign it. These checks use SF4's native type, index and device name; they cannot prove physical hardware identity when identical devices are re-enumerated under the same slot/name.

## Practice

In offline training, F6 opens and closes Ember's training controls from the keyboard. On the assigned pad, hold Back and press Start within half a second to do the same: View and Start on an Xbox pad, Select and Start on a DirectInput pad, whose physical Back and Start the game normalizes to the same buttons. Inside, the pad works as in the other menus: the D-pad moves, the menu buttons select and go back (A and B on an Xbox pad, LK and MK on a DirectInput pad, unless you chose others), Left and Right change values, and B at the root closes the controls. Keyboard arrows, Enter and Escape, and the mouse, work too. The legend and the training HUD's chips show the buttons of whichever device was used last. Typing a recording's name or reply moves needs a keyboard.

![Training controls over a Training fight](../images/guides/controller_menus/training-flyout.webp)

The chord takes nothing from the pad's other uses. Start pressed on its own still opens only the game's pause, and Back alone still resets the position on a tap and saves it on a half-second hold. Start counts only when Back is already held, a Back used for the chord neither resets nor saves (a Start later than half a second comes after the save), and the chord's Start never reaches the game, so it does not pause it. An open flyout captures gameplay input everywhere, including controllers. Held closing buttons must return to neutral before gameplay resumes.

The controls hold Dummy recording, Input history, Frame data, Dummy, Dummy reply and Position. Dummy Recording has eight slots, playback, loop and clear, and saves and loads recordings by name; Input History exposes each player's runs; Frame data gives each fighter's last move, the colour key, the meter's style and how many frames it shows (the HUD page holds Meter settings); Position saves and resets the fighters, on two keys of your choice. Occupied recording overwrite and clearing require confirmation. Record and Play close Ember only after the game thread accepts the command. Failure stays on screen. Opening the controls stops standby, a recording and a playback. Close native pause separately before practice resumes.

F5 toggles the passive training meter, F6 the controls, F7 standby, record and stop, and F8 play and stop. F2 resets and F11 saves the position until moved on the Position page. F7 opens the recording menu for confirmation when a slot is occupied. See [Training lab](TRAINING_LAB.md).

When a room calls you back from Training, the banner offers Go now: Enter, or View on an Xbox pad, leaves at once instead of after its two seconds. That View press only goes now; it does not also reset or save the position. A View left to the fight (Training's **View on the pad** off, or an attack on it in your button layout) does not go now, and that pad is shown Enter. During the call Back and Start do not open the training controls, and that Start does not pause the game. Other pads are shown Enter, and their Select still resets and saves unless it is left to the fight.

## Ember's menus

The screens have a few things in common, and every row and shortcut above works the same on all of them:

- Tabs, such as Settings' seven: LB and RB step them, Page Up and Page Down on the keyboard, and Light punch and Heavy punch on a DirectInput stick; past the last tab they wrap to the first. The directions reach them too: Up on the top row moves onto the tabs, Left and Right step them there, and Down or A goes back to the rows. With the mouse, click a tab or the marks at the strip's ends, which show the same buttons. The room board has no tabs on a wide screen; the same buttons step its areas, and the hint bar names them Areas.
- Lists go round: a fresh Down on the last row is the first, and on a screen without tabs a fresh Up on the first row is the last (with tabs it moves onto them). Holding the direction stops at the end. Settings is the exception: its column of panels, and an open panel's rows, do not go round; Down on the last stays there.
- The header's Back button and the right mouse button both go back, as B and Escape do. Back first closes an open panel, popout or question.
- Settings panels: A, Enter or a click opens the panel on the left; B, Escape or a right click closes it.
- Values: A or Enter flips a switch; Left and Right, or a click on an arrow, step a number; A or Enter opens a choice's panel with every choice, and B keeps the old one.
- Popouts: a room member's actions and the room's More… open beside the row, or where you clicked. B, Escape or a right click closes them.
- The on-screen keyboard: with a pad, a text row opens a keyboard. The D-pad moves, A types, X deletes, Y adds a space, LB switches capitals, Start is Done and B cancels.
- Toasts: a new toast with buttons takes the focus. A or Enter takes its first button, B or Escape its Later, and any other press goes on as usual.

See [V2 menus](V2_MENUS.md) for every screen with pictures.

## Runtime acceptance checklist

These checks require your physical controllers and a running game; synthetic tests are not substitutes:

- XInput: A selects and B returns even with an Ember button layout; after moving LK and MK in Game's button settings, Ember's menus keep A and B (a stick the game reads follows); after binding Menu confirm and Menu back, those buttons act and the prompts name them. X, Y and View never activate a menu row unless bound to one, and otherwise only open Change fighter, Table options and Chat inside a room. DirectInput selects on LK and goes back on MK. Check release/open, directional repeat, focus restoration, disconnect/reconnect and explicit reassignment.
- Native main menu: no cursor movement, selection or Back action underneath the visible overlay; no held close-button leak on return.
- Training: Start alone opens only native pause, and Back alone resets on a tap and saves on a hold. Back held, then Start, opens and closes the controls without pausing, resetting or saving, on XInput and DirectInput. Inside, the D-pad, the menu buttons (A/B, LK/MK on DirectInput, or your bound ones) and Left/Right work, and the legend and HUD chips follow the last device. F6 and keyboard arrows/Enter/Escape still work.
- Training isolation: navigation, by keys or pad, never moves fighters or enters recordings; a recording or playback starts only from a command, never from navigation.
- Rooms: create/join, taking a seat, queue/watch and Lock in to watch, Ready/Unready/rematch, B leaving a seat or queue place, host rules, stale/rejected commands, safe leave, Discord cancellation/switching and two-PC play.
- Settings: rapid changes coalesce, failed persistence displays Retry, and a restart reloads accepted settings.
- Match input: test the same controller as both P1 and P2, after rematches, and after disconnect/reconnect. Press a second controller to confirm it cannot control the local fighter. Check the warning on a changed native device slot.

## Local evidence and rebuild

`ControllerNavigationTest` exercises the renderer's shared semantic model and shell/training journeys. `UiRenderTest` renders all redesigned screens across ten viewport/DPI configurations, including 1920x1080 at 150%, and can decode the installed game's artwork without launching it. Its row-text probe caught 35-pixel Home text being drawn into a 24-pixel padded interior. Rows now reserve space from their actual font metrics, and the extra heading scale was removed. The test checks this on every standard menu row and verifies that all four battle slots fit at standard landscape sizes. The native input analysis is recorded in `2026-09-08_reverse-USF4-menu-input-report.md`; the visual references are in `SF6_ROOM_REFERENCE.md`.

Build only with `scripts/build-current.ps1`. Package only from `build/current` and `build/current/stage`, using `scripts/package-team.ps1`. The parent workspace's `verify-current-package.ps1` checks the source fingerprint, receipt, staged/package binaries and ZIP contents. Other historical checkouts are not release targets.
