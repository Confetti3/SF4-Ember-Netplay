# Vendored crates

Crates here replace their crates.io release through `[patch.crates-io]` in
`rust/sf4-net/Cargo.toml`. Each one is first committed exactly as published
(`.gitattributes` keeps this folder byte-for-byte), and Ember's changes follow
in later commits: `git log -- rust/vendor/<crate>` lists the vendoring commit
first, and `git diff <vendoring commit> -- rust/vendor/<crate>` shows only
Ember's changes. The helper's CMake rule, the room service image and
dependabot all know about this folder; a build that copies `rust/sf4-net`
alone fails to resolve the patch.

## iroh 1.1.0

Source: `iroh-1.1.0.crate` from crates.io, sha256
`329552fad4e46b5ccb4439d5635216f6289eec2c46f3fde4bc732d762694b9e5`. Used under
the MIT licence (the crate is MIT OR Apache-2.0). The crate ships only
`LICENSE-BSD3` (for the parts derived from Tailscale), so `LICENSE-MIT` and
`LICENSE-APACHE` were added from the v1.1.0 tag of n0-computer/iroh. Modified
by SF4 Ember Netplay, 2026-11-23, 2026-11-25, 2026-12-11 and 2026-12-13; every change is
marked `Ember patch` in the files it touches (`src/net_report.rs`,
`src/endpoint.rs`, `src/endpoint/quic.rs`, `src/socket.rs`,
`src/socket/metrics.rs`, `src/socket/remote_map/remote_state.rs`,
`src/socket/remote_map/remote_state/path_watcher.rs`,
`src/socket/transports.rs`, `src/socket/transports/relay.rs` and
`src/socket/transports/relay/actor.rs` so far).

### How iroh picks the home relay

Each net report (every 20 to 26 s) starts QUIC address discovery probes against
the relays, keeps the latencies of the first 3 to answer, and picks the lowest,
keeping the current relay unless another is under two thirds of its latency.
On a network that blocks UDP, HTTPS probes measure the relays instead. Every
5 minutes, or after a major network change, the report runs in full mode.

### What the patch changes

1. **Every relay gets a probe.** Upstream probed the first 5 relays of the
   map, which iterates in URL order. With Ember's six relays,
   `usw1-1.relay.n0.iroh.link` sorted last: for players whose UDP works it
   never got a latency and could never be the home relay, so West Coast
   players who could not connect directly were relayed through Kansas (a
   NorCal-Seattle pair measured 142-175 ms).
2. **A full report keeps the switching rule.** The full report clears the
   previous report to plan its probes, and upstream lost the current relay
   with it, so it picked without the two-thirds rule. Two relays a few
   milliseconds apart (n0's and Ember's relay in one region) swapped the home
   relay every 5 minutes. `Reports::chosen` carries the relay across;
   a report in which no relay answered keeps it too.
3. **The stored probe connection is the home relay's.** Upstream keeps the
   connection of the first relay to answer a probe. Its address is read again
   only when it changes (a NAT rebinding), and then a report held that relay
   alone, which became the home relay with no comparison. The connection is
   now closed unless its relay is the one the report chose
   (`QadConns::keep_only`).
4. **One report without the home relay does not leave it** (2026-11-25).
   A report holds only the first 3 answers, so the home relay can be missing
   from it while it works. Players' 1.6.4 logs showed exactly that on most
   full reports: the home relay went to whichever relay had answered and came
   back one or two reports later, 20 to 50 s, every 5 minutes. The relay is
   now kept through one report that has answers but none from it
   (`ChosenRelay::unmeasured`) and left on the second such report in a row; a
   report in which no relay answered is not counted. Change 3 makes the next
   report probe every relay again, since it closes the stored connection to
   another relay. That report is the same race for the first 3 answers, so a
   home relay that loses it twice running is still left: the switching is
   rarer, not impossible. Having the probe round wait for the home relay's
   own answer would measure it every time; that is a larger change to
   `spawn_qad_probes`, not made here.

A relay that stopped working is therefore held for one report, 20 to 26 s,
before the home relay moves.

5. **Every relay's state can be watched** (2026-12-11).
   `Endpoint::home_relay_status` reports the home relay only, so the helper
   log could say nothing of the other relays an endpoint dials (a peer's
   home relay, to reach that peer), which carry relay paths too.
   `HomeRelayWatch` now also keeps the state of every relay that has an
   `ActiveRelayActor` (`watch_all`): each actor writes its own entry where it
   already wrote the home relay's, under a lock so two actors' updates do not
   lose one another, and removes it when it stops.
   `Endpoint::relay_statuses` returns it. The helper logs each relay going up
   or down from it. Nothing in iroh reads it.
