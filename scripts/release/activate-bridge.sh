#!/usr/bin/env bash
# Called under sudo on the VPS. Preserve the existing tenant, unit and backup policy.
set -euo pipefail
[[ $EUID == 0 && -n ${SUDO_USER:-} && $2 =~ ^[0-9a-f]{64}$ ]]
case $1 in
    stable) name=ember-bridge ;;
    nightly) name=ember-bridge-staging ;;
    *) exit 2 ;;
esac
home=$(getent passwd "$SUDO_USER" | cut -d: -f6)
kit=$home/$name
installed=/usr/local/lib/$name/ember-bridge
stage=$(dirname "$0")/ember-bridge
backup=/var/backups/$name
check() { printf '%s  %s\n' "$2" "$1" | sha256sum --check --quiet; }
check "$stage" "$2"
if check "$installed" "$2" 2>/dev/null; then
    systemctl is-active --quiet "$name"
    exit 0
fi
cmp "$installed" "$kit/bin/ember-bridge"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
install -m 0755 "$stage" "$work/new"
check "$work/new" "$2"
since=$(date -u +%Y%m%dT%H%M%SZ)
systemctl start "$name-backup.service"
latest=$(find "$backup" -maxdepth 1 -type f -name 'bridge-[0-9]*Z.sqlite3' -printf '%f\n' | sort | tail -1)
[[ -n $latest && ! $latest < bridge-$since.sqlite3 ]]
"$work/new" rehearse "$backup/$latest" "$work/database.sqlite3"
# Keep the previous executable with its backup; never roll back a live database automatically.
install -m 0700 "$installed" "$backup/$latest.previous-bridge"
install -o "$SUDO_USER" -m 0755 "$work/new" "$kit/bin/ember-bridge"
if ! bash "$kit/setup.sh"; then
    install -o "$SUDO_USER" -m 0755 "$backup/$latest.previous-bridge" "$kit/bin/ember-bridge"
    exit 1
fi
check "$installed" "$2"
systemctl is-active --quiet "$name"
