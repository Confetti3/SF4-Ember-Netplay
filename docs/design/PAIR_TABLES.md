# Tables of pairs

SFxT Ember's 2v2: two sides of two players, each player one fighter of their side's team. The whole design, with what
the game offers and the staging, is SFxT's `docs/design/EMBER_2V2.md` (branch `ember/2v2`); this file is the library's
part of it: what is generic, what is built, and what SF4 and SFV see (nothing).

Why it is in the library: seats, Ready, match data and the match authority's grant are the library's, and a feature that
needs a seat per human cannot live in a game's adapter. Every rule is opt-in through the game's catalog.

## Built

In addition to four-player Tag and Scramble, a private Classic table can seat three players for Tag 2v1
(seats 0 and 2 together against seat 1) or two for Co-op training (both on the left). Use `SeatCount(table)`
for the number of peers, `SideOfSeat(table, seat)` for the team and `TeammateSeat` for the partner, not
arithmetic on the seat number. The game owns the dummy. There is no dummy room member, readiness, receipt
or result credit. Training games do not rotate the table or advance a set. All team modes exclude spectators.

**A match of up to four fighters** (`session/MatchAuthority`, `session/IrohMatchSession`). `MatchAuthority::Begin`
takes how many of its participants, from the first, play: 2 through `room::MaxFighterSeats` (4).
The grant links the fighters each to each, the lower slot waiting for the higher slot's dial (`dial`), with a
capability per edge as before; spectators stay linked to P1, who owns the spectator stream. With optional spectators
the start waits for every fighter; a fighter that leaves ends the generation; the count is part of both checkpoints.
`IrohMatchSession` checks a grant against that shape. `OpponentPeer` follows the frozen table's layout:
both left players face the solo in 2v1, and teammates in a drill have no opponent.

**The room model** (`common/RoomRules.hxx`, `session/TableSeats.hxx`, `session/RoomModel*.cxx`).

- `Snapshot::teams`: `Singles` (the default, every room of SF4 and SFV) or `Pairs`, the room's rule, written on the wire
  only for Pairs; every table plays it (`Table::teams`). The host sets it in Room settings (`SetTeams`) where
  `PairsOffered`: the game's catalog has `validPair` (null for SF4 and SFV), and the room is a Classic one, private or
  public (Beta 23), with no tournament. Kate (12-04): a table of four takes two tables' room, so a room of pairs has
  half the table limit (`TableLimit`, the one rule `SetTableCount` and `SetTeams` read: 4 where singles allows 8) and
  the switch halves the room's tables (4 become 2; back to singles doubles them; `TablesAfterTeams`). To pairs only
  with no game under way, nobody watching and the tables it gives up empty; back to singles only with every partner
  seat empty (`TeamsRefusal`, the one judge the authority and a public room's creator read).
- Create (Kate, 12-09: nobody found the Room settings row): a private room is created as one of pairs by
  `Charter::teams` where `PairsOfferedFor(type)`; the authority's constructor sets every table's teams and holds the
  tables to `TableLimit`. `CharterOf` keeps it for a replacement room. Nothing new on the wire.
- Public rooms of pairs (Beta 23). A room host opens every public room as one of singles; its creator's runtime makes
  it one of pairs (`netplay::CreatedRules`: one `SetTeams` once the type is the room's, before the seat rules and the
  tables' rules, which are set over the Tag the switch starts them at). A room that someone already watches, or sits at
  a table it gives up, is left to its host (`teams_not_allowed`). The host switches it in Room settings as in a
  private room. Emptied, a public room reopens Classic and of singles (`ReopenEmptyRoom`). Its games are not rated:
  `room::GameCounted` (a table of two seats) is the one rule `RecordWonGame` and a private room's points report
  (`netplay::levels::PrivateGameOf`) read, since a won game names one winner and one loser; a 2v2 game counts for
  nobody's rating, points, fighter levels or mastery rather than for its two leads alone (the private report counted
  the leads from Beta 21 to 22). The words on both Teams rows say so (`rules.teams.unrated`).
- Listing (Beta 23): the room host's status line writes `details.pairs: true` only for a room of pairs; the bridge
  keeps it (`rooms.pairs`, migration 076) and lists `pairs: true` in a player's detailed listing (`RoomSummary::pairs`,
  absent for singles). The client reads it (`Room::teams`), shows a 2v2 chip on the card and the preview, reads no
  rotation for it (a table of pairs never rotates), and Quick join never picks it (`QuickJoinCandidate`): a player
  joins a room of pairs only by choosing it.
- `Table::partners` (`PartnerSeats`): seats 2 and 3, each side's partner beside its lead (P1, P2). `TableSeats.hxx`
  numbers the four (`SeatCount`, `Seat`, `SeatAt`, `SeatOfMember`, `SeatedMembers`, `SeatsFilled`, `AllSeatsReady`,
  `OthersReady`); seat s plays side s % 2 and is player s of its match (lead 0, lead 1, partner 0, partner 1). Every rule
  that walks a table's seats reads it, so a singles table runs the code it always ran. A member's `seat` is 0 to 3.
