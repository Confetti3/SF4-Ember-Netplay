#!/usr/bin/env bash
# SFV Ember's own bridge and database on the VPS (docs/design/SFV_BRIDGE.md):
# a third instance of the Ember bridge, ember-bridge-sfv, at
# https://sfv-bridge.embernetplay.link on 127.0.0.1:47822, beside SF4 Ember's
# production bridge (ember-bridge, 47820) and the staging bridge (47821). It
# shares the room pool with SF4's bridge (each bridge reconciles only the
# rooms it created) and never opens, writes or restarts anything of SF4's:
# it reads SF4's bridge.json (the rooms block with its door, and Discord's
# server, moderator and supporter roles), integrations.json (the Discord
# client secret and bot token) and a read-only snapshot of its database
# (SFV's ratings), and every phase checks at the end that SF4's bridge files
# and its running process are as they were.
#
# Run each phase with sudo, from your own account, after stage.sh has put this
# folder at ~/ember-sfv-bridge:
#
#   sudo bash ~/ember-sfv-bridge/upgrade.sh bridge   install or upgrade ember-bridge-sfv (its own account,
#                                                    state, backups, units and nginx site) with SF4's
#                                                    settings: the room pool and its door, Discord sign-in,
#                                                    moderators and supporter marks. An installed one is
#                                                    first backed up and the new binary tried on a copy
#   sudo bash ~/ember-sfv-bridge/upgrade.sh import   once, before players use it: copy SFV's ratings,
#                                                    sittings and ranking choices from a read-only
#                                                    snapshot of SF4's database into SFV's
#   sudo bash ~/ember-sfv-bridge/upgrade.sh site     embernetplay.link: /rooms-sfv.json, /rankings-sfv.json
#                                                    and SFV match links from SFV's bridge
#   sudo bash ~/ember-sfv-bridge/upgrade.sh rooms    the staged SFV room build (room-build/) added to the
#                                                    VPS room supervisor: a reload, no room touched;
#                                                    earlier SFV builds stay for older SFV Ember
#   sudo bash ~/ember-sfv-bridge/upgrade.sh check    read-only: both bridges, the listings, SF4 untouched
#
#   sudo bash ~/ember-sfv-bridge/upgrade.sh rollback-site     the site as it was before the site phase
#   sudo bash ~/ember-sfv-bridge/upgrade.sh rollback-bridge   SFV's bridge stopped, disabled and its site
#                                                    removed; its state and backups stay
#   sudo bash ~/ember-sfv-bridge/upgrade.sh rollback-rooms    the staged SFV room build out of the supervisor
#   sudo bash ~/ember-sfv-bridge/upgrade.sh rollback-upgrade <stamp>
#                                                    the SFV bridge from before the bridge phase that
#                                                    upgraded it, with that phase's backup (the phase
#                                                    prints the command); SFV's writes since are lost
#
# Before the bridge phase: a DNS A record sfv-bridge.embernetplay.link ->
# this VPS (the *.embernetplay.link certificate already covers the name).
# After it: the Discord application's OAuth2 redirects get
# https://sfv-bridge.embernetplay.link/v1/discord/callback (sign-in and /mod).
# Order: bridge, import, site, then rooms for each SFV Ember release whose room
# build is new (its data/pick-space.json "build"). SFV Ember builds that name
# the new origin go out after that; until then SFV players keep using SF4's
# bridge. Never run ~/ember-rooms/setup.sh --prune: it stages only SF4's room
# hosts and would drop every SFV build.
set -euo pipefail
[ "$(id -u)" -eq 0 ] || { echo "Run with sudo." >&2; exit 1; }
OPS=$(getent passwd "${SUDO_USER:?run with sudo from your own account}" | cut -d: -f6)
STAGE=$OPS/ember-sfv-bridge
OPERATOR=$OPS/ember-bridge-sfv
NAME=ember-bridge-sfv
LIB=/usr/local/lib/$NAME
STATE=/var/lib/$NAME
BACKUPS=/var/backups/$NAME
HOST=sfv-bridge.embernetplay.link
LOCAL=http://127.0.0.1:47822
SITE=/etc/nginx/sites-available/$HOST
SITE_ENABLED=/etc/nginx/sites-enabled/$HOST
NOTES=/var/lib/ember-sfv-bridge
SF4_LIB=/usr/local/lib/ember-bridge
SF4_STATE=/var/lib/ember-bridge
SF4_SITE=/etc/nginx/sites-available/bridge.embernetplay.link
SF4_LOCAL=http://127.0.0.1:47820
ROOMS_SECRET=/etc/ember-rooms/supervisor.secret
SHORT=$OPS/ember-short
SHORT_SNIPPET=/etc/nginx/snippets/ember-short.conf
ROOMS_LIB=/usr/local/lib/ember-rooms
ROOMS_CONFIG=/etc/ember-rooms/config.json
PULL_LOCK=/var/lib/ember-build-pull/lock

sha() { sha256sum "$1" | cut -d' ' -f1; }
staged() { awk -v f="$1" '$2 == f || $2 == "*" f { print $1 }' "$STAGE/SHA256SUMS"; }
short() { echo "$1" | cut -c1-8; }
fail() { echo "$*" >&2; exit 1; }
install -d -o root -g root -m 0700 "$NOTES"

