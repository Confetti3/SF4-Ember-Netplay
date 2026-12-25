# Training lab

Ember adds an offline training overlay. Its frame meter shows native fighter states, action IDs, animation frames, observed action durations, startup and signed recovery advantage. Authored attack boundaries give the startup, active and recovery numbers, and the bars colour an attack's frames by them. New timing behavior still needs gameplay correlation.

## Getting there

Offline, choose **Play offline** on Ember's Home, then Training in the game's own menu. The lab comes on with the game's Training mode, however it was entered. In a room, **Wait in Training** sends the game straight into Training mode without the main menu's Fight Request question, while the room stays joined (see TRAINING_IN_ROOMS.md in docs/design).

![Training controls](../images/guides/training_lab/controls.webp)

## Open the lab

Use the game's main menu to enter **Training** and select both fighters and a stage. The meter appears at the bottom of the screen once the fight is ready. The Training menu exists only inside native offline Training. There is no Training page in the main Ember overlay.

![The frame meter under a Ryu jab that hit](../images/guides/training_lab/meter.webp)

**Tap Start** to open the Training menu, and tap it again to close it. **Hold Start** for half a second to get the game's own pause menu instead: a bar fills on the HUD while you hold, labelled "Hold for game menu". On the keyboard, F6 opens and closes the menu. Both can be turned off on the Shortcut Settings page (see below). The Training menu opens on the tab you used last.

The **function button** is View on an Xbox pad and Select on a DirectInput pad. It does the following, and nothing happens until you let go:

| Press | Action |
| --- | --- |
| Function button, tap | Reset the position to the saved one |
| Function button, hold half a second, let go | Save the position |
| Function button + Left or Right | Put the dummy against that wall (reset to that corner) |
| Function button + Down + Left or Right | Put yourself against that wall |
| Function button, held, then Start | Open or close the Training menu; on standby, start the recording |
| F2 / F11 | Reset / save the position (keys can be changed on Shortcut Settings) |
| F5, F7, F8 | Hide the HUD; record (standby, record, stop); play (and stop) |
| Enter, or the function button | While a room calls you back ("Your match is ready"): go now |

Holding the function button to save fires as you let go, so a hold that turns into the Start chord saves nothing. The function button is left to the fight, and does none of the above, when **View on the pad** is off or when your button layout gives it an attack (Select in fights on the Button layout page). Bind **Training reset** and **Training save** on that page to reset and save from the pad then.

![Training controls](../images/guides/training_lab/controls.webp)

### The Training menu

The menu has six tabs across the top: **Basic Settings**, **Dummy Settings**, **Recording Settings**, **Reversal Settings**, **Screen Display** and **Combo Check**. LB and RB on a pad, Q and E (or Page Up and Page Down) on the keyboard, or a click on a tab name steps through them and wraps around. Up from a page's first row focuses the tab strip on tabs that have a Record/Playback or Wake-up/On block/On hit switch. Every row can be reached with the pad, the stick, a leverless layout or the keyboard: directions move, A changes or opens, B goes back, X (F on the keyboard) turns a switch On or Off, and Left and Right step a value. View on a pad (Delete on the keyboard) asks, with Cancel selected first, whether to put the page's settings back to their defaults; slots, recordings and the saved position are never reset. Rows that cannot be used now stay on the page, marked, and the line under them says why. Pages below a tab (Shortcut Settings, Reply slots, the HUD parts and so on) go back with B. A line under the list describes the focused row, and a hint bar names the buttons.

| Tab | What is on it |
| --- | --- |
| Basic Settings | Save and reset the position, put a fighter in the corner, the dummy's gauges, Hakan's oil, Ultra music, Music settings, **Shortcut Settings**, Phone remote, and Back to the room when you are in a room's Training |
| Dummy Settings | What the dummy does: its action, guard, counter hit, quick stand, and how many blocks before it replies |
| Recording Settings | A **Record** and a **Playback** page: slots 1 to 8, how a recording starts, Countdown, Save as, Load, Clear, Mirror, playback order |
| Reversal Settings | **Wake-up**, **On block** and **On hit** pages, each with its own On or Off, reply, timing, chance and vary-stance rows; slots and order are shared |
| Screen Display | The frame meter and its settings, Hitboxes, Data panel, Input display, HUD size and parts, and the readers for input history and each fighter's last move |
| Combo Check | Record a combo, pick the fighters and stance, start and stop a check, and the results |

On Screen Display the rows are a column on the left and a **Preview** tile sits on the right. It shows a sample of the focused row drawn with the real colours and your real settings: the meter at its position and style, with each colour named beside it, the hitbox colours, the input display, the Data panel with the parts you turned on, or the HUD's numbers at the chosen size. A narrow window leaves the tile out. The last row, **Live view**, and the tile's note say how to look at the fight without the menu: hold LT on a pad (Tab or the right mouse button on the keyboard and mouse) and the menu hides, the HUD stays; let go and it returns.

The Settings > Gameplay > Training width choice no longer sizes the Training menu; it still sizes the Music window and the readers.

### Shortcut Settings

Basic Settings has a **Shortcut Settings** row. Each shortcut has an On or Off switch (X or Left and Right) and a line naming its pad button and its key:

- **Open Training menu** (Start tap, F6) can be turned Off only while the pad has another button for the menu (R3 by default); the line says so when it cannot.
- **Game menu** (Start held half a second). Off makes Start a pure tap whatever its length.
- **View on the pad** (reset and save, both together), **Corner** and **Your corner** (the function button with directions), **Record** (F7, and the chord on standby), **Play** (F8) and **Hide HUD** (F5).
- The **Reset position** and **Save position** keys can each be F1 to F4, F9, F11 or Off; one key does one thing.

