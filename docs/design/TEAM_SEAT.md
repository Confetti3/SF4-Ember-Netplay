# Team seat

The maintainer, after seeing SFxT Ember's room table show one face per seat: "it should show a player's team not just a
selected character in the lobby. I understand this will require a modified design from base." SFxT's pick is a team, a
point and a partner (SFxT's `src/ember/SfxtPick.*`: the partner rides in the pick's `ultra`, its costume and colour in
`personalAction` and `winQuote`). Wherever Ember shows "this player's pick", SFxT Ember shows the team, as two equal
faces. SF4 Ember and SFV Ember, whose pick is one fighter, draw and say exactly what they did.

Sizes are logical pixels times the interface scale `s` (`Scale()`); SFxT's and SF4's overlays give `s = 1` at 1280x720,
1600x900 and 1920x1080 on a 100 % display, so the wireframes are true pixels at all three.

## New Component: Lineup picture (the team seat)

### Problem

A room shows each player as one fighter's picture with words beside it. For SFxT that picture was the point alone, and
the partner existed only in the caption ("Ryu & Ken · Costume 1"), which SFxT made by reordering the shared
`room.seat_look` text in its English overlay: in the other twelve languages the partner read as if it were an Ultra
("Ryu · Costume 1 · Ken"), and a viewer who does not read the words (a stream at 720p, a glance across the board) saw
one fighter where a team plays. Nothing in the library knew a pick could show more than one fighter: the table seat,
the Arcade cabinet, the Members row and the post-match row each built one `FighterPicture` from the pick's `fighter`,
`costume` and `color`, and the table card's layout (`TableCardShape`) gave each seat one square.

The extension must not change the wire pick, the room model or the protocol (the team already travels in the pick),
and must leave every SF4 and SFV pixel as it was.

### Existing Patterns

| Related Component | Similarity | Why It's Not Enough |
|---|---|---|
| Seat screen (`DrawSeatScreen`, `RoomPanelArcade.cxx`): a table card's seat is a cabinet screen, bezel, glass and the fighter standing on its foot | the place a pick is shown, square, 48 to 172 px | one picture |
| Table card layout (`TableCardShape`, `LayOutTableCard`, `FaceSize`): the seat's square at the card's outer end, as tall as the body allows while the player's lines keep 200 px | decides where and how large a seat's picture is | one square per seat; the least versus card (632) has no room for a second |
| The Ultra corner mark (`DrawScreenUltra`): a pick's second part drawn small in the glass's corner | a second part of the pick on the seat | a letter badge, not a fighter |
| Arcade cabinet screen (`DrawCabinetFighter`) | the same glass, smaller, words at its foot | one fighter |
| Members row portrait (`DrawMemberRow`) | the pick in a 38 px square | one fighter |
| Post-match row tile (`post_match_rows::DrawPicture`) | the pick played, 48 px, its tier line | one fighter |
| SFxT picker's team pane (`SfxtPickDraw.cxx`): Point over Partner, two 180 px slots | the team itself, two equal pictures | a pane's height; a seat is a row |
| SFxT's English overlay of `room.seat_look` ("{0} & {2} · {1}") | names the team | words only, English only, and it bent the Ultra's slot into a partner |

### Proposed Design

**The lineup.** A game declares what a pick shows in its catalog: `GameCatalog::lineup`, a function from a pick to an
`ember::Lineup`, the fighters lead first (at most `MaxLineup`, 2). Null (SF4, SFV) is a lineup of one: the pick's
fighter in its costume and colour. A game declares its size by what it returns, the same for every pick
(`LineupSize()` reads it); SFxT's (`SfxtCatalog.cxx` `ShownTeam`, from the codec) is always two: the point, then the
partner, or a partner of -1 where the pick names none. The lineup is pictures and names only: no rule, room, message or
wire field reads it.

