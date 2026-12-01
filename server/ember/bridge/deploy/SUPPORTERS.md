# The Ember Supporter mark

A player whose Discord account holds the supporter role in Ember's Discord
server gets a heart on their card and beside their own points. The bridge
reads the role itself: every `refresh_minutes` (15 by default) it pages the
server's member list with the Ember application's bot and keeps the user IDs
holding the role in memory. Nothing is stored and there is no migration. A
new or lapsed supporter is seen at the next sync. If Discord fails, the last
good set is kept for 24 hours, then nobody is marked until a sync succeeds.
Answers carry only `"supporter": true`, never an ID or a name. It is off
until configured.

## What it needs

1. The Ember application (the one players sign in with, `discord.client_id`)
   has a bot, with the **Server Members** privileged intent switched on
   (Developer Portal, the application, Bot, Privileged Gateway Intents).
2. That bot is in Ember's server. It needs no permissions to list members:
   invite it with
   `https://discord.com/oauth2/authorize?client_id=<client id>&scope=bot&permissions=0`.
3. The bot token in the integration secrets:

   ```
   sudo bash ~/ember-bridge-staging/set-integration-secret.sh discord-bot
   ```

   (`~/ember-bridge/` for production). The token is pasted at a hidden
   prompt; the bridge restarts. The same token would also send the desk's
   private match messages (`delivery::dms`), but only on a bridge with a
   `desk`, which neither tenants file configures.
4. In the instance's tenants file (`tenants.staging.json`, `tenants.json`),
   the server and the role under `discord`:

   ```json
   "discord": {
     "client_id": "1546980049692135514",
     "guild_id": "<Ember's server ID>",
     "supporters": {
       "role_id": "1553295869262958653"
     }
   }
   ```

   Optional: `"refresh_minutes"` (5 to 240, default 15) and `"enabled":
   false` to switch it off while keeping the IDs. Apply it with the
   instance's `setup.sh`. The same keys can instead be set in the installed
   bridge.json: a deploy keeps every key the tenants file does not name
   (`Config::deployed`).

## Checking it

Each sync writes one line to the bridge's log, counts only:

```
sudo journalctl -u ember-bridge-staging -n 50 | grep supporters:
supporters: synced, 40 supporters of 2203 members in 812 ms
```

A failure says why (`Discord refused the member list (403)` is a missing
intent or a bot not in the server; `401` a wrong token) and whether the last
good set is still in use. `supporters: off, no discord_bot_token` at start
means step 3 is missing.

The client reads the mark from the bridge whatever its version says: a
bridge without it simply never sends it, so no capability is listed.
