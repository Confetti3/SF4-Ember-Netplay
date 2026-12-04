# Tables of pairs (2v2 with four humans)

SFxT Ember's 2v2: two sides of two players, each player one fighter of their side's team. The whole design, with what
the game offers and the staging, is SFxT's `docs/design/EMBER_2V2.md` (branch `ember/2v2`); this file is the library's
part of it: what is generic, what is built, and what SF4 and SFV see (nothing).

## Built

**A match of up to four fighters** (`session/MatchAuthority`, `session/IrohMatchSession`). `MatchAuthority::Begin`
takes how many of its participants, from the first, play: 2 (every match so far) or up to `room::MaxFighterSeats` (4).
The grant links the fighters each to each, the lower slot waiting for the higher slot's dial (`dial`), with a
capability per edge as before; spectators stay linked to P1, who owns the spectator stream. With optional spectators
the start waits for every fighter; a fighter that leaves ends the generation; the count is part of both checkpoints.
`IrohMatchSession` checks a grant against that shape (a fighter's links: the other fighters, and P1's also the
spectators; a spectator's: P1) and names the fighter across (`OpponentPeer`: slot ^ 1, so P1 faces P2 and each partner
the other). The helper (`rust/sf4-net`) needs nothing: a game slot per peer, dialed or waited for, all on the one
local GGPO port, is what it already does for P1 and its spectators.

**What SF4 and SFV see.** A 1v1 grant, its links in the same order with the same random draws, its checkpoints: the
count is written only when it is not two (`fighters`), so every byte is as before.
`session_server_transport_barriers_test` `TestFourFighterMesh` pins the mesh, the barrier, the departure and the
checkpoint.

## Not built yet (the room model, the UI)

- `room::Rules::teams` (Singles, Pairs), offered only where `GameCatalog::pairs` says the game plays them, in Classic
  rooms; seats 2 and 3 of a pair table (each side's partner) beside P1 and P2 (each side's lead), through one query
  layer (`TableSeats`) that every new rule reads; Ready for four; the side's pair rule (`GameCatalog::validPair`);
  `MatchData::partners` (written only for a pair match); `RejectReason::PairNotAllowed`, `NotWatchable` (appended).
- `SessionServer` beginning a pair match with `fighters = 4` and the participants in the order lead 0, lead 1, partner
  0, partner 1.
- The desync check with three remote fighters: each relayed `battle_hash` keyed by its sender's fighter slot.
- The table card of a pair table: each side's lineup from its two members' picks (the team seat's two faces).
