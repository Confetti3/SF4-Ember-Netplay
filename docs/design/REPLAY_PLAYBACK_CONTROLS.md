# Replay playback controls

Pause, frame step and slower speeds while the game's Battle Log plays a replay, with the frame meter and live input lanes over it. This is version one of the plan in `REPLAY_PLAYBACK_CONTROLS_DESIGN_2026-10-09.md`, kept outside the repository (work packages 1 to 6). Seek and rewind came later, with the camera timeline's snapshots (`ReplaySnapshotRing.hxx`); taking a fighter over is in `REPLAY_TAKEOVER.md`. The player's side is in `docs/guides/USER_NETPLAY.md`, under "Replay controls".

Nothing here has been run in the game yet. The mechanism is read from the code; the checks that need the game are listed at the end.

## Mechanism

The game's own half speed is the replay cadence function `0x5D7750`. `SysMain_UpdatePauseState` (`0x5DBAA0`) calls it after the pause menu check. In a fight with the slow-motion flag (`System+0x1464`) set, it sets the freeze bit `0x8` of the simulation flags (`System+0x1454`) on one call and clears it on the next. `0x5DBAA0` then suspends or resumes the simulation tasks when the flags change, as it does for the pause menu, and the replay cursor moves only on frames that run.

Ember detours `0x5D7750` (`sf4e__ReplayPlayback.cxx`). During playback in the fight it sets or clears the freeze bit itself, once a call, from its transport. A call without the bit plays one frame. So 1/2 is release, hold; 1/4 is release, hold, hold, hold; a pause holds every call; and a step releases one call. The frame limiter, `BattleUpdate`, the GGPO gate and the developer gate are untouched.

## When Ember acts

`replaytransport::Decide` (`common/ReplayTransport.hxx`) picks one of four routes on each call:

- **Original:** the game's function, unchanged. Taken with a GGPO session, when the recorder is not playing back (`ReplaySystem+0x708` is not 1), in Training, outside the fight, and while the pause menu is open (bit `0x1`). With the slow-motion flag set the game's function toggles the freeze bit rather than clearing it, so during playback Ember first takes back a half speed it wrote itself (`replaytransport::Relinquish`) and the game's function then clears the bit: the introduction, the knockout, the round's end and the pause menu run at 1x, and the transport keeps the speed the player chose for when its own cadence resumes. A half speed the player set with Select there is the game's and stays.
- **FullSpeed:** a video export (`replaystore::Exporting()` or the capture recording). The slow-motion flag is cleared, then the game's function runs, so an export always plays at 1x.
- **Takeover:** the player has a fighter (`REPLAY_TAKEOVER.md`): always 1x, held once the takeover's round is over.
- **Transport:** everything else, which is a replay in the fight with the pause menu closed.

With netplay, the detour reads only the GGPO pointer before it calls the game's function. Versus, Arcade and Training add one read of the recorder's mode. None of them writes anything.

The guard does not require that Ember started the replay. Replays picked from the game's own list get the controls too. Only the input lanes need Ember's copy of the file.

## Transport

`replaytransport::Transport` holds playing or paused, a speed divisor (1, 2 or 4) and a bounded count of frames to step. Step while playing pauses without playing a frame. A speed change releases on the next call.

The game's Select toggles its half speed in `0x484170` (BATTLE CHECK SLOW), which flips the slow-motion flag before the cadence runs, from any pad or keyboard through the game's menu tables. While Ember drives the cadence it writes the flag back as "slower than 1x" every call and remembers what it wrote. A flag found different from that is a Select press (`Transport::SelectPressed`), which opens replay takeover's side picker (`REPLAY_TAKEOVER.md`) and leaves the speed alone; the speed is Y, a click on the strip's speed, and the Replay tab. On the first call after the game's own cadence ran (the round's introduction, the pause menu), a changed flag is the half speed the player set with Select there, and it becomes Ember's speed as before (`FoldNative`).