An older `training.json` keeps working: the old single "View on the pad" switch turns both pad shortcuts On or Off, and every other shortcut is On unless the file says Off.


The passive HUD is a translucent panel with a row for each player: the frame advantage, the startup, then a bar of rectangular cells across the rest of the width. Under the bars, one line gives the meter's state (`FRAME ADVANTAGE | live`, `held`, `measuring` or `wakeup`) and, after it, why a reading is unavailable. While a slot is recorded or played, a strip over the rows names the slot, how far along it is and the key that stops it. Above the panel, a chip opens the controls (F6) beside the F5 hint to hide the HUD; after a pad press, the chip shows the pad's Start. **Recovery on HUD** (Frame data, off at first) adds each fighter's last recovery to its row. The numbers, the bars, the state line, the chip with its hint and the recording strip can each be turned off on the HUD parts page of Screen Display; with all of them and Inputs on HUD off nothing is drawn. **Inputs on HUD** on Screen Display (Off at first) shows each fighter's pad beside the meter, Player 1's on the left and Player 2's on the right, with its six buttons lit while held. **Stick** draws the stick in a gate with a fading line through its last directions, **Arrows** draws eight arrows with the held one lit, and **Hybrid** draws both. With every other part off, the pads stay where the meter's edges would be. They show in offline Training only, not in matches or replays. **HUD size** on Screen Display picks small, standard (the default) or large: at 1080p their text is about 17, 22 and 28 pixels tall. Small is 620 pixels wide at 900p; every size is bounded by 75% of viewport width. The size follows the viewport and the player's Interface size, not Windows' DPI scale, and in a smaller or narrower window shrinks down to 65% of small at 900p. By default it sits just above the game's super meters, with its bottom edge at 82% of the viewport height, so it does not cover them. **Meter position** on Screen Display (see below) moves it, and the match meter moves with it.

## Read the frame meter

**Frame data** in the training controls (F6) gives each fighter's last move: **Startup** (the frame it first hits on), **Active** and **Recovery** in frames, hitstop left out, so the move's total is startup - 1 + active + recovery. They are counted as the game's frame data counts them: Startup includes the first active frame, and a move that completes has its Recovery count the frame it is free on, so one that ends with no recovery frames left reads 1. After them comes what the move met and what it was worth: **Hit** or **Block** with the frame advantage, or **Whiff** when it touched nothing, which has no advantage to give. A cancel into another attack counts as a new move. A focus cancel is read as one: a move, a focus started before it recovered, then a forward or back dash out of the focus. Frame data then gives that move's Startup and Active, its Recovery as **Cancelled**, a line such as **Focus cancel, forward dash**, and the advantage after the dash; the HUD gives the same startup, `Rec cancelled` and the same line under the bars. The game's own move data says which actions are a focus and which a dash out of one (docs/design/FOCUS_CANCEL_MARKER.md). What the thrower still has to play once the thrown fighter is let go counts as its recovery. A multi-hit move's gaps between hits count as active. **Meaty** appears after a knockdown: the number of the attack's active frames that had already passed when the other fighter could first be hit. Each is a frame of advantage gained, so an attack that is +2 on block with Meaty 3 is +5. A signed number means the attack missed that frame: +N left the other fighter N frames to act, -N went active N frames before it and was over by then. Screen Display holds the meter's style, the frames it shows, and the HUD's recovery option.

![Frame data after the jab: Startup 3, Active 3, Recovery 21, Hit +3](../images/guides/training_lab/frame-data.webp)

Each bar shows one fighter, the upper one Player 1's, one cell a simulated frame. The bars work like SF6's meter. They start empty on the first frame either fighter does something (an attack, a walk or dash, a hit, a block, a knockdown) and fill from the left. Standing, crouching and jumping are idle. Once both fighters have been idle for four frames the bars hold the exchange, ending on its last frame of action; a shorter gap, such as a frame trap's, stays in it. Any action after that starts the next exchange on clear bars. **Frames shown** on the Frame data page sets how many frames cross the bar: 60 at first, so each cell is wide enough to count by eye, 90 or 120. An exchange longer than that goes on from the left edge, or slides along with Smooth scrolling. The meter keeps the last 1200 frames (20 seconds) by default; **Meter history** on the Meter settings page makes that 240, 600, 1200 or 3600 frames. While it is held, each notch of the mouse wheel over the bars steps back a page through them, or ten frames with Smooth scrolling. A thin gap parts every cell; every fifth boundary is a faint line and every tenth a brighter one with a tick under the bar. **Meter style** on the same page chooses how the cells are drawn: Angled, Flat or Classic. The meter in matches follows both choices, and the Meter settings too.

**Angled**, the default, leans each cell as the game's gauges lean and colours it by what the fighter is doing that frame: an attack's startup, active and recovery frames apart, and hitstun apart from blockstun (the first table below). Each run of one kind carries its length, centred on it, where the number fits. A new action inside a run (a cancel, the next hit of a string) and each hit of a combo start a count of their own, parted from the one before by a dark edge. Holding back in the air near an attack is a guard status with nothing to guard, so it shows as idle.

**Flat** is Stable's bars: rectangular cells, a cell's colour the fighter's state group (the second table), so an attack is one colour from start to end and its numbers are in Frame data. A bright line marks the cell where the native action ID changed, so a cancel or a follow-up starts a stretch of its own.

