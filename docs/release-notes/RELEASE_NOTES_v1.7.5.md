# SF4 Ember Netplay v1.7.5

## Button layout: profiles, and Select and Start in fights

- Button layout has a Layout row that opens a list of ready-made layouts and eight profile slots. Save as profile keeps the layout you play with now in the first free slot; pick a profile in the list to use it on the pad you are editing, also while you are in a room's lobby. On a saved profile, X overwrites it with your current layout and Y deletes it.
- Select (View on an Xbox pad) can carry an attack in fights. Open Controllers, pick your pad, Button layout, select an attack row such as 3P, then press Select. The Select in fights row shows what it does, and Give Select back returns it to the game.
- While Select carries an attack, it no longer resets or saves the position in Training, and it no longer goes now when a room calls you back: use Enter for go now. Your Training reset and Training save buttons still work. Back with Start still opens the Training controls.
- With View on the pad turned off in Training, View now also stops going now on a room's call, and the banner shows Enter.
- Start can carry an attack in fights the same way: select an attack row, then press Start. It no longer pauses a fight then: in an offline fight, hold Select and press Start to pause. Over a room's match it no longer opens Ember; F10 does. Give Start back returns it to the game. While Start carries an attack, that pad has no way into SF4's Training pause (dummy settings, character select), since Select with Start opens Ember's Training controls there; give Start back for it. A Start you gave an attack in the game's own button screen pauses and opens Ember as before.
- Select and Start take an attack on pads Ember serves: recognised pads and sticks set up with Ember's wizard. A pad the game reads through DirectInput (one Ember has no mapping for, every pad with Let the game read controllers on, or when Ember's controller layer failed to start) gets no Select or Start change; use the game's own key config there.
- Start no longer cancels a button capture on the Button layout page. Move the stick, press Esc or wait to cancel.

## Vulkan (experimental)

Needs the upstream owner's OK before it ships: it adds DXVK v3.1.1 (zlib licence) inside Sidecar.dll.

- Settings > System has a new Vulkan (experimental) switch. With it on, the game draws through DXVK, which turns its Direct3D 9 graphics into Vulkan, the way it runs on Linux and Steam Deck. It applies the next time the game starts. Online matches are not affected: only the drawing changes, and the two players may choose differently.
- The Vulkan panel and a new Vulkan options panel hold DXVK's own options (Performance HUD, shader cache, Tear-free, Max frame latency, frame rate cap, refresh rate, exclusive fullscreen, latency sleep, GPU choice, hide integrated GPU, descriptor buffer, descriptor heap, Graphics Pipeline Library, anisotropic filtering, float emulation), each with what it does. They are greyed while Vulkan is off. VSync stays off, and frame caps under 120 are not offered, because Ember paces the game's frames itself.
- Descriptor heap stays off unless you turn it on: newer DXVK releases turn it off on RTX 50 and AMD cards, where it can freeze the game, and Ember does the same with the DXVK it carries.
- Lines in %APPDATA%\sf4e\dxvk.user.conf are added after Ember's and win over the rows. A dxvk.conf in the game folder is not used while Vulkan is on; copy its lines into that file.
- If Vulkan cannot start (no Vulkan driver, no suitable GPU, another d3d9.dll mod in the game folder), the game draws with Direct3D 9 as before, the log says why, and the menu says so once.
- Local tests and the in-game self-test on one PC only; not yet played in a two-PC match.

## Changes you may notice

- The Video, Camera and Music panel key moved from F12 to Home for everyone, because Steam takes F12 for screenshots. Settings > Accessibility > Help > Video, Camera and Music key picks Home, End, Pause or F12.
- In a replay under Ember's controls, the game's Select no longer sets half speed. It opens a Player 1 / Player 2 picker to take over the replay from that frame; Select or B shuts it. In the picker L3 and R3 take a side at once; F6 and F7 still do anywhere.
- The pad's replay controls are laid out as in Street Fighter 6: A pauses or plays, Left and Right (D-pad or left stick) go a frame back or on, LT and RT go to the start and the end, LB and RB to the previous and next round, RS hides the bar and Y changes the speed. On the keyboard Shift+F2 goes a frame back; the other new buttons take a click on the bar. Under the bar the strip has one line: Select to take over Player 1 or Player 2, and your panel key (Home at first) for Replay options. Locally tested only.
- During a replay the panel key opens the Video, Camera and Music panel on a new Replay tab: Speed, Input lanes, Frame meter, Other fighter during takeover and Replay bar. The pad drives it (Up and Down pick a row, Left and Right or A change it, B closes), and so do the arrow keys and the mouse. The input lanes (B), the other fighter (Up) and the keyboard's F3, F4, F5, F8 and F9 moved there and no longer do anything during a replay; F1, F2, Shift+F2, F6 and F7 stay. Locally tested only.
- The video editor takes the mouse and the keyboard only again; the pad no longer drives its bar or its panel.
- In a replay taken over, the fighter following the replay blocks once the round goes on past the end of what the replay recorded, instead of standing still.
- Taking over a replay now counts in, as SF6 does before a recording: on a take and on every Retry the fight holds on that frame while a small circle over the fighters fills, with the seconds left in it, then play starts. Buttons and directions you hold during it act on the first frame. A tap of Select during it starts it over, holding Select goes back to the replay at once, and the pause menu or the panel pauses it. The Replay tab's new Takeover countdown row sets it to Off, 1, 3 or 5 seconds (1 at first), kept with your Training settings. Local tests and the in-game takeover self-test only; not yet played by hand.
- In Training, Back pressed while Left or Right is held now resets to that side's corner instead of to the saved position, and does not save. Hold Down too to put your own back to the wall. Back on its own resets and saves as before.
- Input delay is chosen from 1 to 5 frames (2 to 5 with Lower input lag on). 0 is no longer offered, because with under one frame of combined delay your opponent's game stutters.
- Battle setup has a new Opponent's delay row under Input delay: the least delay you ask your opponent to play at. It starts on Safe, one frame (two with Lower input lag on), and can be set from 1 to 5 (2 to 5 with Lower input lag on). Rooms on this build and older builds do not mix: everyone in a room needs this build.