check_stage() {
    local f want
    [ -s "$STAGE/SHA256SUMS" ] || fail "$STAGE/SHA256SUMS is missing (stage.sh writes it)."
    while read -r want f; do
        f=${f#\*}
        [ -f "$STAGE/$f" ] && [ "$(sha "$STAGE/$f")" = "$want" ] ||
            fail "$STAGE/$f is missing or not the file SHA256SUMS names."
    done < "$STAGE/SHA256SUMS"
}

# SF4's production bridge as this script must leave it: its binary, its
# configuration, secrets and site, and the process that runs it (a restart
# would change the main PID). The database is left out: the running bridge
# writes it all the time.
sf4_fingerprint() {
    local f
    for f in "$SF4_LIB/ember-bridge" "$SF4_STATE/bridge.json" "$SF4_STATE/bridge-secrets.json" \
        "$SF4_STATE/integrations.json" "$SF4_SITE"; do
        if [ -e "$f" ]; then echo "$(sha "$f") $f"; else echo "absent $f"; fi
    done
    echo "pid $(systemctl show -p MainPID --value ember-bridge)"
}
SF4_BEFORE=
sf4_hold() {
    SF4_BEFORE=$(sf4_fingerprint)
    systemctl is-active --quiet ember-bridge || fail "SF4's bridge (ember-bridge) is not running; nothing done."
}
sf4_unchanged() {
    local now
    now=$(sf4_fingerprint)
    if [ "$now" != "$SF4_BEFORE" ]; then
        echo "SF4's bridge changed during this phase (it should not have):" >&2
        diff <(echo "$SF4_BEFORE") <(echo "$now") >&2 || :
        exit 1
    fi
    echo "SF4's bridge: binary $(short "$(sha "$SF4_LIB/ember-bridge")"), configuration, site and process unchanged."
}

sfv_id() {
    sudo -u "$NAME" python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["bridge_id"])' "$STATE/bridge.json"
}
wait_sfv() {
    local i
    for i in $(seq 1 15); do
        curl -fsS --max-time 3 "$LOCAL/.well-known/ember-bridge.json" >/dev/null 2>&1 && return 0
        sleep 1
    done
    fail "SFV's bridge does not answer on $LOCAL: journalctl -u $NAME"
}

# SFV's tenants file: the staged one with SF4's settings laid in, the one
# place SFV's bridge takes them from. setup.sh lays it over bridge.json with
# the new binary (config/deployed.rs `lay_over`), which refuses it before
# anything moves if the bridge would not load it. From SF4's bridge.json: the
# rooms block (supervisor, badges, developers, the door), as SFV's game, and
# Discord's server, supporter role and moderator roles, so both bridges have
# the same moderators and marks; null where SF4's bridge has none, which turns
# SFV's off as well. SFV's game is sfv, and its friends are off: SFV players
# keep their friends on SF4's bridge, and SFV's cards show the friend code
# each saved there (docs/design/PROFILE.md, "The friend code on a card").
# Prints the file.
sfv_tenants() {
    python3 - "$STAGE/bridge-deploy/tenants.sfv.json" "$SF4_STATE/bridge.json" <<'PY'
import json, sys
tenants = json.load(open(sys.argv[1]))
sf4 = json.load(open(sys.argv[2]))
rooms = sf4.get("rooms")
tenants["rooms"] = dict(rooms, game="sfv", friends=False) if rooms else None
discord = sf4.get("discord") or {}
for key in ("guild_id", "supporters", "moderation"):
    tenants["discord"][key] = discord.get(key)
json.dump(tenants, sys.stdout, indent=2)
print()
PY
}
has_rooms() {
    python3 -c 'import json, sys; sys.exit(0 if json.loads(sys.argv[1])["rooms"] else 1)' "$1"
}

# Whether the bridge.json $1 holds what the tenants file $2 takes from SF4's
# bridge: the rooms block whole, and Discord's server, supporter and moderator
# roles. `lay_over` merges key by key, so a key SFV's bridge.json has in one of
# those blocks and SF4's lacks (a door's "steam": false, say) would stay; this
# names it, and prints what the bridge holds when it agrees.
holds_sf4_settings() {
    python3 - "$1" "$2" <<'PY'
import json, sys
config, tenants = json.load(open(sys.argv[1])), json.loads(sys.argv[2])
discord = config.get("discord") or {}
keys = ("guild_id", "supporters", "moderation")
held = dict({"rooms": config.get("rooms")}, **{key: discord.get(key) for key in keys})
wanted = dict({"rooms": tenants["rooms"]}, **{key: tenants["discord"][key] for key in keys})
differ = [key for key in wanted if held[key] != wanted[key]]
for key in differ:
    print(f"  {key}: {json.dumps(held[key])}; SF4's: {json.dumps(wanted[key])}", file=sys.stderr)
if differ:
    sys.exit(1)
rooms = wanted["rooms"] or {}
print("SF4's settings: door %s, game %s, friends %s; %d moderator role(s) in Discord server %s; supporter role %s" % (
    json.dumps(rooms.get("door")), rooms.get("game"), json.dumps(rooms.get("friends")),
    len((wanted["moderation"] or {}).get("role_ids", [])), wanted["guild_id"], (wanted["supporters"] or {}).get("role_id")))
PY
}

# The value under $2 in the integrations.json $1, or nothing.
integration() {
    python3 -c '
import json, sys
try:
    print(json.load(open(sys.argv[1])).get(sys.argv[2]) or "")
except FileNotFoundError:
    print("")' "$1" "$2"
}

# A secret handed to the instance's own set-integration-secret.sh on stdin,
# which skips its prompt when stdin is not a terminal, stores it as the
# service account and restarts SFV's bridge; nothing when SFV's
# integrations.json holds it already under its key $2.
store_secret() {
    local kind=$1 key=$2 value=$3
    if [ "$(integration "$STATE/integrations.json" "$key")" = "$value" ]; then
        echo "$kind: stored already"
    else
        { printf '%s' "$value"; echo; } | bash "$OPERATOR/set-integration-secret.sh" "$kind" >/dev/null
        echo "$kind: stored"
    fi
}
# SF4's secret under $2 in its integrations.json, stored as SFV's $1.
copy_sf4_secret() {
    local kind=$1 key=$2 value
    value=$(integration "$SF4_STATE/integrations.json" "$key")
    if [ -n "$value" ]; then
        store_secret "$kind" "$key" "$value"
    else
        echo "$kind: SF4's bridge has none; store one: sudo bash $OPERATOR/set-integration-secret.sh $kind"
    fi
}

