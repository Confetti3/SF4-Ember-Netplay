# Public replay archive

A bridge with an archive keeps the games played on Ember for anyone to
download from its archive page, with tournament sets listed by event and
round.

## What goes in

- **Tournament sets.** A desk event's set games always go in. An organizer turns
  them on by accepting tournament desk access; nobody opts in per game. The
  bridge archives a set's game only when the set is a match on its desk's
  connection; a partner's or a provider's set (BluMint, say) keeps its replays
  for the set alone: its games never reach the archive through the set route
  or the backfill, whatever its players share. Once such a set is closed (see
  Where it is kept) its games can still arrive as their senders' own online games, if
  their games share them, with only the sender's own name and no event. The game sends
  each set game to the set's bridge (`replay_send`, `PUT
  /v1/matches/{id}/replays/{crc}`). The bridge keeps the game for the set and
  also puts the set's copy in the archive.
- **Sets from before the archive.** When a bridge's archive is turned on, the
  sets' games it already holds go in too: each maintenance pass takes the next
  16 of them the archive has not taken in (`match_replays.archived` is 0),
  oldest first. A pass stops where the archive has no room (see Limits) and
  the next one goes on from there.
- **Other games.** When a player has Settings › Account › Privacy › **Share my replays**
  on (it is on by default), the game sends each game it played and did not
  just watch through `replay_archive`, which is `PUT /v1/replays/{crc}`. Only a
  player whose Ember ID has a Discord account connected (Settings › Account ›
  Connections) is shared: the bridge refuses the others with `forbidden`, reason
  `discord_required`. The helper tries each of the player's bridges and stops
  at the first one that keeps the game. Only `.emberreplay` files are sent,
  and only games saved since sharing came on, so the replays already on the PC
  stay theirs. A game not sent before closing is sent the next time.
- **Played, not watched.** A game's provenance is unknown, played or watched,
  as the note bound to its body says. Only a played game is ever shared; an
  unknown one (no note yet, an unreadable note, or a game put back into the
  game and saved again) is never sent.
- **The cutoff.** The Share my replays cutoff changes only where preferences
  are loaded or accepted: turning sharing off clears it, turning it on from
  off sets it to now, and loading with sharing on and no cutoff sets it to now
  and saves it. The sender only reads it.
- A bridge without an archive answers `replays_unsupported`. The game then
  stops sending other games for the rest of the run and marks none of them
  sent.
- A bridge that wants a Discord account answers `forbidden` with reason
  `discord_required`; the helper tells the game `discord_required` when no
  bridge kept the game and one refused for that, ahead of
  `replays_unsupported`. The game then holds other games back and marks none
  of them sent, while a set's games go on (they need no Discord). Sending
  resumes when the interface reads a Discord account that differs from the
  one read when the bridge refused, such as one just connected; the games
  held back then go, as none was marked sent.
- The game sends one replay at a time. It sends a set's games before any
  other game, except that one its bridge has not confirmed yet
  (`replay_unconfirmed`) waits 10 minutes while the others go. The bridge
  stores tournament games first (`priority` 0). The helper answers each request within 45 seconds across
  all of the player's bridges; the game gives up on one only after 3 minutes,
  ignores any later answer to it, and never sends the same replay again while
  the first request may still be live.

The bridge takes only a whole replay, checked as the game checks an export
before it imports one (`replays::Replay::parse`, after `Describes` in
`src/common/ReplaySlots.hxx`): the record is used, names the replay's size
and CRC, and the replay has a whole `#BRP` header whose two fighters are the
record's.

## Which game it is

A game is known by what was played: the SHA-256 of its two fighters and the
replay from 0x320 on, its round records and input streams
(`replays::Replay::game`). Both players' PCs save the same game, but each
writes its own values into the replay's header before 0x320 (the time it was
played, and fields in each player's block), so the two copies differ there
and nowhere else. The archive keeps a game once, as the copy that came first,
under that copy's digest, the SHA-256 of its whole replay (the bytes after
the record and the slot's two bytes, which hold the saving PC's slot
number). Two games whose CRCs collide are two. A replay too short to hold a
round is known by its digest. The CRC is only the native name the game is
sent under; the bridge checks it against the file.

