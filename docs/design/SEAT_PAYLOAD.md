# Seat payload: a game's own bytes beside a seat's pick

## What it is

A seat's pick is the wire's fixed 9-byte record (`wire::ConfirmedCharaConditions`, read in place by SF4's engine).
Some games need more of a seat to build the same battle on every machine. In Street Fighter X Tekken a player's
custom costume colours are ten palette ids (0 to 63) for each of a team's two fighters, which the battle request
carries by value: both machines' requests must hold them, or the two battles differ.

The seat payload is those bytes: opaque, game-defined, at most 32, travelling beside the seat's pick from the member
who owns the seat, through the room's authority, into the match data every participant receives at the match's
start. The room stays the single source of the match's inputs: no peer sends anything to another peer ad hoc.

The payload is not shown outside the battle. The room snapshot (`room::Member`) does not carry it, so no table,
listing or bridge sees it.

## Why this shape

- The pick record cannot grow: SF4's engine reads it in place (`static_assert(sizeof == 9)`) and its one spare byte
  already holds SFV's size.
- A side channel between the two games after `Battle::Enter` would bypass the authority, would not reach spectators
  through the same data, and would be a second way to move match inputs.
- The match data already goes to fighters and spectators alike (`SessionDataUpdate::matchData`, sent to each
  participant before the prepare grant), and the recovery checkpoint already stores it. A field there reaches every
  hop with no new message.

## Limits

- `MaxSeatPayloadBytes` = 32. SFxT uses 20 (one byte for each palette id). The other 12 bytes leave room for another
  game's small record, for example SFV's cosmetics, without a new limit. A payload is then at most 64 hex characters
  for each seat, on a message sent at a Ready.
- `GameCatalog::seatPayloadBytes`: every pick of the game carries exactly this many bytes. SF4 and SFV leave it at
  0, so their seats carry none. `Usable()` requires 0 to 32, and a rule (`validSeatPayload`) whenever the size is not 0.
- `SeatPayload` holds its bytes by value in a fixed array. `Assign` refuses more than 32 bytes and leaves the payload
  as it was. The library never interprets the bytes.

## Each hop

| Hop | What happens |
|---|---|
| Game (`GameState::SeatPayloadFor(pick)`) | Returns the local player's payload for the exact pick the runtime sends. The default returns none. |
| Runtime (`SharePick`, `sf4e__NetplayRuntime.hxx`) | The runtime's one way to send the player's pick. A Ready and a Random roll shown on the board both go through it, so the payload is asked for the pick that is actually sent (a Random roll's fighter included). |
| Member's send (`SessionClient::PreBattle_SetChara(chara, payload)`) | `ember::ValidSeatPick` must pass, or the send returns `InvalidPayload` and nothing goes out. |
| Wire (`PreBattleSetChara::seatPayload`, `MatchData::seatPayload[2]`) | Lowercase hex, two digits for each byte. The key is written only when a seat carries a payload. A reader refuses anything else as a whole (a JSON `out_of_range`, as `ReadByte` refuses a pick field). |
| Authority (`SessionServer::HandleSetChara`) | Applies `ValidSeatPick` (the pick rule, the exact size, the game's rule) and stores the payload beside the pick, or refuses both. A Ready seat keeps the pick and payload it readied with. |
| Room host (`server/roomhost`) | Runs the same session server under the game's host catalog. A host catalog that declares a payload (SFxT's, later) carries it and judges it with no change of its own. SF4's and SFV's host catalogs declare none. |
| Participants (`SessionDataUpdate`) | Each fighter and spectator gets both seats' payloads in `matchData` before the grant. `FindMatchProblem` refuses a seat whose payload the game does not play, as `MatchProblem::Fighter`. |
| Game adapter | Reads `client._matchData.chara[side]` and `client._matchData.seatPayload[side]` together (SFxT: `RoomMatchNow`). |
| Recovery | `MatchData` is part of the session server's checkpoint (`table_matches`), so a successor authority keeps the payloads. |
| Rust helper, bridge | The helper carries room messages as opaque frames: nothing in `rust/sf4-net` reads a pick. The bridge sees only match facts (results) and never a match's inputs. Neither is changed. |
| Replays | The library stores no picks for a replay. A replay is the game's own record of the battle, which already holds what its request held. Watching a live game is the spectator path above. |

## The rule for a payload change

The payload follows the rule for a costume or colour change (`RoomAuthority::SetMemberChara`):

- A seat that is not Ready may send a new payload at any time. It replaces the old one and reaches every member with
  the next match-data projection. It does not take back the opponent's Ready, because a costume or colour change
  does not either. Only a fighter change does.
- A seat that is Ready cannot change its pick or its payload: the authority refuses both. To change, the player
  takes back their Ready, and the next Ready carries the payload they have then. So when both seats are Ready,
  neither look can change before the match starts.
- A Rematch over the WIN goes on in place only when the pick and the payload are the ones the battle loaded
  (`rematch::GoesOnInPlace`). Otherwise the battle ends, and the Rematch goes on as a room Ready that carries the
  new payload.

A pick is shared at a Ready (and when a Random roll is shown), not on every edit. An edit made while seated and not
Ready therefore travels with the next Ready, as a pick change does. A separate "payload changed" notice would send
a message that nothing reads before that Ready, so there is none.

## Compatibility

Rooms admit only one build, so old and new builds of the same game never meet. Builds of SF4 and SFV made from this
library still talk to builds made before it, because a game with payload size 0 writes the same bytes:

- `PreBattleSetChara` and `MatchData` write no `seatPayload` key while the payloads are empty. JSON objects are key
  sorted, so the rest of the object is unchanged.
- `RoomPrivateGolden` pins `protocol_prebattle_setchara`, `protocol_match_data`, `protocol_match_data_default` and
  `protocol_session_dataupdate` byte for byte. Those fixtures are unchanged. The two new fixtures
  (`*_seat_payload`) pin the form a payload game sends.
- An older reader ignores an unknown key, and a newer reader treats a missing key as empty. Both directions read
  each other's messages.
- `GameCatalogTest` pins SF4's catalog at size 0 with no rule. SFV's host catalog and SF4's catalog leave the new
  fields at their zero values.

## What a game implements

```cpp
// Its catalog (GameCatalog, the last two fields):
int seatPayloadBytes;                                    // e.g. 20
bool (*validSeatPayload)(const sf4e::selection::Pick&, const sf4e::selection::SeatPayload&);

// Its GameState (game thread; cheap: asked every frame while a Rematch waits over the WIN):
sf4e::selection::SeatPayload SeatPayloadFor(const sf4e::selection::Pick& pick) const override;

// Its battle, at Enter:
const auto& match = ember::RuntimeSession::netplay->client._matchData;
match.seatPayload[0], match.seatPayload[1]               // beside match.chara[0], match.chara[1]
```

A room host for the game sets the same two catalog fields in its host catalog. Tests: `SeatPayloadTest` (team
catalog, SFxT-shaped), `RoomArcade` (`GoesOnInPlace`), `RoomPrivateGolden`, `GameCatalog`.
