# Public room moderation

Trusted moderators can warn, mute, time out and ban players and close public rooms; everything applies to public features only (private rooms and invitations are untouched).

## Who a sanction lands on

A case lands on every identifier of the player: the Ember ID, the Discord account connected to it, and the Steam account it proved last (STEAM_PROOF.md: the game sends its Steam ticket, and the bridge checks Steam's signature on it). A Steam proof opens the door until the ticket's own expiry (21 days after Steam made the ticket, not after the proof), but the account it named stays the player's for cases until a newer proof names another. Device signals come in a later phase: HMAC-hashed evidence shown to moderators only, never an automatic ban. Lookups go through every identifier, so a new Ember ID with the same Discord or Steam account does not escape a case, and an account connected or proved while a case is in force takes the case on (`sanction_subjects` kinds `ember`, `discord`, `steam`). Where the door asks for no account (`discord_min_age_days: null` and `steam: false`), a case holds the Ember ID and whatever account the player chose to connect: `/web/session` says `cases_follow: "ember_id"` (else `"accounts"`) and the desk warns that a ban is easy to step around there.

## Moderators

Moderators are members holding one of the Discord roles in bridge config `discord.moderation` (1 to a few role ids) of the guild `discord.guild_id`. Roles: Moderator, Ember Dev, Community Manager, Admin; one tier. The bridge checks the role live for each action through the Discord bot (each answer kept 60 s for up to 256 accounts, the oldest forgotten first; fails closed: if Discord cannot be asked, or its member bucket is spent, the action is refused rather than waited for). Without `discord_bot_token` in the integration secrets nobody moderates, and the bridge says so once as it starts. Moderators open no case on another moderator and lift no case held by their own Ember ID, Discord account or Steam account; a case opened before someone got the role stays in force until another moderator lifts it. At most 30 changes per 10 minutes per moderator. Every change needs a reason (at most 512 bytes) and is written to the audit log.

## Sanctions

| Kind | What it does | Length |
|---|---|---|
| Warning | shown to the player; must be acknowledged before the next public room ticket | none; ends when acknowledged |
| Mute | can still join and play; cannot chat in public rooms ("In the room") or create one. The Ember name is still shown | one minute to one year |
| Timeout | cannot join or create public rooms until it ends | one minute to one year |
| Ban | cannot join or create public rooms | one minute to one year, or permanent until lifted |

A timeout or ban keeps its player out at the door only: a player already seated keeps their seat, silenced ("In the room"), and a room they created stays open until a moderator closes it (the player's file names that room). Moderators can lift a case; the bridge reports whether each case is in force. A lifted case is not put back (open a new one), and lifting it again is refused with `already_lifted`, who lifted it and when. Opening a case takes an `Idempotency-Key`, so a repeated request opens it once; a case may name the room it happened in, by its 32-hex room ID, which must be a room the bridge has.

## The door

Public room join and create pass one check in the bridge, in this order: (1) code of conduct accepted at the current version, else refusal `conduct_required`; (2) an account the door takes, from `rooms.door.steam` (default `true`: a Steam proof that has not lapsed) and `rooms.door.discord_min_age_days` (default 7: a connected Discord account at least that many days old; null takes none). Any account the door takes opens it. With no account it takes the refusal is `account_required` where it takes either, `discord_required` where it takes Discord alone and `steam_required` where it takes Steam alone; a Discord account too new, with no Steam proof, is `discord_too_new`; a door that takes neither asks for no account (STEAM_PROOF.md, "The door", has the table). (3) cases: a ban or timeout gives `sanctioned`, an unacknowledged warning gives `warning_pending`, and on create a mute also gives `sanctioned`. Room names are checked against the shared word lists (assets/chat-filter, the same lists and test cases the game's chat filter uses) and refused with `name_refused`; a rename the room host reports is held to the same rule (`moderation::words::room_name_ok`), and a refused one keeps the stored name. A room closed by a moderator ends with `closed_by_moderator`.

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
- Mute: you can still play, but you cannot chat or create rooms.
- Timeout: no public rooms for a while.
- Ban: no public rooms.

Cases apply to the accounts you connected, not just your Ember ID.

**Accept**

Accept the code of conduct and continue. You are asked again only when it changes.

**Not now**

Public rooms stay closed until you accept. Private rooms are not affected.

The text above is the game's own (`conduct.*` strings) and changes with it. Players report each other from a room's member page ("Client", "Who was in a room, finding a player, reports").

## Moderator desk

The bridge web desk (/desk) shows moderators the open public rooms, player files (with the public room the player has open now, which they can close from there) and the moderation log, and lets them open cases, lift them and close rooms. The log (`GET /v1/moderation/log`, newest first, 50 a page, `?before=` for the next) is read from the audit rows of moderators' changes: who did what (a case opened with its kind and length, a case lifted, a room closed), to whom (the case's player, or the room's name and creator while the bridge keeps the room), when and why. Case rows written before cases named their case number are not listed. A room close's reason is also kept on the room as `closed_note`; the log shows it from the audit row, which outlives the room. Reading works with the game's sign-in or a desk session. Changes need the CSRF header and a desk session that proved the moderator: opened from the game, or signed in with Discord on /mod. Non-moderators never see the moderation pages. The desk's top bar names its two sections, Tournaments and Moderation (the second only to a moderator), on every page past the desk's sign-in, and marks the one that is open; on /mod, Tournaments loads the desk.

/mod is the moderators' own page, linked from nowhere and sent with `X-Robots-Tag: noindex`. It signs in with Discord through the bridge's existing Discord app and callback (`/v1/discord/callback`, state marked `web.`, single use, tied to the browser by a cookie, ten minutes). The sign-in finishes only for a Discord account linked to an Ember ID that holds a moderator role at that moment, and the role is read again on every action. The session is the desk's usual one: an HttpOnly, SameSite=Lax, Secure cookie, at most 12 hours and 2 hours idle, listed in the game's web sessions where the player can end it. A site sign-in alone still makes no moderator change.

## Client

The public rooms panel owns the moderation flow (src/ui/ModerationGate.cxx). When a join or create is refused with `conduct_required`, the game shows the code of conduct; accepting sends `conduct_accept` with the game's conduct version and then asks for the room again. On `warning_pending` or `sanctioned` the helper passes only the reason, so the game reads the player's standing (`moderation_standing`) and shows the case behind the refusal: its reason, what it does, when it ends (local time, or never) and how to appeal. A warning is acknowledged with `warning_acknowledge` and the room is asked for again; a timeout or ban only explains. If the case ended between the refusal and the read, the room is asked for again at once. Leaving either screen drops the refused request.

Each of the two screens is a page to read, not a list to walk (src/ui/ModerationNotice.hxx). The gate builds what the page says (`ModerationGate::ConductNotice`, `CaseNotice`: a `ModerationNotice`) and one function draws it (`DrawModerationNotice`) as the screen's body: one centred column of at most 760 px, a card with a rule down its side (Ember's accent for the code of conduct and a mute, amber for a warning, red for a timeout or ban), the heading and what it means, then for a case the moderator's reason set apart as their own words, when it ends in this PC's time, and how to appeal; for the code of conduct, its four parts each under its heading. Everything is on the page at once. A page taller than the window scrolls with Up and Down and the wheel, and the actions stay under it. The actions are the screen's only rows, buttons on one line: Accept (asked once more before it is sent) and Not now under the code of conduct, I understand (asked once more) and Back under a warning, Back alone under any other case; the focus starts on the first. Speech reads the page's words from `GameMenu::pageWords` when the accessibility button is pressed, before the focused button's own description. The UI lab shows each page (`UiLab.exe --moderation conduct|warning|mute|timeout|ban|long`), and the render test shoots the same ones (`moderation-*`).

In a public room another member can be reported (src/netplay/PlayerReports.hxx decides, src/ui/ApplicationShell__Report.cxx asks). Report is the last choice of their popout and the last row of their page, offered only for a member whose ticket carried a card token, in a room the panel joined whose bridge lists the `reports` feature (the helper says so beside the room's admission). Private rooms and invitations offer nothing. Report opens a page titled with the player's name: the six reasons (Hate speech, Harassment, Offensive name, Spam, Cheating, Something else) and Back. A reason asks once ("Report Player 2 for spam?", Cancel first), and Report sends `player_report` with the room, the card token and the reason code; the reasons wait while it is in flight, 65 s at most. How it ended is a toast: reported (the page closes), not shared a public room in the last two hours (`not_together`), today's ten spent (`rate_limited`), or could not be sent (anything else, no answer included). A member the bridge took a report of is already reported for the rest of the run in that room, and nothing is sent again.

## Who was in a room, finding a player, reports

The bridge records each ticket it issues for a public room (`room_admissions`: room, Ember ID, when last), and keeps it while the room is open and seven days at least. Being admitted is not being there still: the bridge is not told who left.

- **A room's players.** The desk lists everyone a room admitted, latest first, with their card name, Discord account, Steam account (linked to its Steam profile) and whether a case is in force (`GET /v1/moderation/rooms/{room_id}/players`).
- **Finding a player.** A moderator searches by Ember ID, Discord user ID, whole Steam ID (every Ember ID that proved it), or the first letters of a card name or Discord username (`GET /v1/moderation/players?q=`, two to 64 bytes, at most 20 players).
- **Reports.** A player reports another from the game (`POST /v1/moderation/reports`: the room, the reported player's card token as the room shows it, and a reason code; no text). The bridge takes it when the two can have been in the room together in the last two hours (the room admitted both, and is open or closed less than two hours ago, or admitted each of them in that time), once per reporter, reported player and room, at most ten reports a day per reporter; it never tells the reported player. The desk's queue lists each reported player with how many players reported them and the reasons, never who reported. A report stays open for two weeks, until a moderator sets the player's reports aside with a reason (audited as `moderation.dismiss_reports` and listed in the log) or opens a case on them; no moderator sets aside reports of themselves. Reports are kept thirty days (`player_reports`). A case opened from the queue or from a room's players may name a room the bridge no longer keeps, as long as its admissions or reports are still held. The bridge lists the `reports` feature, and the game sends reports from a room's member page (the "Client" section above).

Reading these needs a moderator, as every other moderation read; setting reports aside is a change like any other.

## In the room

A mute holds where the chat is taken: in the room host. The bridge decides who is silenced and the room host only obeys, so no room's own state, and no client, has a say.

- **Who.** A player is silenced while a mute, timeout or ban is in force on them (`Standing::silenced`). The last two matter for a player who was seated when the case was opened: the door keeps them out of their next room, and until they leave this one they say nothing in it. A warning silences nobody.
- **What.** A silenced account's chat lines, quick lines among them, and its "is typing" are refused (`room::IsSpeech`). The player's game shows the refusal `room.reject.silenced`; a refused "is typing" shows nothing. Everything else of theirs goes on: they queue, play, watch and leave as before. Nobody else is told.
- **How the room hears.** After each poll of the supervisor (every 5 s) the bridge works out, for each public room open now, which of the players it admitted are silenced (`moderation::admissions::silenced`: one statement over the open rooms' admissions and the cases in force on any identifier of each player, at most 128 a room) and sends the whole set to the supervisor when it differs from the set that room's host was last told (`routes::rooms::moderated::tell_hosts`). The supervisor writes it to the room host's stdin (`PUT /rooms/{room_id}/silenced`, PUBLIC_ROOMS.md), and the room host's server refuses those accounts from its next tick (`SessionServer::SetSilencedAccounts`, checked before the room model sees the action). One message covers a case opened, lifted or run out. A ticket for a player who is silenced tells the room's host before the ticket is answered, so they never arrive unsilenced.
- **What it rests on.** The set is by Ember ID, as the ticket admitted the connection. It is the server's, outside the room's replicated state and its checkpoints, so a recovery keeps it. A room is told once when the bridge first sees it, with nobody silenced if so, which clears whatever an earlier bridge had told its host. A supervisor that does not answer is told at the next poll; one from before the route answers 404 and is not asked again for that set; a room host from before the line ignores it, and its room is as it was before: a mute there only keeps the player from creating rooms.
- **Not done.** A silenced player's Ember name is still shown as they set it, and a timeout or ban does not take a seated player out of the room.

## Phases

1. Door, cases, desk, conduct (this change)
2. Enforcement inside the room host: a silenced player's chat is refused where it is accepted ("In the room"): built. Still to do: a forced Steam name, and a barred player removed from the rooms they are in
3. Steam proof, from the game's own Steam ticket (STEAM_PROOF.md): built
4. In-game moderator tools and a Discord mod log
5. Device signals
6. Discord `/mod` commands