A game whose two PCs disagreed on a round's starting state (a desync) has
round records that differ, so its two copies stay two games, each with one
side named; they do not play back the same.

A copy of a game the archive already holds changes nothing (200), whoever
sends it and whatever it says, with exceptions below: a set's own players, and
an online game's side that has no name yet, named by an account other than the
game's first sender.

## Who says what

- **Who may share.** Only a player signed in with Discord shares online
  games: `PUT /v1/replays/{crc}` refuses anyone else with 403 `forbidden`,
  `details.reason` `discord_required`, which a 1.5.0 game takes as final for
  that file, so its games are never shared. A tournament set's games go
  through the set's route and are archived whoever sends them.
- **Online games.** The first copy to arrive says its sender's side and that
  side's name and country. A name is only ever taken from its own player's
  copy: the game sends its own name alone (the other side empty), and the
  bridge ignores a name for the side that is not the sender's, so an older game
  that sends both names names no opponent. A copy that does not say its side
  names no one. A side with no name yet takes the name a later copy
  gives it, and that copy's country with it, only from an account other than
  the first sender, never for the side the first sender said was theirs, and
  one account names one side; nothing else a later copy says is taken. The archive cannot check that the
  account played the side it names, so any account with a play session can
  name an empty side of a game it downloaded; this is inherent to a public
  archive. `sent_by` records whose word the first copy is, `sent_side` the
  side it claimed, and `named_by_a` / `named_by_b` who named a side later. A side nobody's copy named is
  shown unnamed, so a player who shares nothing is never named by the other.
- **Set games.** The sides are the set's roster: slot 0 is P1. The names are
  the players' accounts on the event's site, as the desk shows them, never
  what a player's game sent. A player adds their own country, on their own
  roster slot, when they send the game, and the other player's copy adds
  theirs.
- A game goes into a set only through the set's replay route, from one of its
  two players, and only as the replay of one of the set's confirmed games:
  one saved within that game's own time, from its permit to the last report
  on it, or to the organizer's decision for a game nobody reported, give or
  take 2 minutes. Each confirmed game takes one replay, the first that fits
  it (the nearest game when two fit); a replay that fits no game without one
  is refused (400). A replay that fits a game not decided yet (awaiting its
  second report, or held for review) is told to come back: 503
  `service_unavailable` with `details.reason` `replay_unconfirmed`, which the
  game puts aside for 10 minutes and then sends again. A voided game's replay
  holds no game, so the game played in its place takes its own. A replay kept before games
  were told apart holds one of the set's confirmed games without a replay,
  which one unknown, so such a set takes a new replay only while it has more
  of those games than such replays. The set's copy of a game is the one the
  archive gets, whoever sends it.
- The `revision` a game is sent with must be one the set's room binding had
  (1 to its current revision). The bridge does not record which binding each
  game was played under, so that is all it checks; the pack's room count is
  the senders' word.
- What this does not prove: the save time is in the record, outside the
  replay's CRC and digest, so a set's own player can still send another
  replay with its record's time moved into a free game's time. The set route
  takes only a participant's word for which game a replay is, and `sent_by`
  records whose word it was.
- An online game the archive holds as the same file joins the set only when
  its own sender sends it for the set; nobody else's copy relabels it. A set's
  own copy of a game, recorded by a player's PC, is kept over its own
  players' online copies of it, whichever came first: they are folded into
  it and leave the bucket (`duplicates::fold`). Anyone else's copy stays its
  own game. A set's player could forge
  such a copy of another game, as with the save time above, and the set's
  roster would then name it.

## Where it is kept

