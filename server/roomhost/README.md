# sf4e-room-host on Linux

`sf4e-room-host` is the authority of one public room (docs/design/PUBLIC_ROOMS.md).
The ember-rooms supervisor starts one per room on the server, with the helper
`sf4-net` as its child. This file is the operator recipe for producing the
Linux pair the supervisor needs for one client release:

```
~/ember-rooms/builds/<build_id>/sf4e-room-host
~/ember-rooms/builds/<build_id>/sf4-net
```

which `server/ember-rooms/deploy/setup.sh` then installs (see
`server/ember-rooms/deploy/README.md`). Nothing here needs sudo.

## How the Linux host differs

The program is the same on both platforms except for the helper link
(`RoomHostHelper.hxx`): Windows starts `sf4-net` on a named pipe in a job
(`RoomHostHelperWindows.cxx`); Linux starts `sf4-net --stdio --bind-port <port>
--coordination-port <coordination_port>` with its stdin and stdout piped
(`RoomHostHelperPosix.cxx`, `src/platform/HelperClientPosix.cxx`). The frames on
the pipes are the Windows pipe's frames, and the helper stops when its stdin
closes, so it cannot outlive the room host. The checkpoint digests
(`src/common/CoordinationBytes.hxx`) use Windows CNG on Windows and the session
layer's portable SHA-256 elsewhere; both give the standard SHA-256 (checked
against the `abc` and two-block test vectors on both platforms).

## The build id

A room host admits only clients of its own build. The client presents
`sf4e::sidecarHash`: the lowercase SHA-256 hex of the `Sidecar.dll` it runs
(`GetHash` in `src/sf4e/sf4e.cxx`). The same value is in the release's build
receipt: `scripts/build-current.ps1` writes `build-provenance.json` with a
`binaries` list of `{ path, sha256 }` for every staged `.exe` and `.dll`, and
`scripts/package-team.ps1` copies that file into the package. Take the `sha256`
of the `Sidecar.dll` entry and lowercase it (Get-FileHash writes uppercase):

```powershell
((Get-Content build\current\build-provenance.json | ConvertFrom-Json).binaries |
    Where-Object path -eq 'Sidecar.dll').sha256.ToLowerInvariant()
```

`build\current` is the `buildDirectory` named in `build-target.json`; the same
file is in the package next to the binaries. (Checked against the v1.0.0
package's receipt: the entry's `path` is `Sidecar.dll`.) That string is
`<build_id>`: the folder name under `builds/` and the key in the supervisor's
`config.json`. The test fixture (`src/tests/public_room_host_test.cxx`) uses the
literal build id `public-room-host-test` instead, so a host built for the
fixture is configured with that.

## Build machine

A Linux box of the same distribution release as the server (the room host links
the C++ runtime statically and spdlog and fmt header-only, so it needs only the
server's glibc; `sf4-net` is a Rust binary with the same glibc requirement).
Debian or Ubuntu packages: `g++` (C++17), `nlohmann-json3-dev`, `libspdlog-dev`,
`libfmt-dev` (Debian's spdlog is built over the external fmt; both -dev
packages ship the `-inl.h` headers the header-only build compiles), and the
Rust toolchain pinned by `rust/sf4-net/rust-toolchain.toml` (rustup). Installing
the packages needs sudo on that machine; the server itself needs nothing
installed. Here that machine is the WSL Ubuntu on the build PC; the server has
no compiler load and too little memory to build the helper.

## Steps

All from the release commit, so the room host and the helper are the sources
the client was built from.

1. Archive the sources (`git archive` takes committed content only, so commit
   first; `-c core.autocrlf=false` keeps the shell script's line endings LF on
   a Windows checkout):

   ```
   git -c core.autocrlf=false archive --format=tar.gz -o room-host-src.tgz <commit> src rust server
   ```

2. On the build machine, unpack and build the room host:

   ```
   mkdir room-host && tar -xzf room-host-src.tgz -C room-host && cd room-host
   bash server/roomhost/build-linux.sh . ./sf4e-room-host
   ```

   `build-linux.sh [<source root>] [<output>]` compiles the same source list as
   the `sf4e-room-host` CMake target (the room host files, the session server,
   the Iroh room, the room model and the common pieces they use) with
   `g++ -std=c++17 -O2`, in parallel, and links the C++ runtime statically.
   About 25 s on 20 cores. `ldd ./sf4e-room-host` should list only libc.

   `bash server/roomhost/test-linux.sh .` builds and runs the helper client pipe test
   (about 30 s, most of it waiting out a 15 s write deadline).

3. Build the helper from the same tree (its path dependencies `server/ember` and
   `server/ember-short` are in the archive):

   ```
   (cd rust/sf4-net && cargo build --profile server --locked)
   ```

   The binary is `rust/sf4-net/target/server/sf4-net` (or under
   `$CARGO_TARGET_DIR`). About 1.5 min on 20 cores from a warm registry.

4. Stage the pair on the server under the build id and install it:

   ```
   ssh vps "mkdir -p ~/ember-rooms/builds/<build_id>"
   scp ./sf4e-room-host rust/sf4-net/target/server/sf4-net vps:~/ember-rooms/builds/<build_id>/
   ssh -t vps "sudo bash ~/ember-rooms/setup.sh"
   ```

   setup.sh checks both files are ELF binaries, copies them to
   `/usr/local/lib/ember-rooms/builds/<build_id>/`, adds the `builds` entry to
   `/etc/ember-rooms/config.json` and restarts the supervisor (which drains
   first; see the deploy README).

## A room host for another game

The room host judges picks by the game catalog it links (`ember::Catalog()`,
`src/common/GameCatalog.hxx`). This build links SF4's (`[catalog]` and
`[selection]` in `sources.txt`) and SF4's `PrepareCatalog` (`[host_catalog]`),
which takes only rooms whose configuration line names no `game` or `"usf4"`;
another game's room closes at once with `other_game`. A game whose catalog is
data builds the same host with its own catalog in place of those three groups:
`CATALOG_SOURCES="<absolute paths>"` (and the include folders in `CXXFLAGS`)
for `build-linux.sh`. SFV Ember's is `scripts/build-room-host-linux.sh` in the
sfv-ember repository (its docs/design/EMBER_LIBRARY.md section 24), which
embeds the pick space the game exported and refuses, before the room opens, a
configuration whose `build_id` or `game` is not that pick space's.

