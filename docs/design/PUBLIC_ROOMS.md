# Public rooms

Status: in development on `feat/public-rooms`. This file is the interface
contract the pieces are built against. Change it in the same commit as any
change to a shape it names.

## What a public room is

A public room is listed by a bridge, and any player with an Ember ID may join
it. Its room authority does not run in a player's game. A room host process on
the bridge's server runs the same `SessionServer` and `RoomModel` the game
uses, with its own helper, and is the room's only coordination voter. Players
are learners. Gameplay links are unchanged: fighters connect to each other and
spectators stream from P1.

Private rooms are unchanged in every respect: wire forms, checkpoints,
coordination and admission.

A public room is "server-owned". The differences from a private room:

| | Private | Server-owned |
|---|---|---|
| Authority | the host player's game | room host process |
| Coordination voters | 1 to 5 members | the room host only, always |
| Leader loss | election, new leader | the room is closed |
| Admission | room capability | signed ticket naming the Ember ID and endpoint |
| Kick | until the helper restarts | by Ember ID, for the room's life |
| Moderator (`host`) | hosting player, then oldest member | first member in (the creator), then oldest member |
| Empty room | closes | closes at once when the last member leaves, after a grace period when they dropped |

Bans follow one rule. A server-owned room may ban at most 512 accounts in its
lifetime (`MAX_ROOM_BANS`), counted per room and not per session. A ban is
never evicted or expired while the room lives; it ends when the room does. The
room authority (the room model in the room host) closes the room when it would
have to ban a 513th account, so a kick never goes unrecorded and no one it
removed can return. The number is the same in the room model, the helper's ban
set (a ban past 512 is refused with the `ban_limit` error), the supervisor
(a status listing more than 512 banned accounts is a protocol error) and the
bridge's `room_bans` table, which keeps every reported ban.

## Pieces

```
game -- helper --HTTPS--> bridge /v1/rooms          (list, create, ticket)
                             | loopback HTTP, shared secret
                             v
                          ember-rooms supervisor     (one host per room)
                             v
helper --iroh--> sf4e-room-host + its sf4-net child  (authority, sole voter)
```

- `server/ember/protocol/src/rooms/`: shared types below.
- `server/ember/bridge/src/routes/rooms.rs`, `migrations/012_rooms.sql`.
- `server/ember-rooms`: supervisor, loopback only.
- `server/roomhost/`: `sf4e-room-host`. `RoomHost` is the portable core; the
  helper process and its pipe are the one platform file: a named pipe on
  Windows (`RoomHostHelperWindows.cxx`), the stdio helper on Linux
  (`RoomHostHelperPosix.cxx`; build and deployment in `server/roomhost/README.md`).
- `rust/sf4-net`: Unix entry, public host mode, public join, client requests.

## Ticket

The bridge signs a ticket per join. Signature domain `Domain::RoomTicket`,
prefix `EMBER:ROOM-TICKET:1\n`, same construction as `Binding`.

```rust
pub struct RoomTicket {
    pub version: u8,            // play::VERSION
    pub bridge_id: String,      // brg_...
    pub room_id: String,        // 32 hex, the room's 16-byte id
    pub ember_id: EmberId,
    pub endpoint_id: String,    // 64 hex, the joiner's helper endpoint
    pub issued_at: u64,         // unix seconds
    pub expires_at: u64,        // issued_at + 60
}
pub struct SignedRoomTicket { pub ticket: RoomTicket, pub kid: String, pub signature: String }
```

`RoomTicket::check`, `sign`, `SignedRoomTicket::verify(key, kid)` follow
`Binding`. `verify` does not look at the clock; `RoomTicket::admits(room_id,
endpoint_id, now)` checks room, endpoint and `issued_at <= now + 30 &&
now < expires_at`.

## Bridge API

All three need a player session (`ems_`). A connection whose configuration
allows it also creates, lists, reads and closes rooms for its linked players
with its provider credential; that is in `INTEGRATION_PATHS.md`. Errors use
the bridge's existing error body.

`GET /v1/rooms?build_id=&game=` returns at most 100 open rooms of one game
(`usf4` when `game` is absent, see Games) that have at least one member,
fullest last. A new room is listed once its creator is inside, so
the creator is its first member and moderator:

