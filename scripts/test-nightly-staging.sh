#!/usr/bin/env bash
# Only inert text fixtures in an isolated directory; never SSH or execute a binary.
set -euo pipefail
script_dir=$(cd -- "$(dirname -- "$0")" && pwd)
fixture=$(mktemp -d)
trap 'rm -rf -- "$fixture"' EXIT
id=$(printf 'sidecar fixture' | sha256sum | awk '{print $1}')
host_hash=$(printf 'host fixture' | sha256sum | awk '{print $1}')
net_hash=$(printf 'helper fixture' | sha256sum | awk '{print $1}')
token=00000000000000000000000000000001
run_stage() { bash "$script_dir/stage-nightly-room-hosts.sh" "$root" "$id" "$host_hash" "$net_hash" "$token" "$1" "$fixture"; }
upload_pair() {
    run_stage prepare
    incoming="$fixture/$root/.incoming-$id-$token"
    printf 'host fixture' > "$incoming/sf4e-room-host"
    printf 'helper fixture' > "$incoming/sf4-net"
}
for root in ember-rooms ember-rooms-box; do
    case "$root" in
        ember-rooms) final="$fixture/ember-rooms/builds/$id" ;;
        ember-rooms-box) final="$fixture/ember-rooms-box/lib/builds/$id" ;;
    esac
    incoming="$fixture/$root/.incoming-$id-$token"
    unrelated="$fixture/$root/.incoming-$id-00000000000000000000000000000002"
    mkdir -p "$unrelated"
    printf 'unrelated bytes' > "$unrelated/sf4-net"
    # scp failure never invokes commit: clean only this upload, then retry.
    run_stage prepare
    printf 'partial' > "$incoming/sf4e-room-host"
    run_stage cleanup
    run_stage cleanup
    test ! -e "$incoming" && test ! -e "$final"
    [[ $(cat "$unrelated/sf4-net") == 'unrelated bytes' ]]
    # A stopped publisher leaves the token-owned directory; recovery removes it.
    run_stage prepare
    printf 'interrupted upload' > "$incoming/sf4-net"
    run_stage cleanup
    test ! -e "$incoming"
    upload_pair
    # Simulate interrupted/truncated scp: no incomplete build becomes visible.
    printf 'partial' > "$incoming/sf4-net"
    if run_stage commit; then echo 'Accepted truncated upload' >&2; exit 1; fi
    test ! -e "$final"
    test ! -e "$incoming"
    upload_pair
    run_stage commit
    test ! -e "$incoming"
    test -x "$final/sf4e-room-host" && test -x "$final/sf4-net"
    upload_pair
    run_stage commit
    test ! -e "$incoming"
    # Existing build IDs, including partial pre-existing folders, are immutable.
    printf 'existing different bytes' > "$final/sf4-net"
    upload_pair
    if run_stage commit; then echo 'Accepted different existing pair' >&2; exit 1; fi
    [[ $(cat "$final/sf4-net") == 'existing different bytes' ]]
    rm -- "$final/sf4-net"
    upload_pair
    if run_stage commit; then echo 'Accepted incomplete existing pair' >&2; exit 1; fi
    test ! -e "$final/sf4-net"
    [[ $(cat "$final/sf4e-room-host") == 'host fixture' ]]
    [[ $(cat "$unrelated/sf4-net") == 'unrelated bytes' ]]
done
echo 'PASS staging on both roots: failed/interrupted upload cleanup, unrelated upload preservation, atomic pair and immutable identities'
