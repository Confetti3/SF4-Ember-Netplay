# Arcade teams: the units board

The Arcade and King of the hill board of a game whose pick is a team (TEAM_SEAT.md; SFxT). The maintainer chose it
from three rendered directions (versus cabinets, the floor re-proportioned, head-to-head units): "C, UNITS". Each match
is one wide head-to-head unit, two across and four down. This note is the board as built.

SF4's and SFV's Arcade boards, whose pick is one fighter, are the sixteen cabinets of ARCADE_CABINET_MODE.md, drawn
exactly as before (below, What does not change).

Sizes are logical pixels times the interface scale `s`; SFxT's and SF4's overlays give `s = 1` at 1280x720, 1600x900
and 1920x1080 on a 100 % display, so the wireframes are true pixels at all three. They were measured on UiRenderTeam's
`team-arcade-*` and `team-king-*` shots (src/tests/ui_render_arcade_units.hxx).

## The model

**A row is a match.** A unit stands for a table in play (`Snapshot::tableCount`), its left side the table's first seat
(`Table::p1`), its right side the second, as a Classic card's seats. Its row is `match-N` (N the table). The room's
line, while anyone waits in it, is one more row under the units, `arcade-line`. The cabinets (`Snapshot::cabinets`)
are the room's bookkeeping and are never drawn: first come, first paired puts a pair's two cabinets anywhere, and a
unit is the pair. So the pair colours, the joining lines and the matchup strip of the cabinets board are gone.

**Sitting down is offered only where the room will seat the player** (`arcade_units::SeatingOf`). The room seats a
member at no cabinet (`RoomAuthority::PairArcade`) beside whoever has waited alone longest (`room::WaitingAlone`; a
newcomer has parted from nobody, so `MayMeet` never stops them), else at the first empty table in play, else, with every
table a pair, at the table of a fighter waiting for a new opponent, whose pair parts for them, else in the line. Which
free cabinet the Queue names changes none of this, so the board sends the first free one
(`room::CabinetQueueAction`). That one unit offers Sit down, its open side lit "INSERT COIN"; every other open side and
empty unit shows INSERT COIN muted and opens its table. With every table a pair, the line's row offers Sit down. A
member who holds a cabinet, or a full room, is offered no seat. RoomArcadeUnits checks this against the authority on
random rooms (members join, leave, sit at any free cabinet, stand up, sets end, pairs answer): about 15,000 sits at 8, 4
and 1 tables in both room types, every one where `SeatingOf` said, about 6,400 of them to the line and 63 beside a
fighter asking for a new opponent.

**Move to this cabinet is gone** for team games: with no cabinets drawn, a move between them would change nothing a
player sees. The room still takes the Queue; the board never offers it.

**A press** (`ArcadeFloor::Pressed`, carried out by the shell as a typed `FloorPress`):

| Row | Select |
|---|---|
| The unit `SeatingOf` names | Sit down (the Queue naming a free cabinet) |
| Your own unit | Ready, Unready, or after a set the unit's choice of Rematch or New opponent; Leave seat is B's, asked on the unit when it costs a score |
| Any other unit | its table's options: Watch, Follow the room, the rules |
| The line, while you are in it | Leave seat (stand up from the line) |
| The line, while every table is a pair | Sit down, into the line |
| The line, seated | nothing: it is read (speech says who waits, front first) |

Y opens the focused unit's table options, as a Classic card's. The Members list numbers a player by table
("Seated / Table 3"), not by cabinet.

**Navigation** is by where the rows are drawn (MenuNavigation's box moves), as the Classic floor's: Up and Down go
between the units of a column (tables 1 to 4 left, 5 to 8 right), Left and Right between the columns, Right from the
right column to Members, Down from the bottom unit to the line or the action bar. Up from the top unit stays. The
opening focus of a newly joined room is where the player would sit.

## Layout

**The parts** (RoomPanelArcadeUnits.cxx), the cabinets' own (ArcadeParts.cxx: bezel, glass, the fighter on it) and the
team seat's screens (`DrawSeatScreen`), theme tokens only:

- **Marquee** across the top: the table's number, each player's King of the hill streak (a crown, gold on the top
  slot) and name at their own end (XS tag, the flag where the unit is 300 px wide or more), and the table's state
  between them over the score: OPEN, WAITING, PREPARING GAME, IN GAME, REMATCH?, or a table card's banner (a held
  start, the Ready timeout, a Training call) in the pending tone. A lamp line along its top is lit gold on the top
  slot, in the accent while a game is on, warm while anyone sits, and muted on an empty unit. Its height is 16 px or a
  fifth of the face.
