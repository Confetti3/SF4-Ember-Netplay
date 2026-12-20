# Replay takeover

While the game's Battle Log plays a replay, the player can take one fighter and play on from that moment. The other fighter either follows the replay or becomes a training dummy that stands, blocks or blocks low. A takeover lasts until its round is over. Retry goes back to the moment it began, and Back to the replay plays on from there as recorded. SF4 only for now; SFV gets it through the next library branch.

## Controls

| | Keyboard | Pad (XInput) |
|---|---|---|
| Open or shut the side picker | the game's Select | Back (the game's Select) |
| Choose a side in the picker / take it | (click a side) | Left, Right / A |
| Shut the picker | the game's Select | B, or Back |
| Take Player 1 / Player 2 | F6 / F7 (in the picker or not) | L3 / R3 (in the picker; RS hides the replay bar outside it) |
| What the other fighter does (replay, stands, blocks, blocks low) | the panel's Replay tab (panel key), or a click on the strip's Other while taking over | the Replay tab (Up, Down, Left, Right, A) outside a takeover |
| Retry (taking over) | F6 | Back, tapped |
| Back to the replay (taking over) | F7 | Back, held half a second |

With the mouse, each button of the strip at the bottom does what its keys do while the strip is shown, and a side of the picker takes that side.

### The side picker

As in SF6, Select while the replay plays opens a small picker over the strip: Player 1 and Player 2, the chosen side lit. The replay pauses on the frame it opened at, and the side taken is taken from that frame. Select again, or B, shuts it and the replay plays on as it did (paused if it was). It shuts too when the pause menu opens or the fight ends. The side last chosen stays chosen for the replay. Select is the game's own (`0x484170` flips the battle's half speed flag), so any pad or keyboard key the game maps to Select opens it; it no longer halves the speed in the fight (`REPLAY_PLAYBACK_CONTROLS.md`). While the player has a fighter, Select is Retry: the takeover goes back to the moment it began. On an XInput pad that is the tap of Back above; the game reads its own Select through the fight tables then, so a keyboard retries with F6.

### The count-in

As SF6 counts in before a recording, a take and every Retry count in: the fight holds on the frame taken over while a small circle over the fighters fills clockwise (an ivory ring on an ink disc, filled in the accent), with the seconds left in it, then play starts. The length is the Replay tab's **Takeover countdown**: Off, 1, 3 or 5 seconds, 1 at first. One second is enough to put a hand back on the pad after a click or an F key, and short enough that a Retry loop stays quick; SF6's own is longer, but it also counts the dummy's recording in. During the count-in nothing reaches the fighters; what the player holds at its end is read on the first frame played, as a start buffered before a round's call. Retry (a tap of Back, Select or F6) during it starts it over, Back to the replay (held Back, F7) ends it and plays on at once, and the pause menu or the panel being shown pauses it.

Taking over works in the fight under Ember's controls, paused or not, and starts at 1x. While the player has a fighter, every pad button except Back belongs to the fighter, so the transport's pad controls stand down. Their keys are dropped too, with no "works during the fight" chip. The player's own controller is the one the game reads as Player 1's, for either side taken: outside a match Ember keeps the selected device there (`input::AssignToSide`), the same device whose Back the pad controls read. The strip at the bottom shows the takeover's controls, and its place line names the fighter taken. Once the round is over it stays up with Retry lit. The input lanes and the frame meter's inputs are the replay file's, so the lanes hide and the meter gets no inputs while the player has a fighter. A take that cannot begin (the fight just ended, no recording, a battle that would not save) is refused like a control outside the fight.

## How it works

The spike (branch `spike/replay-takeover`, never merged) found:

- The recorder writes its recorded words over what the battle reads while it plays. With its mode set to stopped (`ReplaySystem+0x708` = 0), `fSystem::ReadButtons` decides what both fighters do.
- `fSystem::SaveState` keeps the recorder, its mode and cursor included. A load is exact, and 50 loads in a row left both fighters where the save put them.
- The recorder's cursor at the save names the record the first update after a load reads. Feeding both sides the recorded words from there (`cursor + updates since`) plays the recording again exactly.

So (`sf4e__ReplayTakeover.cxx`):