- Seating fills the seats in order from the queue; a Queue may name seat 2 or 3. Ready for four; the Ready that would
  field one fighter twice on a side is refused (`PairNotAllowed`, the members' shown picks through `validPair`); a
  fighter change takes back every other seat's Ready; the Ready timeout runs for the one seat every other waits for.
- Nobody watches a table of pairs (`Watchable`, `NotWatchable`): GGPO's spectator input record holds two players.
- A result scores the sides; every member of a side counts the set; a table of pairs does not rotate.
- A member leaving mid-game ends it for all four with no result; the terminal receipt names the four fighters.
- Pair play (Beta 22, Strawn and Kate on Discord 12-10): `Rules::pairPlay`, `Scramble` (all four fighters on screen,
  what every pair table played before) or `Tag` (one fighter a side on screen, each player tagging their own fighter
  in). Tag is what a new table of pairs starts at since Beta 23 (players, 12-11): `RulesSwitchedTo` is the one switch,
  read by `SetTeams` and by the room defaults' `WithRoomTeams` (Create's Teams, a template); the wire's absent pair
  play still means Scramble, so `room::PairPlay`'s numbers and every message stay as they were. A table rule like the
  gems rule: the host sets it in the table's rules (`SetRules`), `ValidPairPlay` is
  the one range check every reader makes, the rules' JSON writes `pair_play` only for Tag, and the session server
  copies it into the lobby data (`LobbyData::pairPlay`, key `pairPlay` only for Tag) that the game launches from. Tag is
  a rule of a table of pairs only: `ember::PlayableRules(rules, teams)` takes it only at a table of pairs in a game
  with `validPair` (so no table of singles and no SF4 or SFV table holds it), the room's authority applies that to its
  defaults, `SetRules` and `SetRoomType`, and `RulesAt(rules, teams)` sets a table of singles back to Scramble: a room
  created singles, and a room of pairs going back to singles (`SetTeams`). The shell offers its row only at a table of
  pairs (`PairPlayRows`, first of the rule rows; read-only for members who are not the host).
- Create keeps Teams (Beta 21 open item): `PlayerPreferences::roomTeams` and `RoomTemplate::teams` are a room default
  and a template's, written (`teams`) only for Pairs and read as Singles when missing, so every SF4 and SFV document
  reads and saves as it did; a template whose Teams does not read, or one of singles whose tables keep Tag, is left out
  (`SavedTeams`, `RoomTemplate::Valid`). The table rules' pair play is kept with them (`pairPlay` in the default, the
  public rules and each template's table rules): a room of pairs writes it, Scramble too, so a Scramble chosen
  survives a restart, and reads a document of pairs without it (saved before Beta 23) as Tag; a room of singles writes
  it only for Tag, as before, so a document of singles saves byte for byte as it did. Choosing 1v1 on Create sets it
  back to Scramble, choosing 2v2 starts it at Tag (`WithRoomTeams`). `WithRoomTemplate` is the one copy of a template
  into the defaults. Create's 2v2 offer is `PairsOfferedFor(type)`, public or private: a game with no `validPair`
  shows 1v1 whatever the document holds.

**The protocol and the session server.** `MatchData::partners` (each side's partner's pick, payload and delay; key
written only for a pair match), `Fighters()`, `CharaOf`/`PayloadOf`/`DelayOf` by slot; `FindMatchProblem` judges the
partners and each side's pair. The server keeps each seat's pick, projects the four fighters in seat order, begins the
grant with four fighters, holds the load and punch barriers for every fighter, and stamps a fighter's checkpoint hash
with its slot (`fromSlot`, pair matches only) for the three others; the client keeps each sender's hashes apart
(`pendingSlotHashes`) and steps the game's verifier over each.

**The runtime and the shell.** The runtime's seat checks read seats 0 to 3 (`SeatTable`, `LocalFightingSeat`); a
spectator is a slot past the fighters (`IrohMatchSession::LocalSpectating`); a partner's record counts its side's
result. The shell: Create's Teams row (1v1 / 2v2) under Room type, which makes the room Classic when 2v2 is chosen and
says so (public or private), and Room settings' Teams row, both saying a 2v2 game is not rated (`TeamsRow`); a table of pairs two tables tall (`TableCardShape::seatRows`,
`TableCardLayout::players`), each player a row with their own face and lines (the singles seat's `DrawSeat`), the sides
facing across the score, an open place one Sit here (walked lead then partner, left side first); every member of a room
of pairs shows their one fighter (`FaceOf`); the reasons and words in all fourteen catalogs.

**What SF4 and SFV see.** Nothing: their catalogs have no `validPair`, so no table of theirs is ever one of pairs, no
new key is written, and their 1v1 grants, checkpoints and projections are byte-identical (`RoomPrivateGolden`).

Tests: `RoomPairTablesTest` (team catalog: offered, seats and Ready, the pair rule, result and sets, the leave, the
wire, pair play on the wire and through the session server's lobby, four fighters through the session server, the
client's hash buffers, Tag refused at a table of singles, started at a switch to pairs and reset going back to singles,
a public room of pairs played, unrated and reopened singles, its creator making it one), `RoomDefaultsTeams` (Teams and
pair play as room defaults and a template's, Scramble kept, an older document's Tag, `WithRoomTeams`,
`WithRoomTemplate`), `CreateTeams`/`CreateTeamsOn` (Create's Teams and Pair play, 2v2 starting at Tag, 1v1 resetting
it, a public room of pairs, Tag under a catalog without pairs, Table options and Apply rules), `PrivateGames` (a pair
table's game not reported), `QuickJoinFit` (a room of pairs never picked), the protocol's and the bridge's `pairs`
tests, `session_server_transport_barriers_test` `TestFourFighterMesh`, and every room and session test unchanged.

## Not built (later)

- Spectators at a table of pairs (a GGPO input record for four), pairs in Arcade and King rooms.
- Rated 2v2: a won game naming both players of each side, and a rating and points rule for a side.
- A Teams filter on the Public rooms list.
- The table's seat state as one array of seats (`p1`/`p2` and `PartnerSeats` folded together): the review's
  recommended end state; today `TableSeats.hxx` is the one reader.