# The new binary on a copy of SFV's database, before anything of SFV's live
# bridge changes. A fresh backup by the instance's backup unit is copied into
# a folder of the service account's with the configuration setup.sh will
# write (the new binary's apply-tenants of $1 over the backup's bridge.json),
# whose database and secrets are named relative to it, so the copy's are the
# copy. It runs as a transient unit with a network of its own (loopback alone)
# and only its folder writable: it holds SFV's bridge ID, pool secret and
# pending deliveries, and must reach neither the pool, Discord nor a
# webhook's receiver, nor write anything live; the unit's end stops whatever
# it started. It must answer as SFV's bridge, and its migration records must
# be the ones the new binary writes on an empty database: the bridge refuses
# another file or checksum itself, and this also refuses the records of a
# newer bridge, which it would leave alone. Sets BACKUP to the backup's stamp;
# otherwise fails, with nothing live changed.
preflight() {
    local tenants=$1 since newest
    since=$(date +%s)
    systemctl start "$NAME-backup.service" || fail "SFV's backup unit failed ($NAME-backup.service). Nothing changed."
    newest=$(ls -1t "$BACKUPS"/bridge-*.sqlite3 2>/dev/null | head -1 || :)
    [ -n "$newest" ] && [ "$(stat -c %Y "$newest")" -ge "$since" ] ||
        fail "No fresh backup in $BACKUPS ($NAME-backup.service). Nothing changed."
    BACKUP=${newest#"$BACKUPS"/bridge-}
    BACKUP=${BACKUP%.sqlite3}
    echo "backup: $newest"
    # Global, for the EXIT trap below.
    COPY=$(mktemp -d "$STATE/preflight.XXXXXX")
    trap 'rm -rf "$COPY"' EXIT
    chown "$NAME:$NAME" "$COPY"
    install -o "$NAME" -g "$NAME" -m 0700 "$STAGE/ember-bridge" "$COPY/ember-bridge"
    install -o "$NAME" -g "$NAME" -m 0600 "$newest" "$COPY/bridge.sqlite3"
    install -o "$NAME" -g "$NAME" -m 0600 "$BACKUPS/bridge-secrets-$BACKUP.json" "$COPY/bridge-secrets.json"
    [ ! -f "$STATE/integrations.json" ] ||
        install -o "$NAME" -g "$NAME" -m 0600 "$STATE/integrations.json" "$COPY/integrations.json"
    printf '%s\n' "$tenants" |
        sudo -u "$NAME" "$COPY/ember-bridge" apply-tenants "$BACKUPS/bridge-config-$BACKUP.json" "$COPY/bridge.json" ||
        fail "The new bridge refuses SFV's configuration with SF4's settings (above). Nothing changed."
    holds_sf4_settings "$COPY/bridge.json" "$tenants" >/dev/null ||
        fail "SFV's bridge.json would keep settings SF4's does not have (above). Nothing changed."
    # `credentials` opens a database, and so migrates it, and lists no
    # credential on an empty one.
    sudo -u "$NAME" "$COPY/ember-bridge" init "$COPY/empty" >/dev/null &&
        sudo -u "$NAME" "$COPY/ember-bridge" credentials "$COPY/empty/bridge.json" >/dev/null ||
        fail "The new bridge does not make an empty database (above). Nothing changed."
    if ! systemd-run --quiet --wait --pipe --collect -p User="$NAME" -p Group="$NAME" -p PrivateNetwork=yes \
            -p ProtectSystem=strict -p ProtectHome=yes -p PrivateTmp=yes -p ReadWritePaths="$COPY" \
            /bin/bash -c '
                "$1/ember-bridge" serve "$1/bridge.json" >"$1/serve.log" 2>&1 &
                for _ in $(seq 1 30); do
                    curl -fsS --max-time 2 "$2/.well-known/ember-bridge.json" >"$1/answer.json" 2>/dev/null && break
                    kill -0 $! 2>/dev/null || break
                    sleep 1
                done
                kill $! 2>/dev/null
                wait
                [ -s "$1/answer.json" ]' serve "$COPY" "$LOCAL" </dev/null ||
        ! python3 -c 'import json, sys; d = json.load(open(sys.argv[1])); sys.exit(d.get("bridge_id") != sys.argv[2] or d.get("origin") != sys.argv[3])' \
            "$COPY/answer.json" "$(sfv_id)" "https://$HOST" 2>/dev/null; then
        tail -n 20 "$COPY/serve.log" >&2 || :
        fail "The new bridge did not answer on a copy of SFV's database (its log above). Nothing changed."
    fi
    echo "the copy answered as SFV's bridge, with a network of its own"
    sudo -u "$NAME" python3 - "$newest" "$COPY/bridge.sqlite3" "$COPY/empty/bridge.sqlite3" <<'PY' ||
import sqlite3, sys
def ledger(path):
    db = sqlite3.connect(f"file:{path}?mode=ro", uri=True)
    rows = db.execute("SELECT version, name, checksum FROM schema_migrations ORDER BY version").fetchall()
    check = db.execute("PRAGMA integrity_check").fetchone()[0]
    db.close()
    return rows, check
def names(rows):
    return ", ".join(f"{version:03d} {name}" for version, name, _ in sorted(rows)) or "none"
before, _ = ledger(sys.argv[1])
copy, check = ledger(sys.argv[2])
listed, _ = ledger(sys.argv[3])
if check != "ok":
    sys.exit(f"the copy fails its integrity check: {check}")
if copy != listed:
    for row in sorted(set(copy) ^ set(listed)):
        print("  %s: %03d %s %s" % ("copy" if row in copy else "bridge", *row), file=sys.stderr)
    sys.exit("the copy's migration records are not the ones the new bridge writes")
print(f"migrations: the copy's {len(copy)} records are the new bridge's")
print(f"  recorded now: {names(set(copy) - set(before))}")
print(f"  no longer: {names(set(before) - set(copy))}")
PY
        fail "The new bridge opened a copy of SFV's database but left it unlike its own migrations (above). Nothing changed."
    rm -rf "$COPY"
    trap - EXIT
}

# Keeps the binary SFV's bridge runs as $NOTES/ember-bridge-before-$BACKUP, the
# pair rollback-upgrade puts back, and sets ROLLBACK to the stamp; only while
# that bridge is running. One that is not (after an earlier phase failed) may
# not take its database any more, and an earlier stamp is the way back.
keep_rollback() {
    if systemctl is-active --quiet "$NAME"; then
        cp -p "$LIB/ember-bridge" "$NOTES/ember-bridge-before-$BACKUP"
        ROLLBACK=$BACKUP
    else
        echo "SFV's bridge is not running, so this backup is no way back; an earlier bridge phase's stamp is."
    fi
}

phase_bridge() {
    check_stage
    sf4_hold
    local new zone tenants
    new=$(staged ember-bridge)
    ROLLBACK=
    getent hosts "$HOST" >/dev/null ||
        echo "note: $HOST does not resolve yet; add its A record. The install goes on (its checks use loopback)."
    tenants=$(sfv_tenants) || fail "Cannot read SF4's settings from $SF4_STATE/bridge.json. Nothing changed."
    if has_rooms "$tenants"; then
        [ -s "$ROOMS_SECRET" ] || fail "Missing $ROOMS_SECRET (the room pool's caller secret). Nothing changed."
    fi

    if [ ! -f "$STATE/bridge.json" ]; then
        echo "== bridge 1. pre-flight: none, SFV's bridge is not installed yet"
    elif [ "$(sha "$LIB/ember-bridge")" = "$new" ]; then
        echo "== bridge 1. pre-flight: none, SFV's bridge runs $(short "$new") already"
    else
        echo "== bridge 1. pre-flight: the new bridge $(short "$new") on a copy of SFV's database"
        preflight "$tenants"
        keep_rollback
    fi

    echo "== bridge 2. the operator folder $OPERATOR"
    install -d -o "$SUDO_USER" -g "$SUDO_USER" -m 0755 "$OPERATOR" "$OPERATOR/bin"
    (cd "$STAGE/bridge-deploy" && find . -type f) | while read -r f; do
        install -D -o "$SUDO_USER" -g "$SUDO_USER" -m 0644 "$STAGE/bridge-deploy/$f" "$OPERATOR/$f"
    done
    chmod 0755 "$OPERATOR"/*.sh
    printf '%s\n' "$tenants" > "$OPERATOR/tenants.sfv.json"
    if [ -f "$OPERATOR/bin/ember-bridge" ] && [ "$(sha "$OPERATOR/bin/ember-bridge")" != "$new" ]; then
        cp -p "$OPERATOR/bin/ember-bridge" "$OPERATOR/bin/ember-bridge.prev"
    fi
    install -o "$SUDO_USER" -g "$SUDO_USER" -m 0755 "$STAGE/ember-bridge" "$OPERATOR/bin/ember-bridge"
    # The request zones are shared with SF4's bridge, so setup.sh refuses to
    # install a different file; the installed one is production's and stays.
    zone=/etc/nginx/conf.d/ember-bridge.conf
    if [ -e "$zone" ] && ! cmp -s "$zone" "$OPERATOR/nginx/ember-bridge-zone.conf"; then
        cp "$zone" "$OPERATOR/nginx/ember-bridge-zone.conf"
        chown "$SUDO_USER:$SUDO_USER" "$OPERATOR/nginx/ember-bridge-zone.conf"
        echo "the installed request zones differ from the staged ones: SFV's folder takes the installed file"
    fi

    echo "== bridge 3. ember-bridge-sfv $(short "$new") (setup.sh: account, state, backups, units, site)"
    bash "$OPERATOR/setup.sh" && [ "$(sha "$LIB/ember-bridge")" = "$new" ] && systemctl is-active --quiet "$NAME" ||
        fail "SFV's bridge did not install or start: journalctl -u $NAME.${ROLLBACK:+ If it is not running, go back: sudo bash $STAGE/upgrade.sh rollback-upgrade $ROLLBACK}"
    sfv_id > "$NOTES/bridge-id"
    echo "SFV's bridge ID: $(cat "$NOTES/bridge-id")"

    echo "== bridge 4. secrets: the room pool's, SF4's Discord client secret and bot token"
    if has_rooms "$tenants"; then
        store_secret rooms rooms_supervisor_secret "$(tr -d '[:space:]' < "$ROOMS_SECRET")"
    fi
    copy_sf4_secret discord discord_client_secret
    copy_sf4_secret discord-bot discord_bot_token
    echo "The Discord application's OAuth2 redirects must hold https://$HOST/v1/discord/callback (sign-in and /mod)."

    echo "== bridge 5. answers"
    wait_sfv
    curl -fsS "$LOCAL/v1/rooms/public?game=sfv" | python3 -c '
import json, sys
d = json.load(sys.stdin)
print("SFV listing:", len(d["rooms"]), "room(s), bridge", d["bridge_id"])' ||
        echo "SFV listing: no answer (public rooms are off until the rooms settings and secret are in)" >&2
    curl -fsS "$LOCAL/v1/capabilities" | python3 -c '
import json, sys
features = json.load(sys.stdin)["features"]
print("capabilities:", ", ".join(f for f in ("moderation", "reports", "steam.proof", "card_friend_code") if f in features))' ||
        echo "capabilities: no answer" >&2
    holds_sf4_settings "$STATE/bridge.json" "$tenants" || fail "SFV's bridge.json keeps settings SF4's does not have (above)."
    if [ -n "$(integration "$STATE/integrations.json" discord_bot_token)" ]; then
        echo "bot token: stored, so the moderator and supporter roles are read"
    else
        echo "bot token: missing, so nobody moderates"
    fi
    curl -fsS --resolve "$HOST:443:127.0.0.1" "https://$HOST/.well-known/ember-bridge.json" >/dev/null &&
        echo "nginx: https://$HOST answers" || fail "nginx does not serve https://$HOST"
    sf4_unchanged
    [ -z "$ROLLBACK" ] || echo "Going back to the bridge before this phase means its database as well, the pre-flight's backup:" \
        "an older bridge refuses records a newer one moved (\"no longer\" above). While the backup is kept (14 days):" \
        "sudo bash $STAGE/upgrade.sh rollback-upgrade $ROLLBACK"
    if [ -f "$NOTES/imported" ]; then
        echo "Bridge done."
    else
        echo "Bridge done. Next: sudo bash $STAGE/upgrade.sh import"
    fi
}

# The bridge SFV ran before the bridge phase that took backup $1 and kept that
# bridge's binary beside it (keep_rollback), put back with that backup. A new
# bridge may renumber migration records as it opens the database
# (db/migrations.rs, `settle_renumbered`), which an older one refuses, so the
# database goes back with the binary; SFV's writes since the backup are lost.
rollback_upgrade() {
    local stamp=$1 binary
    [[ "$stamp" =~ ^[0-9]{8}T[0-9]{6}Z$ ]] || fail "usage: upgrade.sh rollback-upgrade <stamp> (the bridge phase printed it)"
    binary=$NOTES/ember-bridge-before-$stamp
    [ -f "$binary" ] || fail "No bridge was kept for $stamp ($binary). Nothing done."
    [ -f "$BACKUPS/bridge-$stamp.sqlite3" ] || fail "The backup $stamp is gone (backups are kept 14 days). Nothing done."
    sf4_hold
    systemctl stop "$NAME"
    install -o root -g root -m 0755 "$binary" "$LIB/ember-bridge"
    bash "$LIB/restore.sh" "$stamp"
    wait_sfv
    sf4_unchanged
    echo "Rolled back: $NAME runs $(short "$(sha "$binary")") on backup $stamp. The bridge phase upgrades it again."
}

phase_import() {
    sf4_hold
    [ ! -f "$NOTES/imported" ] || { echo "Imported already ($(cat "$NOTES/imported")). Nothing done."; return 0; }
    systemctl is-active --quiet "$NAME" || fail "SFV's bridge is not running: run the bridge phase first."
    local stamp
    stamp=$(date -u +%Y%m%dT%H%M%SZ)
    # Global, for the EXIT trap below.
    snap=$STATE/import-from-sf4-$stamp.sqlite3

    echo "== import 1. a read-only snapshot of SF4's database"
    python3 - "$SF4_STATE/bridge.sqlite3" "$snap.partial" <<'PY'
import sqlite3, sys
source = sqlite3.connect(f"file:{sys.argv[1]}?mode=ro", uri=True)
target = sqlite3.connect(sys.argv[2])
source.backup(target)
check = target.execute("PRAGMA integrity_check").fetchone()[0]
target.close()
source.close()
if check != "ok":
    sys.exit(f"the snapshot failed its integrity check: {check}")
PY
    chown "$NAME:$NAME" "$snap.partial"
    chmod 0600 "$snap.partial"
    mv "$snap.partial" "$snap"
    trap 'rm -f "$snap"' EXIT

    echo "== import 2. SFV's bridge backed up and stopped"
    systemctl start "$NAME-backup.service"
    systemctl stop "$NAME"

    echo "== import 3. SFV's rows"
    if ! sudo -u "$NAME" python3 - "$STATE/bridge.sqlite3" "$snap" <<'PY'
import sqlite3, sys
db = sqlite3.connect(sys.argv[1])
db.execute("ATTACH DATABASE ? AS sf4", (sys.argv[2],))
def migrations(schema):
    return {row[0] for row in db.execute(f"SELECT version FROM {schema}.schema_migrations")}
for schema, who in (("main", "SFV's database"), ("sf4", "SF4's snapshot")):
    if 58 not in migrations(schema):
        sys.exit(f"{who} has no ranking games (058): this is not the database this import expects")
def columns(schema, table):
    return [row[1] for row in db.execute(f"PRAGMA {schema}.table_info({table})")]
TABLES = ("skill_ratings", "rated_pairs", "ranking_choices")
for table in TABLES:
    if columns("main", table) != columns("sf4", table):
        sys.exit(f"{table} differs between the two databases: {columns('main', table)} / {columns('sf4', table)}")
    if db.execute(f"SELECT COUNT(*) FROM main.{table} WHERE game = 'sfv'").fetchone()[0]:
        sys.exit(f"SFV's database has SFV rows in {table} already; the import runs once, before anyone plays on it")
with db:
    for table in TABLES:
        names = ", ".join(columns("main", table))
        moved = db.execute(f"INSERT INTO main.{table} ({names}) SELECT {names} FROM sf4.{table} WHERE game = 'sfv'").rowcount
        print(f"  {table}: {moved} row(s)")
    # What migrations 063 and 064 seed from USF4's rows, seeded from the SFV rows
    # just copied: they ran on this database before the rows were here. Only
    # where this bridge has those tables (1.6.0's points and cards).
    tables = {row[0] for row in db.execute("SELECT name FROM main.sqlite_master WHERE type = 'table'")}
    if "award_counters" in tables:
        seeded = db.execute("""INSERT OR IGNORE INTO main.award_counters (discord_user_id, streak, best_streak, peak_band)
            SELECT discord_user_id, 0, 0, band FROM main.skill_ratings WHERE game = 'sfv' AND band > 0""").rowcount
        print(f"  award_counters: {seeded} peak class(es)")
    if "player_cards" in tables:
        seeded = db.execute("""INSERT OR IGNORE INTO main.player_cards (discord_user_id, name, country, since, updated_at)
            SELECT r.discord_user_id, r.name, r.country,
                COALESCE((SELECT d.connected_at FROM main.discord_accounts d WHERE d.user_id = r.discord_user_id),
                         CAST(strftime('%s','now') AS INTEGER)),
                COALESCE(r.changed_at, CAST(strftime('%s','now') AS INTEGER))
            FROM main.ranking_choices r WHERE r.game = 'sfv' AND r.name IS NOT NULL""").rowcount
        print(f"  player_cards: {seeded} card(s)")
listed = db.execute("SELECT COUNT(*) FROM main.ranking_choices WHERE game = 'sfv' AND ranked = 1").fetchone()[0]
print(f"  {listed} SFV player(s) chose to be ranked")
# What stays with SF4's bridge: rooms are live state, and an organised match,
# lobby or tournament belongs to the connection and bridge that made it.
for table in ("rooms", "matches", "lobbies", "tournaments"):
    count = db.execute(f"SELECT COUNT(*) FROM sf4.{table} WHERE game = 'sfv'").fetchone()[0]
    if count:
        print(f"  not copied: {count} SFV row(s) in SF4's {table}")
problems = db.execute("PRAGMA main.integrity_check").fetchone()[0]
if problems != "ok":
    sys.exit(f"SFV's database after the import: {problems}")
PY
    then
        systemctl start "$NAME"
        fail "Nothing was imported (the copy runs in one transaction). SFV's bridge is started again."
    fi
    systemctl start "$NAME"
    wait_sfv
    echo "$stamp" > "$NOTES/imported"
    curl -fsS "$LOCAL/v1/ranking/board/public?game=sfv" | python3 -c '
import json, sys
print("SFV board on its own bridge:", len(json.load(sys.stdin).get("players", [])), "player(s)")' || :
    sf4_unchanged
    echo "Import done. SFV's rows stay in SF4's database as well, untouched: SF4 1.6.0 clears them (SFV_BRIDGE.md)."
}

phase_site() {
    check_stage
    sf4_hold
    [ -s "$NOTES/bridge-id" ] && systemctl is-active --quiet "$NAME" || fail "SFV's bridge is not running: run the bridge phase first."
    [ -f "$NOTES/imported" ] || fail "Run the import phase first, so the SFV board does not show empty."
    [ -d "$SHORT" ] || fail "No $SHORT (the site's operator folder)."
    echo "== site 1. /rooms-sfv.json, /rankings-sfv.json and /link-sfv/ from SFV's bridge, and its links"
    [ -f "$NOTES/ember-short-before-sfv-bridge.tgz" ] || tar -C "$SHORT" -czf "$NOTES/ember-short-before-sfv-bridge.tgz" setup.sh nginx site
    (cd "$STAGE/ember-short" && find setup.sh nginx site -type f) | while read -r f; do
        install -D -o "$SUDO_USER" -g "$SUDO_USER" -m 0644 "$STAGE/ember-short/$f" "$SHORT/$f"
    done
    bash "$SHORT/setup.sh"
    echo "== site 2. served"
    local site=(curl -fsS --resolve embernetplay.link:443:127.0.0.1)
    "${site[@]}" https://embernetplay.link/rooms-sfv.json | python3 -c '
import json, sys
d = json.load(sys.stdin)
found, want = d.get("bridge_id"), sys.argv[1]
if found != want:
    sys.exit("rooms-sfv.json comes from bridge %s, not from the SFV bridge %s" % (found, want))
print("rooms-sfv.json:", len(d["rooms"]), "room(s) from the SFV bridge")' "$(cat "$NOTES/bridge-id")"
    "${site[@]}" https://embernetplay.link/rankings-sfv.json | python3 -c 'import json, sys; print("rankings-sfv.json:", len(json.load(sys.stdin).get("players", [])), "player(s)")'
    "${site[@]}" https://embernetplay.link/rooms.json | python3 -c 'import json, sys; print("rooms.json:", len(json.load(sys.stdin)["rooms"]), "room(s) from the SF4 bridge")'
    local code
    code=$(curl -sS -o /dev/null -w '%{http_code}' --resolve embernetplay.link:443:127.0.0.1 "https://embernetplay.link/link-sfv/emt_00000000-0000-4000-8000-000000000000")
    [ "$code" = 404 ] || fail "/link-sfv/ answers $code (404 from SFV's bridge expected)."
    echo "/link-sfv/: SFV's bridge answers"
    sf4_unchanged
    echo "Site done. Rollback: sudo bash $STAGE/upgrade.sh rollback-site"
}

# The staged room build: room-build/BUILD_ID (SFV Ember's room build, as its
# data/pick-space.json "build" names it), room-build/sfve-room-host and
# room-build/sf4-net, from stage.sh. Its folder under the supervisor's builds is
# named as the earlier SFV builds were: sfv-<the rest, with - for />.
room_build() {
    local build
    [ -f "$STAGE/room-build/BUILD_ID" ] || fail "No room build staged (stage.sh's room-host arguments)."
    build=$(tr -d '[:space:]' < "$STAGE/room-build/BUILD_ID")
    [[ "$build" =~ ^sfv-ember/[0-9]+/[0-9]+\.[0-9]+/[0-9a-f]{16}/layout-[0-9a-f]{16}$ ]] ||
        fail "room-build/BUILD_ID is not an SFV room build id: $build"
    echo "$build"
}
room_dir() { echo "$ROOMS_LIB/builds/sfv-$(echo "${1#sfv-ember/}" | tr / -)"; }

# The VPS supervisor's own API (not the pool), with its secret.
limits() {
    local bind
    bind=$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1])).get("bind", "127.0.0.1:47830"))' "$ROOMS_CONFIG")
    printf 'Authorization: Bearer %s\n' "$(tr -d '[:space:]' < "$ROOMS_SECRET")" | curl -fsS --max-time 5 -H @- "http://$bind/limits"
}

# config.json's builds, changed under the build puller's lock (it writes the
# same file), written root:ember-rooms 0640 as setup.sh leaves it. $1 is add or
# remove; the file as it was is kept in NOTES first.
edit_builds() {
    local action=$1 build=$2 dir=$3
    cp -p "$ROOMS_CONFIG" "$NOTES/config.json.before-$action-$(date -u +%Y%m%dT%H%M%SZ)"
    python3 -c '
import grp, json, os, sys, tempfile
path, action, build, folder = sys.argv[1:5]
with open(path) as file:
    config = json.load(file)
builds = config.setdefault("builds", {})
entry = {"room_host": folder + "/sfve-room-host", "helper": folder + "/sf4-net", "game": "sfv"}
if action == "add":
    if builds.get(build) == entry:
        print("config: the build is there already")
        sys.exit(0)
    builds[build] = entry
elif builds.pop(build, None) is None:
    print("config: the build is not there")
    sys.exit(0)
handle, temporary = tempfile.mkstemp(dir=os.path.dirname(path), prefix=".config.json.")
with os.fdopen(handle, "w") as file:
    json.dump(config, file, indent=2)
    file.write("\n")
    os.fchmod(file.fileno(), 0o640)
    os.fchown(file.fileno(), 0, grp.getgrnam("ember-rooms").gr_gid)
os.replace(temporary, path)
print("config:", action, build)' "$ROOMS_CONFIG" "$action" "$build" "$dir"
}
supervisor_has() {
    limits 2>/dev/null | python3 -c 'import json, sys; sys.exit(0 if sys.argv[1] in json.load(sys.stdin)["builds"] else 1)' "$1"
}
supervisor_summary() {
    limits | python3 -c '
import json, sys
l = json.load(sys.stdin)
sfv = sorted(b for b, g in (l.get("build_games") or {}).items() if g == "sfv")
print("supervisor  %s of %s rooms; SFV builds: %s" % (l["rooms"], l["max_rooms"], ", ".join(sfv) or "none"))
sys.exit(0 if sfv else 3)'
}

phase_rooms() {
    check_stage
    sf4_hold
    local build dir line out i tmp
    build=$(room_build)
    dir=$(room_dir "$build")
    systemctl is-active --quiet ember-rooms || fail "The room supervisor (ember-rooms) is not running; nothing done."
    # A supervisor from before games would refuse the entry's "game" at
    # reload; one that already holds an SFV build knows games.
    supervisor_summary || fail "The supervisor holds no SFV build, so it may not know games; nothing done."

    echo "== rooms 1. the build's folder $dir"
    if [ ! -d "$dir" ]; then
        tmp=$ROOMS_LIB/builds/.sfv-tmp
        rm -rf "$tmp"
        install -d -o root -g root -m 0755 "$tmp"
        install -o root -g root -m 0755 "$STAGE/room-build/sfve-room-host" "$tmp/sfve-room-host"
        install -o root -g root -m 0755 "$STAGE/room-build/sf4-net" "$tmp/sf4-net"
        mv -T "$tmp" "$dir"
    fi
    [ "$(sha "$dir/sfve-room-host")" = "$(staged room-build/sfve-room-host)" ] &&
        [ "$(sha "$dir/sf4-net")" = "$(staged room-build/sf4-net)" ] ||
        fail "$dir holds other binaries than the stage. Nothing else done."
    # The room host checks its embedded pick space against the build before
    # anything else: its own build passes and stops at the missing helper,
    # another is refused.
    line='{"room_id":"0123456789abcdef0123456789abcdef","name":"check","capacity":2,"build_id":"%s","bridge_id":"brg_check","ticket_key":"key","ticket_kid":"kid","helper":"/nonexistent","game":"sfv"}'
    out=$(printf "$line\n" "$build" | timeout 10 runuser -u nobody -- "$dir/sfve-room-host" 2>/dev/null | grep -o '"reason":"[a-z_]*"' | head -1 || true)
    [ "$out" = '"reason":"helper_unavailable"' ] ||
        fail "The room host on $build answers $out (helper_unavailable expected): it holds another pick space. Not added."
    out=$(printf "$line\n" "sfv-ember/0/0.0/0000000000000000/layout-0000000000000000" | timeout 10 runuser -u nobody -- "$dir/sfve-room-host" 2>/dev/null | grep -o '"reason":"[a-z_]*"' | head -1 || true)
    [ "$out" = '"reason":"other_build"' ] || fail "The room host on another build answers $out (other_build expected). Not added."
    echo "room host: its own build passes the catalog check, another is refused"

    echo "== rooms 2. the supervisor takes it (a reload; running rooms stay)"
    install -d -o root -g root -m 0711 "$(dirname "$PULL_LOCK")"
    exec 9>"$PULL_LOCK"
    flock 9
    edit_builds add "$build" "$dir"
    systemctl reload ember-rooms
    for i in $(seq 1 10); do
        if supervisor_has "$build"; then
            exec 9>&-
            grep -qxF "$build" "$NOTES/room-builds" 2>/dev/null || echo "$build" >> "$NOTES/room-builds"
            supervisor_summary || :
            sf4_unchanged
            echo "Rooms done; no room touched. Rollback: sudo bash $STAGE/upgrade.sh rollback-rooms"
            return 0
        fi
        sleep 1
    done
    edit_builds remove "$build" "$dir"
    systemctl reload ember-rooms || :
    exec 9>&-
    fail "The supervisor did not take $build (journalctl -u ember-rooms); its entry is removed again."
}

rollback_rooms() {
    sf4_hold
    local build dir
    build=$(room_build)
    dir=$(room_dir "$build")
    install -d -o root -g root -m 0711 "$(dirname "$PULL_LOCK")"
    exec 9>"$PULL_LOCK"
    flock 9
    edit_builds remove "$build" "$dir"
    systemctl reload ember-rooms
    exec 9>&-
    # A room still running this build keeps its open files.
    rm -rf "$dir"
    sed -i "\#^${build}\$#d" "$NOTES/room-builds" 2>/dev/null || :
    sf4_unchanged
    echo "Rolled back: $build is out of the supervisor and $dir is gone. Earlier SFV builds stay."
}

phase_check() {
    echo "SF4 bridge  $(short "$(sha "$SF4_LIB/ember-bridge")") ($(systemctl is-active ember-bridge))"
    if [ -f "$LIB/ember-bridge" ]; then
        echo "SFV bridge  $(short "$(sha "$LIB/ember-bridge")") ($(systemctl is-active "$NAME")) $(cat "$NOTES/bridge-id" 2>/dev/null)"
        echo "SFV backups $(systemctl is-active "$NAME-backup.timer"), newest: $(ls -1t /var/backups/$NAME/bridge-*.sqlite3 2>/dev/null | head -1)"
        echo "imported    $(cat "$NOTES/imported" 2>/dev/null || echo no)"
        curl -fsS "$LOCAL/v1/rooms/public?game=sfv" | python3 -c 'import json, sys; print("SFV rooms  ", len(json.load(sys.stdin)["rooms"]))' || echo "SFV rooms   no answer"
        curl -fsS "$LOCAL/v1/ranking/board/public?game=sfv" | python3 -c 'import json, sys; print("SFV board  ", len(json.load(sys.stdin).get("players", [])))' || echo "SFV board   no answer"
    else
        echo "SFV bridge  not installed"
    fi
    curl -fsS "$SF4_LOCAL/v1/rooms/public" | python3 -c 'import json, sys; print("SF4 rooms  ", len(json.load(sys.stdin)["rooms"]))' || echo "SF4 rooms   no answer"
    curl -fsS "$SF4_LOCAL/v1/rooms/public?game=sfv" | python3 -c 'import json, sys; print("SFV rooms on SF4 bridge (older SFV builds):", len(json.load(sys.stdin)["rooms"]))' || :
    if grep -q '127.0.0.1:47822' "$SHORT_SNIPPET" 2>/dev/null; then echo "site        SFV feeds from SFV's bridge"; else echo "site        SFV feeds from SF4's bridge"; fi
    supervisor_summary 2>/dev/null || :
}

rollback_site() {
    sf4_hold
    [ -f "$NOTES/ember-short-before-sfv-bridge.tgz" ] || fail "No site backup recorded. Nothing done."
    tar -C "$SHORT" -xzf "$NOTES/ember-short-before-sfv-bridge.tgz"
    chown -R "$SUDO_USER:$SUDO_USER" "$SHORT/setup.sh" "$SHORT/nginx" "$SHORT/site"
    bash "$SHORT/setup.sh"
    sf4_unchanged
    echo "Rolled back: the site as it was before the site phase (SFV feeds from SF4's bridge)."
}

rollback_bridge() {
    sf4_hold
    if grep -q '127.0.0.1:47822' "$SHORT_SNIPPET" 2>/dev/null; then
        fail "The site still reads SFV's bridge: sudo bash $STAGE/upgrade.sh rollback-site first."
    fi
    systemctl disable --now "$NAME-backup.timer" "$NAME" 2>/dev/null || :
    if [ -e "$SITE_ENABLED" ] || [ -L "$SITE_ENABLED" ]; then
        rm -f "$SITE_ENABLED"
        if nginx -t; then
            systemctl reload nginx
        else
            ln -s "$SITE" "$SITE_ENABLED"
            fail "nginx -t failed without SFV's site; put its link back. Fix nginx first."
        fi
    fi
    sf4_unchanged
    echo "Rolled back: $NAME stopped and disabled, $HOST no longer served."
    echo "Kept: $STATE, /var/backups/$NAME, $LIB, the account and units, so the bridge phase brings it back as it was."
}

case "${1:-}" in
    bridge) phase_bridge ;;
    import) phase_import ;;
    site) phase_site ;;
    check) phase_check ;;
    rollback-site) rollback_site ;;
    rollback-bridge) rollback_bridge ;;
    rooms) phase_rooms ;;
    rollback-rooms) rollback_rooms ;;
    rollback-upgrade) rollback_upgrade "${2:-}" ;;
    *) sed -n '2,49p' "$0"; exit 2 ;;
esac