**One projection.** A member's look (`SeatLook`) carries its lineup, built once: `HeldLook` for this PC's own pick
(the whole pick, so its partner's own costume and colour), `SharedLook` for a member as the room shares them (the room
carries the point's look and the partner's id, so a partner's costume and colour read as the original), and `StandIn`
for a player with no pick (a main in SF4 Ember, nobody where faces are picks). `FaceOf` chooses between them as it
always has; every place that draws or names a pick reads `look.lineup`.

**Treatments considered.** The maintainer chose the first after seeing the second built.

1. *Two equal faces side by side* (chosen). Both fighters are a whole face at the size one would have; nothing
   overlaps or is cropped. The seat's picture widens and the table card is re-proportioned for it (below).
2. *The lead whole with the partner inset in its lower inner corner*, a small screen half its side. Built first, it kept
   every box of the base layout; the maintainer was "not a fan": the partner read as a badge, not a fighter.
3. *The lead large with a smaller partner beside it*, as the game's HUD: still two sizes for two equal fighters.
4. *A stacked pair* (point over partner, each half the height): halves both faces to 24 px on a Compact card.
5. *One square split diagonally*: crops both busts to triangles; neither face reads whole.

**One face or two.** A lineup of one goes through exactly the path it always did: every new branch is taken only for a
lineup of two (`count < 2` returns the given box, `DrawSeatScreen` draws one screen, the card's arithmetic multiplies by
one and adds nothing), so SF4 and SFV render byte-identically (the UI render shots, below). A lineup of two draws both
faces where a pick is drawn on the Classic board and in the lists: a table seat, a Members row, a post-match row. A
player who has shared no pick is one bare glass ("Fighter not shared"), as before: there is no team to show. An Arcade
or King of the hill cabinet keeps one fighter on its glass, the point, and its screen's words name the team ("Ryu &
Ken" while no score shows): sixteen small cabinets have no room for a pair, and the Arcade board for team games is a
design of its own (Open Questions, ARCADE_TEAMS).

**The seat's size.** A face stays square and as tall as the seat's place allows; the seat's picture is the lineup's
faces side by side, `FaceBetween` (6·s, the card's own `Between`) apart: `FacesWidth = n x face + (n - 1) x 6`. The
rule that sizes a face (`FaceSize`) is the base's, with the second face and its gap taken from the room the player's
lines leave: a face is as tall as the body allows while the lines keep their least (200 px), never under a Compact
face (48), and the pair takes at most half its seat, as a stacked seat's pair takes at most half the card (one face
never reaches that bound, so SF4's and SFV's seats are untouched by it; without it a team at 1920x1080 left its words
only their 200). The least versus card grows by a face and a gap each side, from 632 to 740 px (`VersusLeastFor(2)`); under
it the card stacks its seats, as the base does under 632. A stacked seat's pair is at most half the card, as one face
was.

| Step | Face | A seat's pair | Versus card it needs |
|---|---|---|---|
| Compact | 48 | 102 | 740 |
| Medium (84 body) | up to 84 | up to 174 | 884 for the full 84 (narrower, the faces shrink to what the lines leave) |
| Roomy (124 body) | up to 124 | up to 254 | 1136 for the full 124 |
| At the cap (172 body) | up to 172 | up to 350 | 1520 for the full 172 (1920x1080's 1152 gives 126) |

**Order and mirroring.** Each player's point is outermost: the left seat reads [point][partner] from the card's left
edge, the right seat [partner][point] to its right edge, so the two partners meet in the middle round the score and the
card stays symmetric about it, as the base card is (each player's picture at their own outer end). Each face is mirrored
with its seat as a single fighter is (`SeatFacing`). The other mirror (both seats reading left to right, [point][partner]
on the right too) puts the right player's point against the score and its partner at the edge: the card is no longer
symmetric and the eye has to cross the right seat to find its first fighter. A stacked card's seats, a Members row and
a post-match row face right: [point][partner], the words after the partner.

**Point and partner apart without colour.** Order (the point at the player's outer end), and the words: the caption
names them in that order, "Ryu & Ken". A small POINT / PARTNER label was weighed for the Roomy card and left out: at 124
px it either covers the chin of the face (a strip over the glass, as the level band does) or costs a line under both
that the card's step does not give; the caption beside the faces already names them, lead first, at every size, and
the picker, where a player builds the team, labels the slots.

**Words.** A team is named lead first, "Ryu & Ken" (`room.lineup_names`, "{0} & {1}" in every catalog; fighters' names
are the game's own and stay English in every language), followed by the lead's costume, "Ryu & Ken · Costume 1". No
Ultra is named beside a team (`NamesUltra`): its second fighter is its partner. A Random point reads "Random · Ryu &
Ken · Costume 1". Where the line is too narrow: the names alone ("Ryu & Ken", the brief caption, as SF4's brief caption
shortens its Ultra), then cut with "..." and whole in the card's tooltip (`DrawCardText`). A partner not shared leaves
the point's name alone. The Ready line names the opponent's team: "Ready with Ryu & Ken, against Chun-Li & Guile." The
SFxT overlay's reordered `room.seat_look` is gone.

**What does not change.** The wire pick, the room model, the protocol, the room host. SF4's and SFV's every picture,
box and word (their lineup is one). The focus, the pad's moves and the pointer: the pair belongs to its seat, which is
part of its card; the card's focus ring goes round the whole card, and the seat's pending ring (a banner naming the
seat) round both faces. The level band (on the point's face), the Ready chip, the streak, the seat's tag. The match HUD
and the versus strip (names and telemetry, no fighter; the game's own battle HUD shows the team). The watch list and a
spectator's places (names, no fighter). Public room cards (the room host lists each room's fighters as ids, one per
player; SFxT Ember has no public rooms). The player card (a member's card shows the fighter whose points it lists, the
point). Friends, rankings and Profile (they show mains, not picks). Toasts and the fight chat (they name no pick).
"Opponent changed to Ryu" names the point (the runtime's check compares fighters).

**Wireframes** (measured on `team-room-*`, `team-room-grid-*`, `team-members-*`, `team-parts-*` and `team-arcade-*`):

A versus card at 1280x720, Members open (the tables column 764 wide, four tables, this PC's own at the top with its
strip; Compact seats). `P` the point's face, `k` the partner's, `#` a bezel:

```
x: 24 36    84 90   138 146                     406                   667 675  723 729  777  788
   +------------------------------------------------------------------------------------------+ y 125
   | TABLE 1 [Waiting for fighters]                                                           |
   |  +#####+ +#####+  player1 [link]          0 - 0          player2 [wifi] +#####+ +#####+  | 153
   |  #  P  # #  k  #  Ryu & Ken · Original           [Ready] Chun-Li & Guile #  k  # #  P  #  |
   |  #  P  # #  k  #                                                         #  k  # #  P  #  |
   |  +#####+ +#####+                                                         +#####+ +#####+  | 201
   |             [ Ready up ]   [ Leave seat ]   [ Table options ]                           |
   +------------------------------------------------------------------------------------------+ y 246
    faces 48 x 48 (x 36-84 and 90-138; 675-723 and 729-777), 6 apart; words from x 146 and to x 667
    (212 each: "Chun-Li & Guile · Original" and the Ready chip do not fit, the brief caption does).
```

At 1600x900 (the column 969 wide, Roomy) the faces are 102 (x 36-138 and 146-248; 769-871 and 879-980, y 161-263),
the words keep 200 and more. At 1920x1080 (1152 wide, at the cap's body) the faces reach their limit of half the seat,
126 (x 52-178 and 184-310; 924-1050 and 1056-1180, y 192-318), and the words keep 250: "Chun-Li & Guile · Original"
with the Ready chip whole.

```
x: 40 52          178 184         310 318                   616                     916 924        1050 1056       1180 1192
   +--------------------------------------------------------------------------------------------------------------------+
   | TABLE 1 [Waiting for fighters]                                                                                     |
   |  +############+ +############+                                                         +############+ +############+ |
   |  #   P P P    # #   k k k    #  player1 [link]          0 - 0          player2 [wifi]  #    k k k   # #    P P P   # |
   |  #  P P P P   # #  k k k k   #  Ryu & Ken · Original           [Ready] Chun-Li & Guile #   k k k k  # #   P P P P  # |
   |  #   P P P    # #   k k k    #                                            · Original  #    k k k   # #    P P P   # |
   |  +############+ +############+                                                         +############+ +############+ |
   |                         [ Ready up ]   [ Leave seat ]   [ Table options ]                                          |
   +--------------------------------------------------------------------------------------------------------------------+
```

A stacked card (Room layout's Grid, two across at 1280x720, 379 wide): the pair at the row's start, [point][partner],
68 each (x 36-104 and 113-181), the words from x 189:

```
+-------------------------------------+
| TABLE 1 [Waiting]             0 - 0 |
| +####+ +####+  player1 [link]       |
| # P  # # k  #  Ryu & Ken · Original |
| +####+ +####+                       |
| +####+ +####+  player2 [wifi]       |
| # P  # # k  #  Chun-Li & Guile [Rdy]|
| +####+ +####+                       |
| [Ready up] [Leave seat] [Options]   |
+-------------------------------------+
```

A Members row, 50 tall, its height kept: two 38 px portraits (x+6 to x+44 and x+50 to x+88), the words from x+98.
A partner not shared is the backing alone; a missing face the library's "?".

```
+------------------------------------------------------------------+
| +------+ +------+  [flag] player2                          [link] |
| |  P   | |  k   |  Seated / Table 1                               |
| +------+ +------+                                                 |
+------------------------------------------------------------------+
```

A post-match row, 64 tall: two 48 px faces (x+8 to x+56 and x+62 to x+110), the lead's tier line round the point,
the tag from x+124:

```
+------------------------------------------------------------------------------------+
| +--------+ +--------+   [flag] player2   [ Choosing ]                [ Add friend ] |
| |   P    | |   k    |                                                               |
| +--------+ +--------+                                                               |
+------------------------------------------------------------------------------------+
```

#### API / Props

| Property | Type | Default | Description |
|---|---|---|---|
| `GameCatalog::lineup` | `ember::Lineup (*)(const selection::Pick&)` | null | The fighters a pick shows, lead first. Null: the pick's fighter alone (SF4, SFV). |
| `ember::Lineup` | `{LineupFighter fighters[2]; int size;}` | `OneFighter(-1, 0, 0)` | A pick's fighters; `fighter` -1 is not shared. Plain C++11 aggregates (`common/GameCatalog.hxx`). |
| `ember::LineupOf(pick)`, `LineupSize()` | `Lineup`, `int` | | The catalog's lineup, or one fighter; how many every pick shows. |
| `SeatLook::lineup` | `ember::Lineup` | one nobody | What a member's look shows; filled by `SharedLook`, `HeldLook`, `StandIn` (`ui/Lineup.hxx`), chosen by `FaceOf`. |
| `table_card::FaceBetween`, `FacesWidth(side, faces, s)` | `float` | 6 | The gap between a seat's faces, and the width of its picture. |
| `ShapeTableCards(width, columns, grid, s, faces)`, `TableCardShape::faces`, `FaceSize(..., faces)`, `VersusLeastFor(faces)` | | `faces` 1 | The card's layout for seats of `faces` faces (`LineupSize()`). |
| `FaceSquare(faces, index, count, facing, s)` | `v2::Box` | | The arrangement: a fighter's square in its lineup's picture, the point at the seat's outer end. One fighter: the whole box. |
| `DrawSeatScreen(d, b, lineup, art, tone, ultra, s, facing)` | returns the point's glass | | A table seat: one screen as ever, or a screen per fighter in `FaceSquare`'s order, each named on its glass where the art has none. |
| `DrawLineupPortraits(faces, lineup, art, backing, s)` | | | A Members row's and a post-match row's portraits in `FaceSquare`'s order; a partner not shared is the backing alone. |
| `LineupName(lineup)`, `NamesUltra(lineup)` | `std::string`, `bool` | | "Ryu", or "Ryu & Ken"; whether words name an Ultra beside the fighters. |
| `MemberCardView::lineup` | `ember::Lineup` | one nobody | The Members row's fighters (it replaced `fighter`, `costume`, `color`). |

The arrangement is owned in one place per placement: `FaceSquare` (the order and spacing every placement shares),
`DrawSeatScreen` (a table seat), `DrawLineupPortraits` (a Members row, a post-match row), and the card's widths in `TableCardShape`. Nothing else knows how a team is laid out.

#### Variants

| Variant | Use When | Visual |
|---|---|---|
| One fighter | SF4, SFV; a player with no pick; a main standing in | the seat screen or portrait as it always was |
| Team, versus card | a table seat on a card at least 740 wide | two equal screens side by side at the seat's outer end, the point outermost, the right seat mirrored |
| Team, stacked card | a narrower card, or Room layout's Grid | two equal screens at the row's start, [point][partner], the words after them |
| Team, cabinet screen | an Arcade or King of the hill cabinet, until ARCADE_TEAMS | the point on the glass as one fighter is drawn, the team named in the screen's words |
| Team, flat portrait | Members row, post-match row | two equal portraits at the row's height, 6 apart, the words after them |

#### States

| State | Behavior | Notes |
|---|---|---|
| Team shared | both faces; caption "Ryu & Ken · Costume 1" | this PC's own pick is held whole, a member's as the room shares it |
| Only the point shared | the point's face; the partner's square a quiet empty glass (rows: the backing alone), never a hole; caption the point's name | a room host older than the Ultra field shares the fighter alone |
| Random point | the rolled point and the partner; "Random · Ryu & Ken · Costume 1" | the library's Random rolls the point only (SFxT's L3) |
| Not shared | one bare glass, "Fighter not shared" | no rule in the library hides picks until Ready: a pick shows once its player shares it |
| Loading | bare glass for each face until its picture is decoded | SFxT decodes every face before the board first opens |
| Missing art | the fighter's name on their glass, quiet (muted, at most 13 px, cut to the glass) | a seat's team only; rows keep the library's "?" |
| Playing | both glasses in the accent tone | as the one glass was |
| Marked (a banner names the seat) | the pending ring round the whole pair | unchanged rule, wider box |
| Focused / hovered card | the card's ground and its one focus ring round the card, both faces inside it | the pair is not a target of its own |

#### Tokens Used

- **Colours** (all existing, `ShellTheme` through `v2::Colors()`): the seat's tone, `muted` or `accent` while playing,
  for both glasses; `ink` for each bezel; `portrait` and `frame` backings in the rows; `muted` for a missing face's name;
  `text`, `muted`, `ready` for the words and chips. No new colour.
- **Spacing**: `FaceBetween` = 6, the card's `Between` (between cards, between a card's buttons), between a pair's faces
  everywhere; the card's steps (48, 84, 124, 172), `FaceGap` (8, the faces to the words), `SeatTextLeast` (200) and
  `Middle` (96) unchanged; the least versus card follows from them (740).
- **Typography**: the seat line's sizes by step (13, 14, 15), the tag's, the chips'; "&" and "·" in Inter. No new size.

### Accessibility

- **Focus order and visibility**: unchanged. The pair belongs to its seat; a seat is reached by its table card, whose
  focus ring (`v2::Focus`) goes round the whole card, both faces inside it; a marked seat's pending ring goes round both.
- **Pad and keyboard**: nothing new to reach; the team is chosen in the picker. Describe (F2) speaks a focused row's
  words: a table row names its players (as before), the Ready control's detail names both teams ("Ready with Ryu & Ken,
  against Chun-Li & Guile."), the board's focused line shows the same.
- **Contrast** (WCAG relative luminance, SFxT's theme; SF4's in brackets where it differs): the caption, `muted` on the
  card ground, 7.69:1; on a focused card 6.48:1 [5.95]; on a hovered card 4.97:1 [4.16]; the name, `text` on the card,
  14.96:1; the Ready chip 6.75:1; a row's status line 7.20:1 on the panel, 6.48:1 [5.95] focused. Each face's ink bezel
  against the glass's top is 3.28:1, the 3:1 a component's boundary needs; between the two faces the 6 px gap shows the
  card's ground.
- **Minimum sizes at 720p**: every face at least 48 px on a seat and on a post-match row, 38 px in a Members row: the
  sizes a single fighter has. The caption keeps 13 px.
- **Colour is never the only signal**: point and partner differ by order (the point at the player's own edge) and are
  named in order.
- **Localisation**: `room.lineup_names` is "{0} & {1}" in all 14 catalogs; the fighters' names are the game's own
  English in every language, so a team's name is as long in Russian or Japanese as in English (the longest SFxT pair,
  "Yoshimitsu & Heihachi", 21 characters). The costume word is translated ("Костюм 1", "コスチューム 1"); where the line
  does not fit, the names come first and the costume goes, then the names are cut with "...", whole in the tooltip.
- **Streams at 720p**: two 48 px faces per player on the smallest card, with the team in 13 px words beside them.

### Open Questions

1. **Should a member's player card show the team?** Recommended default: no, the card shows the point, because its
   points line is that fighter's. Alternative: both faces in the card's hero.
2. **Should "Opponent changed to Ryu" also fire when only the partner changes?** Recommended default: no (it is the
   runtime's fighter check, not a picture); the seat shows the new partner at once.
3. **Open: ARCADE_TEAMS.** The Arcade and King of the hill board (sixteen cabinets, one player's fighter on each glass)
   needs its own design for team games rather than a pair squeezed onto a cabinet's screen. Until then a team's cabinet
   shows its point and names the team in words; SF4's and SFV's boards are not touched by either.
