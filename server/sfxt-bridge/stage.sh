#!/usr/bin/env bash
# Assembles the folder setup.sh runs from (SFxT Ember's
# docs/design/PUBLIC_ROOMS.md), on this machine, from this checkout and four
# Linux binaries. Copying it to the VPS is a separate, deliberate step:
#
#   bash server/sfxt-bridge/stage.sh <ember-bridge> <ember-rooms> <sfxte-room-host> <sf4-net> <SFxT commit> <out folder>
#   scp -r <out folder> vps:ember-sfxt-rooms
#
# Build them on Linux from the library commit staged here: the bridge with
# `cargo build --release --locked -p ember-bridge` and the supervisor with
# `-p ember-rooms` in server/ember and server/ember-rooms, sf4-net with
# `cargo build --profile server --locked` in rust/sf4-net, and the room host
# with SFxT Ember's `scripts/build-room-host-linux.sh <this checkout>` at
# <SFxT commit>, which writes the build family it serves beside it
# (<sfxte-room-host>.family).
# The folder holds:
#   setup.sh                the phases
#   ember-bridge            the binary ember-bridge-sfxt runs
#   ember-rooms             the binary the SFxT supervisor runs
#   ember-rooms-sfxt.service  its unit: SF4's supervisor unit with the SFxT
#                           instance's names, and its memory and task limits
#                           sized for its 24 rooms (40 MB each)
#   bridge-deploy/          the bridge's deploy files (setup.sh, instance.sh,
#                           units, nginx templates, tenants.sfxt.json), copied
#                           into ~/ember-bridge-sfxt by the bridge phase
#   room-build/             sfxte-room-host, sf4-net and BUILD_FAMILY
#                           ("sfxt/<version>/", from <sfxte-room-host>.family
#                           and confirmed by the room host itself)
#   DEPLOY_COMMIT           the library and SFxT commits
#   SHA256SUMS              every file above; setup.sh refuses a folder that differs
set -euo pipefail
[ $# -eq 6 ] || { sed -n '2,30p' "$0"; exit 2; }
BRIDGE=$1 SUPERVISOR=$2 HOST=$3 HELPER=$4 SFXT_COMMIT=$5 OUT=$6
REPO=$(cd "$(dirname "$0")/../.." && pwd)
for f in "$BRIDGE" "$SUPERVISOR" "$HOST" "$HELPER"; do
    [ -f "$f" ] && head -c 4 "$f" | grep -q $'\x7fELF' || { echo "$f is not a Linux binary." >&2; exit 1; }
done
[[ "$SFXT_COMMIT" =~ ^[0-9a-f]{7,40}$ ]] || { echo "$SFXT_COMMIT is not a commit." >&2; exit 1; }
[ ! -e "$OUT" ] || { echo "$OUT exists; give a new folder." >&2; exit 1; }

# The family the room host serves, from the file its build wrote beside it
# (<sfxte-room-host>.family), confirmed by the host itself: it takes an id of
# that family as far as starting the helper (its catalog check comes first, so
# with no helper it closes "helper_unavailable") and refuses another version's.
read -r VERSION < "$HOST.family" || { echo "No $HOST.family: build the room host with scripts/build-room-host-linux.sh." >&2; exit 1; }
[[ "$VERSION" =~ ^sfxt/[0-9A-Za-z.+-]+/$ ]] || { echo "$HOST.family names no build family: $VERSION" >&2; exit 1; }
LINE='{"room_id":"0123456789abcdef0123456789abcdef","name":"check","capacity":2,"build_id":"%s","bridge_id":"brg_check","ticket_key":"key","ticket_kid":"kid","helper":"/nonexistent","game":"sfxt"}'
answer() { printf "$LINE\n" "$1" | timeout 10 "$HOST" 2>/dev/null | grep -o '"reason":"[a-z_]*"' | head -1 || true; }
[ "$(answer "${VERSION}0000000000000000")" = '"reason":"helper_unavailable"' ] &&
    [ "$(answer "sfxt/0.0.0-check/0000000000000000")" = '"reason":"other_build"' ] ||
    { echo "The room host does not serve $VERSION alone." >&2; exit 1; }

mkdir -p "$OUT/bridge-deploy/nginx" "$OUT/room-build"
cp "$REPO/server/sfxt-bridge/setup.sh" "$OUT/"
cp "$BRIDGE" "$OUT/ember-bridge"
cp "$SUPERVISOR" "$OUT/ember-rooms"
D=$REPO/server/ember/bridge/deploy
cp "$D"/setup.sh "$D"/instance.sh "$D"/backup.sh "$D"/restore.sh "$D"/set-integration-secret.sh \
    "$D"/ember-bridge.service.in "$D"/ember-bridge-backup.service.in "$D"/ember-bridge-backup.timer.in \
    "$D"/tenants.sfxt.json "$OUT/bridge-deploy/"
cp "$D"/nginx/bridge.conf.in "$D"/nginx/ember-bridge-zone.conf "$OUT/bridge-deploy/nginx/"
cp "$HOST" "$OUT/room-build/sfxte-room-host"
cp "$HELPER" "$OUT/room-build/sf4-net"
printf '%s\n' "$VERSION" > "$OUT/room-build/BUILD_FAMILY"
{
    echo "# Made from server/ember-rooms/deploy/ember-rooms.service by server/sfxt-bridge/stage.sh: the SFxT"
    echo "# supervisor's names, and limits for its 24 rooms (MemoryMax 24 x 40M plus the supervisor)."
    sed -e 's#ember-rooms#ember-rooms-sfxt#g' -e 's#^Description=.*#Description=Ember public room supervisor (SFxT)#' \
        -e 's#^MemoryMax=.*#MemoryMax=1200M#' -e 's#^MemorySwapMax=.*#MemorySwapMax=256M#' -e 's#^TasksMax=.*#TasksMax=512#' \
        "$REPO/server/ember-rooms/deploy/ember-rooms.service"
} > "$OUT/ember-rooms-sfxt.service"
grep -q '^ExecStart=/usr/local/lib/ember-rooms-sfxt/ember-rooms-sfxt /etc/ember-rooms-sfxt/config.json$' "$OUT/ember-rooms-sfxt.service" ||
    { echo "SF4's supervisor unit changed shape: check $OUT/ember-rooms-sfxt.service by hand." >&2; exit 1; }
printf 'library %s\nsfxt %s\n' "$(git -C "$REPO" rev-parse HEAD)" "$SFXT_COMMIT" > "$OUT/DEPLOY_COMMIT"
chmod 0755 "$OUT/setup.sh" "$OUT/ember-bridge" "$OUT/ember-rooms" "$OUT/bridge-deploy"/*.sh \
    "$OUT/room-build/sfxte-room-host" "$OUT/room-build/sf4-net"
(cd "$OUT" && find . -type f ! -name SHA256SUMS | sed 's#^\./##' | LC_ALL=C sort | xargs sha256sum > SHA256SUMS)
echo "Staged $(wc -l < "$OUT/SHA256SUMS") files in $OUT: room build $VERSION, bridge $(sha256sum "$BRIDGE" | cut -c1-8), supervisor $(sha256sum "$SUPERVISOR" | cut -c1-8), library $(git -C "$REPO" rev-parse --short HEAD), SFxT $SFXT_COMMIT."
