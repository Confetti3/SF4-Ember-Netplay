# Music player

The player picks which music plays at menus, in rooms, in Training and in
battles, the game's own or MP3s of their own music folder, on this PC only. It never sends anything to the other
player and never changes the match, rollback, save states or replays.

## What it plays

`music::Tracks()` (src/common/MusicCatalog.hxx) is the one list of tracks:
every stage bank `battle/sound/bgm/BGM_<stage>.csb` of
`selection::StageList()` and every fighter bank `BGM_<fighter>_2CH.csb` of the
fighter catalog, each with a typed `music::TrackId`. A track is installed when
its bank is in one of the game folder's layers (`training::GameLayers`), looked
up once as the game starts. Endless lobby music rolls from the same list: the
lobby's own pool, the native stages 1 to 21 and every fighter.

## Own music folder

The player's MP3s join the tracks this PC has (src/common/MusicFolder.cxx):
every `.mp3`, in any case, at the top of the folder and in every subfolder,
found again as the game starts, when the folder changes and on Look again.
The folder is Music in Ember's data folder, made the first time it is used,
until the player picks another (Music settings > Music
folder: the Windows folder picker,
`platform::FilePicker` with `PickKind::Folder`, on its own thread with an
invisible owner window like the replay picker). It is saved with the music
choices (`musicFolder`).

- An own file's `TrackId` is its path from the folder, parts joined by `/`,
  in UTF-8 (`TrackId::Own`), not a catalog number, so the same file keeps its
  id wherever the folder is. A path that could leave the folder is no id.
- Its name is its ID3v2.3/2.4 title and artist, else its ID3v1 ones, else
  the file's name.
- It is in the Library ("From your folder"), My mix, Menu music and Match
  music like any track. A My mix file the folder no longer holds is skipped
  and listed as missing, where it can be taken out; nothing fails.
- It plays on Ember's own voice (`sf4e__MusicVoice`): decoded a quarter
  second at a time with minimp3 (src/third_party/minimp3), played on an
  XAudio2 source voice made from XAudio2_7.dll as the game's sound is (also
  FAudio's under Proton), on a thread of its own, at the game's music volume
  and silent where the game's own sound is (Background play). Meanwhile the
  game's music players are paused where they are and go on when it stops
  (`music::OwnPlay`, plain code with tests). Without the game's pause no own
  file is offered, as the game's music would go on under it.
- In a battle it starts once the battle's music players are there; they stay
  paused, so the game's Ultra and low-time changes of cue do not apply.
- Local only: nothing of it is in save states, the desync hash or anything
  sent.

## What the player chooses

`music::Choices` (src/common/MusicChoices.hxx) holds the saved choices, one
typed value each, inside `PlayerPreferences` (saved by
src/netplay/MusicChoicesJson.hxx):

- Menu music: Game, Endless lobby music, My mix. The old `endlessLobbyMusic`
  key maps to Endless lobby music (true) or Game (false) when it is read, so a
  saved setting carries over.
- Match music: Stage theme, Your fighter, Opponent's fighter, My mix, Random.
  "Your fighter" is this PC's seat; a match it only watches counts from
  Player 1's.
- Rematch: a new track or the same one, for the next battle with the same
  fighters on the same stage.
- Stage mods' music: play the mod's own bank or the game's track of the stage
  it stands in for.
- My mix: one list of track ids, in order, the game's and own files. It is a
  `std::vector<TrackId>` in `Choices`, not a fixed "one list" anywhere else,
  so more lists can follow. A catalog track is saved by its number, an own
  file by its path in the folder.

