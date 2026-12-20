# SF4 Ember Netplay v1.7.5

## Button layout: profiles, and Select and Start in fights

- Button layout has a Layout row that opens a list of ready-made layouts and eight profile slots. Save as profile keeps the layout you play with now in the first free slot; pick a profile in the list to use it on the pad you are editing, also while you are in a room's lobby. On a saved profile, X overwrites it with your current layout and Y deletes it.
- Select (View on an Xbox pad) can carry an attack in fights. Open Controllers, pick your pad, Button layout, select an attack row such as 3P, then press Select. The Select in fights row shows what it does, and Give Select back returns it to the game.
- While Select carries an attack, it no longer resets or saves the position in Training, and it no longer goes now when a room calls you back: use Enter for go now. Your Training reset and Training save buttons still work. Back with Start still opens the Training controls.
- With View on the pad turned off in Training, View now also stops going now on a room's call, and the banner shows Enter.
- Start can carry an attack in fights the same way: select an attack row, then press Start. It no longer pauses a fight then: in an offline fight, hold Select and press Start to pause. Over a room's match it no longer opens Ember; F10 does. Give Start back returns it to the game. While Start carries an attack, that pad has no way into SF4's Training pause (dummy settings, character select), since Select with Start opens Ember's Training controls there; give Start back for it. A Start you gave an attack in the game's own button screen pauses and opens Ember as before.
- Select and Start take an attack on pads Ember serves: recognised pads and sticks set up with Ember's wizard. A pad the game reads through DirectInput (one Ember has no mapping for, every pad with Let the game read controllers on, or when Ember's controller layer failed to start) gets no Select or Start change; use the game's own key config there.
- Start no longer cancels a button capture on the Button layout page. Move the stick, press Esc or wait to cancel.

## Changes you may notice

- The Video, Camera and Music panel key moved from F12 to Home for everyone, because Steam takes F12 for screenshots. Settings > Accessibility > Help > Video, Camera and Music key picks Home, End, Pause or F12.
- In a replay under Ember's controls, the game's Select no longer sets half speed. It opens a Player 1 / Player 2 picker to take over the replay from that frame; Select or B shuts it. In the picker L3 and R3 take a side at once; F6 and F7 still do anywhere.
- The pad's replay controls are laid out as in Street Fighter 6: A pauses or plays, Left and Right (D-pad or left stick) go a frame back or on, LT and RT go to the start and the end, LB and RB to the previous and next round, RS hides the bar. Speed moved from LB to Y and the input lanes from LT to B. On the keyboard Shift+F2 goes a frame back; the other new buttons take a click on the bar. Locally tested only.
- The video editor takes the mouse and the keyboard only again; the pad no longer drives its bar or its panel.
- In a replay taken over, the fighter following the replay blocks once the round goes on past the end of what the replay recorded, instead of standing still.
- In Training, Back pressed while Left or Right is held now resets to that side's corner instead of to the saved position, and does not save. Hold Down too to put your own back to the wall. Back on its own resets and saves as before.
- Input delay is chosen from 1 to 5 frames (2 to 5 with Lower input lag on). 0 is no longer offered, because with under one frame of combined delay your opponent's game stutters.
- Battle setup has a new Opponent's delay row under Input delay: the least delay you ask your opponent to play at. It starts on Safe, one frame (two with Lower input lag on), and can be set from 1 to 5 (2 to 5 with Lower input lag on). Rooms on this build and older builds do not mix: everyone in a room needs this build.