```rust
pub struct RoomList { pub rooms: Vec<RoomSummary> }
pub struct RoomSummary {
    pub room_id: String,
    pub name: String,           // 1..=64 bytes, single line
    pub build_id: String,
    pub members: u8,
    pub capacity: u8,           // 2..=16
    pub tables_playing: u8,
    pub region: String,         // the creator's relay code, e.g. "use1", else the host's: routing, never a place
    pub area: Option<String>,   // where the creator plays from ("naw" ...), when they said; written only then
    pub created_at: u64,
    pub own_delay: bool,        // each fighter plays at their own input delay; written only when true
    pub game: String,           // "usf4" or "sfv"; written only when not "usf4"
    // detail=1 by a player only, each written only when said (QUICK_JOIN.md):
    pub classes: Option<Vec<u8>>,              // one class band per member, ascending; left out while classes are hidden
    pub waiting: Option<Vec<WaitingPlayer>>,   // { class, area? }: who a newcomer meets at once (one at the cabinets)
}
```

`POST /v1/rooms` with `CreateRoom { name, capacity, build_id, region?, area?, game? }` returns
the new room's `RoomSummary` (201). The creator then asks for a ticket like any
joiner. `region` is the creator's home relay code (`use1`, `usw1`, `euc1` or
`aps1`), which the helper sends when it has a known one; anything else is
refused as an invalid request. Matches are played player to player, so the
listing gives the creator's relay, and the room host's own only for a room
created without one. The bridge keeps the host's relay apart (`rooms.region`,
set once the room is hosted) for its own bookkeeping. Refusals: `room_limit` (the caller already owns a room, or
the address or the server is at its limit), `unsupported_build` (no room host
for that build), `invalid_name`.

`CreateRoom` and `RoomSummary` also carry `own_delay`, set when the room is
created and fixed for its life. With it a game is played at each fighter's own
Ready delay; without it both play at the higher of the two. The field is
written only when true, in requests, listings and admissions alike, so every
message about a room with the shared delay is what it was before and a reader
that refuses unknown fields never meets it. An older bridge refuses a create
that carries it as an invalid request; the helper reports that as its own
failure and never retries the create without it. The bridge records the
request in `rooms.own_delay` (old rows are the shared delay) and passes it to
the supervisor in the same `POST /rooms` body; the room host's own report
(`details.own_delay`) then decides what the listing says.

A detailed listing (`detail=1`, and the public `GET /v1/rooms/public`) also
carries `room_type`, the room model's `RoomType`: 0 Classic, 1 Arcade, 2 King
of the hill. The creator sets it just after the room opens, so the room host
reports it in every status line (`details.room_type`) and the bridge keeps the
latest in `rooms.room_type`. A room host that predates the field says nothing,
and the listing leaves it out; readers take such a room as Classic, which is
all a host before 1.5.0 can run.

A detailed listing also carries `wired_only` for a room that takes wired
players alone (an opt-in room rule). Like `own_delay` it is written only when
true, so a reader that predates it never sees it and an absent key is a room
open to every connection. The client decodes it leniently with the other
details: a value that is not a boolean is ignored.

A detailed listing carries `pairs` for a room of pairs (2v2, a game whose
catalog plays them: `docs/design/PAIR_TABLES.md`), written only when true in
the same way: the room host reports `details.pairs`, the bridge keeps it in
`rooms.pairs` (migration 076), and the room's host can switch it while the room
is open. The creator makes a room one of pairs just after it opens, as with its
type. The list shows it as a 2v2 chip; Quick join never picks such a room.

The Public rooms list is filtered on the client, from the rooms the listing
returns: by area (every area, Near me: the player's own area and the ones next
to it, or any set of areas the player ticks; a room without an area shows only when no area is ticked), by
room type (Classic, Arcade or King of the hill; a room that sent no
type shows only when every type is allowed), by open seats, and by wired-only
rooms. The list shows one Filters row that summarises what is on; Select opens a page
(`public-filters`) with the four values and Clear filters; the Area row opens a second page (`public-filter-areas`) with Near me and a switch per area. The filter is saved with the player's preferences (`roomFilter` in the
netplay section) as `region` (`all`, `near` or `areas`) and `areas` (the ticked codes); a build from
before several areas saved one area's code as the region, and that loads as the one area. A saved place that
is not an area (a relay code saved before areas, or the US West no build could report) loads as every area.
A build from before several areas reads `areas` as an unknown region and lists every room, keeping the other fields.
Quick join takes the room the filter lists that fits the player best: near the
player's area, then near their class, then one where a player waits alone to play,
then the list's own order (QUICK_JOIN.md). A room with no area is near no one: the
bridge may not list areas, or its creator hid it. Near me is not offered while no
listed room names an area, and then lists every room. Nothing is sent to the bridge.

