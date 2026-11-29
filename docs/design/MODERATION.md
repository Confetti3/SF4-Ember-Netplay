# Public room moderation

Trusted moderators can warn, mute, time out and ban players and close public rooms; everything applies to public features only (private rooms and invitations are untouched).

## Who a sanction lands on

A case lands on every identifier of the player: Ember ID and Discord account now; Steam account (Steam OpenID 2.0, matched to the in-game Steam ID) and device signals in later phases. Device signals are HMAC-hashed evidence shown to moderators only, never an automatic ban. Lookups go through every identifier, so a new Ember ID does not escape a case.

## Moderators

Moderators are members holding one of the Discord roles in bridge config `discord.moderation` (1 to a few role ids) of the guild `discord.guild_id`. Roles: Moderator, Ember Dev, Community Manager, Admin; one tier. The bridge checks the role live for each action through the Discord bot (cached 60 s, fails closed: if Discord cannot be asked, the action is refused). Moderators cannot hold cases. At most 30 changes per 10 minutes per moderator. Every change needs a reason (at most 512 bytes) and is written to the audit log.

## Sanctions

| Kind | What it does | Length |
|---|---|---|
| Warning | shown to the player; must be acknowledged before the next public room ticket | none; ends when acknowledged |
| Mute | can still play; cannot talk anywhere in public rooms and shows their Steam name instead of their Ember name; cannot create public rooms | one minute to one year |
| Timeout | cannot join or create public rooms until it ends | one minute to one year |
| Ban | cannot join or create public rooms | one minute to one year, or permanent until lifted |

Moderators can lift a case; the bridge reports whether each case is in force.

## The door

