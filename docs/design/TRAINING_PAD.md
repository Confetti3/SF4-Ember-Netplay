# Training pad gesture

How the pad opens and drives the Training menu and what the function button (FUNC, the View button on an Xbox pad) does. The code is `src/common/TrainingPad.hxx` (`TrainingPadGesture`); the menu routing is in `src/sf4e/sf4e__Overlay.cxx`, `TrainingControls`, and `src/ui/TrainingShortcuts.cxx`.

## Function button (FUNC)

- Down: the time is remembered and nothing fires. While it is down, another physical button (LB, RB, Y, Left or Right, Down with Left or Right, Start) makes the press a chord: the chord's own event fires (Record, Play, Hide HUD, Corner, Your corner, open menu) and the release fires nothing.
- Release with no other button: under 0.5 s a reset event, otherwise a save event. Both fire on release, so FUNC + LB records and neither resets nor saves. The saved position is the one at the moment FUNC went down.

## Start

In a Training fight that is not paused, not a replay and not under a room's call:

- The game does not see Start while it is down and under 0.5 s.
- Released before 0.5 s: a tap. It opens the menu, or closes it when it is open.
- Still down at 0.5 s: a hold. From that sample the game receives a fresh press and opens its own pause menu, and the release is the game's. The HUD shows "Hold for game menu" with a bar that appears 0.12 s after Start goes down and fills at 0.5 s.
- While the Training menu is open Start is Ember's: a tap closes it, there is no hold.
- FUNC held with Start is an alias of a Start tap. On standby, that chord or R3 starts a recording.

When the game's own pause is up, Start passes through. A room's call blocks the menu. Reset, focus loss and a pad change drop a press under way, and a Start held when Training begins does nothing until it is pressed again.

## Why a tap and not a press

A tap sampled in an old focus period must never open the menu, so presses are posted with the `TrainingControls` epoch and one from an earlier epoch is dropped.

## Switches

Every shortcut has an On or Off switch in Shortcut Settings (`training.json`, `shortcuts` and `keys.pad_*`). A shortcut that is Off does nothing; the menu tap cannot go Off while it would leave no way in.
