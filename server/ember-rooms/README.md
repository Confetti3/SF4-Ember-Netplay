# ember-rooms

Public room supervisor for SF4 Ember Netplay. The bridge asks it, over
loopback HTTP with a shared secret, to start, list and close public rooms.
Each room is one `sf4e-room-host` child process. The contract is in
`docs/design/PUBLIC_ROOMS.md`.

```
ember-rooms <config.json>
```

## Configuration

```json
{
  "bind": "127.0.0.1:47830",
  "secret_file": "/etc/ember-rooms/secret",
  "max_rooms": 8,
  "port_range": [45800, 45899],
  "empty_close_secs": 120,
  "drain_secs": 600,
  "builds": {
    "<build_id>": {
      "room_host": "/usr/local/lib/ember-rooms/<build_id>/sf4e-room-host",
      "helper": "/usr/local/lib/ember-rooms/<build_id>/sf4-net",
      "game": "usf4"
    }
  },
  "families": {
    "<family>": {
      "room_host": "/usr/local/lib/ember-rooms/<folder>/sfxte-room-host",
      "helper": "/usr/local/lib/ember-rooms/<folder>/sf4-net",
      "game": "sfxt"
    }
  }
}
```

Only `secret_file` is required; the values above are the defaults. The
supervisor refuses to start if `bind` is not a loopback address, the secret
(trailing whitespace trimmed) is under 32 bytes, the port range is not two
different ports from 1024 up with the lowest first, `max_rooms` is not 1 to 1024,
a build id is not 1 to 128 printable ASCII characters, or a build's `game` is
not a known game. Unknown keys are errors. Zero builds is allowed.

A build's `game` is the game its room host is for: `usf4` (SF4 Ember, the
default when absent) or `sfv` (SFV Ember). A build id may hold slashes, as
SFV Ember's do (`sfv-ember/13173604/0.2/8dafe602f7615d90`). `deploy/setup.sh`
does not handle either yet: it stages a build only from a folder whose name
has no slash, and it writes each staged build's entry as `room_host` and
`helper` alone, which drops a `game` set by hand.

A family's build serves every build id `<family>/<fingerprint>` whose
fingerprint holds no slash, for a release whose ids vary with each player's
installed game: SFxT Ember's ids are `sfxt/<version>/<hash>`, its family
`sfxt/<version>`. A build of the id itself comes first. A family is named
without a trailing slash, in 1 to 127 printable ASCII characters. A `builds`
key that ends in a slash (`sfxt/<version>/`, as `server/sfxt-bridge/setup.sh`
writes it) is still read as that family; written both ways, the family is an
error. `GET /limits` lists a family in `builds` as the prefix it serves,
`<family>/`.

## HTTP

Every route except `/health` needs `Authorization: Bearer <secret>`, compared
in constant time. Refusals are JSON `{ "reason": "..." }`.