Ultra music (the game's swap to the Ultra track, or keeping the track) stays
the Training lab's own setting, where it already is.

`music::MatchTrack` and `music::MenuTrack` (src/common/MusicPlan.hxx) turn the
choices plus what is loading (the stage, a stage mod's bank, both fighters,
the local seat, the battle before) into the track that plays. They are plain
code with unit tests; the game side, Settings, the panel and the phone only
read their answers.

## Who does what

- The game side (`sf4e__Music.cxx`) owns every native sound call. Requests
  from the panel and the phone are `commands::Music` on the runtime's local
  request queue, handled on the game thread's tick, never from a GGPO callback
  or a re-simulated frame. Only that handler writes the music choices; a save
  of the other settings keeps the game thread's. A sender asks for one change
  (`music::Change`: Menu music, Match music, Rematch, Stage mods' music to a
  value; or `music::ToggleMix`: a track into or out of My mix), applied to the choices the PC
  holds then, so a phone page loaded earlier never writes over them. The
  music folder is set only by the folder picker's answer, and Open folder
  opens Explorer on it only when it is a folder.
- The music controls (`MusicControlRows`: what plays, Previous, Pause,
  Next, Music volume) are a section of the panel (`CameraPanel`,
  `DrawMusicSection`) everywhere but an online match the player fights in:
  inside the camera's window in Training and replays, and alone in the
  panel's place at the menus and in rooms. The section is the pointer's and
  the keyboard's and never takes the pad, which plays the game; Home opens (the key is a Settings choice)
  and closes the panel with Ember's menu shown or not. What plays is one
  line, and the description of the control under the pointer stands on the
  section's last line. Its Music settings button opens the music settings.
- The music settings (`MusicPageRows`: the controls again, so the pad
  reaches them, the rows that open the Library and My mix, then the choices,
  `MusicSettingRows`: Menu music, Match music, Rematch, Stage mods' music
  and the own folder's rows) are the Music tab of the Training lab's F6
  panel in Training (`ui::AskTrainingMusic`), and the same pages in a window
  of their own with the F6 panel's look elsewhere (`DrawMusicSettings`),
  because the F6 panel is the lab's and runs only in Training. While that
  window shows, the pad drives it alone, the Training controls stay shut and
  the replay keys stay off (`PanelFrame::MusicSettings`). The panel's button
  opens them (`ui::ShowMusicSettings`): Ember's menu hides, and comes back
  when that window closes. Ember's menu has the same pages on Settings >
  Audio > Music (`SettingsMusicScreen`, built by `MusicRowsOf` on the
  menu's own navigation), which Y on Home opens (outside a room, for the
  pad: a Steam Deck has no Home).
  The two pages of tracks (`MusicTrackRows`) are the Library,
  every track this PC has, and My mix, its tracks in order with its files
  the folder lost; Select on a track plays it next (at once away from a
  battle and in a battle no peer shares) or adds it to My mix or takes it
  out. They are menus like the rest of the lab: every row focusable, the
  pad, keyboard and mouse drive them, and every state is written out. Rows
  show only their label and value; the focused row's description stands on
  one line at the bottom (`GameMenu::oneLine`), and speech still reads it
  whole.
- `ui::OfferedViews` (src/ui/PanelViews.hxx) is the one rule for the panel's
  views: Camera in Training and replays, Video editor only over a replay,
  the music section everywhere but an online match the player fights in.
  The overlay decides the panel's frame once per frame, before anything
  reads the input, and gives it to every input owner.
- The phone remote has a Music tab beside its Training tabs (GET and POST
  `/api/music`, src/training/RemoteMusic.hxx) in the same order: the
  controls at the top, then a Music settings heading with the choices, My
  mix and the Library (the own folder's files listed with the game's
  tracks), each track with Play next. The phone shows a row's description
  under the row focused or tapped. It is there whenever the remote runs; no
  new option turns it on.

## When a change is heard

- Menus and rooms: a change of track loads at the main menu at once (Next,
  Previous, Play next, a new Menu music choice). Elsewhere it waits for the
  main menu. After every match Endless lobby music and My mix pick again.
- A battle's track is decided as the battle loads its music. In a battle
  no rollback peer shares (Training, an offline battle, a replay: no GGPO
  session, no room match, nothing watched), Next, Previous and Play next
  change its track at once (`music::LiveTrack`, src/common/LiveTrack.hxx,
  plain code with tests): an own file plays on Ember's voice, the battle's
  own track has its players go on, and any other track's bank is made then
  and plays once ready, on a player of Ember's own taken as the battle
  loaded, while the battle's players are held paused as for an own file. A
  sheet given up (a newer choice, the battle's end) is released once it no
  longer loads. In an online match and a watched one they choose the next
  battle's track ("Up next") and the battle's own does not change. The
  panel and the phone say which on the rows.
- Pause holds until Resume, a new battle or the end of the battle. Each
  Pause and Resume writes one line in the log with the players it told. The game
  starts its music again on its own at some points (a new round, a menu that
  plays it again), so a pause is told again every tick. A Resume reaches
  every player the pause was told to, the next time that place's players
  are there: one pressed away from the main menu resumes the menu's music
  when the menu is back (`music::PauseTell`, src/common/PauseTell.hxx, plain
  code with tests). An own file that stops elsewhere gives the players it
  held back the same way.

## Native access

From the closed PR #113 (Flavio's static reading of Steam 1.05): the menu
music manager's Release, Load, Ready and Play, the battle BgmPlayer
constructor and its signature, and the note that a one-cue fighter bank needs
a one-cue player. Each function is bound only where it starts with this
build's bytes; otherwise the rows that need it read as unavailable.

- Menus: the menu reads its bank's path from the table entry at RVA 0x66b6f0
  each time it loads its music. `MenuMusic::Entry` checks the entry once and
  points it at a catalog path (or back at the game's own); then, at the main
  menu, Release, Load, and Play once Ready. A bank that is not Ready in 10 s
  falls back to the game's track once. No hook.
- Battles: the battle music's path is built at RVA 0x1efd20 from the stage
  code lookup (the call returning to RVA 0x1efdb2), which `custom::` already
  hooks for stage mods. At that call the code comes from
  `Music::BattleBankCode`: a stage's code or `<FIGHTER>_2CH`, so the game
  loads the chosen bank itself.
- One new hook: the BgmPlayer constructor (RVA 0x192630, signature
  `55 8b ec 6a ff 68 38 29 90 00`), only for its caller at RVA 0x1928e8. With
  a fighter's bank it gives mode 0 (one cue player) instead of mode 1 (three),
  so the Ultra or low-time change of cue never asks for a cue the bank lacks.
  Without it the battle rows are unavailable and battles keep the game's
  music.
- Pause and resume: the sound player's pause at RVA 0x274e30 (cdecl, handle,
  1 pauses, 0 resumes), on the menu manager's two handles or the battle
  BgmPlayer's cue handles (sound unit +8, cues at +8, count at +0x10).
- A track changed in a battle: its bank made with SoundResource::Create
  (async, its file read on the game's file thread, `Loader::loadBgm`'s own
  arguments), RequestSetup, then Update each tick on the game thread until
  ready (state 6) or failed (-1); only the parse of the read file runs on
  the game thread. Its cue 0 plays with PlayCue on the player taken as the
  battle loaded; a track change stops it (Stop) and plays the next on the
  same player, and the battle's end stops and frees it. Static reading: the
  sound system has 32 sheet slots and 32 players; a full table fails the
  load and the battle's music goes on.
- Music volume is the game's own Options setting, not a second one: the
  level (0..9, `music::LevelVolume`, src/common/MusicVolume.hxx) at +4 of the
  sound settings, OptionData +0x2c, which the root "Game" event holds at
  +0x64. A change is made as the Options screen makes it: a copy committed
  through OptionData's setter at RVA 0x28f200, applied with RVA 0x28ff60
  (which calls SetCategoryVolume(0, ...) at RVA 0x274f00), and once the
  level has settled for a second, one save asked of the save data
  controller (`SaveDataController::RequestSave`, RVA 0x27c530) while it is
  not busy, so the Options screen shows it and the game saves it. Game thread only; read each tick.
  While the Options sound page is open its sliders keep the value they
  opened with.
- Netplay: BgmPlayer and the sound unit are not mementos, and sound is left
  out of the desync hash (DESYNC_V2.md), so a different bank on each PC
  changes neither. Nothing new is saved in a save state.

None of the native part has run in the game yet; it needs a real game run,
and a two-PC match with different choices on each side with the desync check
on.

## System media

The first row of Music settings ("Music from", in their own window and the
F6 panel's Music tab) and the phone's Music tab choose between the game and
your tracks, and another app's music (System media), sent as
`music::ChooseSource`, one of `music::Request`'s alternatives. It is not
saved, so it is not a row of the Settings table: the game starts with its
own music.

- What it is: the Windows media controls (SMTC,
  `GlobalSystemMediaTransportControlsSessionManager`), the same session
  Windows shows for any app that plays (a music app, a browser). No account,
  no login.
- What shows: the panel's music section's line is the session's title, with the
  artist, album, the app's name as plain text and whether it plays on its
  last line under the pointer; its Previous, Play or Pause and Next work that
  session, each only while the session enables it, and the volume row goes.
  Music settings show the same as a card with the cover, then the same
  buttons; the game's own rows (the Library, My mix, the choices) are hidden
  meanwhile (`AddSystemMediaControls`, src/ui/SystemMediaRows.cxx). Every
  screen reads the same `MusicControls` (src/ui/MusicPanel.hxx), whatever
  the source: the rows, the section's line and what each button sends, so
  the panel's music section, Music settings and the phone send what the game says the
  button is (`music::PauseAsk`).
- Who does what: `platform::system_media` (src/platform/SystemMedia.cxx) reads
  and presses the session on a thread of its own, started at the first read,
  which only the music player's screens (while one was shown the frame
  before, `ui::MusicShownLately`) and the phone's Music tab make. It reads
  every half second while one of them reads, and otherwise waits, with no
  time limit, for the next read or button. A screen gets what it read last
  (`Peek`) from its first frame, before it reads. It
  publishes an immutable `media::Snapshot` and takes the buttons through a
  short queue (src/common/SystemMediaModel.hxx, plain code with a fake
  session in its tests); the lock is never held across a system call. The
  cover is decoded with WIC on that thread to at most 256 pixels, and made a
  texture on the drawing thread (sf4e__MusicPanelView.cxx).
- Loading: every Windows Runtime call (combase, shcore) is looked up at run
  time, so the sidecar gains no import. On Wine and Proton (the Steam Deck)
  and on a Windows without the media controls (before Windows 10 1809) the
  source reads as unavailable with the reason. The game side takes System
  media only once the service shows it (Ready), which is final: a service
  that started stays Ready, and one that cannot start reads unavailable
  before it ever is.
- The game's music: with System media chosen, the game side holds the
  game's players, the theme's and the live player and Ember's own voice
  paused through the same pause the Pause button uses (`PauseTell::Hold`,
  which is also where the source is kept),
  which a Resume or the end of a battle does not lift; its Pause, Play, Next
  and Previous go to the other app. Choosing the game again resumes the
  game's music, unless the player's own Pause holds, and leaves the other
  app as it is.
- What it never does: play, mix, capture or loop back the other app's sound
  (so a replay's video export never holds it), or send any of it to room
  members, spectators or over the wire. It touches no save state, desync hash
  or GGPO. No other app's name or logo is shown other than the session's own
  app name as text.
- The phone: GET `/api/music` carries `source`, `media` (with `choosable`,
  as `media::SystemChoosable` decides for every screen) and `pauseAsks`
  (what the Pause button sends, which also names it), POST takes
  `{"source": "game" | "system"}`, and GET `/api/music/art` is the cover as a
  PNG (the PIN may be in the address, for an image).

Not checked in the game in this form yet: a real session (a music app on this
PC) with the panel's music section, Music settings, the F6 Music tab and the phone, and
the game's music held paused at the menu and in a battle.

## Release notes

- Music controls in the panel: what plays, Previous, Pause, Next and
  Music volume (the game's own Options setting), beside the camera in
  Training and replays and on their own at the menus and in rooms, anywhere
  but an online match you play. Their Music settings button opens the
  Training lab's Music tab (F6) in Training, or the same pages elsewhere:
  Menu music, Match music, Rematch, Stage mods' music, the Music folder, the
  Library and My mix. Ember's menu has them in Settings > Audio > Music,
  which Y on Home (outside a room) opens, with the controller.
- Your own MP3s: put them in Ember's Music folder (or pick another folder in
  Music settings) and they play at the menus and in battles
  from My mix, Menu music and Match music, on this PC only.
- In Training, offline battles and replays, Next, Previous and Play next
  change the battle's music at once. Online and watched matches keep the
  battle's track and play your choice in the next battle.
- System media: choose "Another app" under Music from in Music settings
  (or on the phone) and the panel's music section and Music settings show what a
  music app or browser on this PC plays, with its Previous, Play or Pause
  and Next. The game's music pauses meanwhile. Not on Wine or Proton (the
  Steam Deck).
- Settings > Interface > Sounds > Endless lobby music is now the Menu music
  choice "Endless lobby music" in Music settings, and the old on or off setting carries over (on
  is Endless lobby music, off the game's menu track).

## Not in this change

A change of track inside an online or watched battle, match point
(Climax) music, a seek bar.