6. **A relay send drops instead of waiting** (2026-12-11). Upstream's
   `RelaySender` waited for room in the 256-datagram channel to the relay
   actor (`PollSender::poll_reserve`), and the relay actor, finding one
   relay's 64-datagram queue full, stopped reading that channel until the
   queue had room. iroh's `UdpSender` already turns a waiting send into a
   drop for noq, so a QUIC connection's own driver never waited; but while
   one relay connection was stuck, the datagrams for every other relay were
   held behind it and then dropped at the full channel, and a
   `RemoteStateActor` sending to all of a peer's paths (`send_datagram`)
   waited with them, handling none of that peer's path events meanwhile.
   Now `RelaySender::send` uses `try_send` and the relay actor drops a
   datagram whose relay queue is full (`RelayActor::send_datagram`): either
   way the datagram is counted in the new `send_relay_dropped` metric and
   reported sent, as a full UDP socket buffer drops a packet, and QUIC
   recovers it like any loss. Nothing waits, so no waker is needed; the
   datagrams that go keep their order. The helper's per-minute endpoint
   line reports the count. What a relay can buffer is now its 64-datagram
   queue alone, where before about 320 could wait (the 256-datagram channel
   filled behind it), and that queue is shared by every peer and connection
   this endpoint reaches through that relay. If `relay_dropped` shows up in
   normal play, raise the per-relay queue (`start_active_relay`).
7. **A path's timers can be set** (2026-12-11). iroh's `Path` gives a path's
   statistics but not noq's per-path setters, and noq's `ClosedPath` was not
   re-exported. `Path::set_max_idle_timeout` and
   `Path::set_keep_alive_interval` now call noq's, and `ClosedPath` is
   exported from `iroh::endpoint`. The helper uses them on game connections
   only: their direct paths get a 3 s idle timeout and a 1 s keep-alive
   (iroh's default 15 s outlasts GGPO's 8 s), relay paths and every other
   connection keep iroh's settings. Nothing in iroh calls them.
8. **Holepunching rounds keep a minimum gap** (2026-12-11). A field log
   showed a game's direct path carrying 33 to 41 times the game's packets.
   `trigger_holepunching` skips the 5 s `HOLEPUNCH_ATTEMPTS_INTERVAL` when
   the remote advertises a candidate the last round did not have, but the
   last round kept only the addresses it probed, and a round probes no IPv6
   candidate from an IPv4 socket: a peer that advertised one looked new to
   every trigger, and each trigger started a round (REACH_OUT frames and
   probes to every candidate, cancelling the round before). The comparison
   also held the advertised addresses as given against stored canonical
   ones, so an IPv4-mapped candidate would have looked new too.
   `last_holepunch` now keeps every advertised candidate, canonical on both
   sides (`do_holepunching`), and new candidates start the next round no
   sooner than `HOLEPUNCH_MIN_GAP` (300 ms) after the last one, scheduled
   for the end of the gap (`HolepunchAttempt::next_round`): at most about
   three rounds a second, and a candidate that arrives just after a round is
   still probed well inside the helper's 2.5 s wait for a direct path. The
   first round to a peer is not held. The 100 ms retry
   after `Multipath` or `NotEnoughAddresses` stays: those fail before a
   round sends anything, and `holepunch_attempts` now counts only rounds
   that started, so the helper's per-minute count is the rounds sent.
9. **Retry each blocked path once per remote per round** (2026-12-13).
   A retry opens the path on every connection. If multiple connections
   run out of path IDs or remote CIDs, queuing the path for each failure
   multiplies work every round. `OpenPathRetries` deduplicates full tuples
   (iroh#4551) and keeps the first 333 ms deadline. `path_open_no_ids` and
   `path_open_no_cids` count blocked attempts by cause before deduplication.

Tests: `test_full_report_keeps_preferred_relay_hysteresis`,
`test_unmeasured_preferred_relay_is_left_on_the_second_report` and
`test_stored_qad_conn_only_to_preferred_relay` in `src/net_report.rs`, and
every test named `ember_patch_*` (so far
`ember_patch_all_relays_watch_keeps_non_home_relays` in
`src/socket/transports/relay/actor.rs` and
`ember_patch_full_relay_channel_drops_instead_of_waiting` in
`src/socket/transports/relay.rs`, and the holepunch and path retry tests in
`src/socket/remote_map/remote_state.rs`), run by the CTest test
`IrohPatchRust`; `iroh_is_the_vendored_copy` in `sf4-net` fails if Cargo.lock
stops using this copy. By hand, with the target directory outside the tree:

    cd rust/vendor/iroh
    CARGO_TARGET_DIR=<outside the checkout> cargo test --locked --features test-utils --lib -- net_report ember_patch

Dependabot ignores iroh (a bump would leave this patch unused), so it raises
no iroh pull requests: check iroh's releases and security advisories by hand
when touching the helper's dependencies.

iroh 1.5.0 has the same `MAX_RELAYS = 5` and the same preferred-relay code
(read in its published crate on 2026-11-23). When upgrading iroh: vendor the
new release unchanged in one commit, re-apply these changes if upstream has
not made them, and run both test suites.