| Route | Answer |
|---|---|
| `POST /rooms` `{ room_id, name, capacity, build_id, creator, bridge_id, ticket_key, ticket_kid, own_delay?, game? }` (`own_delay` only when true; `game` is `usf4` when absent) | 201 `{ invitation, region }` once the host reports `hosted` |
| | 409 `room_limit` (room limit, no free port, or draining) |
| | 409 `unsupported_build` (no such build, or `game` is not the build's), 409 `exists`, 400 `invalid_request` (names the `field`) |
| | 502 `host_failed` (the host exited, broke the protocol or took over 30 s) |
| `GET /rooms` | 200 `[{ room_id, members, capacity, tables_playing, invitation, banned, opened, details? }]` |
| `DELETE /rooms/{room_id}` | 204 once the host has been asked to close, or 404 |
| `PUT /rooms/{room_id}/silenced` `{ accounts }` | 204 once the set is the host's to read; 404 `room_not_found` for a room that is not listed (not hosted yet, closing or gone); 400 `invalid_request` |
| `GET /limits` | 200 `{ max_rooms, port_range, builds, build_games?, rooms, reloads, bind, secret_file, empty_close_secs, drain_secs }` (`build_games` maps each build that is not for `usf4` to its game, and is left out when there is none) |
| `GET /health` | `ok` |

`opened` is false until the host has reported a status with at least one member
and true from then on, even after the room empties; `members` is the latest
count. The bridge reads it so a member who came and went between two polls still
opens the room. `details` is the host's latest `details` object, passed on as it
came; it is left out when the host sent none or sent one that is not a JSON
object or is over 2 KB.

`room_id` is 32 hex characters (compared case-insensitively), `name` 1 to 64
bytes on one line, `capacity` 2 to 16. A room holds two UDP ports, the two lowest in
`port_range` that no room holds and nothing else on the machine has bound
(not necessarily adjacent), and gets `room_limit` when fewer than two are free.

## Child protocol

This is the interface `sf4e-room-host` implements.

The supervisor starts `room_host` with no arguments, stdin and stdout piped
and stderr inherited. It writes one line of JSON to stdin and keeps the pipe
open:

```json
{ "room_id": "...", "name": "...", "capacity": 8, "build_id": "...",
  "creator": "...", "bridge_id": "...", "ticket_key": "...",
  "ticket_kid": "...", "helper": "/path/to/sf4-net", "port": 45800,
  "coordination_port": 45801 }
```

`port` is the primary endpoint port and `coordination_port` the second UDP
port the room needs.

A room whose fighters each play at their own input delay also carries
`"own_delay": true`, only for such a room: a child reads an absent key as the
shared delay. A room of a game other than `usf4` carries `"game"` (for
example `"game": "sfv"`) the same way; an SF4 room's line has no such key.

The child writes one JSON object per line to stdout:

- `{ "type": "hosted", "invitation": "...", "region": "..." }`, once, first.
- `{ "type": "status", "members": 0, "tables_playing": 0, "invitation": "...",
  "banned": ["emb_..."], "details": { ... } }` whenever something changes. The
  invitation changes as it renews, so every status carries the current one.
  `details` is optional: `{ "name", "capacity", "locked", "host_name",
  "fighters", "set_format", "rotation", "room_type", "creator_in", "own_delay", "wired_only", "pairs" }` as the room
  host sees its room (`own_delay`, `wired_only` and `pairs` are there only when true). The
  supervisor does not interpret it. A JSON object of at most 2 KB (unknown keys
  included) goes to the bridge in `GET /rooms`; anything else (another type, a
  larger object, one nested more than 8 levels deep, even past the JSON
  parser's own limit) is dropped, never an error. It must still be well-formed
  JSON: the line is one JSON object, and a syntax error anywhere in it
  (`details` included) or a member named twice is a protocol error.
- `{ "type": "closed", "reason": "..." }`, optionally, before exiting on its
  own. The room leaves the list at once and the child's stdin is closed, so
  it has the same 10 s to finish. `sf4e-room-host` says it when its last
  member leaves on purpose (`last_member_left`) or its room model closes the
  room; a member who dropped leaves the room to `empty_close_secs`.

After the configuration line the supervisor writes one more kind of line to
the child's stdin, whenever the bridge sends `PUT /rooms/{room_id}/silenced`:

```json
{ "type": "silenced", "accounts": ["emb1_...", "emb1_..."] }
```

It is every account the bridge has silenced among those it admitted to the
room (at most 128 accounts of at most 64 printable bytes each), and it
replaces the set before: the room takes no chat from them. Only the newest
set is kept for a child that is slow to read. A child that does not take the
line within the 10 s a close is given is killed. A room host from before this
line ignores it, as it ignores any line after the first.

Closing the child's stdin means "close the room and exit". A child that has
not exited 10 s after that is killed. A child that exits for any reason is
reaped, both its ports are freed and its room is removed.

A line over 128 KiB, a line that is not a known JSON shape, a `status` before
`hosted`, an empty invitation and a `status` listing more than 512 banned
accounts are protocol errors; the child is killed. 512 is a room's lifetime
cap on bans (bans are never evicted; the room closes at the cap), and a
status carrying 512 of them and a full-size invitation is about 35 KB.
Objects with an unknown `type` and blank lines are ignored.

## Lifecycle

- A room is closed once its latest status has had `members == 0` for
  `empty_close_secs` without a break. For a room nobody has entered, the time
  runs from `hosted`.
- A host that has not said `hosted` in 30 s is killed.
- On SIGHUP the supervisor re-reads its configuration and applies
  `max_rooms`, `port_range` and `builds` without touching running rooms; the
  other settings wait for a restart, and a file that does not validate
  changes nothing.
- On SIGTERM (Ctrl-C on Windows) the supervisor drains: it refuses new rooms,
  keeps serving the API, waits until every room is gone or `drain_secs` has
  passed, closes the rest and exits 0.
- It logs one line per room start and stop to stderr (room id, ports, build,
  exit status, reason). It never logs the secret or invitations.

## Tests

`cargo test` builds `fake_room_host`, a stand-in child that behaves by room
name (see its doc comment), and drives the router with real processes. The
`test-fake-host` feature gates it; the crate lists itself as a dev-dependency
with that feature so plain `cargo test` finds it. A release build does not
contain it.
