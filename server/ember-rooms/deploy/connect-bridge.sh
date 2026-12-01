#!/usr/bin/env bash
# Connects the Ember bridge to the room supervisor on this machine.
# Run as: sudo bash ~/ember-rooms/connect-bridge.sh [--door open|checked]
#                [--skip-bridge-check] [--replace-supervisor]
#
# Needs the supervisor running (setup.sh) and a bridge build that supports
# public rooms already installed (~/ember-bridge/setup.sh). It does two things
# and restarts the bridge once:
#   1. sets rooms.supervisor_url in /var/lib/ember-bridge/bridge.json, keeping
#      every other key of the "rooms" block (door, skill_badges, developers,
#      friends). A bridge.json without a "rooms" block needs --door, the
#      operator's choice of what the public door checks: "open" (rooms.door
#      null) lets every player in, for players whose builds cannot show the
#      code of conduct or a case; "checked" turns on the code of conduct and
#      case checks and asks for an account: rooms.door {} (a proved Steam
#      account or a Discord account 7 days old) where the bridge connects
#      Discord, else {"discord_min_age_days": null} (a Steam account alone).
#      Without it nothing changes. An existing block keeps
#      its door; a --door that says otherwise is refused, as is a block
#      without rooms.door: set it in bridge.json first.
#   2. stores the supervisor's secret as rooms_supervisor_secret in the bridge's
#      integrations.json, through ~/ember-bridge/set-integration-secret.sh rooms
#      (the secret is piped in from the secret file, never typed or printed)
# EMBER_ROOMS_ROOT moves every path under that folder, skips the root check
# and runs the bridge account's reads and writes as the caller
# (test-connect-bridge.sh).
# The daily-backup service runs first, so bridge.json and the database are
# copied before anything changes. Running it again when both are already in
# place changes nothing and does not restart the bridge. A later
# ~/ember-bridge/setup.sh keeps the "rooms" key: it only overwrites the keys
# that tenants.json names.
#
# A bridge that already uses another supervisor, such as the room pool that
# merges this machine's supervisor with a room box's, is left alone: pointing
# it here would drop the other rooms. --replace-supervisor points it here.
#
# If the bridge does not come back, bridge.json is put back as it was and the
# bridge is restarted. The stored secret is left: without the config key it is
# ignored.
set -euo pipefail

SRC="$(cd "$(dirname "$0")" && pwd)"
cd /
ROOT=${EMBER_ROOMS_ROOT:-}
STATE=$ROOT/var/lib/ember-bridge
BRIDGE_CONFIG=$STATE/bridge.json
INTEGRATIONS=$STATE/integrations.json
BRIDGE_BIN=$ROOT/usr/local/lib/ember-bridge/ember-bridge
ROOMS_CONFIG=$ROOT/etc/ember-rooms/config.json
BRIDGE_DEPLOY="$(dirname "$SRC")/ember-bridge"

USAGE="usage: sudo bash connect-bridge.sh [--door open|checked] [--skip-bridge-check] [--replace-supervisor]"
DOOR=
CHECK_BRIDGE=1
REPLACE_SUPERVISOR=0
while [ $# -gt 0 ]; do
    case "$1" in
        --door)
            case "${2:-}" in
                open|checked) DOOR=$2; shift ;;
                *) echo "$USAGE" >&2; exit 2 ;;
            esac ;;
        --skip-bridge-check) CHECK_BRIDGE=0 ;;
        --replace-supervisor) REPLACE_SUPERVISOR=1 ;;
        *) echo "$USAGE" >&2; exit 2 ;;
    esac
    shift
done

if [ -z "$ROOT" ] && [ "$(id -u)" -ne 0 ]; then
    echo "Run with sudo." >&2
    exit 1
fi
# The bridge's files belong to its service account.
as_bridge() {
    if [ -n "$ROOT" ]; then "$@"; else sudo -u ember-bridge "$@"; fi
}
for file in "$BRIDGE_CONFIG" "$BRIDGE_BIN" "$ROOMS_CONFIG" "$BRIDGE_DEPLOY/set-integration-secret.sh"; do
    if [ ! -f "$file" ]; then
        echo "Missing $file" >&2
        exit 1
    fi