- **Glass** in its bezel (6 px sides): each team as two equal screens, the point outermost and the right side mirrored
  (FaceSquare), and between the teams the score, or VS before the set's first game. A player who has shared no pick:
  two bare screens with "?" on the point's. A partner not shared: the point and a bare screen. A Random point: a
  RANDOM band at its foot. A ready side: a READY band at the foot of its partner (the point keeps its own marks) until
  the game starts. Missing art: the fighter's name, quiet, on its screen (the team seat's rule). The glass glows in
  the unit's tone: the accent while a game is on, the text's while a pair waits, pending for one waiting alone or a
  pair deciding, muted for nobody.
- **Control panel** under the glass (10 px or a tenth of the face): each player's stick and six buttons at their own
  end, lit where someone sits; the kick under it, warm while a game is on.
- **Focus**: the accent ring round the whole unit, 4 px out (inside the 6 px margin and gutter). The accent outline is
  the focus's alone.
- **Your own unit** is marked as a table card marks your seat: " / YOU" after your name.

**Sizes.** A unit's height is its face plus the marquee, the panel and 12 px of fixed parts; its face is as large as
both its width (two teams of two, the 64 px score, the pad and bezel: `(width - 95) / 4`) and the board's height allow,
and never under 40 px. Under 40 the units keep 40 and scroll, with the line after them. A Members row's portrait is
38 px, the smallest pick picture the product shows; at 40 the portrait keeps its eyes and outline, at 32 it is a blob.
Two across where each unit keeps 255 px (four 40 px faces), else one. The gutter between units is the Classic cards'
own 6 px, across and down; the units align to the card grid (6 px in from the tables column, as the cards) and stand
from the top of the floor, as the cards do.

| Size | Tables column | Unit | Face | Bound by |
|---|---|---|---|---|
| 1280x720 | 764 x 365 | 373 x 86 | 48 | height |
| 1600x900 | 968 | 475 x 136 | 95 (King of the hill under its banner: 78) | width |
| 1920x1080 | 1152 | 567 x 165 | 118 | width |