- **Take over:** before a battle update, read the round's recording from the recorder's own stream (`ReplayInputs::ReadStream`, the file's record format), refusing a round with nothing to follow, then save the battle. The recorder plays one more update (the opening, below) and stops before the next. From then on, `ReadButtons` asks the takeover what each side reads (`replaytakeover::ReadFor`, the last of the side's overrides in `Pad::System::OverrideFor`). The side taken reads the player's own controller, the game's Player 1 words, which the self-test may play (`selftest::MatchInput`). The other side reads the word worked out once before each update (`takeover::OtherWord`): the recorded word for its frame (or, once the round goes on past the frames the replay recorded, a block away from the player, so it never stands still), or the dummy's, which holds away from the player's fighter by their positions (`battle::ReadRoots`).
- **The player's buttons:** the game maps a side's buttons once per pad update (`0x512180`), through each device's fight table in a match and its menu table otherwise (`Pad::System+0x08`, `PadBindingRecords.hxx`). It maps a replay for its menus, and a menu table holds one function per button, so a button set to Focus attack, Red Focus, 3P or 3K pressed nothing for the fighter taken, on either side. While a takeover plays, the pad system is put on its fight tables (`FightMappingLoan`, held on every update), which covers pads, sticks and keyboards and any Ember layout written into them. At the round's end and when the takeover is over, the mapping found is put back, so the replay's own controls work as before. The pad update runs before the battle update, so the frame a takeover begins on still reads the menu table.
- **The frame:** the record an update plays is the cursor at the save plus the battle's frames simulated since. A frame the game holds (its pause menu) does not count, and a load puts the count back with the battle.
- **Retry:** load the save; the recorder it holds plays the opening again and stops after it. The load also puts back whether the game held its tasks when the save was made (`SaveState::d.tasksHeld`, every load does, `TaskHold.hxx`): the pause state (`0x5DBAA0`) suspends the update core's tasks while the battle is paused or frozen and records that at System+0x145c, which the System memento does not keep, while the save keeps each task suspended. A take from a paused replay, retried while playing, otherwise kept its tasks suspended through the opening and the count-in: the battle was back on the frame taken over, but the fighters and the timer were drawn where play had left them, out of the camera's view after a long play, until play started. The replay's snapshots, Training's checkpoint and every other load get the same from SaveState.
- **The opening:** the game draws the battle only as an update simulates it, and a load under the freeze bit is neither drawn nor exact (the in-game test saw the fighters a few hundredths apart, and a Retry showed the count-in over the last frame played before the fight jumped back). So the update after a take or a Retry plays the frame taken over with the recorder still playing, as the replay did (`takeover::Opening::Settle`): the freeze bit is cleared for it, both sides read their native pads, which the recorder's words land over, and the replay's snapshots skip it. Before the next update the recorder stops (`Opening::TakeStop`) and the count-in holds the battle on that drawn frame. A take and every Retry open the same way, from the same save, so they stand on the same frame, and the takeover's first player frame is the one after it.
- **The count-in:** a take or a Retry that acts starts it (`takeover::CountIn::After`), with the player's length (`ui::TakeoverCountdown`, saved as `replay.takeover_countdown` in training.json; a file without it, or a length not offered, reads as 1). Each battle update while it runs is held with the freeze bit, set before the update in `replaytakeover::BeforeUpdate` and kept by the cadence's `Takeover` route (`replaytakeover::CountingIn`), so no frame is simulated: the battle stands on the saved frame and the replay's frame (`Cursor`) does not move, so the recording stays aligned. The fighter taken reads nothing while it holds. Retry during a count-in loads and opens again, so the count starts over on the same frame; Back to the replay during one loads nothing and sets the recorder playing at the cursor where it stopped. An update under the pause menu (`kPauseOrHold`) or with the panel shown (`camera::Control::PanelShown`) holds without counting. The view publishes the frames left and in all, and the overlay draws the circle (`DrawTakeoverCountIn`).
- **Back to the replay:** load the save and leave the recorder playing. The save is then freed.
- **Round over:** the first update out of the fight (a knockout or time) ends the takeover's round. The battle is held there with the freeze bit, so the game's round result, the next round and the end of the battle never run on a fight that no longer matches its recording.
- **The game's Restart:** the replay's pause menu Restart starts the replay over (`System::restart`) without a battle start. A round set up under a takeover (no flow, then the battle's, match's or round's start or the round's call) ends it, and the hold at the round's end goes with it, so the new round plays as recorded (`takeover::PhaseBefore`).
- **Speed:** `replaytransport::Decide` gives a takeover its own route, `Takeover`. It always runs at 1x and ignores the game's Select half speed. The transport resets each time the takeover's phase changes, as it does at a round's start, so the replay plays on at 1x afterwards. A camera jump asked for during a takeover is dropped, and one under way ends.
- **One save:** the takeover's save sits beside the snapshot ring, about 90 memento claims next to the ring's budget, so Retry is always exact. The battle's close frees it, and "Play again" reclaims it.

