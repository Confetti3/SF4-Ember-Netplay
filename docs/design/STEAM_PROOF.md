# Steam proof

A signed ticket is the second account a bridge can hold for an Ember ID, beside Discord, for games
that run through Steam. SFxT's Community Fix has no such requirement.

## SFxT public rooms without ownership

The SFxT client uses a **local room key**, not a ticket. At create or join it checks the active Steam
account and running client on Windows. It derives an opaque key from the account number, a random seed
kept under the Windows user and the bridge ID. The helper sends `steam_room_key` only to a service
advertising `rooms.sfxt_steam`. No Steam account number or profile goes with it. Missing or stale
client state leaves the existing Discord path available. This does not authenticate a player to Steam,
link a profile, grant account points or authorize a moderator.

The signal lets a service recognize a new Ember ID on the same local account. It cannot establish
identity across Windows profiles, and a modified client can supply a different key. Keep it separate
from `steam_accounts` and from the account-to-account case transfer described below.

## What is proved

The game asks its own Steam client for the account's ticket for the game (`ISteamUser::GetAuthSessionTicket`,
interface `SteamUser017`, `sf4e::steam::SessionTicket`). The ticket is two parts:

- a session part (52 bytes: a "game connect" token, the token's time, a 24-byte header with the client's
  address and connection counters), which only Steam's own servers can check;
- an ownership ticket, signed by Steam: version, the account's 64-bit ID, the app ID, two addresses, flags,
  when it was made, when it expires (21 days later), the licences that grant the app, the account's DLC, and
  a 128-byte signature over all of it.

The bridge reads the ownership ticket and checks the signature: RSA PKCS#1 v1.5 with SHA-1, against Steam's
"system" public key (1024 bits, exponent 17). That key is public and fixed; it is the one every Steam client
encrypts its session key to. A ticket that verifies says: Steam states that this account owned this app when
the ticket was made, and the statement holds until the expiry inside it.

The bridge asks Steam nothing and needs no Steam Web API key. `ISteamUserAuth/AuthenticateUserTicket` would
also vouch for the session part, but takes a publisher key for the app, which belongs to the game's
publisher.

Layout, little-endian, after SteamKit's `steam3_appticket.hsl`:

| Part | Field | Bytes |
|---|---|---|
| session (optional; present when the first length is 20) | length (20), GC token, Steam ID, token time | 4, 8, 8, 4 |
| | header length (24), two unknown, external address, filler, connection time, connection count | 4, 8, 4, 4, 4, 4 |
| | length of the ownership ticket with its signature | 4 |
| ownership ticket | length (counts itself), version, Steam ID, app ID | 4, 4, 8, 4 |
| | external address, internal address, flags, made at, expires at | 4, 4, 4, 4, 4 |
| | licence count, then that many licences | 2, 4 each |
| | DLC count, then for each: app ID, licence count, licences | 2, then 4, 2, 4 each |
| | reserved | 2 |
| signature | over the ownership ticket's `length` bytes | 128 |

A ticket is taken only when every length adds up exactly, the signature verifies, the app is one of the
games' (`game::Game::info`: USF4 45760, SFV 310950, SFxT 209120), the account is a player's own
(`steam::is_player_account`), and it has not expired. The ticket names its own app and the bridge keeps it
with the account (`steam_accounts.app`); nothing in the request says which game it is for. The door of a
public room then reads it (`steam::proved`): a proof opens only the rooms of the game whose app it is for, so
an SFV proof does not open a USF4 room, and the reverse. A bridge holds one proof for each Ember ID, so
proving another game's app replaces the earlier proof; a bridge serves its own game's players in deployment
(`rooms.game`), which makes that a replacement of one proof by a newer one of the same game.
The session part is read past: its two lengths must be 20 and 24 and its last length must count exactly
what follows, but nothing else in it is checked, the Steam ID in it included, since Steam did not sign it.
The ownership ticket's version and its time made are not checked either; the signature covers both.

## What a proof does not show

- That the sender is the account's owner. The ownership ticket is the same bytes for its 21 days and is not
  bound to an Ember ID, so whoever holds a copy can present it. It only travels from the game to its helper on
  the same PC and from there to the bridge over TLS, and the bridge does not keep it. A copied ticket gets
  someone through a door their own ticket would also open. The harm is in what a proof does to cases, at
  once: every case in force on the sender's identifiers lands on the account, and every case in force on
  the account lands on the sender's Ember ID. So someone presenting a copied ticket puts their existing
  cases on the account's owner, and through the account on the owner's other Ember IDs; while such a case
  holds, a moderator who owns that account cannot lift it themselves. Both directions are kept on purpose:
  a player banned before they ever proved an account must not shed the ban by proving it under a new
  Ember ID.
- Open: whether the game's own online play hands session tickets to other players has not been checked.
  If it does, copies are easy to come by.
- The account's age. A ban costs a new account that owns the game, not a wait.
- Whether the game is borrowed through Steam Families: the ticket names the borrower's account.

## The bridge

- `POST /v1/steam/proof` (`steam::Proof`, the ticket in unpadded base64url), from the session player. Answered with
  `steam::SteamAccount`. The bridge keeps the account's ID, the app, when it was proved and when the ticket
  lapses (`steam_accounts`), never the ticket, and logs nothing of it. One Steam account for each Ember ID,
  the latest proof; one Steam account may be several Ember IDs' (a reinstall makes a new Ember ID). A
  ticket not taken, for whatever reason, lapsed ones included, is `invalid_request` with `details.reason`
  `steam_ticket_refused` and nothing else. A player sends at most ten proofs an hour, refused ones
  counted. Where capabilities do not list `steam.proof` the route is not found.
