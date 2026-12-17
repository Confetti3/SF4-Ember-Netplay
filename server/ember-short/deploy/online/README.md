# Active Ember IDs

`GET /s/online` on the website is read only. A response looks like
`{"total":5,"usf4":3,"sfxt":2,"sfv":1}`. One ID in two games counts in
both games but only once in `total`. Website visits, unexpired credentials,
anonymous users and occupied public seats are not evidence of activity.

When enabled, the existing assignment check runs about every minute. A
successful check by a play-capable session, a signed room admission or a
non-offline Friends sync indicates a player is present. Authentication and
shared card lookups alone don't count. Friends may be on a different game's server: use the
reported game, not the server name. A new public game result from the room
host also counts both Ember IDs, even without linked accounts. Hosts repeat
untimed results, so only newly committed games between two successful room
polls qualify. The earlier poll is the conservative activity time. Initial
history, repeats, rollbacks and room seats do not refresh the count.
No game update or Discord link is needed.
An ID with no such activity for 135 seconds expires; offline play without
bridge traffic cannot be measured. The figures are a recent-activity estimate,
not a count of everyone with the program open.

Each production bridge replaces a private snapshot in `/run` at maintenance
time (about every 10 seconds). Format: `ember-online-v1 UNIX_SECONDS` then one
`GAME DIGEST` per distinct pair, LF terminated. The digest is a 128-bit
truncation of HMAC-SHA256 over `ember-online-v1`, NUL and the Ember ID, keyed
once per boot. Treat it as pseudonymous; keep these
files out of logs, backups and web roots. No names, room details, invitations
or account credentials are exported. The reader recomputes the union every
five seconds. Missing, malformed or stale (>35 s) input from **any** bridge
means HTTP 503, not a partial count or a zero. After restart or overflow,
each bridge withholds its snapshot for a full activity window. Empty fresh
inputs are valid after warm-up.

## Operator setup on the shared host

Install each game's **own** reviewed bridge build with count support. Keep
the existing database, service user, secrets and tenant configuration for
each game. Install the matching `ember-short` binary and website. Do not
enable the feed on staging. Configure the feed separately from regular site
upgrades, after all three production service users exist:

1. Create a dedicated system group `ember-online` with no login users. Install
   `ember-online.conf` as `/etc/tmpfiles.d/ember-online.conf` owned by root,
   mode 0644. Run `systemd-tmpfiles --create /etc/tmpfiles.d/ember-online.conf`.
2. Install `ember-online-key.service` under `/etc/systemd/system`. The three
   units below pull it in. It creates one root-only binary key in `/run`.
   Do not rotate it for just one bridge or share it with the web reader.
   Add this drop-in to each bridge unit, substituting the matching directory
   for **both** directory settings. Grant write access only to that directory.

   ```ini
   [Unit]
   Requires=ember-online-key.service
   After=ember-online-key.service

   [Service]
   LoadCredential=ember-online.key:/run/ember-online/count.key
   Environment=EMBER_ONLINE_DIR=/run/ember-online/usf4
   ReadWritePaths=/run/ember-online/usf4
   ```

   | Unit | Directory |
   | --- | --- |
   | `ember-bridge` | `/run/ember-online/usf4` |
   | `ember-bridge-sfv` | `/run/ember-online/sfv` |
   | `ember-bridge-sfxt` | `/run/ember-online/sfxt` |

3. For `ember-short` only, add `[Service]` with
   `Environment=EMBER_ONLINE_DIR=/run/ember-online` and
   `SupplementaryGroups=ember-online`. Do not grant access to bridge state
   directories. Install both updated nginx snippets together: `/s/online`
   uses a separate request budget and caches successful responses for five
   seconds. Check `nginx -t` before reloading.
4. Reload systemd, restart the updated services in the approved window and
   allow 135 seconds plus one publication interval. Check the group on each `players`
   file (`ember-online`, mode 0640), without printing file contents. Confirm
   `GET /s/online` returns only the four integers, a POST is refused, and
   the website displays the same numbers on every game page.

For rollback, restore the previous site first, remove only these drop-ins,
reload systemd and restart the affected services. No database migration is
part of the count. The runtime directories are temporary; remove their
tmpfiles configuration when retiring the feed.