The preview tile on Screen Display lists the colours of the style chosen, with their names. A projectile still in flight when the bars are held keeps its exchange: when the other fighter guards, blocks it or is hit, the bars show that exchange whole, from the throw. The frame advantage beside the bars stays until the next reading replaces it, dimmed while that one is measured. The Frame data page gives each move's own result and, while the next exchange has no reading yet, the last one apart as **Last advantage**. Reset position, Clear input history and the battle's end clear both. The line below them gives the meter's state and says what a pending reading is waiting for. The menu's six tabs hold all of this; Position save and reset and their configurable keys are on Basic Settings and in Shortcut Settings, in offline Training.

Angled:

| Color | What the fighter is doing | Preview tile (F6, Screen Display) |
| --- | --- | --- |
| Dim gray | Standing/crouching neutral, idle, jumps | (none) |
| Green | An attack's startup, up to its first active frame | Startup |
| Ember orange | An attack's active frames | Active |
| Amber | An attack's recovery; also what a thrower still plays once the thrown fighter is let go | Recovery |
| Muted | An attack whose script names no attack boundary | Attack, not split |
| Red | Hitstun: damage, blowback or stun | Hit |
| Blue | Blockstun: guard posture or guard damage | Block |
| Purple | Bound, down or rising (wakeup) | Knockdown |
| Light blue | Walks, dashes, turns, crouching and standing up | Move |
| Beige | A throw or cinematic sequence holding both fighters | Throw / cinematic |

Flat:

| Color | Native state group | Preview tile (F6, Screen Display) |
| --- | --- | --- |
| Dim gray | Standing/crouching neutral, idle | (none) |
| Light blue | Movement: walks, dashes, jumps, turns, crouching and standing up | Move |
| Ember orange | Attack (`AS_SKILL`), from startup to the end of recovery | Attack |
| Blue | Guard posture or guard damage | Block |
| Red | Damage, blowback or stun | Hit |
| Purple | Bound, down or rising (wakeup) | Knockdown |
| Beige | Any other state, chiefly a throw or cinematic sequence holding both fighters | Throw / cinematic |

Guard posture alone is not proof of blockstun. The native animation frame can pause or change rate while simulation frames continue; the passive bar is not a move-table recovery or total-duration lookup.

By default, the timeline holds the last exchange after 4 neutral frames and resumes on activity. Clear input history also clears the meter. Native time discontinuities clear the timeline. No states are inferred for missing frames or fighters.

### Meter settings

Press F6 and open **Screen Display**. The meter's choices are kept in `training.json`.

![Meter settings](../images/guides/training_lab/meter-settings.webp)

- **Meter position**: how far down the screen the meter's bottom edge sits, as a percent of the height. The choices are 12, 25, 40, 55, 70, 82 and 92. 82 is the default, just above the super meters; lower numbers move it up, and 92 sits over the super meters.
- **Meter history**: how much the meter keeps, 4, 10, 20 or 60 seconds (240, 600, 1200 or 3600 frames). 20 seconds is the default. A longer history lets a held meter step back to the start of a long combo.
- **After a pause**: what the meter does when something moves again after both fighters were quiet. **Start over**, the default, clears the bars for the new exchange, as SF6 does. **Continue** goes on after the last exchange, so the history scrolls back through several.
- **Meter scrolling**: **Pages**, the default, turns a full page and starts again at the left edge. **Smooth** keeps the newest frame at the right edge and slides the bars along.
- **Classic meter**: only listed while the Classic style is chosen. It opens the Classic page.

Meter history and After a pause apply in Training, in replays and in matches that show the meter.

### Classic style

**Classic** is chosen with **Meter** on the Screen Display tab. It follows the first Ember meter: a data line for each fighter above two slanted bars, with the startup, active, recovery, meaty and result numbers on the line. A dot sits between the bars for each frame, every fifth one bold, for counting. A cell keeps a width that reads, so when more frames are asked for than fit, the newest ones are shown.

Each fighter's presses are drawn on a lane beside its bar: a direction when it changes and a button when it goes down. In Training they show what each side pressed. In an online match the lanes are left out, since a match keeps no inputs, and they show over a replay only, whose file holds every input.

The **Classic meter** page of Meter settings holds:

![Classic meter settings](../images/guides/training_lab/classic.webp)

