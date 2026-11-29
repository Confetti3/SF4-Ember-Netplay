# Deploying the room supervisor

These notes cover running `ember-rooms` on the VPS (`ssh vps`) from staged
binaries. The same service as a container, with the room host and helper
built into the image, is in [../docker/README.md](../docker/README.md). What
the supervisor does and its API are in `../README.md` and
`docs/design/PUBLIC_ROOMS.md`. What a room costs, how many rooms a server
size holds and hosting options are in
`docs/development/PUBLIC_ROOM_HOSTING.md`.

## What runs where

- `ember-rooms` is one systemd service, user `ember-rooms`, listening on
  `127.0.0.1:47830`. Only the bridge talks to it, with a shared secret. It is
  not behind nginx and nothing in nginx changes.
- For every public room it starts two child processes: `sf4e-room-host` and
  its helper `sf4-net`. They open UDP sockets to the Internet, so players
  connect to them directly (iroh QUIC) and nothing passes through nginx.
- Files on the server:

| Path | What |
|---|---|
| `/usr/local/lib/ember-rooms/ember-rooms` | the supervisor binary |
| `/usr/local/lib/ember-rooms/builds/<build_id>/` | `sf4e-room-host` and `sf4-net` for one game release |
| `/etc/ember-rooms/config.json` | settings, including the `builds` map |
| `/etc/ember-rooms/supervisor.secret` | shared secret, `0640 root:ember-rooms` |
| `/var/lib/ember-rooms/` | state for the room hosts |
| `/etc/systemd/system/ember-rooms.service` | the unit |

The unit allows 4500 MB of memory, 1 GB of swap and 2048 tasks for the
supervisor and all rooms together, and the example config starts at
`max_rooms` 10. A room of 4 members (room host plus helper) measured about
29 MB and 8 tasks on 2026-10-31, and about 3% of a vCPU on the VPS. The bridge
and the short-link service have their own unit limits, so a full room
supervisor cannot starve them. Budget `MemoryMax` at 40 MB per room and check
`systemctl status ember-rooms` before raising `max_rooms`. setup.sh warns when
`MemoryMax` or `TasksMax` looks too small for `max_rooms`. Sizing and the
VPS target: `docs/development/PUBLIC_ROOM_CAPACITY_2026-10-31.md`.

To change the room limit on an installed server, stage this folder and run
setup.sh with `--max-rooms`. It refuses a limit the port range cannot hold
(two ports per room). With an unchanged supervisor binary it reloads, so the
running rooms are not touched, and it puts the old config back if the reload
does not take:

```
ssh -t vps "sudo bash ~/ember-rooms/setup.sh --max-rooms 30"
```

## Staging layout

As with the bridge, you copy files into your home folder and run a script with
sudo. Put everything from this `deploy` folder in `~/ember-rooms/`, plus:

```
~/ember-rooms/bin/ember-rooms                       Linux build of the supervisor
~/ember-rooms/builds/<build_id>/sf4e-room-host      Linux build, same commit as the release
~/ember-rooms/builds/<build_id>/sf4-net             Linux build, same commit as the release
```

`<build_id>` is the sidecar build hash of the client release. The folder name
is used as the key in `config.json`, so it must match the hash exactly
(letters, digits, dots, dashes and underscores only).

## First install

```
ssh -t vps "sudo bash ~/ember-rooms/setup.sh"
```

It creates the user, directories and secret, installs the binary and any
staged builds, creates `config.json` from `config.example.json` if there is
none, opens the UDP port range in ufw if ufw is active, installs and starts the
service and checks `/health`. It never overwrites an existing `config.json`
or secret. With no builds staged the service runs but refuses every room as
`unsupported_build`.

If the install, the restart or the health check fails, setup.sh puts back the
supervisor binary, unit and `config.json` it had saved before replacing them,
removes the builds this run added, restarts the previous service and checks
`/health` again. It then exits with an error saying whether the previous
installation came back. On a first install there is nothing to restore, so it
stops the service and removes what it added. `test-setup.sh` in this folder
runs these paths against a mocked server (no root, no systemd): `bash
test-setup.sh`.

Then connect the bridge, once the bridge build that supports public rooms is
installed:

```
ssh -t vps "sudo bash ~/ember-rooms/connect-bridge.sh"
```

That runs the bridge's backup, sets `rooms.supervisor_url` to
`http://127.0.0.1:47830` in `bridge.json` (every other key of the `rooms`
block is kept, and a block without `door` is refused), stores the supervisor
secret through `set-integration-secret.sh rooms` (read from the secret file,
so you never copy it) and restarts the bridge. It undoes the config change if
the bridge does not come back. Running it again when everything is in place
does nothing. A bridge that already uses another supervisor, such as the room
pool on `:47840`, is left alone unless you add `--replace-supervisor`.

A `bridge.json` with no `rooms` block yet needs your choice of door, and the
script stops before changing anything without one:

```
ssh -t vps "sudo bash ~/ember-rooms/connect-bridge.sh --door open"
```

`--door open` writes `rooms.door: null`, which lets every player in (for
players whose builds cannot show the code of conduct or a case);
`--door checked` writes `rooms.door: {}`, the code of conduct and case checks
and an account: a Steam account the game proved, or a Discord account 7 days
old (a bridge that connects no Discord gets `{"discord_min_age_days": null}`,
a Steam account alone). An existing block keeps its door, and a `--door` that
says otherwise is refused. `test-connect-bridge.sh` in this folder runs these
paths against a mocked server: `bash test-connect-bridge.sh`.