`POST /v1/rooms/{room_id}/tickets` with `TicketRequest { endpoint_id, build_id, game? }`
returns `RoomAdmission`. Refusals: `room_not_found`, `room_not_open`,
`room_full`, `banned`, `unsupported_build` (the build or the game is not the
room's).

A room has no member until its creator is inside, and the creator is its first
member. Until the supervisor has first reported a member (`rooms.opened_at`), the
route issues a ticket to the creator only; anyone else is refused
`room_not_open` (404, like `room_not_found`, since the room is not yet public).
The creator can always ask while the room is open. Once a room has had a member
this never comes back: a room that empties again is not listed (that needs a
member right now), but takes tickets from anyone, as the helper's own
first-member rule does.

```rust
pub struct RoomAdmission {
    pub room: RoomSummary,
    pub invitation: String,     // the room host's current sf4e3 invitation
    pub ticket: SignedRoomTicket,
}
```

The invitation routes the joiner to the room host. In a server-owned room the
capability inside it admits nobody by itself; the ticket does.

Limits: one open room per Ember ID as creator, counted until the room has
opened and its host reports the creator is no longer a member
(`details.creator_in: false`, kept in `rooms.creator_in`), so a creator who
left a room the others still play in can open another; per address (keyed hash of
`X-Real-IP`, IPv6 by /64) 2 open rooms and 30 ticket requests per 10 minutes;
a server-wide room cap from supervisor configuration. Bans are rows
`(room_id, ember_id)` written when the room host reports a kick.

### Games

Public rooms of SF4 Ember and of SFV Ember are kept apart by a game key:
`usf4` (SF4 Ember, the default) or `sfv` (SFV Ember), `rooms::GAMES` in the
protocol. `CreateRoom`, `TicketRequest` and `RoomSummary` each carry `game`,
written only when it is not `usf4`, so every message about an SF4 room is
byte for byte what it was before games existed. A game outside `GAMES` is
refused as an invalid request (`InvalidField("game")`). A room's game is
fixed when it is created (`rooms.game`, migration 057; older rows are
`usf4`).

- `GET /v1/rooms` and `GET /v1/rooms/public` take an optional `game` query
  parameter. Without it a listing is of `usf4` rooms, so a caller that
  predates games lists what it always did; with a known key it lists that
  game's rooms; any other value is an invalid request. A connection's
  listing does not read it: a connection's rooms are `usf4` rooms.
- A ticket request whose `game` is not the room's is refused
  `unsupported_build`, like one whose build is not the room's.
- Skill classes are each game's (`SKILL_BADGE.md`, "Games"): games reported
  in a room are rated in its game's rating, and a ticket carries the class of
  the room's game.
- A room host lists each member by their profile's main (`details.fighters`)
  or, for a game whose players have no main, by the pick they shared in the
  room, else none (`roomhost::CatalogFaces`): SFV's host lists picks.
- The bridge passes a non-default `game` to the supervisor in `POST /rooms`,
  which refuses a game that is not the build's own.
- The room host checks it once more before its room opens
  (`roomhost::PrepareCatalog`): SF4's takes only `usf4` rooms, and another
  game's host takes only its own game and build (`server/roomhost/README.md`,
  "A room host for another game"). A refusal is a `closed` line with the
  reason (`other_game`, `other_build`, `catalog_invalid`).
- The game is the product's (`ProductIdentity::roomGame`). The game's runtime
  names it on its `room_list`, `room_create` and `room_ticket` requests only
  when it is not `usf4`, and the helper then lists with `&game=`, sends it in
  the create and ticket bodies, and refuses a listing or an admission that
  names a room of another game.

Build IDs are any printable ASCII up to 128 bytes everywhere a build ID is
checked (protocol, bridge, supervisor, room host). SF4 Ember's is a 64-hex
SHA-256; SFV Ember's has slashes (`sfv-ember/13173604/0.2/8dafe602f7615d90`)
and is percent-encoded in a query.
### Where a room is

