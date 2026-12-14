#!/usr/bin/env bash
# Read on stdin by ram-lock. Keep this body in one function: children never consume script input.
set -eo pipefail
main() {
    local src=$1 job=$2 revision=$3 branch=$4 rooms=$5 network=$6 quality=$7
    local root=${src%/*} output=$job/services
    cd "$src"
    test -z "$(git status --porcelain --untracked-files=all)" || { echo 'Dirty laptop publish tree'; return 1; }
    test "$(git branch --show-current)" = "$branch"
    if test -f "$job/source.bundle"; then
        git fetch --no-tags "$job/source.bundle" HEAD
        test "$(git rev-parse FETCH_HEAD)" = "$revision"
        rm "$job/source.bundle"
    fi
    git checkout -q -B "$branch" "$revision"
    test "$(git rev-parse HEAD)" = "$revision"
    cp "$job/build-target.json" "$root/build-target.json"
    mkdir "$output"
    export SF4_PUBLISH_CHECKOUT=${src##*/}
    if ! systemctl is-active --quiet gdm; then
        trap '"$HOME/ai/model-mode.sh" on' EXIT
        "$HOME/ai/model-mode.sh" off
    fi
    "$root/build.sh" "$job/build.log" -CompilerCache -Symbols
    grep -q '^BUILD-CURRENT EXIT 0 ' "$job/build.log"
    source "$HOME/sf4/env.sh"
    export RUSTC_WRAPPER=sccache
    export SCCACHE_SERVER_PORT=4229 SCCACHE_DIR="$root/sccache-$SF4_PUBLISH_CHECKOUT"
    if [[ $network == 1 ]]; then
        export SF4E_TEST_EMULATOR="$HOME/sf4/bin/ember-wine" DISPLAY=${DISPLAY:-:0} XDG_RUNTIME_DIR=/run/user/$(id -u)
        pwsh -NoProfile -File scripts/test-current-network.ps1 -IncludeLargeRooms -OutputDirectory "$job/network" > "$job/network.log" 2>&1
        cp "$job/network/network-provenance.json" "$output/"
    fi
    if [[ $quality == 1 ]]; then
        python3 scripts/test-full-quality-linux.py "$src" "$job/quality" +1.98.0 > "$job/quality.log" 2>&1
        cp "$job/quality/linux-quality.json" "$output/"
    fi
    if [[ $rooms == 1 ]]; then
        # Archive the committed bytes, not the cross checkout's CRLF Rust/SQL inputs.
        git archive --format=tar.gz -o "$job/services.tgz" "$revision" src rust server
        bash scripts/build-nightly-room-hosts.sh "$revision" "$job/services.tgz" "$output" "$job/quality/sf4e-room-host" > "$job/services.log" 2>&1
        rm "$job/services.tgz"
    fi
    test "$(git rev-parse HEAD)" = "$revision"
    test -z "$(git status --porcelain --untracked-files=all)"
    echo "$revision" > "$output/DEPLOY_COMMIT"
}
main "$@" </dev/null