What an existing `rooms.door: {}` asks changed when the bridge learned Steam
proof (docs/design/STEAM_PROOF.md): it used to take a Discord account alone,
and now also lets in a player whose game proved their Steam account, with no
Discord account; and `{"discord_min_age_days": null}`, which used to ask for
no account, now asks for a Steam account. To keep asking for Discord alone, set
`"door": {"steam": false}`; for Steam alone, `"door": {"discord_min_age_days":
null}`; for the code of conduct alone, both. A bridge whose door takes a Steam
account lists `steam.proof`, and a game that knows Steam proof sends its
ticket there by itself.

Two things to weigh when moving to it:

- A game build from before Steam proof does not know `account_required`. With
  the default door, a player of such a build who has no Discord account sees
  the game's general "not allowed" text instead of being told to connect one.
  Keep `"steam": false` while such builds are served, or accept that.
- A bridge binary from before Steam proof does not start on a `bridge.json`
  whose door has a `steam` key. Take the key out before going back to one.

Example `builds` entry, which setup.sh writes for you:

```json
"builds": {
  "<build_id>": {
    "room_host": "/usr/local/lib/ember-rooms/builds/<build_id>/sf4e-room-host",
    "helper": "/usr/local/lib/ember-rooms/builds/<build_id>/sf4-net"
  }
}
```

## Every client release needs its own room hosts

A room host only admits clients of its own build. For each client release,
build `sf4e-room-host` and `sf4-net` from the same commit as that release and
add them under the release's build hash. Keep the old release's build until
its players have moved on.

To add a build, stage `~/ember-rooms/builds/<build_id>/` and run setup.sh
again. It copies the files, adds the `builds` entry and reloads the service
(see Reloading and restarting).
Existing builds stay as they are: a build id names one exact pair of binaries,
so if the staged files for an installed id differ from the installed ones,
setup.sh refuses before changing anything (running rooms use those files).
Stage changed binaries under a new build id.

To remove an old build, delete its folder from `~/ember-rooms/builds/` and run:

```
ssh -t vps "sudo bash ~/ember-rooms/setup.sh --prune"
```

Without `--prune`, setup.sh keeps builds that are no longer staged. Rooms of a
removed build keep running until they are empty; new rooms for that build are
refused as `unsupported_build`.

## Reloading and restarting

`systemctl reload ember-rooms` sends SIGHUP: the supervisor re-reads
`config.json` and applies `max_rooms`, `port_range` and `builds` at once.
Running rooms keep their ports and binaries, and a lower `max_rooms` closes no
room; it only refuses new ones until fewer run. A file that does not parse or
validate is logged and changes nothing. `GET /limits` shows what is in force
and counts the reloads. `bind`, `secret_file`, `empty_close_secs` and
`drain_secs` still need a restart.

setup.sh reloads by itself when that is enough: the staged supervisor binary
is the one installed, the running supervisor answers `GET /limits`, those four
settings match what it runs with, and the unit changed at most in its comments,
`ExecReload` and its resource limits (which it sets on the running service with
`systemctl set-property --runtime`). Anything else, or `--restart`, restarts.
It prints `apply: reload` or `apply: restart, because ...` before it does.

A supervisor older than the reload support (before 2026-10-06) ends on SIGHUP,
so never run `systemctl reload` against one; setup.sh only reloads a
supervisor that answers `GET /limits`.

A restart drains: SIGTERM stops new rooms,
existing rooms run until they are empty or `drain_secs` (600) has passed, then
the rest are closed and the service exits. The unit waits up to 660 seconds for
that, so `systemctl restart ember-rooms` and setup.sh can take up to eleven
minutes when rooms are busy. During the drain the supervisor refuses new
rooms. Restart when the rooms are quiet.

The unit uses `KillMode=mixed`: systemd sends the SIGTERM to the supervisor
only, so the room hosts keep running while it drains. Only if the unit is
still running at `TimeoutStopSec` does SIGKILL go to everything left in it.

```
ssh -t vps "sudo systemctl restart ember-rooms"
```

If you change `drain_secs`, change `TimeoutStopSec` in the unit to stay above
it by about a minute.

## Logs and checks

```
ssh -t vps "sudo journalctl -u ember-rooms -f"
ssh vps "curl -fsS http://127.0.0.1:47830/health"
```

The supervisor logs one line per room start and stop. Room host and helper
output goes to the same journal. Neither logs the secret or invitations.

## Closing idle lone rooms

A host who opens a public room and walks away holds a slot until they leave.
`idle-close.py` closes a room that has had at most one member and no table
playing for 15 minutes in a row; a second member or a match starting resets
the clock. Rooms with two or more people are never closed by it, and empty
rooms are left to `empty_close_secs`. It runs from `ember-rooms-idle.timer`
every 30 seconds as a throwaway user that only gets the config and the
secret, and closes rooms through `DELETE /rooms/<id>` like the bridge does.

```
ssh -t vps "sudo bash ~/ember-rooms/install-idle-close.sh"
ssh -t vps "sudo python3 ~/ember-rooms/idle-close.py --dry-run"
ssh -t vps "sudo journalctl -u ember-rooms-idle"
```

The first installs it (run it again after changing the script or units), the
second lists the quiet rooms and how long each has been quiet without closing
anything, and the third shows one line per closed room. To change the 15
minutes, edit `--idle-minutes` in `ember-rooms-idle.service` and install
again. To stop it: `sudo systemctl disable --now ember-rooms-idle.timer`.

## Firewall

Each room uses two UDP ports from `port_range` (45800 to 45899 by default),
so the default range holds 50 rooms; widen it before `max_rooms` goes past 50. setup.sh opens the
range in ufw only if ufw is active, and says so if it is not. If the hosting
provider has its own firewall in front of the machine, open the same UDP range
there; setup.sh cannot see or change that. If you change `port_range`, run
setup.sh again to add the new rule, and remove the old rule by hand
(`sudo ufw status numbered`, then `sudo ufw delete N`).