The commands are the replay controls' own (`replaytransport::Command`). The keys send them (`overlay::SendReplayKeys`), and so does the pad (`ReplayPad`): its `Transport` mode while the replay plays, and its `Takeover` mode while the player has a fighter, which times Back with Training's own gesture (`TrainingPadGesture`: a tap resets, half a second held saves). `replaytransport::FateOf` decides each command at the cadence call, and `replaytransport::StepOf` turns a takeover's into its step there, in the phase it was taken in. The steps act before the next battle update, from `replayplayback::BeforeUpdate`, each only if it still applies (`takeover::Applies`): two takes in one batch take one fighter.

## Files

- `common/ReplayTakeover.hxx`: the model. It covers phases, plans, steps, `Recording` and `OtherWord`.
- `common/ReplayTransport.hxx`: the commands and their kinds, `StepOf`, `Meaning` (Select in a takeover is Retry), the `Takeover` route, `FateOf`, `Transport::SelectPressed`, the side `Picker`, `ReplayPad` and its `PadMode`, and the F6 and F7 keys.
- `common/ReplayInputs.hxx`: `ReadStream` and `PadWord`, the record format both ways.
- `sf4e/sf4e__ReplayTakeover.cxx`: the save, the recorder, the round's end and the words the battle reads.
- `sf4e/sf4e__Pad.cxx`: `ReadButtons` reads each side's first override (GGPO playback, then Training's, then the takeover's), else its native pad.
- `ui/ReplayPlaybackHud.cxx`: the strip's takeover controls, the side picker, their clicks, and the count-in circle.
- `ui/CameraReplayTab.cxx`: the Replay tab, with the Takeover countdown row; `ui/TrainingPanel.cxx` keeps its value in training.json.

Tests: `ReplayTakeoverTest`, `ReplayTransportTest`, and the in-game `-Test takeover` (`sf4e__SelfTest__Takeover.cxx`, listed in its header). The in-game test plays the fighter taken itself from the replay's file through `selftest::MatchInput`, and checks these against frame-by-frame positions:

- before any takeover, paused, twelve frame backs (Shift+F2's command) each stand one frame further back, stay paused there, and show the positions the replay had on that frame as it played forward
- with a 1 s count-in, the fight stands still on the frame taken over (the walk held all the while) until the count is over, then the fighter moves; Retry counts in again on that frame, showing the take's positions from its first tick, and plays the same frames after it, a second Retry during it starts it over, and Back to the replay halfway through one plays on at once (the passes after this run with the count-in Off)

- a followed takeover equals the recording
- with Player 2 taken and played as recorded, Player 1 follows the recording
- the player's input reaches the fighter
- Retry is exact
- the dummy blocks away and its low block is another stance
- while a fighter is taken the game maps through its fight tables, and afterwards and at the round's end the pad system is as the replay had it (the test reads the mapping; it cannot press a button the player set, so a Focus attack button itself is checked by hand)
- the battle holds at the round's end, and Retry and Back work from there; that takeover starts from a paused replay stepped three frames back, with a 1 s count-in
- what is on the screen during a Retry's count-in, not only the battle's state: the test keeps a small grey copy of each picture the game presents, before Ember's menu and HUD (`selftest::Picture`), and a Retry's count-in has to look like the take's and not like the frame played last, after play and from the held round's end; and after six seconds of play that walk into the other fighter and jump back across the stage, from a take while playing and from a take while paused after frame backs, the count-in's camera (targets, follow points, view) has to be the take's from its first tick and mid-way, and its picture the take's at tick 3 and tick 20. `SF4E_SELFTEST_PICTURES=<folder>` saves the pictures compared there (`.pgm`), and `SF4E_SELFTEST_RENDER_THREAD=1` runs the game on its rendering thread (Faster display off) for the same checks
- Select (the game's flag flipped as `0x484170` does) opens the picker and pauses the replay, Select again shuts it and plays on at 1x, the picker takes Player 2 from the frame it opened at, and Select during that takeover is an exact Retry

## Open points

- The replay's pad controls read XInput pads only (`replayplayback::Tick`), so a DirectInput pad takes over by keyboard. The physical bits themselves (`PadKind.hxx`: `PhysicalBack`) are the same on both.
- Dummy recording slots (the Training dummy's saved recordings) are not offered yet. They need Training's recording banks moved out of `TrainingRuntime.cxx`.