A relay code is how a PC connects, not where its player is: relays are chosen
for reachability and are sticky, and the Americas have only three relays
(Ember's in Kansas and n0's US East, both coded `use1`, and n0's US West,
`usw1`), so a player in Montevideo connects through a US relay. A room's place is its creator's area instead (`ember_protocol::area`,
`src/common/Area.hxx`): one of twelve coarse areas (NA West, NA Central, NA
East, Central America & Caribbean, South America, Europe West, Europe East,
Middle East & Africa, South Asia, East Asia, South-East Asia, Oceania), the
player's own claim. Settings, Country and area, holds it: Automatic, from
Windows' time zone with Windows' country as the tie-break
(`AreaFromWindows`), an area the player picked, or Hidden. No network lookup
is made for it.

`CreateRoom::area` carries it, and the bridge keeps it in `rooms.creator_area`
(migration 066) and lists it as `RoomSummary::area` in every listing, the
web rooms page's included. A creator who hid it, or a build from before
areas, gives none, and the room has no place. The bridge lists the
`room_area` capability (`rooms::AREA_FEATURE`), and a helper sends `area`
only to a bridge that lists it, since an older one refuses the field; so a
new client against an old bridge still creates rooms, and the bridge must be
deployed first only for areas to show. The relay code keeps travelling in
`region` exactly as before, so Stable 1.5.7 builds, which send and read only
`region` and ignore summary fields they do not know, list and join
unchanged. A listing's area code a client does not know reads as none.

The Public rooms list shows a room's area on its card ("Ken · NA West"),
names no place for a room without one, and marks a room "Near you" when it is
in the player's own area or one next to it (`areas::Neighbours`, one
symmetric table). The sort puts joinable rooms first, then the player's own
area, then its neighbours. The header says "Your area: NA West", or asks the
player to set one. A player who chose Hidden hides the area from others (the card
and the rooms they create); their own list still uses the area they chose or Windows
gives (`OwnArea`), so it sorts, marks "Near you" and answers Near me as before. The relay itself is shown only as a relay, on Online
play's Relay row ("Relay: Ember US (Kansas) · connected").

## Supervisor API (loopback, `Authorization: Bearer <shared secret>`)

