#!/usr/bin/env bash
# Exercises connect-bridge.sh against a mock server: no root, no systemd, no
# network. Run as: bash test-connect-bridge.sh
#
# Every server path lives under a temporary folder (EMBER_ROOMS_ROOT), and
# stand-ins for systemctl, curl and sleep come first on PATH. The supervisor
# always answers; the bridge answers on its origin unless BRIDGE_DOWN is set.
# ember-bridge/set-integration-secret.sh beside the script is a stand-in that
# stores the secret it reads and restarts the bridge.
set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/stubs"

cat > "$T/stubs/systemctl" <<'EOF'
#!/usr/bin/env bash
echo "systemctl $*" >> "$STUB_LOG"
[ "$1" = is-active ] && echo active
exit 0
EOF
cat > "$T/stubs/curl" <<'EOF'
#!/usr/bin/env bash
cat > /dev/null
for last in "$@"; do :; done
case "$last" in
    */health) echo ok ;;
    */rooms) echo '[]' ;;
    */.well-known/ember-bridge.json) [ -z "${BRIDGE_DOWN:-}" ] || exit 7 ;;
    *) exit 22 ;;
esac
EOF
printf '#!/bin/sh\nexit 0\n' > "$T/stubs/sleep"
chmod +x "$T"/stubs/*
export PATH="$T/stubs:$PATH"

pass=0
fail=0
check() {
    local label=$1
    shift
    if "$@"; then
        pass=$((pass + 1))
        echo "  ok   $label"
    else
        fail=$((fail + 1))
        echo "  FAIL $label"
    fi
}
mentions() { grep -q -- "$1" "$OUT"; }
failed() { [ "$RC" -ne 0 ]; }
succeeded() { [ "$RC" -eq 0 ]; }
unchanged() { cmp -s "$T/$CASE/before.json" "$BRIDGE_CONFIG"; }
nothing_started() { ! grep -q "start\|restart" "$STUB_LOG"; }
# rooms_is <python expression over rooms> : true when it holds in bridge.json.
rooms_is() {
    python3 -c 'import json, sys; rooms = json.load(open(sys.argv[1]))["rooms"]; sys.exit(0 if eval(sys.argv[2]) else 1)' \
        "$BRIDGE_CONFIG" "$1"
}

# new_case <name> <bridge.json contents>: a fresh server root and a copy of
# the script beside its stand-in ember-bridge deploy folder.
new_case() {
    CASE=$1
    export EMBER_ROOMS_ROOT=$T/$CASE/root
    export STUB_LOG=$T/$CASE/systemctl.log
    unset BRIDGE_DOWN
    OUT=$T/$CASE/out.txt
    local home=$T/$CASE/home
    mkdir -p "$home/ember-rooms" "$home/ember-bridge" "$EMBER_ROOMS_ROOT/var/lib/ember-bridge" \
        "$EMBER_ROOMS_ROOT/usr/local/lib/ember-bridge" "$EMBER_ROOMS_ROOT/etc/ember-rooms"
    cp "$HERE/connect-bridge.sh" "$home/ember-rooms/"
    SCRIPT=$home/ember-rooms/connect-bridge.sh
    cat > "$home/ember-bridge/set-integration-secret.sh" <<'EOF'
#!/usr/bin/env bash
read -r secret
python3 - "$EMBER_ROOMS_ROOT/var/lib/ember-bridge/integrations.json" "$1" "$secret" <<'PY'
import json, os, sys
path, kind, secret = sys.argv[1:]
stored = json.load(open(path)) if os.path.exists(path) else {}
stored[f"{kind}_supervisor_secret"] = secret
json.dump(stored, open(path, "w"))
PY
systemctl restart ember-bridge
EOF
    printf 'ELF ember-bridge supervisor_url\n' > "$EMBER_ROOMS_ROOT/usr/local/lib/ember-bridge/ember-bridge"
    printf 'supervisor-secret\n' > "$EMBER_ROOMS_ROOT/etc/ember-rooms/supervisor.secret"
    printf '{"bind": "127.0.0.1:47830", "secret_file": "%s"}\n' \
        "$EMBER_ROOMS_ROOT/etc/ember-rooms/supervisor.secret" > "$EMBER_ROOMS_ROOT/etc/ember-rooms/config.json"
    BRIDGE_CONFIG=$EMBER_ROOMS_ROOT/var/lib/ember-bridge/bridge.json
    printf '%s\n' "$2" > "$BRIDGE_CONFIG"
    cp "$BRIDGE_CONFIG" "$T/$CASE/before.json"
    : > "$STUB_LOG"
}
run() {
    bash "$SCRIPT" "$@" > "$OUT" 2>&1
    RC=$?
}

DISCORD='"integration_secrets": "integrations.json", "discord": {"client_id": "1"}'
PLAIN='"integration_secrets": "integrations.json"'
URL=http://127.0.0.1:47830

echo "1. a bridge without rooms and no --door"
new_case no-choice "{ $DISCORD }"
run
check "refused" failed
check "says to choose a door" mentions "--door open"
check "bridge.json unchanged" unchanged
check "no backup, no restart" nothing_started

echo "2. a --door that is neither open nor checked"
new_case bad-door "{ $DISCORD }"
run --door maybe
check "usage, exit 2" test "$RC" -eq 2
check "names --door in the usage" mentions "--door open|checked"
check "bridge.json unchanged" unchanged
run --door
check "a --door with no value is refused too" test "$RC" -eq 2

echo "3. a new block with --door open"
new_case open "{ $DISCORD }"
run --door open
check "exits 0" succeeded
check "the door is null" rooms_is 'rooms == {"door": None, "supervisor_url": "'$URL'"}'
check "the backup ran first" grep -q "start ember-bridge-backup.service" "$STUB_LOG"
check "the secret is stored" grep -q supervisor-secret "$EMBER_ROOMS_ROOT/var/lib/ember-bridge/integrations.json"

echo "4. a new block with --door checked"
new_case checked "{ $DISCORD }"
run --door checked
check "exits 0" succeeded
check "every check is on, Steam or Discord" rooms_is 'rooms["door"] == {}'
new_case checked-plain "{ $PLAIN }"
run --door checked
check "without Discord, exits 0" succeeded
check "without Discord, a Steam account alone" rooms_is 'rooms["door"] == {"discord_min_age_days": None}'

echo "5. an existing block keeps its door and its other keys"
new_case existing "{ $DISCORD, \"rooms\": {\"door\": null, \"skill_badges\": true, \"developers\": [\"7\"], \"supervisor_url\": \"http://127.0.0.1:1\"} }"
run --replace-supervisor
check "exits 0 without --door" succeeded
check "door, badges and developers kept" rooms_is 'rooms == {"door": None, "skill_badges": True, "developers": ["7"], "supervisor_url": "'$URL'"}'
run --door open
check "running again with the same door changes nothing" succeeded
check "says it is connected" mentions "already connected"
cp "$BRIDGE_CONFIG" "$T/$CASE/before.json"
run --door checked
check "a --door the block's door is not is refused" failed
check "names the door it has" mentions "rooms.door is null"
check "bridge.json unchanged" unchanged

echo "6. an existing block with a checked door"
new_case existing-checked "{ $DISCORD, \"rooms\": {\"door\": {\"discord_min_age_days\": 3}, \"supervisor_url\": \"$URL\"} }"
run --door open
check "--door open is refused" failed
check "bridge.json unchanged" unchanged
run --door checked
check "--door checked exits 0" succeeded
check "--door checked keeps its settings" rooms_is 'rooms["door"] == {"discord_min_age_days": 3}'

echo "7. a block without a door is still refused"
new_case no-door "{ $DISCORD, \"rooms\": {\"skill_badges\": true} }"
run --door open
check "refused" failed
check "says the block lacks rooms.door" mentions "without rooms.door"
check "bridge.json unchanged" unchanged
check "no backup, no restart" nothing_started

echo "8. a bridge that does not come back gets bridge.json back"
new_case down "{ $DISCORD }"
export BRIDGE_DOWN=1
run --door open
check "fails" failed
check "says it put bridge.json back" mentions "Put bridge.json back"
check "bridge.json put back" unchanged

echo
echo "passed $pass, failed $fail"
[ "$fail" -eq 0 ]