Each round starts playing at 1x: the transport resets, and the flag is cleared, while the battle flow is ROUND_START or READY and whenever the recorder's round changes. The battle start and close reset it too. "Play again" starts a battle without a known close, so the battle start also clears the flag when a replay is playing back.

Each battle's playback is a session. Its start and its close begin a new one, which drops the commands still waiting, the pad's held buttons and repeat, the transport, the meter's gate and the strip's first showing; only the input lanes' visibility is kept. Every command carries the session it was made under (`View::session`), and the cadence takes only those of the current session, so a key pressed over an older snapshot never acts on the next playback.

The round, the cursor and the rounds' frames are observed after each battle update (`replayplayback::AfterUpdate`, `replaytransport::ObserveUpdate`), once the Command unit's CMD POST has moved the cursor, never at the cadence call, which runs before it. The strip, the lanes and an export's progress read that observation.

## Frame meter (P8)

The meter was drawn only with a GGPO session, so "Watch with frame meter" showed nothing offline. It is now drawn during playback when the replay asked for it, and the Replay tab's Frame meter row turns it on or off. `FrameMeter::Observe` starts over on any frame that does not follow the last, and a held frame repeats the frame count, so the meter is fed only when the battle's frame counter moved (`replaytransport::AdvanceGate`). This also keeps the meter whole under the game's own half speed.

## Input lanes

When a Watch request plays, `replaystore::PlayingFile()` names the archived file. The replay detail worker reads it off the game thread and builds its lanes with it (`replaylane::Build`, once, into `Detail::lanes`); the playback asks as a requester of its own (`platform::replays::DetailFor::Playback`), so its request and completion never meet the Replays screen's, and only takes the finished lanes. The overlay looks up up to 14 rows a side by the recorder's round (`+0x710`) and the frame just played, `cursor - 1` (`+0x714`).

## Input