- `POST /rooms` `{ room_id, name, capacity, build_id, creator, bridge_id, ticket_key, ticket_kid, own_delay?, game? }` (`own_delay` only when true, `game` only when not `usf4`; the supervisor writes each on to the room host's configuration line the same way) → `{ invitation, region }` once the host reports `hosted`. Each configured build has a game (`builds.<build_id>.game`, `usf4` when absent); a create whose game is not its build's is refused `409 unsupported_build`, as is one for a build that is not configured.
- `GET /rooms` → `[{ room_id, members, capacity, tables_playing, invitation, banned: [ember_id], opened }]`, polled by the bridge. `members` is the latest count; `opened` is the supervisor's latch, set the first time a status with at least one member arrives and kept for the room's life. The bridge sets `rooms.opened_at` from `opened`, not from the count a poll happens to see, so a creator who joined and left between two polls still ends creator-only admission; it lists a room on the current count. A supervisor that omits the field is judged by the count.
- `DELETE /rooms/{room_id}`.
- `PUT /rooms/{room_id}/silenced` `{ accounts }`: the Ember IDs the room takes no chat from, the whole set each time. The supervisor writes it to the room host's stdin as `{ "type": "silenced", "accounts": [...] }` (MODERATION.md, "In the room").
- `GET /health`.

A room's `status` line and its `GET /rooms` entry also carry an optional
`games`: the room's 32 newest won games for public room classes, oldest first,
each `{ table, generation, winner, loser }` with the two players' Ember IDs
(`SKILL_BADGE.md`). The supervisor treats it like `details`: it does not read
it, keeps the array of the latest status if it is at most 6 KB, drops anything
else without failing the line, and writes `games` in the listing only when it
has one, so a room without games lists exactly what it did before. The bridge
reads each game by itself and rates each once, by room, table and generation,
so the host repeats its recent games in every status.

Each `GET /rooms` entry also carries `rev`, a number the supervisor moves
when any field it reports for the room (members, tables playing, bans, opened,
details, games) differs from the host's last status, and only then, so a host
that repeats its status leaves it where it was. It is drawn from one counter
that starts at the clock in microseconds when the supervisor starts, so a
restarted supervisor never repeats an earlier number, and it is only compared
for equality. The bridge keeps the `rev` it last applied for each room, in
memory, and skips an entry whose `rev` is the same: its fields, its games and
its bans came in with that report. It remembers a room's `rev` only after the
write of that poll committed and the room's row was open, published and either
written or found already equal, so a poll that lands before the creating
request has stored the invitation applies the room again at the next poll. The
remembered set is replaced after each committed poll and a room the report
leaves out is forgotten, as is everything when the bridge restarts. An entry
without a `rev`, or with one that is not an unsigned integer (an older
supervisor), is applied every poll, and an older bridge ignores the field, so
the supervisors and the bridge can be deployed in any order.

`creator` is the Ember ID of the player who made the room. The room host
passes it to its helper as `HostPublic.creator`.

The supervisor starts `sf4e-room-host` with a JSON config on stdin and reads
one JSON status line per change on its stdout. It closes a room that has been
empty for 120 s, and a room whose creator never arrived within 120 s. When the
last member leaves with a Leave action (not a dropped connection), the room
host closes the room itself and says `closed` at once, so the room stops
counting as its creator's open room; a create the bridge would refuse for
`room_limit` asks the supervisor once before refusing, instead of waiting for
the next 5 s poll.

## Helper IPC additions

On Linux the room host starts its helper as `sf4-net --stdio --bind-port N`:
the same frames as the Windows pipe, commands on the helper's stdin and events
on its stdout. The helper stops when its stdin closes, so it never outlives the
room host.

Commands (`service/protocol.rs`):

```rust
HostPublic { epoch: u64, build: String, ticket_key: String, ticket_kid: String, bridge_id: String, room: [u8; 16], creator: String },
JoinPublic { epoch: u64, invitation: String, ticket: SignedRoomTicket, build: String },
BanAccount { epoch: u64, account: String },
```

`HostPublic` hosts like `Host`, with the room marked server-owned: control
admission requires `PublicRoomProof`, and coordination keeps one voter.
`creator` is required (JSON key `creator`, an Ember ID); a value that is not
one is refused with `invalid_request`.
`JoinPublic` joins like `Join`, sending `PublicRoomProof`, and marks the room
server-owned locally: this helper never campaigns and takes coordination
appends and snapshots only from the host it was admitted by.

Handshake on the control stream, a distinct struct so `RoomProof` is untouched:

```rust
struct PublicRoomProof { version: u16, room: [u8; 16], capability: [u8; 32], build: String, ticket: SignedRoomTicket }
```

The host checks, before a control slot is taken: the invite's own `admit`
rules, ticket signature and `kid`, `ticket.admits(room, remote endpoint, now)`,
`bridge_id`, that `ticket.ember_id` is not banned, and that no other endpoint
holds a control under that account. While the room has had no member, the
ticket must also name `creator`; once any member has been admitted ordinary
rules apply, and they stay in force when the room empties again (a creator who
never arrives is the supervisor's empty-room timer's business).

These are one decision (`AdmissionPolicy::decide`), made at three points. The
handshake makes it with the clock read after the proof has arrived. The
helper's actor makes it again, on its own state and a fresh clock, when the
handshake completes, using the verified ticket the handshake carried, so a
doomed connection is refused promptly. A control from an endpoint that
already has one waits behind the old worker (up to 5 s) and is decided a
third time immediately before it is installed, with no asynchronous gap: the
install is the admission boundary. A waiting candidate is a reservation for
the duplicate-account rule and nothing more; it becomes a member only when
installed, so it cannot grant itself the exception below.

What the joiner is told. Only the refusals made while the handshake is open
are told: the handshake's check (ticket, ban, duplicate account, invitation,
and a full room, which reads the proof first) answers with one `PublicRefused`
frame in place of `Accepted`, which names no reason, and the joiner's helper
ends the join with `join_failed` and reason `refused`. A proof that does not
parse, or a connection on the wrong ALPN, is closed on without an answer
(`join_failed`, no reason). The refusals at the second and third points above
come after `Accepted` has gone out, so the joiner has installed the control and
sees it close; it redials, and the join ends as `join_failed` with reason
`control_lost` once the helper gives up. The other reasons are
`host_unreachable` and `relay_unreachable` (no connection opened) and `timeout`
(the connection opened and the handshake ran out of time). The private
handshake never sends `PublicRefused`.