The bridge holds each game in `archive_games` until the `Archive` delivery
queue (`src/delivery/archive.rs`) has stored it. Games are stored with
signed S3 PUTs to the rustfs bucket `replays`, with these keys:

- `games/{sha256}.emberreplay`: one game, as its first copy came
- `sets/{match_id}.emberpack`: a set's pack (EMBRPAK1)

Once a game is stored, the bridge drops its bytes and keeps only the row that
lists it. When the store refuses a game, the bridge tries again an hour later
and keeps the game until then.

A set's pack has its own queue (`src/delivery/packs.rs`) and its own row in
`archive_sets`. Every game the set gains in the archive, new or an online
game joining it, raises the row's `version` in the same transaction. The
queue builds the pack from the set's replays as they stand, and records the
version it built in `uploaded_version` once the bucket has it; a set that
gained a game meanwhile stays due and is stored again. A set is not leased
again while a lease of it runs, so an older pack never replaces a newer one.
A set with no replays left is never stored as an empty pack. Replay
retention keeps a set's replays while the bucket's pack is older than the
set's archived games, whether the bridge has an archive now or not, and,
while it has one, until each is `archived`. When retention removes a set's replays, the same transaction marks
its `archive_sets` row `pruned_at`, and the set is closed: its replay route
refuses every later game (400, `details.reason` `set_closed`, which the game
takes as final), so no pack is ever rebuilt from part of a set. Such a game
can still go in the archive as an online game, if its sender's game shares
it.

The endpoint is read once, at configuration load, as an origin (http or
https, a host and an optional port; no credentials, path, query or
fragment). Each object's URL is built from it once, and the signature and
the request are both made from that URL, so a default port or an IPv6 host
is signed as it is sent.

Anyone can read the bucket at its public address (`public_base`), but
nobody can list it: the archive site's nginx passes only exact game and set
file names (`games/<64 hex>.emberreplay`, `sets/emt_<uuid>.emberpack`), with
GET, HEAD and OPTIONS, and the bucket policy allows anonymous `s3:GetObject`
on those two prefixes and nothing else. Staging serves the page, its listing
and the bucket under `/archive/` on the staging bridge's own host
(`https://bridge-staging.embernetplay.link/archive/`), where the bridge's own
`/v1/archive` is 404 so the listing has one way in; production gets a site of
its own, `https://archive.embernetplay.link/`. Deployment:
`server/ember/archive-site/deploy/README.md`.

## Listing

`GET /v1/archive` takes these filters: `event` (a title, or `online`),
`fighter` (native ID), `country`, `round` (`top8`, `pools`, `winners`,
`losers`, `grand`), `q` (part of a name or an event's title), `class` (band 1
to 10, either side), and `sort` (`class` for the higher class of the two
sides first, else newest first) and `cursor`. It answers with up to 400
games, newest first by save time, then by digest (by class: Grand Master
games newest first, then Master, down to games with no class), each with
its digest, CRC, download URL, each side's class and `rounds`, the rounds
each side won, P1 first (`[2, 1]`), or `null` when its replay does not say
who won (see Rounds); the side with more rounds won. It also answers with
each listed set's score, and its pack's URL once the bucket holds one
(`null` before), the events and countries the filters can choose from, the
order it used (`sort`: `class`, or `newest`, which a class order becomes
while the bridge hides classes), and `total` (every stored game) and
`matching` (the games the filters keep; `null` when counting them would
read more than 100,000 games).

When there is more to look through, the answer carries `next`, an opaque
string, and `more: true`; the request with `cursor=<next>` goes on from
there, so games saved in the same second are never skipped at a page's end.
A cursor belongs to its order: one from the other order is refused (400).

### The index

A listing reads the games it lists through an index migration 055 adds,
rather than through the games, so it costs about the same at a thousand
games as at the 20 GiB cap (measured at a million: 2 ms for one filter or
none, about 50 ms for three filters together, 7 to 16 ms for a search).