- **Bar height**: Small, Standard or Large (12, 16 or 22 at the HUD's scale).
- **Data line on HUD**: the startup, active, recovery, meaty and result line.
- **Input lanes**: the presses beside the bars.
- **SF6 colors**: the colors of SF6's meter, with meaty frames in pink. Off, the cells use the Angled colors.
- **Key and markers**: the trim line over the meter, the color key under it, and a `<` or `>` at an end of the bar when earlier or later frames lie out of view.
- **Slanted cells**: off, the cells stand upright and the bars sit straight over each other.

### Signed frame advantage

Both rows display reciprocal numbers after a supported grounded hit/block exchange: P1 `+5 f` / P2 `-5 f` means P1 recovered five simulated frames earlier. Positive is green, negative is red, and equal recovery reads `+0 f`. Let both fighters recover before starting another attack.

Measurement starts from an observed attack and a native damage/guard-damage contact. It follows action changes through target combos, special cancels, airborne phases and landing until grounded recovery, requiring positive unit time scale and no native basic-action inhibit. Each further contact resets the defender's recovery boundary. The attacker's recovery timestamp survives delayed projectile contact. After knockdowns, the HUD says `wakeup` because the comparison includes the defender getting up. This is a measured exchange recovery comparison, not a move-table lookup or a universal cancel/actionability predicate.

In the Classic style, each hit or block also gets its own number, in the row between the two bars: the advantage had the exchange stopped at that hit, so a combo shows what every link and cancel point is worth. A bracket over the number spans the advantage frames themselves: at +5, the five frames in which the attacker can already act and the defender is still in hitstun or blockstun; at -3, the three in which the defender is free first. Player 1's bracket hangs from Player 1's bar, Player 2's rises from Player 2's.

The number is read as the hit lands from the game's own count of frames until each fighter can act, and a knockdown shows none. That count can stall a frame in a long stun, so a hit's number is read again when the first fighter becomes free, from the other's remaining count; a hit followed by another before then keeps the count. Where a multi-hit move's numbers would overlap, the later hit's shows.

Hitstop and a super's freeze, frames in which neither fighter's animation moves, are left out of the bars, so a move that hits draws the same startup, active and recovery cells as one that whiffs. A dotted light-blue line across a bar marks where such frames were cut out.

`--` means no completed supported exchange. Whiffs, guard posture without contact, trades/interruption, missing actors and timeline gaps do not produce numbers. Slow/frozen phases retain the exchange; values count accepted simulation steps. A new attack after a completed exchange clears the previous result; an action change within an unfinished chain continues measurement. Pending exchanges expire after 600 frames without a new action/contact. Reset and battle exit clear all values. Attribution assumes a two-fighter exchange; reflected projectiles and unusual scripted interactions are not independently verified.

Point the mouse at `Start --` on the passive meter to see why startup is unavailable, or at the `FRAME ADVANTAGE` line below the bars to see why advantage is unavailable. Startup and advantage are independent: a whiff can retain authored startup while correctly leaving advantage unavailable.

### Hitboxes

**Hitboxes**, a page of its own opened from the HUD page of the training controls (F6), draws the fighters' collision boxes over the fight, read from the game after every simulated frame and drawn through the game's own camera. Green is where a fighter can be hit on this frame, yellow where it can be thrown, red where an attack hits on this frame (a fireball's too) and blue where it throws; the white lines are the fighter's skeleton. Which green and yellow boxes show is the game's own choice for the frame, after the move's script, invincibility and facing. Beside the switch for them all, the page has a row each to turn off the hurt boxes, the throw boxes and the skeleton. They show while the HUD does, so F5 hides them with it, and stay drawn under the training controls. The choice is kept in `training.json`. Offline Training only.

The green boxes are the body's parts, each built round a line between two points of the fighter's skeleton; the yellow ones are where a throw connects, and neither stands for where the fighters push each other.

The box that makes the opponent guard at a distance is not drawn.

### Startup

Each player row shows `Start N f`. It counts observed advancing frames from the action's start to its native BAC script's first attack boundary. This handles animation speed changes; repeated frozen animation frames do not increase startup. It does not wait for the opponent to be hit, so projectile travel distance does not inflate it. Target-combo follow-ups update startup; recovery-only actions retain the preceding value. A multi-phase move without an initial attack boundary keeps counting into the next phase. A projectile move whose script names no attack frames (Evil Ryu's light Hadoken) takes them from the fighter's script file instead: the frame the move spawns a projectile that can hit. That frame shows as the one active cell, the rest as recovery; the projectile's own flight is not on the meter, and the count may be a frame late. `Start --` means the script has no usable boundary or observation began mid-move. This uses authored attack timing, not live collision-box activation, and needs native off-by-one and character-specific validation. The last startup remains visible after recovery.

### In an online match

**Settings > Match frame meter** (off by default) draws the meter over the online matches you watch (not over a match you fight, except in a Practice room), with the style, frames shown and Meter settings chosen in the Training lab (angled, 60 frames, 20 seconds of history and Start over, until changed). Only you see it. It reads the game and changes nothing in it. It shows a frame once the other player's inputs for it have arrived, so it trails the fight by the frames still predicted and never shows one that is later played differently. The controls, recordings and hotkeys of Training are not there. A projectile move without attack frames in its script shows no startup in a match.

### Training with another player

To practise with another player, create a private room with **Practice room** on (Online play > Create room). It is off each time that screen opens, and a public room never offers it. Every game in a Practice room is a Practice match: both fighters' health, Super and Ultra gauges fill again about a second after they are left alone, and nobody is knocked out. Both players and every spectator get it from the room; nothing has to be set on their side. The room keeps it for as long as it is open, and its status line says **Practice room**. To play normal matches, close the room and create a new one.

![A Practice room's board with End practice](../images/guides/training_lab/practice-room.webp)

Nobody is knocked out, so every game in a Practice room takes the longest round time, 9999, and does not end on its own while you practise; its tables have no round time to choose. To end the game, either fighter presses Start or F10 during the fight: Ember opens on the room board at **End practice**, and confirming it ends the game for both with no result and the notice "Practice ended". Both stay seated and can ready again. While Ember is open over the fight your fighter stands still; closing Ember (B back to Home and B again, or F10) returns you to the fight. The match HUD names those keys. Leaving the room also ends the game. There is no shared position save/reset in rollback matches; the match HUD says so. The position keys and pad Back apply only in offline Training; a Practice room does not enable them.

There is no dummy and no recording in a Practice room: the other player is the dummy. A Practice match always shows the frame meter, to both players and everyone watching, whether **Match frame meter** is on or off; a public room still never shows it.

### Opt-in frame-meter capture

Maintainers can set `SF4E_TRAINING_CAPTURE=1` before launching Ember. Offline Training then buffers accepted observations and writes `training-samples-<process>.csv` under `%APPDATA%\sf4e\logs` on a background thread. Rows include the simulation frame, fighter side, status, action ID/frame, posture, time scale, action inhibit, BAC attack start/end with provenance, startup/result state and unavailable reasons, and each action's class (`action_class`: 0 unknown, 1 other, 2 focus, 3 forward dash, 4 back dash) with the reading's focus cancel by that side (`cancel_dash` and `cancel_startup`). Queue saturation drops capture rows rather than waiting inside simulation. Record the selected fighter editions and the `SSFIV.exe` SHA-256 alongside the CSV; the current native sample does not expose that selection metadata safely.

For Waldo's report, capture both sides and each light/medium/heavy/EX Ryu or Ken DP and Guile Flash Kick on whiff, hit and block, then permitted forward/back FADC. Repeat representative Poison and Adon specials as comparisons. Native player acceptance remains required even when the synthetic `FrameMeter::Observe` regressions pass.

## Record a dummy sequence

Nothing needs setting in the game first, and Player 2 needs no controller: while Ember is on standby, records or plays a slot on Player 2, or plays the dummy's reply, the dummy plays from Player 2's input, which Ember supplies, for exactly those frames, and the dummy's Training-menu action is left as the player set it. Outside them the game's own dummy plays, so its action and guard settings apply as usual. Picking another action in the pause menu meanwhile stops the recording or playback, and the new action stands.

1. In the Training menu, open **Recording Settings**, stay on **Record**, and pick a slot (Slot 1 to 8).

   ![Dummy recording](../images/guides/training_lab/dummy-recording.webp)

2. Close the controls and press F7 three times: standby, record, stop.

   ![Recording slot 1, with F7 Stop on the strip](../images/guides/training_lab/recording.webp)

3. Press F8 to play the recording, or switch the page to **Playback** and choose how it plays.

   ![Slot 1 playing, with F8 Stop on the strip](../images/guides/training_lab/playing.webp)

Select on an empty slot chooses it too. **Start recording** on the Record page says whether the recording begins after standby, as before, or on your first input, and **Countdown** (Off, 1, 3 or 5 seconds) counts down on the HUD before standby ends. As in SF6, the first F7 puts the dummy on standby: P1's controller operates P2 while P1 stays neutral, and nothing is recorded yet, so the dummy can be walked into place. The second starts recording, from the first direction or button pressed after it, and the third stops it. On a pad, Back held while Start is pressed starts the recording from standby, where it does not open the controls; while recording it opens them, which stops the recording and keeps it. The HUD names both ways. The slot keeps its old recording until the new one stops, and then the new one replaces it; one with no input at all replaces it with its idle frames. Escape, opening the controls or the game losing focus leaves standby with nothing recorded, and stops a recording, keeping what was recorded. F7 on a slot that already holds a recording first asks whether to overwrite it. Each slot holds at most 7,200 accepted simulation frames (120 seconds at 60 fps).

A slot with a recording is on; Select on its row turns it off and on. F8 or **Play** plays a slot that is on, picked by **Playback order**: **Random** or **In order**. Playback can loop: Left and Right on **Play** choose once or looped, and each repeat picks a slot again. F8, Escape or opening the controls stops a playback. A recording follows the side the dummy faces: it is kept as if the dummy faced right and played for the way the dummy faces on each frame, so a dragon punch recorded on the left comes out on the right too, and a side switch inside a sequence plays correctly. Facing is taken from which fighter stands further left, one frame old; the game turns a fighter a few frames later, after a jump lands, so a recording that changes sides in the air may turn early. Input history shows the directions actually pressed or played.

The slots belong to the dummy's fighter while the game runs: restarting the battle, or picking the same dummy fighter again, finds them, and each dummy fighter has its own. They are not written to disk; **Save recording as** keeps a slot by name.

Input history shows controller inputs, newest first, with how many simulated frames each input was held. It does not identify CPU-generated moves or measure startup.

## Position and dummy

Open the Training menu and use **Basic Settings** for the position rows, and **Dummy Settings** for the dummy's settings. The keys that reset and save are on **Shortcut Settings**. These settings and the two hotkeys are kept in `training.json` beside Ember's settings; dummy recordings saved from the Dummy Recording screen go to `recordings\` next to it, at most 4 MiB each, which holds a full slot. Files saved before recordings followed the dummy's facing are read as recorded with the dummy on the right, facing left; **Mirror selected recording** swaps a loaded slot's Left and Right in one press for one that comes out the wrong way round.

![Position: Save position, Reset position and their keys](../images/guides/training_lab/position.webp)

**Save position** keeps both fighters' place, health, meters and dummy state for this battle. **Reset position** restores the saved state. On a pad, a tap of Back (View on an Xbox pad, Select on a DirectInput pad) resets and a hold of half a second saves as you let go; The function button held while Start is pressed opens or closes the menu instead and does neither, except on standby, where it starts the recording. Back is left to the fight, and neither resets nor saves, when **View on the pad** is off or when your button layout gives Back an attack (Select in fights on the Button layout page). Bind **Training reset** and **Training save** on that page to reset and save from the pad then; Back with Start still opens the controls.

Back pressed with Left or Right held resets to the corner on that side, as Select with a direction does in SF6: the saved position goes back and both fighters move to that wall at the distance it had, the dummy with its back to the wall. Hold Down as well (Down-Left or Down-Right) to put your own fighter against the wall instead. With nothing saved, the fighters move to the wall as they stand. Hold the direction before Back: a direction pressed after it is the fight's, and Back is a tap or a hold as ever. Left and Right held together are no direction. The corner resets follow View on the pad like the tap and the hold, and do nothing while the controls or the pause menu are open.

The dummy rows (dummy action, guard, counter hit, quick stand, super and revenge gauge) show the game's own Training menu settings and change them at once. The action row offers Stand, Crouch, Jump and CPU; Human, Record and Playback set in the pause menu are shown by name. Save position leaves standby, a recording, a playback or a reply running. Reset position leaves standby and a recording running, starts a playback again from its first frame, in step with the restored positions and with its waits cued by the restored fight, and ends a reply, whose timing belonged to the stun the reset undid.

![Dummy settings](../images/guides/training_lab/dummy.webp)

### Dummy reply

**Reversal Settings** makes the dummy act by itself once it is free again. It has three reversals that can all be On at once, each on its own page: **Wake-up**, **On block** and **On hit**. Each has an On or Off row, **Reply with**, **Timing**, **Chance** and **Vary stance**; the reply slots and their order are shared. None starts on standby or while a playback or a recording runs. When two could answer the same moment, the one whose moment came first answers, and one that has begun is not replaced by another.

Training files saved before this keep their choice: an old single reply that fired after a dropped combo, after blocking, on wake-up, or on any recovery turns on the matching reversals with the same timing, chance and number of blocks, and "after a number of blocks" is On block with that count.

#### Set one up

1. Open the Training menu and the **Reversal Settings** tab, and pick the moment's page with Left and Right.
2. Turn the page's reversal On. On **On block**, **Blocks before reply** (on Dummy Settings) sets how many hits in a row it blocks first, 1 to 10. It replies as soon as it can act after that many, even when the attack goes on, so a string with a gap after its third hit can be tested on its own. A hit that lands, or the dummy free between two blocks, starts the count again.

   ![Dummy reply](../images/guides/training_lab/reply.webp)

3. Open **Reply slots** and press Select on a slot to give it a move: pick one from the list, the moves every fighter has first, then the dummy's own from its command list, with its strengths as buttons on the row that Left and Right move between (a charge move has a **Charge** row under it with the ways to hold it: `[4]6`, `[1]6` or `[1]3` for a back charge, `[2]8`, `[1]8`, `[1]7` or `[1]9` for a down charge), or press Select on **Reply moves** to type your own. Left and Right on a slot turn it on or off; **Empty this slot** removes its move.
4. With more than one slot on, **Reply order** says how the dummy picks: at random, each slot as often as its **Weight** says, or in order, one after the other. With no slot on, the dummy replies with the recordings that are on.
5. Close the controls and knock the dummy down, or hit it, as the reply needs.

The first time the dummy sees a given knockdown or stun, it measures it and replies as it ends, often a little late. Every time after that, the reply comes out on the first free frame, as a reversal. **Timing** moves it up to five frames earlier, or up to 60 frames later for a delayed reply (0 is the reversal). While a reply plays the dummy from Player 2's input, a charge from the hit that knocks it down for one, the dummy taps Down as it falls to the ground when **Quick stand** is Quick (or Random says so), so it still gets up quickly; Delayed is not done then.

#### Ready-made replies

Directions are written for a dummy facing right; the dummy turns them for the side it faces, so `6` is always forward and `4` always back.

| What you want | Type |
| --- | --- |
| Reversal dragon punch | `623HP` or `dp HP` |
| Throw | `LP+LK` |
| Backdash | `44` |
| Forward dash | `66` |
| Jump back, up, forward | `7`, `8`, `9` |
| Fireball | `236P` or `qcf P` |
| EX fireball (needs a quarter of the Super gauge, or the game plays the plain move) | `236PP` |
| Super | `236236P` |
| Ultra | `236236PPP` |
| Spinning piledriver | `360P` |
| Low short | `2LK` or `cr.LK` |
| Focus attack | `MP+MK` |
| Dragon punch, then focus cancel and dash | `623HP xx FADC` |
| Short combo | `2LK > 2LP xx 623HP` |
| Hundred Hand Slap | `HP(mash)` |
| Block low until free, then sweep | `[1] > 2HK` |
| Move on letting a button go (Zonk Knuckle, Quesadilla Bomb, Turn Punch) | `]HP[` |
| Charge move on wake-up (Flash Kick, Sonic Boom) | `[1] > 8HK`, `[1] > 6HP` |

#### Charge moves

Pick the charge move from the list, or type it: `[4]6P` for a Psycho Crusher, `[2]8HK` for a Flash Kick. You can also start the reply with a held direction and type the move **without** its charge: `[1] > 8HK`, `[1] > 6HP`. `[1]` is down-back, so it charges both back and down. The dummy holds the charge from the moment it is hit, blocks or is knocked down, and lets go just in time to press the move on its first free frame.

While the dummy holds, Ember keeps its charges full, so the move comes out charged however short the stun, after a single jab as after a knockdown.

Don't write the charge twice: `[1] > [4]6P` holds back for a whole new charge after the dummy gets up. `[4]6P` on its own is right only when nothing comes before it to hold the charge through.

#### Notation cheat sheet

Any case works, and spaces are optional.

| Write | Means | Example |
| --- | --- | --- |
| `1` to `9` | Directions, as on a number pad: `2` down, `4` back, `6` forward, `8` up, `5` neutral | `623HP` |
| `LP MP HP LK MK HK` | Buttons; join several with `+` | `LP+LK` |
| `P` `PP` `PPP`, `K` `KK` `KKK` | Any one, two or three punches or kicks | `236PP` |
| `qcf` `qcb` `dp` `rdp` `hcf` `hcb` | 236, 214, 623, 421, 41236, 63214 | `qcfP`, `dp HP`, `qcb+LK` |
| `360` `720` | A full or double circle | `360P` |
| `cr.` `st.` | Crouching (2) or standing (5) | `cr.MK` |
| `cl.` `far.` | Close or far standing normal | `cl.HP` |
| `j.` | A straight-up jump with the attack in the air | `j.HK` |
| `>` or `,` | Then the next move, once the dummy can act again (a link) | `2LK > 2LP` |
| `xx` | Cancel into the next move when the hit lands, or after a dash as soon as the dash can be cancelled | `2MK xx 236HP`, `66 > xx 5MP` |
| `~` | Follow-up pressed about ten frames into the move before | `236P ~ LP` |
| `[4]6` | Charge back, then forward | `[4]6P` |
| `[1]` | Hold a direction until the next move | `[1] > 2HK` |
| `[2]30f` | Hold a direction for 30 frames | `[2]30f > 8K` |
| `10f` | Wait 10 frames, holding nothing | `2LP > 10f > 2LP` |
| `[HP]` / `]HP[` | Hold a button / let it go | `[MP+MK]` |
| `(mash)` | Press five times | `HP(mash)` |
| `FADC` `FADC44` | Focus cancel, dash forward or back | `623HP xx FADC` |
| `RFADC` | Red focus that lands, then dash | `RFADC` |
| `@N` | Move this one N frames later or earlier | `623HP@+2` |
| `#N` | Press this one N frames into the reply | `2LP > 10f > 2LP#30` |

Character-specific move names (`shoryuken`, `sonic boom`) are not read. A line the dummy can't use shows an error and is not sent.

#### Notation reference

**Reply preset** picks a common reply with Left and Right: **Recordings** (no moves, so the dummy replies with a recording), `623P`, `44`, `66`, `LP+LK`, `8`, `9`, `2LK`, `214K`, `236P`, or **Custom**, which brings back the last reply typed that is not a preset. Select on it opens Reply moves to type one. A preset is checked and sent exactly as the same text typed into Reply moves would be, and a reply that spells a preset, in any spelling (`lp+lk`, or an old `throw`), shows as that preset.

**Reply moves** is the reply typed in numpad notation (`623HP`, `44`, `2LK > 2LP xx 623HP`), read for the side the dummy faces. Older saved replies using shared names such as `dash`, `throw` or `focus` migrate to notation when loaded. Character-specific move names are not read. Invalid nonempty text shows an error and is not sent to the dummy. While the line is empty the dummy replies with a recording instead: a slot that is on and presses something, picked by **Playback order** as the stun begins and played once from its first pressed frame. The reply keeps that recording and its timing even if the slots change before it starts; changing a slot, the reply settings, or starting a playback or a recording drops it for that stun. A recording that only stands still is played by **Play** but never as a reply. A recording that begins by holding down or back alone for half a second or more, as a charge is recorded, then presses a button (`[4]60f > 6LP`), plays as a typed charge does: the dummy holds that direction from the stun's first frame, from the hit that knocks it down when it replies on getting up and every such slot holds first, keeps its charge full, and lets go so the button lands on the first free frame plus **Reply timing**, a reversal, instead of playing the recorded hold's length after the stun. Any other recording plays its leading input as it was recorded. If no slot can be a reply, the Dummy reply page says so in its status line.

Moves are separated by `>` or `,`; `xx` before a move means it cancels the one before it, `~` that it is a follow-up pressed about ten frames into it with no hit to wait for (`@N` moves it), otherwise it links. The full form of one move:

```
[xx|~] [j.|cr.|st.|cl.|far.] [motion] [buttons] [(mash)] [#N] [@N]
[xx] FADC[66|44] [#N] [@N]
[xx] RFADC[66|44] [#N] [@N]
[d] | [d]Nf | Nf
```

- motion: numpad digits, `[4]6` for charge, `360`, `720`, or a word: `qcf` (236), `qcb` (214), `dp` (623), `rdp` (421), `hcf` (41236), `hcb` (63214), with its button straight after, after a space or after `+` (`qcfP`, `dp HP`, `qcb+LK`). `cr.` is 2; `st.`, `cl.` and `far.` are 5.
- buttons: `LP MP HP LK MK HK` joined by `+`, or `P PP PPP K KK KKK`. `[HP]` holds, `]HP[` releases, `(mash)` presses five times: `P(mash)`, `K(mash)` or several buttons cycle one per frame (a piano, five presses in five frames), a single button goes on and off (five in ten). `(mash HP-MP-LP-HP-MP)` sets the order and the count, one press per frame, up to 10; a digit before a button gives that press its own direction, `5K(mash 1MK-1MK-1MK-1MK)`.
- `@N`: the move's own timing offset, -120 to +120 frames, from what it waits on: the dummy being free for the first move (added to **Timing**), the move before for a link, the hit for a cancel. `#N`: the frame of the reply the move takes effect on (its button; with none, its last direction, as for a jump or a dash; for a jumping attack, its jump), 0 to 7200, counted from the reply's first played frame, a later move's `@N` then counted from that frame (the first move's stays the reply's); only frames of a known length can come before it, so it is refused on the first move with nothing before it, after a hold with no count leading the reply, and after any wait on the fight (a link or a cancel). The first move cannot be a cancel or a follow-up. It can be a plain button let go (`]HP[`): the dummy holds the button through the stun and lets go when the reply is due, so a hold-and-release move such as Cody's Zonk Knuckle comes out on wake-up with no hold to wait out. A reply needs a move: holds and waits alone are refused.
- `FADC` is the focus cancel (MP+MK, then the dash at once). `RFADC` is the red focus: LP+MP+MK tapped and let go so the red focus attack comes out and lands, then the dash on that hit.
- A direction held alone, read for the facing like any other: `[1]` holds down-back until the next move begins its own input, held through that move's wait for the dummy to be free or a follow-up's delay (`[1] > 3HP`); `[2]30f` holds down for 30 frames (1 to 7200); `10f` waits 10 frames with nothing held. Before the first move these lead into it: the move plays straight after them, and a reply starts early enough for them and the move's motion to end with its button, or a jump's or a dash's last direction, on the first free frame. A hold with no count needs a move right after it, not another hold or a wait; a reply cannot start with a wait; and moves that would take more than 7200 frames are refused whole.

Directions take a few frames each and a button two; between moves the input waits on the fight itself: a link waits for the dummy to be free again, a cancel for the hit to land. The game decides what comes out.

#### How the reply is timed

The reply is timed to the stun. The game does not say how long a stun lasts, so each one is measured the first time it is seen, from the last hit or change of reaction to the free frame, per attacking move and reaction. The first time, the reply starts as the stun ends; from then on its motion goes in while the dummy is still held and its first attack button lands on the first free frame. A charge move first in the reply holds its charge from the stun's first frame, so it comes out charged the first time too, its release and button a few frames after the free frame. `[1]7HP` charges down and back together and keeps back through the release, for a move that follows on a back charge. **Reply timing** moves that frame up to five earlier or 60 later; a later frame is waited for past the free frame, the first time too. A counter hit's longer stun replaces the plain hit's until the plain hit is seen again. Hit again before it is free, the dummy drops the reply it had begun.

A reply that starts with a held direction (`[1] > 3HP`) begins with the stun instead: the dummy holds the direction from the stun's first frame and lets go in time for the move after it, its motion included (`[1] > 623P`), to press its button on the first free frame plus the reply timing and the move's own `@N`, as a reversal when the stun was seen before; the first time, it lets go as the stun ends. It waits out any stun, a dizzy too. A hold later in the line (`5LP > [4] > 6P`) waits as a link does, until the dummy is free again or 90 frames at most.

While a reply plays the dummy takes its input from Ember, and before and after it the dummy follows its own Training-menu settings, so it blocks as its guard setting says. It cannot block during the frames its reply's motion is entered, and while it holds a direction its guard setting is set aside: it blocks by what it holds, low with `[1]`, high with `[4]`, and not at all with anything else, so a hit that comes then lands and drops the reply. The hit it is blocking when the reply begins stays blocked. The Dummy action row shows the chosen setting throughout. **Chance** (25 to 100%) makes it reply only some of the time. **Vary stance** has the dummy stand or crouch at random each time it recovers, while its action is Stand or Crouch.

Recordings stay with the dummy's fighter between battles, as described under Record a dummy sequence, so a recording used as a reply is still there next time.

## Training from Home

Home has a **Training** row
before Play offline. It goes straight into the game's Training mode, without
the Fight Request question, at the game's main menu with no room joined.

The Training menu's pages are tabs: Basic Settings, Dummy Settings,
Recording Settings, Reversal Settings, Screen Display and Combo Check. LB and RB step
them, Q and E or Page Up and Page Down on the keyboard, or click a tab; Up on a
page's top row moves onto the tabs where there are some to switch, where Left and Right step them and Down
goes back. Select on a
dummy, reply, meter or HUD setting opens a panel with all its values at once:
Block all, for example, is Select, Right, Select. Left and Right still step a
value one at a time. On an Xbox pad, R3 (press the right stick) opens and
closes the controls on its own; F6 and a tap of Start still work. R3 is left
alone when it already does something in the fight: an attack, or a function set
on the game's own button screen. The button layout page can change the button
or turn it off. See [V2 menus](V2_MENUS.md#training).

## Phone remote

Change the dummy and the recording from a phone on the same network, so you do not have to open the menu mid-session.

1. Open the lab, then **Phone remote**, and turn it on. It is off until you do, and only devices on your local network can reach it.
2. Point the phone's camera at the QR code. The page opens and signs in. Without a camera, open the address shown and type the PIN.
3. Use the buttons: the dummy's action, block, quick stand, counter hit, stun and gauges, then Record, Play, Stop, Clear, Mirror and the position buttons. The page shows what is set now.

**Save and share combos.** On the phone, open Tools > Combos. Press Record, play the combo, then name it and press Save last. Each saved combo can be played on the dummy, renamed, deleted, downloaded as a `.json` file, or shown as text to copy. Import a file or pasted text to add someone else's combo. Combos are kept in the `combos` folder next to `training.json` (up to 100), and the file holds the exact frames, so it plays the same for everyone. The phone page runs over plain `http` on your network, so it cannot use the phone's share sheet: download the file or copy the text instead.

The PIN changes each time the remote is turned on. Five wrong PINs lock the remote for 30 seconds. If the phone cannot connect, see "Phone remote cannot connect" in [Troubleshooting](TROUBLESHOOTING.md); Windows may ask once to allow Ember on private networks, or setup's firewall option does it for you.

## Implementation notes

How the overlay is built and validated, including the render checks and earlier test builds, is recorded in [Training Lab implementation history](../validation/TRAINING_LAB_HISTORY.md).