- The bridge checks against Steam's key alone; nothing in `bridge.json` or the tenants file names a key.
  Only the test harness (`ember_bridge::testing`, built for tests) makes a bridge that checks against the
  key of the tests' made-up tickets (`bridge/tests/fixtures/steam`, from `make-steam-tickets.py`).
- Capabilities list `steam.proof` only where a Steam account opens the door (below), so a game sends its
  ticket to no bridge that has no use for it.
- **The door** (`rooms.door`): `steam` (default `true`) beside `discord_min_age_days` (default 7). The door
  asks for an account when either is set, and any account it takes opens it:

  | `discord_min_age_days` | `steam` | The door takes | Refusal with no account |
  |---|---|---|---|
  | a number | `true` | a proved Steam account, or a Discord account that old | `account_required` |
  | a number | `false` | a Discord account that old | `discord_required` |
  | `null` | `true` | a proved Steam account | `steam_required` |
  | `null` | `false` | everyone who accepted the code of conduct | none |

  A Discord account too new, with no Steam account, is `discord_too_new` as before. A proof past its expiry
  opens nothing until the game sends a new ticket, which it does each time it runs.
- **Cases** follow the Steam account as they follow Discord: a case lands on every identifier the player has
  (`sanction_subjects` kind `steam`), a standing reads through all of them, and an account proved while a
  case is in force takes the case on. A lapsed proof still names the player's account for cases.
- **Moderators** see the Steam account on a player's file and in the lists, linked to its Steam profile,
  and find every Ember ID that proved an account by its whole Steam ID.
- **Operators**: `rooms.door: {}` takes a Steam account or a Discord account 7 days old. Steam alone is
  `{"discord_min_age_days": null}`, Discord alone `{"steam": false}`, and the code of conduct alone
  `{"discord_min_age_days": null, "steam": false}`. A bridge that connects no Discord must say
  `"discord_min_age_days": null`; `connect-bridge.sh --door checked` writes that there. A bridge already
  deployed with `{"discord_min_age_days": null}` asked for no account before and asks for Steam now
  (server/ember-rooms/deploy/README.md).

## The game

The game sends its ticket to a bridge that lists `steam.proof` before the player reaches a public room
there, and again when the bridge's proof lapses or the door says it holds none, with no screen and no
prompt. `netplay::steamproof::Proofs` decides when (`src/netplay/SteamProofs.hxx`); the runtime asks Steam
and the helper (`sf4e__NetplayRuntime__SteamProof.cxx`).

- **When.** With the first public room request the runtime sends to a bridge in a run (the list when
  Public rooms opens, a create, a join, Quick join, a room link or a visit to a friend's room), and for the
  Ember ID that is the session player then. The game asks its Steam client for the ticket at that moment, on
  the game thread, and hands it to the helper as `steam_proof` (the bytes as unpadded base64url, the text
  `steam::Proof` carries) ahead of the room request. A list goes beside it, since the door does not guard
  the list; a create or a ticket (join, Quick join, a link, a visit) waits until the proof's answer is in, so
  the door never refuses one for a proof still on its way. A newer create or ticket replaces one that waits.
- **The helper** checks the text with `Proof::bytes`, reads the bridge's capabilities (once a run, as for
  its other features) and posts the proof to `PROOF_PATH` only when they list `steam.proof`. It answers the
  game `{"proof": "held", "account": SteamAccount}`, `{"proof": "not_taken"}` for a bridge that does not
  list the feature, or a refusal: `steam_ticket_refused` (the bridge's 400 with that reason), or any other
  code (`not_found`, `rate_limited`, ...). The ticket appears in no log, no `Debug` output and no answer.
  The helper wipes the IPC frame it came in, the request's text, the proof's text, the bytes its check
  decodes and the JSON body it writes, however the request ends. Not wiped: the body's copy inside the HTTP
  client, and the game's own copies (the ticket's bytes, their text and the request's JSON).
- **Each answer.** `held`: the bridge holds the account until its proof lapses (`expires_at`, the ticket's
  own expiry), turned into the game's own clock when the answer comes; the next public room request from a
  minute before then sends a new ticket. `not_taken`: the bridge is not asked again. A refused ticket is
  not sent again that run. Any other end (the bridge or the helper unreachable, no answer in 60 s, the
  Ember ID locked, the bridge's hourly limit) waits a minute; the next public room request after that sends
  the ticket again. The game shows none of these; the log names the bridge, the outcome and how long a held
  proof lasts, never the ticket or the account.
- **A door refusal.** A create or ticket refused with `steam_required` or `account_required` means the
  bridge holds no proof now (it lapsed early or the bridge forgot it). A bridge that held the account, or
  took none, is then due again: the next public room request sends one new ticket, once for each such
  refusal, so a door that keeps refusing never loops. A refused ticket, a run without Steam, a minute's wait
  after a failure and a proof on its way stay as they are. The refused request itself is not repeated; the
  player asks again.
- **Without Steam** (a ticket of no bytes) nothing is sent to any bridge that run, and the door answers as
  the table says.
- **Refusals.** `steam_required` and `account_required` have their own text wherever the door's refusals
  are said (the Public rooms screens, a friend's visit): "Public rooms need your Steam account. Start the
  game through Steam." and "Public rooms need your Steam account or a connected Discord account. Start the
  game through Steam, or connect Discord in Settings > Online > Discord." The second names the place the
  way `discord_required` does. They open no gate, unlike the code of conduct.

## Not in this step

Friends, cards and the board still belong to a Discord account. Moving them onto "any account the bridge
holds" is the next step this one prepares. Moderators' roles, the supporter mark, match messages and
tournament look-ups by Discord name are Discord's own and stay there.