- `archive_keys` holds a row for each stored game and each thing a listing
  picks by: `*` (every game), `f:<fighter>`, `c:<country>`, `n:<name>`, `o`
  (online) or `e:<event>`, `r:<round>`, `k:<class>`, and `t:<class>`, the
  higher class of the two sides (0 for none), which the class order walks.
  Within a key its rows are newest first, with the digest as 32 bytes.
  `archive_key_counts` counts each key's games, so a single filter's count
  and the total cost one read, and a search finds the names and events that
  hold its text among those some stored game still has.
- `archive_games.player_a` / `player_b` are the Ember IDs that played each
  side (a set's roster as assigned now, else who sent or named that side),
  and `class_a` / `class_b` their classes.
- `archive_kept` counts every game the archive holds, in any state, and
  their bytes, for the 20 GiB bound.

SQLite triggers keep all of it from `archive_games` and the set rosters,
whichever write changes them; the views `archive_game_keys` and
`archive_side_players` say what it is, and the tests check the index
against them after every write they make.

A page walks the rows of its smallest clause (each filter is a key; a search
is any of the names and events holding its text), newest first, and checks
the other filters on each game. A search's keys are gathered and sorted
when they have at most 20,000 games together; past that, every game is
walked. One page looks at no more than 10,000 of the walked rows, so a page
of filters common alone but rare together can hold fewer than 400 games,
even none, and still carry `next`; the page asks for more by itself then.

### Classes

The classes are the public rankings board's, as `ranking::public_classes`
reads it. Each maintenance pass, in its own transaction, compares the board
with `archive_player_classes`, the classes the archive's games carry, and
gives the games of each player whose class moved their new one, at most
1,000 games a pass, so a change to many games at once reaches them over
several passes without holding the database. A new game takes its players'
classes as the archive holds them when it comes in. While the bridge hides
classes the listing shows none, filters by class to nothing and lists newest
first, and the games keep the classes they carry, unrefreshed, so showing
classes again moves only those that moved meanwhile. The class order is by
classes as they are on each page: a game whose class moves while someone
pages through it can show up twice or not at all on their pages.

The events and countries are kept in `archive_events` and
`archive_countries` as games are stored or join a set, so a listing does not
read the whole archive for them.

### Rounds

A game's round score is read from its replay as the game reads it
(`replays::Replay::rounds`, a port of `Parse` and `Score` in
`src/common/ReplayInputs.hxx`). The body must be laid out as the game's
recorder lays it out and its sizes must add up: the round count at 0x18, one
0x88-byte record per round from 0x320, and their input streams filling the
rest exactly. Each round's record holds the rounds each side had won as it
started; the rounds must add up from 0-0, give each side at most one win a
round (a draw gives both one), and leave nobody with the match before the
last round, of a match played to one of the game's settings (0x2E0: 1, 3, 5,
7, 15 or 99 rounds). The last round's winner is not in the body: it follows
from the rounds when only one side was a round short of the match, and for a
deciding round it is the winner the slot record names (byte 49), which only
a record the game wrote has; the record Ember makes up for a replay saved
without one (it has a title) names nobody. A record whose winner the rounds
disagree with leaves the score unknown, as does anything else above: the
replay still goes in, with `rounds` `null`.

`archive_games.rounds_a` / `rounds_b` hold the score and `rounds_read_at`
when the bridge read it (migration 067). A new game's is read as it comes
in, from the copy the archive keeps, online or a set's. The listing reads
the two columns from the rows it reads already; they are in no key, so the
index and its triggers do not move.