done
# The bridge refuses a config key it does not know, so an older build would
# not start. The key's name is a string inside a build that supports rooms;
# --skip-bridge-check passes over this test if it ever gives a wrong answer.
if [ "$CHECK_BRIDGE" -eq 1 ] && ! grep -aq supervisor_url "$BRIDGE_BIN"; then
    echo "The installed bridge does not support public rooms yet. Deploy the newer bridge first:" >&2
    echo "  sudo bash ~/ember-bridge/setup.sh" >&2
    exit 1
fi

# What the supervisor listens on and where its secret is, from its own config.
read -r BIND SECRET < <(python3 - "$ROOMS_CONFIG" <<'PY'
import json, sys
config = json.load(open(sys.argv[1]))
print(config.get("bind", "127.0.0.1:47830"), config.get("secret_file", ""))
PY
)
URL="http://$BIND"
if [ ! -s "$SECRET" ]; then
    echo "Missing the supervisor secret $SECRET (run ~/ember-rooms/setup.sh)." >&2
    exit 1
fi
secret_value() { tr -d '[:space:]' < "$SECRET"; }
auth_curl() {
    printf 'Authorization: Bearer %s\n' "$(secret_value)" | curl -fsS --max-time 5 -H @- "$@"
}
if [ "$(curl -fsS --max-time 5 "$URL/health" 2>/dev/null || true)" != "ok" ]; then
    echo "The supervisor does not answer at $URL/health; start it first (sudo systemctl status ember-rooms)." >&2
    exit 1
fi
if ! auth_curl "$URL/rooms" >/dev/null 2>&1; then
    echo "The supervisor refused its own secret from $SECRET; check ember-rooms in the journal." >&2
    exit 1
fi

# Where the bridge stands, read once as the service account, which owns both
# files: "connected" (this supervisor and its secret), "elsewhere <url>"
# (another supervisor), "no-choice" (no rooms block and no --door),
# "no-door" (a rooms block that does not say what its door checks, which the
# bridge will not load), "door-differs <door>" (a block whose door is not
# the --door given), "create <door>" (no rooms block: the door --door chose)
# or "connect".
STATE_OF=$(cat <<'PY'
import json, sys
secret = sys.stdin.read().strip()
url, choice = sys.argv[3], sys.argv[4]
with open(sys.argv[1]) as file:
    config = json.load(file)
rooms = config.get("rooms")
try:
    with open(sys.argv[2]) as file:
        stored = json.load(file).get("rooms_supervisor_secret")
except FileNotFoundError:
    stored = None
checked = {} if config.get("discord") else {"discord_min_age_days": None}
if rooms is None:
    if choice:
        print("create", json.dumps(None if choice == "open" else checked))
    else:
        print("no-choice")
elif "door" not in rooms:
    print("no-door")
elif choice and (rooms["door"] is None) != (choice == "open"):
    print("door-differs", json.dumps(rooms["door"]))
elif rooms.get("supervisor_url") != url:
    print("elsewhere", rooms.get("supervisor_url"))
else:
    print("connected" if stored == secret else "connect")
PY
)
read -r STANDING CURRENT < <(secret_value | as_bridge python3 -c "$STATE_OF" "$BRIDGE_CONFIG" "$INTEGRATIONS" "$URL" "$DOOR")
NEW_DOOR=
case "$STANDING" in
    connect) ;;
    create) NEW_DOOR=$CURRENT ;;
    no-choice)
        echo "bridge.json has no rooms block, so this script would create one. Nothing changed." >&2
        echo "Say what the public door checks: --door open lets every player into public rooms (for builds" >&2
        echo "that cannot show the code of conduct); --door checked turns on the code of conduct and case checks" >&2
        echo "and asks for a Steam account or, where the bridge connects Discord, a Discord account 7 days old." >&2
        exit 1 ;;
    door-differs)
        echo "bridge.json's rooms.door is $CURRENT, which is not --door $DOOR. Nothing changed." >&2
        echo "This script keeps an existing door: change rooms.door in $BRIDGE_CONFIG, or run without --door." >&2
        exit 1 ;;
    connected)
        echo "bridge: already connected to $URL"
        systemctl is-active ember-bridge
        exit 0 ;;
    no-door)
        echo "bridge.json has a rooms block without rooms.door. Nothing changed." >&2
        echo "Set it first: null lets every player into public rooms, {} turns on the code of conduct and case checks" >&2
        echo "and asks for a Steam account or a Discord account 7 days old." >&2
        exit 1 ;;
    elsewhere)
        if [ "$REPLACE_SUPERVISOR" -ne 1 ]; then
            echo "The bridge already uses the supervisor at $CURRENT, not $URL. Nothing changed." >&2
            echo "To point it at $URL instead (its other rooms would no longer be listed), add --replace-supervisor." >&2
            exit 1
        fi ;;
    *)
        echo "Could not read $BRIDGE_CONFIG or $INTEGRATIONS as the bridge's account. Nothing changed." >&2
        exit 1 ;;