1280x720, Members open (`P` point, `k` partner, `#` a screen's bezel; x of the units, y of each part of row 1):

```
x: 30                     216                   403 409                  596                   782
   +[1 player3      IN GAME      player4]-------+ +[5 player9      WAITING      player14]------+   y 131  marquee 16
   | #P# #k#         1 - 0         #k# #P#      | | #P# #k#          VS          #   # #?#     |   y 149  bezel, glass
   |                                            | |                                            |   y 152  faces 48 (to 200)
   +=== o ::::                      :::: o =====+ +=== o ::::                      :::: o =====+   y 205  panel 10, kick to 217
   tables 2, 3, 4 at y 223, 315 and 407, tables 6, 7, 8 beside them; the last row ends at y 493
   left team's faces x 39-87 and 93-141, right team's 291-339 and 345-393 (mirrored: partner, point);
   the score centred on the unit's middle, x 216; 6 px between units across and down
```

At 1600x900 the units are 475 x 136 and the faces 95, the marquee 19 and the panel 10; at 1920x1080 567 x 165, faces
118, marquee 24, panel 12, and the board leaves about 110 px under the units, above the action bar.

**The least board** keeping 40 px faces without scrolling at 1280x720 is 664 px (the units 652 across, Members widened
to 44 % with its grip): the faces stay 48. One grip step further (48 %, 592) the action bar wraps to a third line, the
floor no longer holds four rows of 40 px faces and the units scroll.

**Members folded.** Hiding Members folds it into its heading and Chat takes the column; the tables column keeps its
width (752 at 1280x720). That is right for this board: at 1280x720 the units are bound by the height (the width alone
would give 69 px faces), so a wider board would only stretch the units, not grow a face. And the room's layout is one
rule for the Classic cards, the cabinets and the units: taking the space for the units alone would change SF4's and
SFV's boards and make the column jump with the room's type. The column grip is the player's way to widen the board.

**Long names** are cut with "..." before " / YOU", which stays, and the names come before the state words: the words
keep their own width only where both names leave it, else they are not drawn (the glass says the state too: the score,
VS, READY, INSERT COIN), except a table card's banner, which is cut where it must, in the pending tone; the focused
row's line under the floor carries every word whole. The 13 languages' state words are the shared catalog's
(`room.phase.*`, `room.arcade_waiting`, `room.rematch_ask`), and the line's three new strings are in every catalog.

## King of the hill

One function decides the top slot banner (`LayOutFloor`): it stands over the units only where the units under it keep
their least face (40 px) without scrolling; else the top slot is the gold unit's alone, its lamp, number and the
holder's crown and streak on the marquee in gold. The banner shows the crown, TOP SLOT, the holder's team on two
screens, their tag with the team named ("Ryu & Ken · Original") and the streak ("4 sets in a row"), or "Win a set to
take the top slot." while nobody holds it.

| Size | Top slot |
|---|---|
| 1280x720 | the gold unit alone (under a banner the faces would be 30) |
| 1600x900 | the banner; faces 78 under it |
| 1920x1080 | the banner; faces 118 under it |

Every other player's streak sits at their own end of the marquee.

## Screens without scanlines

A product says how a screen shows its pictures (`ember::PictureShapes::screen`, `ScreenTreatment`): Scanlined, the
arcade monitor's lines over the glass (USF4's and SFV's rendered art; the default), or Clean, the glass without them
(SFxT's ink and brush portraits, where lines read as noise). The cabinet parts' one scanline helper reads it
(ArcadeParts.cxx), so a table seat's screen, a cabinet's and a unit's follow it alike. Glow, bezel, rim and the shine
line stay, so a clean glass still reads as a screen. SFxT Ember's product sets Clean on its PictureShapes.

## Structure

- `ArcadeFloor.hxx`: the seam. An Arcade or King of the hill room's floor builds its rows, gives its least height,
  draws itself, says what a press asks for (`FloorPress`), and maps rows to tables, the member's own place, the
  opening focus and the cabinet the Members list names. `ArcadeFloorOf` chooses the layout in one place, by
  `ember::LineupSize()`. The board (RoomPanelTables.cxx), the rows (RoomPanel.cxx), the room's controls
  (RoomControls.cxx) and the shell's actions (RoomActions.cxx) reach the floor only through it.
- `RoomPanelArcade.cxx`: the sixteen cabinets (SF4, SFV), unchanged in what they draw and do.
- `ArcadeUnits.hxx/.cxx`: the units' model (`UnitsOf`, `SeatingOf`), rows and presses.
- `RoomPanelArcadeUnits.cxx`: the units' drawing and the top slot rule.
- `ArcadeParts.hxx/.cxx`: what both layouts and the table seat draw with: the glass, the fighter on it, the seat screen.

Neither layout knows the other.

## What does not change

The room model, the wire, the room host and the authority: the units read the snapshot as it is. SF4's and SFV's
boards: their lineup is one, so they keep the cabinets, every picture, box and word (UiRender's 1,575 shots: every one
identical between two runs of the base is identical at this change). Classic rooms. The table options page, the
post-match prompt, Ready, Rematch and New opponent on the action bar.

## Opening an Arcade room on SFxT

SFxT Ember has no public rooms yet, but any room type can be private (ARCADE_CABINET_MODE.md): Create's Room type opens a
private Arcade or King of the hill room (`commands::HostRoom::charter.type`), and invited friends join it as any
private room. For an unattended two-copy test, SFxT's developer room (`SFXT_DEV_ROOM`, `src/ember/DevRoom.cxx` on
SFxT's `ember/integration`) opens its private room with `commands::HostRoom`; setting that command's
`charter.type` to `room::RoomType::Arcade` or `King` (from a switch of its own) opens it as one. The library draws the
board from a fake snapshot in RoomArcadeUnits and UiRenderTeam without either.