Both players' copies of one game hold the same rounds, but not always the
same winner of a deciding round: that is the slot record's byte 49, which
neither the replay's CRC nor what the archive knows a game by covers, so
anyone can send a copy of a game that names the other winner. The archive
keeps the first copy's rounds and never takes a later copy's instead. When a
later copy of the game the archive holds (`archive::admit`), or an online
copy a set's copy folds in (`duplicates::fold`), names other rounds than the
game holds, the game is left with none (`archive::rounds::dispute`), still
read, so nothing gives either copy's rounds back. A copy whose own rounds
are unknown contradicts nothing. Anyone can so blank a deciding game's
score, but not choose it: the page shows no winner rather than a wrong one.
A game kept before 067 whose rounds are not read yet cannot be disputed;
the backfill reads its own copy's.

The games kept before migration 067 have none. `delivery::rounds` reads them
back from the bucket (`archive::rounds`), at most 32 a pass, 4 at a time, a
pass every 10 seconds, and records what they say in one short write after
the pass's reads, never holding the database while it reads. That is about
three small reads a second: production's 258,000 games are read in about a
day. The passes sweep the unread games newest first, through an index of the
stored games still unread: each goes on below the last game the one before
took, and once a pass finds fewer than 32 the next starts from the newest
again. A game is read once: one whose replay does not say, that the bucket
answers `NoSuchKey` for, or that it holds another replay for, is read as
having no rounds. One the bucket does not answer for (unreachable, refused,
any other 404 such as `NoSuchBucket`, too long) is left, tried again on the
next sweep, and holds up no other game; a pass logs one line for all the
games it could not read. A bridge from before 067, put back, leaves its new
games unread, and the backfill reads them once 067's bridge runs again. The
backfill is done when no stored game is left without `rounds_read_at`; it
(`archive::rounds::unread`, `delivery::rounds`) can go once production has
none.

The site in `server/ember/archive-site` is plain HTML. It shows the bridge's
listing at `/v1/archive`. Tournament games are grouped by event and set.
Online games are grouped by day; games between the same two players within
30 minutes count as one set.

## In the game

Replays has an Archive tab (`src/ui/ArchiveTab.*`, routed by its own
`ScreenPanel`, `ArchiveScreens`; its tab sits in Replays' strip) that lists the
same sets as the page, grouped the same way (`src/ui/ArchiveSets.hxx`; the
in-game list splits online sets only by the 30 minute gap, not by day), with
the page's filters: player or event, fighter, class, country, event, round and
the order. Find this player's sets (on a match, on an archive set, from a
profile: `ApplicationShell::OpenArchiveFor(name)`) is an exact-name search,
`Filter::name`: the game asks the bridge for `name` with `q` beside it, and
keeps only the sets with a side of that name (`archive::KeepNamed`) whatever a
bridge that does not know `name` listed. The Filters page's text row stays the
substring search.

The listing's types are the protocol's (`ember_protocol::archive`: `Query`,
`Page`, `Game`, `Set`, and the limits and round names): the bridge serializes a
`Page` (`routes/archive.rs`), the helper reads one back (`archive_list`; a game
that is not whole is dropped, not the page) and the game decodes the helper's
answer once (`session::DecodeArchivePage`). The wire JSON is the page's, which
a protocol test pins. The tab sends one `commands::ArchiveList` for each want
(service, filter, whether the end of the list is near, retry) and each listing
heard; the runtime's `netplay::archive::Requests::Ask` decides which page that
asks for, and the answer to a page asked for before a filter changed is dropped.
A profile's sets are a second slot of the same requests (`profile` on the
commands, `ShellView::profileSets`).