Beside `PrepareCatalog` each host defines `CatalogFaces`, which fighter its
status line's `details.fighters` lists for each member: SF4's lists each
member's profile main; SFV's lists the pick a member shared in the room, else
none (255), as SFV Ember's room shows its members (section 28 there).

## Checking a host by hand

The supervisor's child protocol is one JSON line on stdin and status lines on
stdout (`server/ember-rooms/README.md`, "Child protocol"). To run a host without
the supervisor, start it with stdin and stdout piped, write the configuration
line, keep stdin open, and read `hosted` (about 1 s after start on the VPS). Its
`invitation` is what a client joins with; closing stdin closes the room, and the
host exits 0 within about half a second with its helper gone. The fixture's
`--remote <invitation>` mode joins such a host from Windows with two clients
(the host must be configured with the fixture's room id, bridge id, build id,
ticket key and kid, and creator; the fixture's header lists them).

## Status line limits

The room host, the supervisor and the bridge each bound the status line on
their own, so the numbers are written out in each and must agree. The
supervisor's test `the_limits_agree_with_the_room_host_and_the_bridge`
(`server/ember-rooms/src/protocol.rs`) reads the other definitions and fails
when one drifts; the room host's own side is `static_assert`s in
`RoomHostStatus.hxx` and the `RoomHostConfig` test.

| Limit | Value | Where |
| --- | --- | --- |
| Bans a room keeps for its lifetime | 512 | `room::MaximumKickedAccounts` (`src/session/RoomModel.hxx`), `MAX_ROOM_BANS` in `server/ember-rooms/src/protocol.rs` and in `server/ember/protocol/src/rooms.rs` (which the helper and the bridge use) |
| Won games a status carries | 32 | `MaximumWonGames` (`src/common/SkillBadge.hxx`) |
| Accounts a room is told are silenced | 128, of at most 64 bytes each | `MaximumSilencedAccounts` and `MaximumSilencedAccountBytes` (`RoomHost.hxx`), `MAX_SILENCED` and `MAX_SILENCED_ACCOUNT_BYTES` in `server/ember-rooms/src/protocol.rs`, `MAX_SILENCED` in `server/ember/protocol/src/rooms/mod.rs` |
| Waiting players a listing names | 8 | `room::MaximumWaiting` (`src/session/RoomTypes.hxx`, asserted in `RoomHostStatus.hxx`), `MAX_WAITING` in `server/ember/protocol/src/rooms/mod.rs` (a test in `server/ember/protocol/tests/room_quick_join.rs` reads the assert) |
| A status line, as the supervisor reads it | 128 KiB | `MAX_LINE_BYTES` (protocol.rs), `SupervisorLineBytes` (`RoomHostStatus.hxx`); a longer line is a protocol error and the child is killed |
| A status line, as the room host writes it | 60 000 bytes | `MaximumStatusLineBytes` (`RoomHostStatus.hxx`); the host ends the room with `status_too_large` rather than write a longer one |
| The `details` object | 2048 bytes as written | `MAX_DETAILS_BYTES` (protocol.rs), `SupervisorDetailsBytes` (`RoomHostStatus.hxx`), `MAX_DETAILS_REPORT` (`server/ember/bridge/src/routes/rooms/supervisor.rs`); a larger one is dropped and the room stays up |
| The `games` array | 8192 bytes as written (6144 before 1.6.0; a 1.6.0 room host keeps its report within 6144, dropping its oldest games) | `MAX_GAMES_BYTES` (protocol.rs), `SupervisorGamesBytes` (`RoomHostStatus.hxx`), `MAX_GAMES_REPORT` (bridge); a larger one is dropped the same way |

The largest valid line: 512 Ember IDs of 57 bytes (60 with quotes and a comma,
30 720 bytes), an invitation of at most 4096 bytes (`MAX_INVITATION`), the
largest details and the largest games (32 games of two Ember IDs, the table,
the generation, the game's place in its battle and two fighters, at most 213
bytes each, 6 849 bytes), and about 100 bytes for the rest: about 44 KB. That
is under the host's 60 000 bytes, which is under the supervisor's 128 KiB, so a
sound host is never killed for its line.

### Deploy order for 1.6.0

The 1.6.0 room host writes each won game's place in its battle (`game`) and its
two fighters (`fighters`, docs/design/FIGHTER_LEVELS.md), so a busy room's
games can pass the 6144 bytes a supervisor before 1.6.0 passes on. A supervisor
with that limit drops the whole array while it is that large, so the room host
keeps its report within it: it drops its oldest games until the array fits
`MaximumWonGamesBytes` (6144, `src/common/SkillBadge.hxx`), and the bridge has
counted those already (it counts a game the first time a report carries it).
The supervisor upgrade raises the limit to 8192 and is recommended for
headroom, but it may come before or after the 1.6.0 room host is staged. The
bridge must be upgraded before clients that send a room's `area` (the
`room_area` capability decides that). Older room
hosts keep working under the new limits: their games are smaller and read as
before.