`decide` keeps two things apart. Account reservations are held by controls
(installed and waiting) and feed only the duplicate-account rule. Reconnect
eligibility belongs to a seat: the account an installed control was admitted
with, bound to that member's coordination admission (incarnation) once the
host holds it. A returning member's exception (a known endpoint redialing with
the ticket it joined with, whatever the ticket's clock) holds only while the
endpoint's seat is bound and the ticket names that account. The seat ends when
its admission retires, whatever controls remain open, and a control with no
admission yet confers nothing. After that the endpoint is a newcomer: it needs
a current ticket, and, if its old control is still open, the same endpoint is
admitted (it holds its own reservation) while another endpoint under that
account is refused until the control goes. Every other ticket must be current
then.

A connection check between two members: members hold no control to one
another, so the source sends its `ProbeReservation` frame to the host, which
checks the sender is the source it names and passes the frame to the target.
The target accepts it from the host and, as in a private room, only once its
own replica holds the committed reservation.

Event change: `Connected` gains `account: Option<String>`, `serde(default)`
and skipped when empty, set only on a public host.

Client requests on the tournament worker (`tournament::Request`), replies by
`request_id` like `assignment_list`:

```rust
RoomList { bridge_id: String, build: String, game: String },
RoomCreate { bridge_id: String, name: String, capacity: u8, build: String, own_delay: bool, game: String },
RoomTicket { bridge_id: String, room_id: String, build: String, game: String },
```

On the wire these are `{"op":"room_list",...}`, `room_create` and
`room_ticket` inside the `tournament` command, like `assignment_list`. A bridge
without public rooms answers `rooms_unavailable`.

`game` is optional on all three and `usf4` when absent, so SF4 Ember's
requests, paths and bodies are what they were; a value outside `GAMES` is
`invalid_request`. For another game the listing path gains `&game=<key>` and
the create and ticket bodies carry `game`. The helper refuses a listing with
a room of another game, a created room of another game, and an admission
whose room is of another game.

`RoomCreate` creates the room and requests the creator's ticket in one step.
Creating takes up to the bridge's 30 s wait for the supervisor, so that
request alone is allowed 45 s in the helper; every other bridge request keeps
its 15 s.
`RoomCreate` and `RoomTicket` reply with the `RoomAdmission`; the game then
sends `JoinPublic`.

## Native

- `room::Snapshot` gains `serverOwned` (bool), serialized only when true.
- Server-owned `RoomModel`: `Join` is allowed while `host == 0`, and that
  member becomes `host`; when `host` leaves, the oldest remaining member
  becomes `host`; an empty room stays open with `host == 0`.
- `SessionServer` in server-owned mode takes each connection's Ember ID
  from the helper's `connected` event, and keys kicks on the
  Ember ID.
- The game treats a server-owned room's authority loss as "room closed".
- Told to close (stdin end of file), the room host closes the room in the
  model first (`SessionServer::CloseServerOwnedRoom`, the host's Close action
  with no member behind it), waits up to 2 s for that commit to reach the
  members, then leaves. Members see `closed` in their snapshot within about a
  second. A host that dies instead is noticed by the member's helper after
  its 20 s grace: `room_closed`, with the last snapshot still not closed.
  The game ends that room as it ends a closed one ("The room was closed."),
  and while it waits it offers no replacement room.
- The coordination roster of a server-owned room is the members and the host, so
  `control_rebound` may list `MaxMembers + 1` endpoints there; a private room's
  bound is unchanged.
- A kick bans the account in the model at once; the room host gives the ban
  to its helper (`ban_account`) a second later, after the removal notice has
  gone out on the control the ban closes.
- A joining member is sent the commits from before it joined. One whose roster
  names members who have since left cannot be bound and is skipped when a
  newer commit exists (`RoomRecoveryRuntime`, server-owned rooms only).
- Ember IDs are in the authority checkpoint, which every member's helper
  receives, and are not in the snapshot the room UI reads.

## Operating rules

- A room host only admits its own build. Every client release needs room hosts
  built from the same commit and its sidecar build hash in the supervisor
  configuration.
- Redeploys drain: no new rooms, existing rooms run until empty or a timeout.
  The unit uses `KillMode=mixed`, so systemd's SIGTERM reaches the supervisor
  only; room hosts are closed by the supervisor, not signalled.
- A status line from a room host is at most 128 KiB. The largest valid one (512
  Ember IDs, a 4096 byte invitation, details and games) is about 43 KB; the
  limits and their homes are tabled in server/roomhost/README.md.
