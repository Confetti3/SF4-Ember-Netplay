#!/usr/bin/env bash
# SFxT Ember's own bridge and public room supervisor on the VPS (SFxT Ember's
# docs/design/PUBLIC_ROOMS.md): a fourth instance of the Ember bridge,
# ember-bridge-sfxt, at https://sfxt-bridge.embernetplay.link on
# 127.0.0.1:47823 with its own database, and a room supervisor of its own,
# ember-rooms-sfxt, on 127.0.0.1:47831 with UDP ports 45900-45999, running
# SFxT's room host. Beside SF4 Ember's bridges (47820, staging 47821), SFV
# Ember's (47822), SF4's supervisor (47830) and the room pool (47840), none of
# which it opens, writes or restarts: it reads SF4's bridge.json (the rooms
# door, developers and badges, Discord's server, moderator and supporter
# roles) and integrations.json (the Discord client secret and bot token), and
# every phase checks at the end that those services and files are as they
# were. SFxT's bridge counts private rooms' games for points
# (rooms.private_room_points; FIGHTER_LEVELS.md, "Private rooms").
#
# Run with sudo, from your own account, after stage.sh has put this folder at
# ~/ember-sfxt-rooms:
#
#   sudo bash ~/ember-sfxt-rooms/setup.sh check    read-only: the stage, the names, ports and certificate,
#                                                  SF4's and SFV's services, and what `all` would do
#   sudo bash ~/ember-sfxt-rooms/setup.sh all      rooms, then bridge (a first install, or an upgrade)
#   sudo bash ~/ember-sfxt-rooms/setup.sh rooms    the SFxT supervisor (its account, binary, room build,
#                                                  config, secret, unit and ufw ports); a newer room build
#                                                  alone is a reload, no room touched
#   sudo bash ~/ember-sfxt-rooms/setup.sh bridge   ember-bridge-sfxt with the library's bridge setup.sh
#                                                  (account, state, backups, units, nginx site), then its
#                                                  secrets: the SFxT supervisor's, SF4's Discord ones
#   sudo bash ~/ember-sfxt-rooms/setup.sh rollback-bridge   SFxT's bridge stopped and disabled, its site
#                                                  removed; its state and backups stay
#   sudo bash ~/ember-sfxt-rooms/setup.sh rollback-rooms    the SFxT supervisor stopped and disabled, its
#                                                  ufw ports closed; its files stay
#
# Before: the DNS A record sfxt-bridge.embernetplay.link -> this VPS (the
# *.embernetplay.link certificate covers the name). After: the Discord
# application's OAuth2 redirects get
# https://sfxt-bridge.embernetplay.link/v1/discord/callback, the same
# application as SF4's and SFV's bridges.
set -euo pipefail
[ "$(id -u)" -eq 0 ] || { echo "Run with sudo." >&2; exit 1; }
OPS=$(getent passwd "${SUDO_USER:?run with sudo from your own account}" | cut -d: -f6)
STAGE=$OPS/ember-sfxt-rooms
OPERATOR=$OPS/ember-bridge-sfxt
NAME=ember-bridge-sfxt
LIB=/usr/local/lib/$NAME
STATE=/var/lib/$NAME
HOST=sfxt-bridge.embernetplay.link
LOCAL=http://127.0.0.1:47823
SITE=/etc/nginx/sites-available/$HOST
SITE_ENABLED=/etc/nginx/sites-enabled/$HOST
CERT=/etc/ssl/certs/embernetplay.link.fullchain.pem
NOTES=/var/lib/ember-sfxt-rooms
SF4_STATE=/var/lib/ember-bridge
# The SFxT supervisor: its own account, files, unit and ports.
ROOMS=ember-rooms-sfxt
ROOMS_LIB=/usr/local/lib/$ROOMS
ROOMS_ETC=/etc/$ROOMS
ROOMS_CONFIG=$ROOMS_ETC/config.json
ROOMS_SECRET=$ROOMS_ETC/supervisor.secret
ROOMS_UNIT=/etc/systemd/system/$ROOMS.service
ROOMS_BIND=127.0.0.1:47831
ROOMS_PORTS=(45900 45999)
ROOMS_MAX=24
# What this script must leave as it found it.
OTHERS=(ember-bridge ember-bridge-staging ember-bridge-sfv ember-rooms ember-rooms-pool)

