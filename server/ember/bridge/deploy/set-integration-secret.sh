#!/usr/bin/env bash
# Stores a secret the bridge needs to call another service, then restarts it.
# Run as one of:
#   sudo bash ~/ember-bridge/set-integration-secret.sh discord
#       Discord's client secret (Developer Portal, the Ember application, OAuth2).
#   sudo bash ~/ember-bridge/set-integration-secret.sh discord-bot
#       The Ember application's bot token (Developer Portal, the Ember
#       application, Bot, Reset Token): private match messages and the
#       supporter mark (SUPPORTERS.md).
#   sudo bash ~/ember-bridge/set-integration-secret.sh site <site-id>
#       The client secret of that sign-in site's OAuth application, such as
#       challonge or startgg (the `id` of its entry in sign_in_sites).
#   sudo bash ~/ember-bridge/set-integration-secret.sh rooms
#       The shared secret of the room supervisor's loopback API (public rooms).
#   sudo bash ~/ember-bridge/set-integration-secret.sh blumint <connection-id>
#       The API key BluMint issued for that connection, such as blumint-partner-staging.
#   sudo bash ~/ember-bridge/set-integration-secret.sh result <connection-id>
#       The secret that connection's results are signed with (ember-bridge result-secret).
#   sudo bash ~/ember-bridge/set-integration-secret.sh archive [/etc/rustfs-archive/rustfs.env]
#       The replay archive bucket's secret key (archive_secret_key). With the
#       archive's credentials file (server/ember/archive-site/deploy) it is
#       read from there, RUSTFS_SECRET_KEY, instead of pasted.
# These store the production bridge's secrets. The copy in another
# instance's folder stores that instance's, as setup.sh picks its bridge:
#   sudo bash ~/ember-bridge-staging/set-integration-secret.sh discord
#
# The secret is pasted at a hidden prompt, so it never appears on the screen,
# in the shell history or on a command line. It is written to
# /var/lib/ember-bridge/integrations.json (0600, owned by ember-bridge; for
# staging, the same names with -staging), which backups leave out and a
# restore leaves in place. Pasting nothing removes it.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/instance.sh"
bridge_instance "$HERE" operator || exit 2
FILE=$STATE/integrations.json

[ "$(id -u)" -eq 0 ] || { echo "Run with sudo." >&2; exit 1; }
case "${1:-}" in
    discord) what="Discord client secret"; key=discord ;;
    discord-bot) what="Discord bot token"; key=discord-bot ;;
    site)
        [[ "${2:-}" =~ ^[a-z0-9-]{1,32}$ && "$2" != discord ]] || { echo "usage: set-integration-secret.sh site <site-id> (not discord, which has its own)" >&2; exit 2; }
        what="client secret of sign-in site $2"; key="site_client_secrets/$2" ;;
    rooms) what="room supervisor secret"; key=rooms ;;
    blumint)
        [[ "${2:-}" =~ ^[a-z][a-z0-9-]{0,63}$ ]] || { echo "usage: set-integration-secret.sh blumint <connection-id>" >&2; exit 2; }
        what="BluMint API key for $2"; key="api_keys/$2" ;;
    result)
        [[ "${2:-}" =~ ^[a-z][a-z0-9-]{0,63}$ ]] || { echo "usage: set-integration-secret.sh result <connection-id>" >&2; exit 2; }
        what="result secret for $2"; key="result_secrets/$2" ;;
    archive) what="replay archive secret key"; key=archive ;;
    *) echo "usage: set-integration-secret.sh discord | discord-bot | rooms | site <site-id> | blumint <connection-id> | result <connection-id> | archive [credentials file]" >&2; exit 2 ;;
esac
[ -d "$STATE" ] || { echo "Install $NAME first (setup.sh)." >&2; exit 1; }

if [ "$key" = archive ] && [ -n "${2:-}" ]; then
    secret=$(sed -n 's/^RUSTFS_SECRET_KEY=//p' "$2")
    [ -n "$secret" ] || { echo "No RUSTFS_SECRET_KEY in $2." >&2; exit 1; }
else
    read -r -s -p "Paste the $what, then press Enter: " secret
    echo
fi

# Root hands the secret over on stdin; the service account writes its own file.
WRITE=$(cat <<'PY'
import json, os, sys, tempfile
path, key = sys.argv[1], sys.argv[2]
secret = sys.stdin.read().strip()
data = {"format": "ember-bridge-integrations", "version": 1}
if os.path.exists(path):
    with open(path) as file:
        data = json.load(file)
if key == "discord":
    data.pop("discord_client_secret", None)
    if secret:
        data["discord_client_secret"] = secret
elif key == "discord-bot":
    data.pop("discord_bot_token", None)
    if secret:
        data["discord_bot_token"] = secret
elif key == "rooms":
    data.pop("rooms_supervisor_secret", None)
    if secret:
        data["rooms_supervisor_secret"] = secret
elif key == "archive":
    data.pop("archive_secret_key", None)
    if secret:
        data["archive_secret_key"] = secret
else:
    table, connection = key.split("/", 1)
    keys = data.setdefault(table, {})
    keys.pop(connection, None)
    if secret:
        keys[connection] = secret
os.umask(0o077)
handle, temporary = tempfile.mkstemp(dir=os.path.dirname(path), prefix=".integrations.json.")
with os.fdopen(handle, "w") as file:
    json.dump(data, file, indent=2)
    file.write("\n")
os.replace(temporary, path)
PY
)
printf '%s' "$secret" | sudo -u "$NAME" python3 -c "$WRITE" "$FILE" "$key"
unset secret

systemctl restart "$NAME"
sleep 2
if systemctl is-active --quiet "$NAME"; then
    echo "Stored. The bridge restarted."
else
    echo "Stored, but the bridge did not start; see: sudo journalctl -u $NAME -n 30" >&2
    exit 1
fi