- **Keyboard:** F1 and F2, and takeover's F6 and F7, read with `ImGui::IsKeyPressed` as the training keys are. F2 repeats with `GetKeyPressedAmount` (300 ms, then 10 a second); with Shift it steps back. The bar's other buttons (start, end, rounds) take a click, and the rest is the Replay tab's. The window procedure keeps those keys from the game during playback, plain presses only, so Alt+F4 still reaches it. Training's own keys and their swallowing are off during playback. Text input and Alt suppress the keys.
- **Pad:** the game thread reads the player's XInput pad's physical buttons once a tick (`Dimps::Pad::ReadController`), with the left stick's Left and Right from the game's mapped word, and turns them into commands as SF6 lays out its replay bar (`replaytransport::ReplayPad`, in its `Transport` mode; `kBarButtons`, `kOtherButtons`): A (PlayStation Cross) pause or play, Left and Right a frame back or on (held, repeated by `input::DirectionRepeat`, the menus' rule), LT the start, LB the previous round, RB the next, RT the end, RS hides the bar and Y the speed. B and Up ask for nothing: the lanes and takeover's Other are the Replay tab's. L3 and R3 take a side in the side picker only, since RS is the bar's. While the video editor is open the pad is `Blocked`: the editor takes the mouse and the keyboard. So it is while the Replay tab is open (`camera::Control::PadTaken`), which reads the pad itself. Start and View stay the game's, except that View retries or goes back while the player has a fighter (its `Takeover` mode). Under the pause menu it is `Blocked`, and each change of mode starts it over, so a button held across one needs a fresh press. DirectInput pads are not read.
- **Jumps:** StepBack, ToStart, ToEnd, PreviousRound and NextRound are worked out by `replaytransport::Jump` from where the battle stands, each round's recorded frames and each round's earliest snapshot, and played by the camera's seek (`SeekTo`): a place ahead is played to at speed, one behind loads the nearest snapshot at or before it and plays on. Snapshots are taken only when `replaytransport::SnapshotWanted` says so (the game shows its save icon at each): with the video editor open, once at each round's start, while the controls are in use (paused, slower, or a command in the last three seconds), and on a jump's last stretch, so the next frame back is short. A new round keeps each other round's earliest snapshot for the start and LB. A jump that waits at its goal (a frame back, the end) sets the freeze bit itself as it lands (`replaytransport::LandedFlags`): the cadence's own write acts from the update after the call that makes it, and the jump's updates ran with the bit clear, so without it the next update played one frame more and every frame back ended on the frame it began from. Jumps and snapshots count the replay's own frames, the recorder's cursor, which a snapshot puts back and the clock shows; the battle's frames simulated drift a frame from it where the game holds one and not the other (a pause), so a frame back counted in them first stood still. The video editor's frames (frames simulated) are turned into the replay's at the jump.
- **Replay tab:** the panel's key over a replay opens the Video, Camera and Music panel on its first tab (`PanelView::Replay`, `ui/CameraReplayTab.cxx`), offered only over a replay. Its rows are `replaytransport::ReplayOption` (speed, lanes, meter, the other fighter, the bar), and a change asks for the same commands the strip and the keys did (`OptionCommands`): Slower or Faster on Left and Right, CycleSpeed on A; one TakeoverOther to the right, three (round the four) for a step to the left; Inputs, Meter and HideBar. It reads the pad through ImGui's gamepad keys (Up and Down choose, Left and Right adjust, A changes, B closes), the arrow keys and the mouse, never during a takeover, whose fighter has the pad and the keys.
- Commands go through one bounded queue and act at the next cadence call (`replaytransport::FateOf`). Transport and takeover commands outside the fight are refused and counted, which shows the "Controls work during the fight" chip. Under the pause menu and during exports, every command is dropped, and so are the transport's while the player has a fighter.

## Drawing

`ui::DrawReplayStrip` and `ui::DrawReplayLanes` (`ReplayPlaybackHud.cxx`) are passive windows drawn from `DrawOverlayLayers`. While the replay plays the strip shows the rounds with a playhead over the bar's seven buttons, drawn with the video editor's own icons and round strip (`ui/ReplayBarDraw.hxx`), then Hide after a pad press, and one hint line under them (`StripHints`): Take over (Select, or F6 F7), the panel key for the Replay options (`ReplayHudView::panelKey`) and the speed, each clickable; RS hides it (`View::barHidden`). They hide under Ember's windows, the training controls and the game's pause menu, and are not drawn during exports. The strip sits under the frame meter's band, between the super meters, at most 460 by 30 pixels at 720p. The lanes start below the life bars and the name logos.

## Files

- `common/ReplayTransport.hxx`: transport, route, round boundary, meter gate, pad and key mapping, strip fade, clock.
- `common/ReplayInputLane.hxx`: lanes from a parsed replay.
- `common/ReplayRecorder.hxx`: named `mode`, `round` and `cursor` fields.
- `Dimps__Game__Battle__System`: `ReplayCadence` (`0x5D7750`) and `GetSlowMotion` (`+0x1464`).
- `sf4e__ReplayPlayback.cxx`: the detour, the queue, the pad, the published view.
- `ui/ReplayPlaybackHud.cxx`: the strip and the lanes.
- `ui/CameraReplayTab.cxx`: the panel's Replay tab.

Tests: `ReplayTransportTest`, `ReplayInputLaneTest`, `ReplayRecorderTest`, `PanelViewsTest`, and the `replay-strip-*`, `replay-lanes` and `camera-panel-replay*` UiRender shots.

## Checks that need the game

Section 2.6 of the plan, its open questions in section 7, and these:

- `ReadController` reads the pad cleanly in the middle of a battle.
- The game's "BATTLE CHECK SLOW" task still runs while Ember holds the freeze bit, so Select works while paused. It also shows or hides the game's key legend on each press, which no longer follows the speed.
- The Replay tab's Frame meter row feeds the meter on a "Watch now" replay, and the tab's pad reads (ImGui's gamepad keys) see the same pad the replay bar does.
- The lanes' `cursor - 1` lines up with what the fighters do.
