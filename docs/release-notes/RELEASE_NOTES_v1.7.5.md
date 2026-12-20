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

- In a replay under Ember's controls, the game's Select no longer sets half speed. It opens a Player 1 / Player 2 picker to take over the replay from that frame; Select or B shuts it. In the picker L3 and R3 take a side at once; F6 and F7 still do anywhere.
- The pad's replay controls are laid out as in Street Fighter 6: A pauses or plays, Left and Right (D-pad or left stick) go a frame back or on, LT and RT go to the start and the end, LB and RB to the previous and next round, RS hides the bar and Y changes the speed. On the keyboard Shift+F2 goes a frame back; the other new buttons take a click on the bar. Under the bar the strip has one line: Select to take over Player 1 or Player 2, and your panel key (Home at first) for Replay options. Locally tested only.
- During a replay the panel key opens the Video, Camera and Music panel on a new Replay tab: Speed, Input lanes, Frame meter, Other fighter during takeover and Replay bar. The pad drives it (Up and Down pick a row, Left and Right or A change it, B closes), and so do the arrow keys and the mouse. The input lanes (B), the other fighter (Up) and the keyboard's F3, F4, F5, F8 and F9 moved there and no longer do anything during a replay; F1, F2, Shift+F2, F6 and F7 stay. Locally tested only.
- The video editor takes the mouse and the keyboard only again; the pad no longer drives its bar or its panel.
- In a replay taken over, the fighter following the replay blocks once the round goes on past the end of what the replay recorded, instead of standing still.