esac

# Copy the database, secrets and bridge.json first; the backup service is a
# oneshot, so this returns when the copy is done.
systemctl start ember-bridge-backup.service
echo "backup: done"

# Keep bridge.json so a bridge that fails to start gets it back.
backup=$(mktemp -d)
cp -a "$BRIDGE_CONFIG" "$backup/bridge.json"
rollback() {
    cat "$backup/bridge.json" > "$BRIDGE_CONFIG"
    systemctl restart ember-bridge || true
    echo "Put bridge.json back as it was and restarted the bridge. See: sudo journalctl -u ember-bridge -n 30" >&2
}

EDIT=$(cat <<'PY'
import json, os, sys, tempfile
path, url, new_door = sys.argv[1], sys.argv[2], sys.argv[3]
with open(path) as file:
    config = json.load(file)
if not config.get("integration_secrets"):
    sys.exit("bridge.json has no integration_secrets; the bridge needs it for the supervisor secret")
rooms = config.get("rooms")
if rooms is None:
    # The bridge reads no default door: a new block states the one --door chose.
    if not new_door:
        sys.exit("bridge.json lost its rooms block since it was read; run again")
    rooms = {"door": json.loads(new_door)}
rooms["supervisor_url"] = url
config["rooms"] = rooms
print("config: rooms.door =", json.dumps(rooms.get("door")))
handle, temporary = tempfile.mkstemp(dir=os.path.dirname(path), prefix=".bridge.json.")
with os.fdopen(handle, "w") as file:
    json.dump(config, file, indent=2)
    file.write("\n")
os.replace(temporary, path)
PY
)
as_bridge python3 -c "$EDIT" "$BRIDGE_CONFIG" "$URL" "$NEW_DOOR"
echo "config: rooms.supervisor_url = $URL"

# set-integration-secret.sh reads the secret from stdin when it is not a
# terminal (the prompt is skipped), stores it, and restarts the bridge. The
# added newline is what its read needs.
if ! { secret_value; echo; } | bash "$BRIDGE_DEPLOY/set-integration-secret.sh" rooms; then
    rollback
    exit 1
fi

# The bridge must answer on its own origin.
LISTEN=$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1])).get("listen", "127.0.0.1:47820"))' "$BRIDGE_CONFIG")
ok=0
for attempt in 1 2 3 4 5 6 7 8 9 10; do
    if curl -fsS --max-time 3 "http://$LISTEN/.well-known/ember-bridge.json" >/dev/null 2>&1; then
        ok=1
        break
    fi
    sleep 1
done
if [ "$ok" -ne 1 ]; then
    echo "The bridge does not answer at http://$LISTEN after the change." >&2
    rollback
    exit 1
fi
rm -rf "$backup"

echo
echo "=== bridge ==="
systemctl is-active ember-bridge
echo "bridge: answers on http://$LISTEN and uses the supervisor at $URL"
echo "=== done ==="