Public room join and create pass one check in the bridge, in this order: (1) code of conduct accepted at the current version, else refusal `conduct_required`; (2) a Discord account is connected, else `discord_required`, and it is at least `rooms.door.discord_min_age_days` days old (default 7; null turns the Discord rule off), else `discord_too_new`; (3) cases: a ban or timeout gives `sanctioned`, an unacknowledged warning gives `warning_pending`, and on create a mute also gives `sanctioned`. Room names are checked against the shared word lists (assets/chat-filter, the same lists and test cases the game's chat filter uses) and refused with `name_refused`. A room closed by a moderator ends with `closed_by_moderator`.

`rooms.door: null` turns the whole door off, for a bridge whose players' builds cannot show the code of conduct or a case yet (production while Stable lacks the screens). Everyone goes in; the room-name check still runs; moderators still list and close rooms, but the bridge opens no case (`/web/session` reports `cases: false` and the desk hides Warn, Mute, Timeout and Ban), since a case would be recorded and do nothing.

## Code of conduct

The code of conduct is versioned (version 1 now). Acceptance is stored per Ember ID. Changing the text in a way that matters raises the version in both the protocol (`CONDUCT_VERSION`) and the game (`ConductVersion`), and every player accepts again.

**Code of conduct**

Before you play in public rooms

Public rooms are open to everyone. To play in them, accept Ember's code of conduct. It covers everything you write and show: chat, your name and room names.

**Respect other players**

No hate speech, slurs, harassment, threats or sexual content. Do not target anyone for who they are.

**Play fair**

No cheating, no tampering with Ember or the game, and no abusing bugs to ruin other players' games.

**Keep it clean**

No spam or advertising, and do not pretend to be another player or a moderator.

**If you break it**

Ember's moderators act on what they see and what players report. Depending on what happened:

- Warning: you read it and acknowledge it before your next public room.
- Mute: you can still play, but you cannot chat or create rooms, and others see your Steam name.
- Timeout: no public rooms for a while.
- Ban: no public rooms.

Cases apply to the accounts you connected, not just your Ember ID.

**Accept**

Accept the code of conduct and continue. You are asked again only when it changes.

**Not now**

Public rooms stay closed until you accept. Private rooms are not affected.

## Moderator desk

The bridge web desk (/desk) shows moderators the open public rooms and player files and lets them open cases, lift them and close rooms. Reading works with the game's sign-in or a desk session. Changes need the CSRF header and a desk session that proved the moderator: opened from the game, or signed in with Discord on /mod. Non-moderators never see the moderation pages.

/mod is the moderators' own page, linked from nowhere and sent with `X-Robots-Tag: noindex`. It signs in with Discord through the bridge's existing Discord app and callback (`/v1/discord/callback`, state marked `web.`, single use, tied to the browser by a cookie, ten minutes). The sign-in finishes only for a Discord account linked to an Ember ID that holds a moderator role at that moment, and the role is read again on every action. The session is the desk's usual one: an HttpOnly, SameSite=Lax, Secure cookie, at most 12 hours and 2 hours idle, listed in the game's web sessions where the player can end it. A site sign-in alone still makes no moderator change.

## Client

The public rooms panel owns the moderation flow (src/ui/ModerationGate.cxx). When a join or create is refused with `conduct_required`, the game shows the code of conduct; accepting sends `conduct_accept` with the game's conduct version and then asks for the room again. On `warning_pending` or `sanctioned` the helper passes only the reason, so the game reads the player's standing (`moderation_standing`) and shows the case behind the refusal: its reason, what it does, when it ends (local time, or never) and how to appeal. A warning is acknowledged with `warning_acknowledge` and the room is asked for again; a timeout or ban only explains. If the case ended between the refusal and the read, the room is asked for again at once. Leaving either screen drops the refused request.

In a public room another member can be reported (src/netplay/PlayerReports.hxx decides, src/ui/ApplicationShell__Report.cxx asks). Report is the last choice of their popout and the last row of their page, offered only for a member whose ticket carried a card token, in a room the panel joined whose bridge lists the `reports` feature (the helper says so beside the room's admission). Private rooms and invitations offer nothing. Report opens a page titled with the player's name: the six reasons (Hate speech, Harassment, Offensive name, Spam, Cheating, Something else) and Back. A reason asks once ("Report Player 2 for spam?", Cancel first), and Report sends `player_report` with the room, the card token and the reason code; the reasons wait while it is in flight, 65 s at most. How it ended is a toast: reported (the page closes), not shared a public room in the last two hours (`not_together`), today's ten spent (`rate_limited`), or could not be sent (anything else, no answer included). A member the bridge took a report of is already reported for the rest of the run in that room, and nothing is sent again.

## Who was in a room, finding a player, reports

The bridge records each ticket it issues for a public room (`room_admissions`: room, Ember ID, when last), and keeps it seven days. Being admitted is not being there still: the bridge is not told who left.

- **A room's players.** The desk lists everyone a room admitted, latest first, with their card name, Discord account and whether a case is in force (`GET /v1/moderation/rooms/{room_id}/players`).
- **Finding a player.** A moderator searches by Ember ID, Discord user ID, or the first letters of a card name or Discord username (`GET /v1/moderation/players?q=`, two to 64 bytes, at most 20 players).
- **Reports.** A player reports another from the game (`POST /v1/moderation/reports`: the room, the reported player's card token as the room shows it, and a reason code; no text). The bridge takes it when the room admitted both in the last two hours, once per reporter, reported player and room, at most ten reports a day per reporter; it never tells the reported player. The desk's queue lists each reported player with how many players reported them and the reasons, never who reported. A report stays open for two weeks, until a moderator sets the player's reports aside with a reason (audited as `moderation.dismiss_reports`) or opens a case on them. The bridge lists the `reports` feature, and the game sends reports from a room's member page ("Client").

Reading these needs a moderator, as every other moderation read; setting reports aside is a change like any other.

## Phases

1. Door, cases, desk, conduct (this change)
2. Enforcement inside the room host (mute applied where chat is accepted, forced Steam name)
3. Steam OpenID linking
4. In-game moderator tools and a Discord mod log
5. Device signals
6. Discord `/mod` commands