sha() { sha256sum "$1" | cut -d' ' -f1; }
staged() { awk -v f="$1" '$2 == f || $2 == "*" f { print $1 }' "$STAGE/SHA256SUMS"; }
short() { echo "$1" | cut -c1-8; }
fail() { echo "$*" >&2; exit 1; }

check_stage() {
    local f want
    [ -s "$STAGE/SHA256SUMS" ] || fail "$STAGE/SHA256SUMS is missing (stage.sh writes it)."
    while read -r want f; do
        f=${f#\*}
        [ -f "$STAGE/$f" ] && [ "$(sha "$STAGE/$f")" = "$want" ] ||
            fail "$STAGE/$f is missing or not the file SHA256SUMS names."
    done < "$STAGE/SHA256SUMS"
}

# The build family the staged room host serves: "sfxt/<version>/".
family() {
    local family
    family=$(tr -d '[:space:]' < "$STAGE/room-build/BUILD_FAMILY")
    [[ "$family" =~ ^sfxt/[0-9A-Za-z.+-]+/$ ]] || fail "room-build/BUILD_FAMILY is not an SFxT build family: $family"
    echo "$family"
}
# The folder a family's binaries go in: builds/sfxt-<version>.
build_dir() { local v=${1#sfxt/}; echo "$ROOMS_LIB/builds/sfxt-${v%/}"; }

# The other services as this script must leave them: each unit's main
# process, SF4's bridge configuration and secrets, and SF4's supervisor's
# configuration (the databases are left out: the running bridges write them
# all the time).
others_fingerprint() {
    local unit f
    for unit in "${OTHERS[@]}"; do
        echo "$unit $(systemctl is-active "$unit" || :) pid $(systemctl show -p MainPID --value "$unit")"
    done
    for f in /usr/local/lib/ember-bridge/ember-bridge "$SF4_STATE/bridge.json" "$SF4_STATE/integrations.json" \
        /etc/ember-rooms/config.json /etc/nginx/sites-available/bridge.embernetplay.link; do
        if [ -e "$f" ]; then echo "$(sha "$f") $f"; else echo "absent $f"; fi
    done
}
OTHERS_BEFORE=
others_hold() {
    OTHERS_BEFORE=$(others_fingerprint)
    systemctl is-active --quiet ember-bridge || fail "SF4's bridge (ember-bridge) is not running; nothing done."
}
others_unchanged() {
    local now
    now=$(others_fingerprint)
    if [ "$now" != "$OTHERS_BEFORE" ]; then
        echo "Another service changed during this phase (it should not have):" >&2
        diff <(echo "$OTHERS_BEFORE") <(echo "$now") >&2 || :
        exit 1
    fi
    echo "SF4's and SFV's bridges, SF4's supervisor and the pool: processes, configuration and secrets unchanged."
}

# --- the supervisor ---------------------------------------------------------

# The supervisor's own API, with its secret.
limits() {
    printf 'Authorization: Bearer %s\n' "$(tr -d '[:space:]' < "$ROOMS_SECRET")" |
        curl -fsS --max-time 5 -H @- "http://$ROOMS_BIND/limits"
}
supervisor_summary() {
    limits | python3 -c '
import json, sys
l = json.load(sys.stdin)
print("supervisor  %s of %s rooms; builds: %s" % (l["rooms"], l["max_rooms"], ", ".join(sorted(l["builds"])) or "none"))'
}

# The room host answers a configuration line before it opens anything: a
# room of its own family passes the catalog and stops at the missing helper,
# another version's is refused. $1: the binary, root's (the nobody account it
# runs as cannot read the operator's home), $2: its family.
room_host_answers() {
    local host=$1 family=$2 line out
    line='{"room_id":"0123456789abcdef0123456789abcdef","name":"check","capacity":2,"build_id":"%s","bridge_id":"brg_check","ticket_key":"key","ticket_kid":"kid","helper":"/nonexistent","game":"sfxt"}'
    out=$(printf "$line\n" "${family}0000000000000000" | timeout 10 runuser -u nobody -- "$host" 2>/dev/null | grep -o '"reason":"[a-z_]*"' | head -1 || true)
    [ "$out" = '"reason":"helper_unavailable"' ] ||
        fail "The room host on its own family answers $out (helper_unavailable expected). Nothing installed."
    out=$(printf "$line\n" "sfxt/0.0.0/0000000000000000" | timeout 10 runuser -u nobody -- "$host" 2>/dev/null | grep -o '"reason":"[a-z_]*"' | head -1 || true)
    [ "$out" = '"reason":"other_build"' ] ||
        fail "The room host on another version answers $out (other_build expected). Nothing installed."
    echo "room host: ${family}... passes its catalog check, another version is refused"
}

# config.json, written root:ember-rooms-sfxt 0640: created with the
# supervisor's settings, and the family's build entry put in. Other builds
# stay, for SFxT Ember versions still played.
write_config() {
    local family=$1 dir=$2
    [ ! -f "$ROOMS_CONFIG" ] || cp -p "$ROOMS_CONFIG" "$NOTES/config.json.before-$(date -u +%Y%m%dT%H%M%SZ)"
    python3 - "$ROOMS_CONFIG" "$family" "$dir" "$ROOMS_BIND" "$ROOMS_SECRET" "$ROOMS_MAX" "${ROOMS_PORTS[@]}" "$ROOMS" <<'PY'
import grp, json, os, sys, tempfile
path, family, folder, bind, secret, most, low, high, group = sys.argv[1:]
try:
    with open(path) as file:
        config = json.load(file)
except FileNotFoundError:
    config = {"bind": bind, "secret_file": secret, "max_rooms": int(most), "port_range": [int(low), int(high)],
              "empty_close_secs": 120, "drain_secs": 600, "builds": {}}
entry = {"room_host": folder + "/sfxte-room-host", "helper": folder + "/sf4-net", "game": "sfxt"}
if config.setdefault("builds", {}).get(family) == entry and os.path.exists(path):
    print("config: the build is there already")
    sys.exit(0)
config["builds"][family] = entry
handle, temporary = tempfile.mkstemp(dir=os.path.dirname(path), prefix=".config.json.")
with os.fdopen(handle, "w") as file:
    json.dump(config, file, indent=2)
    file.write("\n")
    os.fchmod(file.fileno(), 0o640)
    os.fchown(file.fileno(), 0, grp.getgrnam(group).gr_gid)
os.replace(temporary, path)
print("config: build", family, "->", folder)
PY
}

phase_rooms() {
    check_stage
    others_hold
    local family dir tmp new i fresh=0
    family=$(family)
    dir=$(build_dir "$family")
    new=$(staged ember-rooms)
    install -d -o root -g root -m 0700 "$NOTES"

    echo "== rooms 1. account, binary and the build's folder $dir"
    getent passwd "$ROOMS" >/dev/null ||
        useradd --system --user-group --no-create-home --home-dir "/var/lib/$ROOMS" --shell /usr/sbin/nologin "$ROOMS"
    install -d -o root -g root -m 0755 "$ROOMS_LIB" "$ROOMS_LIB/builds"
    install -d -o root -g "$ROOMS" -m 0750 "$ROOMS_ETC"
    if [ ! -d "$dir" ]; then
        tmp=$ROOMS_LIB/builds/.sfxt-tmp
        rm -rf "$tmp"
        install -d -o root -g root -m 0755 "$tmp"
        install -o root -g root -m 0755 "$STAGE/room-build/sfxte-room-host" "$tmp/sfxte-room-host"
        install -o root -g root -m 0755 "$STAGE/room-build/sf4-net" "$tmp/sf4-net"
        # A refused check stops here; the next run clears the folder.
        room_host_answers "$tmp/sfxte-room-host" "$family"
        mv -T "$tmp" "$dir"
    fi
    # Running rooms use the installed files: a family's binaries are never overwritten.
    [ "$(sha "$dir/sfxte-room-host")" = "$(staged room-build/sfxte-room-host)" ] &&
        [ "$(sha "$dir/sf4-net")" = "$(staged room-build/sf4-net)" ] ||
        fail "$dir holds other binaries than the stage: a new room host needs a new SFxT Ember version. Nothing else done."
    if [ ! -f "$ROOMS_LIB/$ROOMS" ] || [ "$(sha "$ROOMS_LIB/$ROOMS")" != "$new" ]; then
        install -o root -g root -m 0755 "$STAGE/ember-rooms" "$ROOMS_LIB/$ROOMS.new"
        mv -f "$ROOMS_LIB/$ROOMS.new" "$ROOMS_LIB/$ROOMS"
        fresh=1
    fi

    echo "== rooms 2. secret, config and unit"
    if [ ! -s "$ROOMS_SECRET" ]; then
        (umask 0027; openssl rand -hex 32 > "$ROOMS_SECRET")
        chown "root:$ROOMS" "$ROOMS_SECRET"
        chmod 0640 "$ROOMS_SECRET"
        echo "secret: made"
    fi
    write_config "$family" "$dir"
    if ! cmp -s "$STAGE/$ROOMS.service" "$ROOMS_UNIT"; then
        install -o root -g root -m 0644 "$STAGE/$ROOMS.service" "$ROOMS_UNIT"
        systemctl daemon-reload
        fresh=1
    fi
    if ufw status 2>/dev/null | grep -q '^Status: active'; then
        ufw allow "${ROOMS_PORTS[0]}:${ROOMS_PORTS[1]}/udp" comment "$ROOMS" >/dev/null
        echo "ufw: UDP ${ROOMS_PORTS[0]}-${ROOMS_PORTS[1]} open"
    fi

    echo "== rooms 3. the service"
    systemctl enable --quiet "$ROOMS"
    if [ "$fresh" = 1 ] || ! systemctl is-active --quiet "$ROOMS"; then
        # A restart drains: no new rooms until the running ones end (at most drain_secs).
        systemctl restart "$ROOMS"
    else
        systemctl reload "$ROOMS"
    fi
    for i in $(seq 1 15); do
        # Nothing to read while the supervisor restarts: that is a retry, not an error.
        if limits 2>/dev/null | python3 -c '
import json, sys
try:
    builds = json.load(sys.stdin)["builds"]
except ValueError:
    sys.exit(1)
sys.exit(0 if sys.argv[1] in builds else 1)' "$family"; then
            supervisor_summary
            others_unchanged
            echo "Rooms done. Next (once): sudo bash $STAGE/setup.sh bridge"
            return 0
        fi
        sleep 1
    done
    fail "The SFxT supervisor does not answer with $family on $ROOMS_BIND: journalctl -u $ROOMS"
}

# --- the bridge -------------------------------------------------------------

# SFxT's tenants file: the staged one with SF4's settings laid in and SFxT's
# rooms block. From SF4's bridge.json: Discord's server, supporter role and
# moderator roles (so every bridge has the same moderators and marks), and of
# its rooms block the developers, the badges and the door's Discord age. Then
# SFxT's own: its supervisor, its game, its friends on its own bridge,
# private rooms' points on, and local Steam room keys alongside Discord.
# Preserve the existing Discord age and leave a disabled door disabled.
# Prints the file.
sfxt_tenants() {
    python3 - "$STAGE/bridge-deploy/tenants.sfxt.json" "$SF4_STATE/bridge.json" "http://$ROOMS_BIND" <<'PY'
import json, sys
tenants = json.load(open(sys.argv[1]))
sf4 = json.load(open(sys.argv[2]))
discord = sf4.get("discord") or {}
for key in ("guild_id", "supporters", "moderation"):
    tenants["discord"][key] = discord.get(key)
rooms = sf4.get("rooms") or {}
door = rooms.get("door")
tenants["rooms"] = {
    "supervisor_url": sys.argv[3],
    "skill_badges": rooms.get("skill_badges", False),
    "developers": rooms.get("developers", []),
    "game": "sfxt",
    "friends": True,
    "private_room_points": True,
    "door": None if door is None else {"discord_min_age_days": door.get("discord_min_age_days", 7), "steam": True},
}
json.dump(tenants, sys.stdout, indent=2)
print()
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
# which stores it as the service account and restarts SFxT's bridge; nothing
# when SFxT's integrations.json holds it already under its key $2.
store_secret() {
    local kind=$1 key=$2 value=$3
    if [ "$(integration "$STATE/integrations.json" "$key")" = "$value" ]; then
        echo "$kind: stored already"
    else
        { printf '%s' "$value"; echo; } | bash "$OPERATOR/set-integration-secret.sh" "$kind" >/dev/null
        echo "$kind: stored"
    fi
}
copy_sf4_secret() {
    local kind=$1 key=$2 value
    value=$(integration "$SF4_STATE/integrations.json" "$key")
    if [ -n "$value" ]; then
        store_secret "$kind" "$key" "$value"
    else
        echo "$kind: SF4's bridge has none; store one: sudo bash $OPERATOR/set-integration-secret.sh $kind"
    fi
}
wait_sfxt() {
    local i
    for i in $(seq 1 15); do
        curl -fsS --max-time 3 "$LOCAL/.well-known/ember-bridge.json" >/dev/null 2>&1 && return 0
        sleep 1
    done
    fail "SFxT's bridge does not answer on $LOCAL: journalctl -u $NAME"
}

phase_bridge() {
    check_stage
    others_hold
    local new zone tenants
    new=$(staged ember-bridge)
    [ -s "$ROOMS_SECRET" ] && systemctl is-active --quiet "$ROOMS" ||
        fail "The SFxT supervisor is not installed or not running: sudo bash $STAGE/setup.sh rooms first. Nothing done."
    getent hosts "$HOST" >/dev/null ||
        echo "note: $HOST does not resolve here yet; the install goes on (its checks use loopback)."
    tenants=$(sfxt_tenants) || fail "Cannot read SF4's settings from $SF4_STATE/bridge.json. Nothing done."
    install -d -o root -g root -m 0700 "$NOTES"

    echo "== bridge 1. the operator folder $OPERATOR"
    install -d -o "$SUDO_USER" -g "$SUDO_USER" -m 0755 "$OPERATOR" "$OPERATOR/bin"
    (cd "$STAGE/bridge-deploy" && find . -type f) | while read -r f; do
        install -D -o "$SUDO_USER" -g "$SUDO_USER" -m 0644 "$STAGE/bridge-deploy/$f" "$OPERATOR/$f"
    done
    chmod 0755 "$OPERATOR"/*.sh
    printf '%s\n' "$tenants" > "$OPERATOR/tenants.sfxt.json"
    chown "$SUDO_USER:$SUDO_USER" "$OPERATOR/tenants.sfxt.json"
    if [ -f "$OPERATOR/bin/ember-bridge" ] && [ "$(sha "$OPERATOR/bin/ember-bridge")" != "$new" ]; then
        cp -p "$OPERATOR/bin/ember-bridge" "$OPERATOR/bin/ember-bridge.prev"
    fi
    install -o "$SUDO_USER" -g "$SUDO_USER" -m 0755 "$STAGE/ember-bridge" "$OPERATOR/bin/ember-bridge"
    # The request zones are shared with SF4's bridge, so the bridge's setup.sh
    # refuses a different file; the installed one is production's and stays.
    zone=/etc/nginx/conf.d/ember-bridge.conf
    if [ -e "$zone" ] && ! cmp -s "$zone" "$OPERATOR/nginx/ember-bridge-zone.conf"; then
        cp "$zone" "$OPERATOR/nginx/ember-bridge-zone.conf"
        chown "$SUDO_USER:$SUDO_USER" "$OPERATOR/nginx/ember-bridge-zone.conf"
        echo "the installed request zones differ from the staged ones: SFxT's folder takes the installed file"
    fi

    echo "== bridge 2. $NAME $(short "$new") (the bridge's setup.sh: account, state, backups, units, site)"
    bash "$OPERATOR/setup.sh" && [ "$(sha "$LIB/ember-bridge")" = "$new" ] && systemctl is-active --quiet "$NAME" ||
        fail "SFxT's bridge did not install or start: journalctl -u $NAME. The bridge's setup.sh put back what it replaced."
    sudo -u "$NAME" python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["bridge_id"])' "$STATE/bridge.json" > "$NOTES/bridge-id"
    echo "SFxT's bridge ID: $(cat "$NOTES/bridge-id")"

    echo "== bridge 3. secrets: the SFxT supervisor's, SF4's Discord client secret and bot token"
    store_secret rooms rooms_supervisor_secret "$(tr -d '[:space:]' < "$ROOMS_SECRET")"
    copy_sf4_secret discord discord_client_secret
    copy_sf4_secret discord-bot discord_bot_token

    echo "== bridge 4. answers"
    wait_sfxt
    answers
    curl -fsS --resolve "$HOST:443:127.0.0.1" "https://$HOST/.well-known/ember-bridge.json" >/dev/null &&
        echo "nginx: https://$HOST answers" || fail "nginx does not serve https://$HOST"
    others_unchanged
    echo "Bridge done. Discord OAuth2 redirects for the game and website:"
    echo "  https://$HOST/v1/discord/callback"
    echo "  https://embernetplay.link/account-sfxt/discord/callback"
}

# What SFxT's bridge says of itself: its rooms block as installed, the
# listing, and the features players' builds look for.
answers() {
    sudo -u "$NAME" python3 -c '
import json, sys
rooms = json.load(open(sys.argv[1])).get("rooms") or {}
print("rooms block: game %s, door %s, friends %s, private_room_points %s, supervisor %s" % (rooms.get("game"),
    json.dumps(rooms.get("door")), rooms.get("friends"), rooms.get("private_room_points", False), rooms.get("supervisor_url")))' "$STATE/bridge.json"
    curl -fsS "$LOCAL/v1/rooms/public?game=sfxt" | python3 -c '
import json, sys
d = json.load(sys.stdin)
print("SFxT listing:", len(d["rooms"]), "room(s), bridge", d["bridge_id"])' || echo "SFxT listing: no answer" >&2
    # Also used before upgrades and before the Discord secret is stored.
    # Report each optional route independently; neither is a health gate.
    if curl -fs "$LOCAL/v1/website/me" | python3 -c '
import json, sys
sys.exit(json.load(sys.stdin).get("state") != "signed_out")' 2>/dev/null; then
        echo "website: signed out"
    else
        echo "website: sign-in off or no answer" >&2
    fi
    if curl -fs "$LOCAL/v1/points/board/public?fighter=54" | python3 -c '
import json, sys
sys.exit(not isinstance(json.load(sys.stdin).get("players"), list))' 2>/dev/null; then
        echo "SFxT points board: available"
    else
        echo "SFxT points board: no answer for fighter 54" >&2
    fi
    curl -fsS "$LOCAL/v1/capabilities" | python3 -c '
import json, sys
features = json.load(sys.stdin)["features"]
want = ("points_private_games", "points.sfxt_partners", "rooms.sfxt_steam", "moderation", "reports", "friends")
print("capabilities:", ", ".join(f + (" yes" if f in features else " NO") for f in want))' || echo "capabilities: no answer" >&2
    if [ -n "$(integration "$STATE/integrations.json" discord_bot_token)" ]; then
        echo "bot token: stored, so the moderator and supporter roles are read"
    else
        echo "bot token: missing, so nobody moderates"
    fi
}

# --- check and rollback -----------------------------------------------------

phase_check() {
    local family port unit
    if check_stage 2>/dev/null; then
        echo "stage       $STAGE: $(wc -l < "$STAGE/SHA256SUMS") files as SHA256SUMS names them, commit $(cat "$STAGE/DEPLOY_COMMIT" 2>/dev/null)"
        family=$(family)
        echo "room build  $family (room host $(short "$(staged room-build/sfxte-room-host)"), bridge $(short "$(staged ember-bridge)"), supervisor $(short "$(staged ember-rooms)")"
    else
        check_stage
    fi
    getent hosts "$HOST" >/dev/null && echo "DNS         $HOST -> $(getent hosts "$HOST" | awk '{print $1}')" ||
        echo "DNS         $HOST does not resolve: add its A record before the bridge phase"
    [ -f "$CERT" ] && echo "certificate $(openssl x509 -in "$CERT" -noout -enddate -ext subjectAltName 2>/dev/null | tr '\n' ' ' | tr -s ' ')" ||
        echo "certificate $CERT missing"
    for port in 47823 47831; do
        if ss -ltnH "sport = :$port" | grep -q .; then
            echo "port        127.0.0.1:$port in use ($(ss -ltnpH "sport = :$port" | grep -o 'users:(("[^"]*' | cut -d'"' -f2))"
        else
            echo "port        127.0.0.1:$port free"
        fi
    done
    if ss -lunH | awk '{print $4}' | grep -oE '[0-9]+$' | awk -v lo="${ROOMS_PORTS[0]}" -v hi="${ROOMS_PORTS[1]}" '$1 >= lo && $1 <= hi' | grep -q .; then
        echo "UDP         ${ROOMS_PORTS[0]}-${ROOMS_PORTS[1]}: some in use (SFxT rooms, if its supervisor runs)"
    else
        echo "UDP         ${ROOMS_PORTS[0]}-${ROOMS_PORTS[1]} free"
    fi
    python3 - /etc/ember-rooms/config.json "${ROOMS_PORTS[@]}" <<'PY' || :
import json, sys
low, high = int(sys.argv[2]), int(sys.argv[3])
a, b = json.load(open(sys.argv[1])).get("port_range", [45800, 45899])
print("SF4 rooms   UDP %d-%d, %s SFxT's" % (a, b, "overlaps" if a <= high and low <= b else "apart from"))
PY
    for unit in "${OTHERS[@]}" "$ROOMS" "$NAME"; do
        printf '%-12s%s\n' "$unit" "$(systemctl is-active "$unit" 2>/dev/null || :)"
    done
    echo "ufw         $(ufw status 2>/dev/null | head -1)"
    if systemctl is-active --quiet "$ROOMS"; then supervisor_summary || :; else echo "rooms phase would: add $ROOMS (account, files, config, unit, ufw), start it"; fi
    if systemctl is-active --quiet "$NAME"; then
        answers
    else
        echo "bridge phase would: install $NAME on $LOCAL for https://$HOST with this rooms block:"
        sfxt_tenants | python3 -c 'import json, sys; print("  " + json.dumps(json.load(sys.stdin)["rooms"]))'
    fi
    echo "Nothing was changed."
}

rollback_bridge() {
    others_hold
    systemctl disable --now "$NAME-backup.timer" "$NAME" 2>/dev/null || :
    if [ -e "$SITE_ENABLED" ] || [ -L "$SITE_ENABLED" ]; then
        rm -f "$SITE_ENABLED"
        if nginx -t; then
            systemctl reload nginx
        else
            ln -s "$SITE" "$SITE_ENABLED"
            fail "nginx -t failed without SFxT's site; its link is back. Fix nginx first."
        fi
    fi
    others_unchanged
    echo "Rolled back: $NAME stopped and disabled, $HOST no longer served."
    echo "Kept: $STATE, /var/backups/$NAME, $LIB, the account and units, so the bridge phase brings it back as it was."
}

rollback_rooms() {
    others_hold
    systemctl is-active --quiet "$NAME" && fail "SFxT's bridge still sends rooms here: sudo bash $STAGE/setup.sh rollback-bridge first."
    systemctl disable --now "$ROOMS" 2>/dev/null || :
    if ufw status 2>/dev/null | grep -q '^Status: active'; then
        ufw delete allow "${ROOMS_PORTS[0]}:${ROOMS_PORTS[1]}/udp" >/dev/null 2>&1 || :
    fi
    others_unchanged
    echo "Rolled back: $ROOMS stopped and disabled, its UDP ports closed. Kept: $ROOMS_LIB, $ROOMS_ETC, the account and unit."
}

case "${1:-}" in
    check) phase_check ;;
    rooms) phase_rooms ;;
    bridge) phase_bridge ;;
    all) phase_rooms && phase_bridge ;;
    rollback-bridge) rollback_bridge ;;
    rollback-rooms) rollback_rooms ;;
    *) sed -n '2,38p' "$0"; exit 2 ;;
esac