The listing is open, so the op opens no session. The bridge says where its
archive lists its games in its capabilities (`archive`, the host `public_base`
is on, then `/v1/archive`; the host may be another than the bridge's own). A
bridge that says nothing (the deployments before it did) is read at one
fallback: `https://archive.<rest>/v1/archive` for a host `bridge.<rest>`, else
`<origin>/archive/v1/archive`. Games are fetched only from the host the listing
is on.

Watch now fills the one set queue (`src/ui/WatchQueue.hxx`) that Replays' Next
game row plays from, as a set on this PC does, and starts its first game:
`commands::ArchiveWatch` has the game downloaded (`archive_fetch`) into
`watching\<digest>.emberreplay` in Ember's replay folder and then asks for it
to be watched as a replay link's file is. The op takes only an address on the
listing's host under the archive's own file names, and writes the file only once
it is whole and is the game its address names. Only the game asked for last is
kept in that folder, which is emptied when the helper starts. The listing of the
player's own matches does not read that folder. Watching puts the game into the
game's own replay list, as it does for any replay link's file, and Ember's
archive pass then keeps a copy of it among the player's matches, as it would for
a link's file that is not in the archive already.

## Bridge configuration

```json
"archive": {
  "endpoint": "http://127.0.0.1:9400",
  "bucket": "replays",
  "access_key": "emberarchive",
  "public_base": "https://bridge-staging.embernetplay.link/archive/replays"
}
```

It goes in the instance's tenants file (`tenants.staging.json` for staging),
which `apply-tenants` lays over bridge.json. The secret key is
`archive_secret_key` in the integration secrets file
(`set-integration-secret.sh archive`); the bridge does not start with an
archive and no key, so the secret goes in first.

## Limits

Both routes go through one admission, in the transaction that keeps the game:

- One sender can send at most 3000 games a day (429). A set's games do not
  count against it: the games the set played bound them.
- The bridge takes no new game, from either route, while 2 GiB of games are
  still waiting to be stored (503). A set's game refused this way is not kept
  for the set either; the game sends it again later.
- The archive keeps at most 20 GiB of games in all, about two million. Past it
  no new online game is taken (503); a set's game still is, since the archive
  keeps every set and the sets played bound them. The bound reads
  `archive_kept`, so taking a game costs the same however many there are.
- One sender's day counts only the games it sent as online games
  (`archive_games.charged`); a game that joins a set later keeps its charge.
- `GET /v1/archive` needs no credential. The page's nginx site limits it to
  2 requests a second per address (burst 10) and 6 at once, and caches each
  answer for 15 seconds. It is the only way in: the bridge's own public host
  answers 404 for `/v1/archive` (`deploy/nginx/bridge.conf.in`), and the
  archive site reaches the bridge on loopback.
- A set keeps one replay per CRC (`match_replays`), so a CRC collision within
  one set is still one game there.

Migration 054 added `archive_games.game`. Games kept before it have none,
and both players' copies of a game were kept as two games, each naming its
own sender's side. The `duplicates` delivery queue reads each such copy back
from the bucket and records which game it is (`archive::duplicates`), only
once the bucket gives back the whole replay the copy's digest names;
anything else is tried again hourly, logged as `not settled yet`. Once no
row is left without a `game`, maintenance folds every game kept more than
once, a single time (`archive_fold_owed` holds its one row until then): a
set's copy, or else the copy that reached the bridge first, is kept, and
every other online copy, in the order they came, names its sides on it by
the same rules as a late copy, then becomes a `duplicate`, which the listing
never shows. Folding waits for the last copy because the copy kept decides
which names the others may give it, and a copy read late may be the one
that came first. A copy the bucket never gives back holds the folding until
an operator puts its file back or deletes its row; the next maintenance pass
folds. The same queue deletes a duplicate's file from the bucket, after any
upload of it still leased is over, and then its row. A set's copy is never
removed. Folding and removing duplicates stay, since a set's copy folds its
own players' online copies; only reading copies back for their `game` (the
queue's unread copies, `fold_kept_before` and `archive_fold_owed`) can go
once production has no row without a `game`. The bucket's GET and the read
back (`delivery::archive::read_back`) stay while the round scores' backfill
needs them.

Migration 050 rebuilt `archive_games` around the digest. It kept none of the
games 049 held: a stored one no longer has its replay, so its digest cannot
be known, and no bridge had run an archive. The backfill takes the sets'
games in again.
