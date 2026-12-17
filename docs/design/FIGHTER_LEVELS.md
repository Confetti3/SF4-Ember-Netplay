# Fighter points

A points total, a 3- to 5-digit number, for each fighter a player has used in
rated public room games, in the spirit of USF4's own PP and BP numbers. It is a
grind value to show off, not skill: it only goes up, has no cap, and nothing in
a rating is moved by it (ranked play is untouched). All it reads of the rating
is the two players' classes, to decide a win's bonus point (Rules), so that
beating weaker players is worth no more than playing them. The one skill mark
stays the account's class
(`SKILL_BADGE.md`); there are no per-fighter ranks and no rating points are
shown. This replaces `MASTERY.md` (pull request 183): its points stay, its ten
named tiers and 30 emblems become a number in the game's own digits on a frame
coloured by the five award tiers. An earlier draft of this document gave each
fighter a level from 1 to 60; the points replace it, and the file keeps its
name (the `fighter_levels` table and the C++ and Rust type names keep theirs; the
wire says "points" throughout).

Every account also has **account points (BP)**, its own count beside the
fighters' (FP): every counted game earns them, whether or not it named
fighters. Cards are public (Who sees what).

Where points show and how the card is laid out is `PLAYER_CARD.md`.

## Rules

- A game counts when a public room host reports it won (the games that move a
  rating today, `RoomAuthority::RecordWonGame`), both fighters' Discord
  accounts are known and differ, and the host reported both fighters. On a
  bridge that turns them on, a private room's game also counts, for points
  alone, when both its players report it alike (Private rooms).
- The winner's fighter gains a game and a win, the loser's fighter a game.
  Every counted game is 1 point for each player, winner and loser alike.
- **The class bonus.** The winner earns 1 more point only when the loser's
  class is the winner's own or a higher one. The classes are the ones the
  bridge keeps as last shown (`skill_ratings.band` of game `usf4`,
  `SKILL_BADGE.md`), compared when the game is counted. A player with no
  class (no rating yet, or one still placing, band 0) is nobody's lower: when
  either player has none, the bonus is earned. So a win is 2 points against
  an equal, a stronger or an unplaced opponent and 1 against a lower class,
  and picking on weaker players earns no more than losing to them would.
  Until 2026-11-13 every win was 2 (`games + wins`, as `MASTERY.md` had).
- A loss is always 1 point, whatever the classes: nothing is ever taken, so
  a strong player risks no points by playing a weaker one.
- Past eight games between the same two accounts in one sitting (a sitting
  ends after three hours without a game between them) a game counts for
  nothing, for both: neither the point nor the bonus. This is the repeat cap
  of `SKILL_BADGE.md`, now counted for every pair of accounts, not only pairs
  that both take part in ranking (Bridge, `record_games`).
- Nothing else weighs a game: no rating gap, no lopsided-game or
  unsure-rating weight. The class is read as stored: whether a player takes
  part in ranking does not change it. A class is stored when a ticket or the
  player's standing first shows it, so a developer shown Ember's mark in its
  place may have none, and a bridge that shows no classes
  (`rooms.skill_badges` off) stores none: there every win earns the bonus.
- Account points (BP): the same counted games count for both accounts by the
  same rule, with the same answer to the bonus as the fighters' points get,
  whether or not the host reported fighters. They count inside the same
  sitting rule as fighter points (the repeat cap above), and never go down.
- Taking part in ranking does not change what counts, nor who sees it. A
  player who stopped taking part still earns points (USF4 keeps every
  player's per-character record the same way) and their card shows them.
- No history is backfilled: no stored game names its fighters, so every
  account starts with no points on every fighter when the bridge and the 1.6.0
  room host are both live.

### Points and tiers

A fighter's **points** for a Discord account are its counted games plus its
wins that earned the class bonus: a game adds 1, and a win against the same
class, a higher one or a player without a class 1 more. They are at least
`games` and at most `games + wins`, never go down and have no cap. A fighter
with no counted game has no points and is not listed.

The **tier** is the frame's colour, from the five award tiers (`v2::Tier`,
`v2::TierColor` in `src/ui/V2.cxx`), by points. A fighter's tier is its
frame's colour; the number is never coloured by it:

| Tier | Frame | From points | Games at 1.5 points a game |
|---|---|---|---|
| 0 | Ash | 0 | the first |
| 1 | Copper | 50 | about 33 |
| 2 | Silver | 200 | about 133 |
| 3 | Gold | 500 | about 333 |
| 4 | Ember | 1,000 | about 667 |

The account's points have their own thresholds, on the same five tiers:

| Tier | From account points |
|---|---|
| 0 | 0 |
| 1 | 100 |
| 2 | 400 |
| 3 | 1,200 |
| 4 | 3,000 |

The thresholds are unchanged by the class bonus: an even record against one's
own class still averages 1.5 points a game, which is what the table's last
column assumes. A player who mostly beats lower classes climbs at 1 point a
game, as slowly as one who loses every game.

The thresholds live only in the bridge, two constant tables
(`skill/levels.rs`, `TIER_STARTS` for a fighter and `ACCOUNT_TIER_STARTS` for
the account, both checked at compile time to have one start per tier, begin
at 0 and only go up): a client is sent each count's points, its tier and the
points where that tier and the next one begin, so the thresholds can be
retuned after real play without a client update or a data change (games, wins
and the wins without a bonus are stored, never points or tiers). A client
never computes a tier, nor which wins earned the bonus. Points show up to
999,999 (six digits).

## Room host: what it must report

Today a won game is `{table, generation, winner, loser}`
(`src/common/SkillBadge.hxx` `WonGame`, `SkillBadgeJson.hxx`), and the bridge
keys rated games on `(room, table, generation)` (`rated_games`,
`skill::record_games`).

Two additions:

1. **Fighters.** `RecordWonGame` takes `Member::fighter` of `table.p1` and
   `table.p2` (`src/session/RoomTypes.hxx`: the fighter shared through the
   pre-battle message, `RoomAuthority::SetMemberChara`; a Random pick has
   already resolved there, `RandomFighterPick.hxx`). Written as
   `"fighters":[winner, loser]` only when both are 0 to 43
   (`FighterCount`, `src/common/FighterCatalog.hxx`).
2. **The game in its battle.** A rematch in place keeps the generation
   (`RoomModelActions.cxx`, the `continued` branch: `RecordWonGame(id, *table,
   action.result)` with `table->matchGeneration` unchanged; `rematch::
   GoesOnInPlace` makes it the normal path when both pick Rematch with the
   same fighter). Every game after the first of such a battle reuses the key
   and is dropped by `INSERT OR IGNORE` in `record_games`: today those games
   are not rated, and they would earn no points. `WonGame` gains `game`, the
   games before it in the battle (`Action::game`; `EndMatch` gets the agreed
   result's game passed down), written only when not zero, so a battle of one
   game reads as before. The bridge keys on `(room, table, generation, game)`.
   Rating these games is a behaviour change to `SKILL_BADGE.md`; see Open
   questions.

The status line becomes, per game:
`{"table":n,"generation":n,"winner":s,"loser":s,"game":n,"fighters":[n,n]}`,
`game` and `fighters` optional. The checkpoint's `won_games` takes the same
optional members, so a checkpoint from before restores.

### The games cap

The largest game is now 213 bytes (table 7, generation `UINT64_MAX`, two
57-byte Ember IDs, game 1000, fighters 43 and 43): 32 of them are 6,849 bytes,
over the 6,144 enforced together by `SupervisorGamesBytes`
(`server/roomhost/RoomHostStatus.hxx`), `MAX_GAMES_BYTES`
(`server/ember-rooms/src/protocol.rs`) and `MAX_GAMES_REPORT`
(`server/ember/bridge/src/routes/rooms/supervisor.rs`). All three become
8,192; `the_limits_agree_with_the_room_host_and_the_bridge` (ember-rooms)
keeps them equal and `TestTheLargestLineFitsTheSupervisorsLimits`
(`src/tests/room_host_config_test.cxx`) builds the new worst case. The line
stays far under `MaximumStatusLineBytes` (about 44 KB of 60,000).

`MaximumWonGames` stays 32: lowering it would refuse checkpoints written
before (`LoadServerOwned` checks the size).

**Deploy order.** Any. An older supervisor (and an older bridge) drops a whole
games array over 6,144 bytes, so the room itself keeps only the newest games
whose array fits that (`MaximumWonGamesBytes`, `TrimWonGames` in
`src/common/SkillBadgeJson.hxx`): at worst 28 of the longest games, otherwise
up to 32. The 8,192-byte limits above are headroom, not a requirement.

Dropping the oldest is safe. The bridge counts a game the first time a report
carries it (`INSERT OR IGNORE INTO rated_games` in `skill::record_games`) and
never takes one back, so a game that later falls out of the list stays
counted. The room host writes a status line as soon as a game ends, and the
bridge reads every room's latest line every 5 seconds (`POLL_SECS`); a room has
at most 8 tables, each game takes far longer than 5 seconds, so at most 8 new
games arrive between two reads, well under the 28 kept. A game is lost unread
only while the bridge or the supervisor stays down long enough for 28 newer
games to end, as with the 32 kept before.

### Older room hosts

The bridge reads `game` and `fighters` as optional (`Game` in
`skill/mod.rs` does not deny unknown fields, so an older bridge ignores them).
A room of an older build reports neither: its games are rated exactly as
before (game 0) and earn account points but no fighter points. Players are matched by build, so a 1.5.x
player only ever plays in 1.5.x rooms and never sees any points.

## Bridge

### Migration 065 (`065_points_class_bonus.sql`)

Named in the list in `src/db/migrations.rs` after 064. The awards read exact
games and wins, so those stay as they are, and what is stored beside them is
the wins that earned no bonus:

```sql
ALTER TABLE fighter_levels
    ADD COLUMN lower_wins INTEGER NOT NULL DEFAULT 0 CHECK (lower_wins BETWEEN 0 AND wins);
ALTER TABLE account_points
    ADD COLUMN lower_wins INTEGER NOT NULL DEFAULT 0 CHECK (lower_wins BETWEEN 0 AND wins);
```

Points are `games + wins - lower_wins`. Every row starts at 0, so nobody's
points change: every win counted before the migration keeps its bonus. A
bridge from before 065, put back after it, adds games and wins and leaves
the column alone, so the wins it counts keep the bonus it served them with
and no points go down when the newer bridge returns. The test is
`migration_065_keeps_every_accounts_points_and_an_older_bridge_still_counts`
(`tests/levels_migrations.rs`).

### Migration 062 (`062_account_points.sql`)

Named in the list in `src/db/migrations.rs` after 061. One new table, shaped
and referenced like `fighter_levels`; nothing existing changes, and every
account starts at 0 account points (no history is backfilled).

```sql
CREATE TABLE account_points (
    discord_user_id TEXT PRIMARY KEY,
    games INTEGER NOT NULL,
    wins INTEGER NOT NULL CHECK (wins <= games),
    first_at INTEGER NOT NULL,
    played_at INTEGER NOT NULL
) WITHOUT ROWID;
```

Read only by account (its key); a row for good, one per account that ever
played a counted game. Points and tier are worked out when served, as for
fighters.

### Migration 060 (`060_fighter_levels.sql`)

The file is also named in the list in `src/db/migrations.rs`, which records
each migration by file name and checksum.

The three files of this line are 060 to 062, not 057 to 059: those numbers
belong to the shared library's bridge (`057_room_game`, `058_ranking_games`,
`059_match_games`), which records numbers only. That bridge ran them on
production and staging on 2026-11-09, so this bridge carries the three files
byte for byte as its own 057 to 059 and names their unnamed records, as it
names every unnamed record up to 059, each only when the schema shows its
migration ran (`rooms.game`; a key of `skill_ratings` that includes `game`;
`matches.game`), and refuses it otherwise. An unnamed record above 059 is no
file it knows, and is refused.

The database also holds SFV rows (`game = 'sfv'`) until SFV moves to its own
bridge. This bridge's reads of rooms, matches, lobbies and tournaments are not
scoped by game, so it refuses to start on a database with a row of another
game in any of the seven tables that carry `game`, one `EXISTS` each, in the
transaction of the ledger checks. The error names the tables and says to run
`clear-sfv-rows.py` (the library's `server/sfv-bridge`) first, with the bridge
stopped. Its protocol refuses a request that names a game, so no such row is
written afterwards. The tests are in `src/db/migrations_tests.rs`, and those
of 060 and 062 in `tests/levels_migrations.rs`.

058 puts `game` (default `usf4`) at the head of the keys of `skill_ratings`,
`rated_pairs` and `ranking_choices`. This bridge's writes name it in their
conflict targets (`ON CONFLICT (game, discord_user_id)`, `(game, first,
second)`) and its reads take `game = 'usf4'` only, so SFV rows left in the
database (until SFV moves to its own bridge, `SFV_BRIDGE.md` in the library)
are never read or changed.

```sql
-- Each fighter's counted games for a Discord account (FIGHTER_LEVELS.md).
-- Points are games + wins; the points and tier are worked out when served.
CREATE TABLE fighter_levels (
    discord_user_id TEXT NOT NULL,
    fighter INTEGER NOT NULL CHECK (fighter BETWEEN 0 AND 43),
    games INTEGER NOT NULL,
    wins INTEGER NOT NULL CHECK (wins <= games),
    first_at INTEGER NOT NULL,
    played_at INTEGER NOT NULL,
    PRIMARY KEY (discord_user_id, fighter)
) WITHOUT ROWID;

-- A game's place in its battle joins the key (rematches in place).
CREATE TABLE rated_games_next (
    room_id TEXT NOT NULL REFERENCES rooms(room_id) ON DELETE CASCADE,
    table_id INTEGER NOT NULL,
    generation INTEGER NOT NULL,
    game INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (room_id, table_id, generation, game)
) WITHOUT ROWID;
INSERT INTO rated_games_next SELECT room_id, table_id, generation, 0 FROM rated_games;
DROP TABLE rated_games;
ALTER TABLE rated_games_next RENAME TO rated_games;

-- A pair's lifetime record, in a table of its own. The sitting stays in
-- `rated_pairs`, whose rows a bridge from before this migration deletes
-- three hours after a pair's last game: after a rollback that delete would
-- have wiped win columns kept there.
CREATE TABLE pair_records (
    first TEXT NOT NULL, second TEXT NOT NULL,
    first_wins INTEGER NOT NULL, second_wins INTEGER NOT NULL,
    played_at INTEGER NOT NULL,
    PRIMARY KEY (first, second)
) WITHOUT ROWID;
```

Indexes: `fighter_levels` is read only by account (its key). `pair_records`
is read by pair (its key); friends read it by pair too (`FRIENDS.md`).

Row lifetimes: `fighter_levels` and `pair_records` for good (at most 44 rows
per account; one per pair that ever played); `rated_games` with its room row,
and `rated_pairs` (the sitting) for three hours after a pair's last game, both
as before. The sitting now covers every pair of Discord accounts.

### `record_games` (`server/ember/bridge/src/skill/mod.rs`)

One pass per new game, in this order, so the rating keeps its own rules and
points read only the two classes, as they stand before the game moves a
rating:

1. Key `(room, table, generation, game)` into `rated_games`; seen before:
   skip.
2. Both Discord accounts (`account`, any account, not `rated_account`); none
   or the same: skip.
3. The pair's sitting (`rated_pairs`, as before: a row older than three hours
   is deleted, then `games` adds 1) and its record (`pair_records`): the
   winner's side of `first_wins`/`second_wins` adds 1; `played_at` is now.
4. With a sitting count of at most `FULL_REPEATS`: whether the win earns the
   class bonus (`levels::class_bonus`, read once for the game), then upsert
   both accounts' rows of `account_points`, and, when the game has
   `fighters`, both rows of `fighter_levels` (`skill/levels.rs`). A win
   without the bonus adds 1 to the winner's `lower_wins` in each.
5. Both accounts take part in ranking (`ranking_choices`): rate as today,
   with the sitting weight from step 3.

A game where one side does not take part now counts toward the pair's
sitting, which only matters for a pair whose choice changes mid-sitting. A
game whose `fighters` is present but is not two fighters is skipped whole, as
any game the bridge cannot read. Whether games after a battle's first move
ratings is one constant, `RATE_GAMES_AFTER_THE_FIRST`.

## Wire contracts

Capability `points` (`ember_protocol::levels::POINTS_FEATURE`), offered
wherever public rooms are on (`routes/discovery.rs`, beside `ranking`), and
beside it `points_class_bonus` (`CLASS_BONUS_FEATURE`) from a bridge that
counts the class bonus (Builds from before the class bonus, below).
Requests refuse unknown members and answers ignore them, so a field a later
bridge adds does not break a build already out (`levels.rs` header). A build
asks only a bridge that lists `points`, and an older bridge answers 404, which the helper words as
`points_unavailable` (as `ranking_unavailable`, `tournament/ranking.rs`).

### `GET /v1/points/me`

Player session (`routes::account::PlayerAccount`), bucket `points-me` 30 per
10 minutes by Discord account (by Ember ID for a caller without one). Card
look-ups have their own bucket, `cards-lookup` 120 per 10 minutes, keyed the
same way, so a busy room's look-ups never cost a player their own points.

```json
{"points":"no_account"}
{"points":"counted",
 "account":{"points":13,"games":9,"wins":4,"tier":0,"floor":0,"next":500,"since":1729468800},
 "fighters":[
  {"fighter":3,"points":1986,"games":1284,"wins":702,"tier":3,"floor":1500,"next":2500,"since":1729468800}]}
```

| Field | Rule |
|---|---|
| `points` | `no_account` (no Discord account on the Ember ID) or `counted` |
| `account` | the account's points (BP), always present in `counted`: `points`, `games`, `wins`, `tier`, `floor`, `next` as for a fighter but on the account's thresholds, `points` 0 and `games` 0 while no game is counted; `since` (first counted game) is omitted exactly while `games` is 0 |
| `fighters` | played fighters only, ascending by `fighter`, unique, at most 44 |
| `fighter` | 0 to 43 |
| `points` | at least `games` and at most `games + wins` (a game is 1, a win with the class bonus 1 more), so at least 1 for a fighter; which wins earned the bonus is not sent |
| `games`, `wins` | counted games, exact whatever the points; `wins <= games` |
| `tier` | 0 to 4, the frame's colour (Points and tiers) |
| `floor` | the points where `tier` begins, at most `points`; 0 at tier 0; always present (the meter runs from `floor` to `next`) |
| `next` | the points where the next tier begins; absent exactly when `tier` is 4; otherwise `points < next` |
| `since` | `first_at`, unix seconds |

Read only: nothing is remembered as shown. There is no `shown` member:
cards are public.

#### Builds from before the class bonus

The route answers the points as they are earned to every build, asked with
the class bonus query (`GET /v1/points/me?class_bonus=1`,
`CLASS_BONUS_POINTS_PATH`, which a build sends only to a bridge that lists
`points_class_bonus`) or without it. The bridge keeps listing
`points_class_bonus`, and reads the query as the plain path.

The only builds that checked `points == games + wins` are the Nightlies
published before the class bonus (`v1.6.0-nightly20261112.2` and earlier),
in `OwnAccount::check`, `OwnFighter::check` and the game's own decoder
(`DecodeLevel`, `src/session/TournamentAnswers.cxx`). No Stable build ever
called `/v1/points/me` (1.5.7 does not), so the plain answer of games plus
wins that once served those Nightlies was removed before 1.6.0 Stable: such a
Nightly shows no points of its own from its player's first win that earns no
bonus, until it updates. Cards (`POST /v1/cards/lookup`) always carried the
earned points: no build checks a card's points against games and wins. The
checks of newer builds (`games <= points <= games + wins`) also read a bridge
from before the bonus, which is asked with no query.

### The card token in the room ticket

A ticket is signed when a player asks to join, before any fighter is picked
(`routes/rooms/ticket.rs`), and lives 60 seconds. It cannot carry the points of
the fighter they will play, nor anything that changes while they stay. What it
carries instead is a **card token**: an opaque, bridge-sealed name for the
player's Discord account that the room shows its members, so any member can
ask the bridge for that player's card later, as often as it needs, fresh.

- `TicketRequest::card: bool` (written only when true). A build sends it only
  to a bridge that lists `points` (`tournament/play.rs` `Features`), since an
  older one refuses the field.
- `RoomTicket::card: Option<String>` (written only when present), for a
  joiner who asked and has a Discord account. A ticket without one is byte
  for byte what it was. The bridge issues tickets only for rooms of the
  joiner's own build, so a ticket with `card` never reaches a helper that
  refuses it (the argument of `SKILL_BADGE.md`, Deploying).
- Token: `c1.` and base64url (no padding) of `Keys::seal` over 17 bytes:
  purpose byte `0x01`, the Discord user ID as a little-endian u64, the issue
  time as a little-endian u64. 76 characters after the prefix; checked as at
  most 96 characters of the base64url alphabet. A fresh nonce each ticket, so
  tokens from two joins cannot be matched by anyone but the bridge. Valid for
  7 days from issue (`cards::open` refuses older).
- The room host's helper reports it on `connected` (`card`, beside `account`
  and `badge`, `rust/sf4-net/src/service/protocol.rs`); the session server
  hands it to the room model in the `Admission` (`src/session/Admission.hxx`),
  never from the joiner's own words; the snapshot carries it as
  `Member::card` (written only when set). The client drops it in any room it
  did not join as public, as it drops classes
  (`sf4e__NetplayRuntime__Status.cxx`, `ShownRoomOf`).

### `POST /v1/cards/lookup`

```json
{"cards":[{"card":"c1.…"},{"friend":"fr_…"}]}
{"cards":[{"account":{"points":13,"tier":0},"fighters":[{"fighter":3,"points":1986,"tier":3}],"relation":"none"},null]}
```

| Field | Rule |
|---|---|
| request `cards` | 1 to 16 selectors: `card` (a token) or `friend` (a friend id, `FRIENDS.md`) |
| answer `cards` | one entry per selector, in order; `null` for a token that does not open, is over 7 days old, or names an account without a Discord account now, for a friend id that is not the caller's friend, and for every selector of a caller whose Ember ID has no Discord account (`PROFILE.md`, Privacy) |
| `account` | always present: the account's `points` and `tier` only (its games and wins are in `awards`) |
| `fighters` | as in `points/me` but `fighter`, `points`, `tier` only; always present, an empty array when nothing is played |
| `relation` | the caller's relation to that player: `none`, `friend`, `sent`, `received`, `blocked` (the caller blocked them); `none` for a player who blocked the caller |

The bridge serves `relation` once `friends` is offered; before that it is
always `none`.

`PROFILE.md` (Wire contracts) adds the selectors `request` (a friend request
the caller received) and `code` (a friend code), and a card's `awards` (the
counted `games`, `wins` and `best_streak` exactly, the `peak_class`, and the
`rival` and `opponents` milestones), `name`, `country`, `main`, `badge`,
`since`, `worn`, `pins`, `style`, `versus` and `friend`. Each is written only
when there is something to say, and a bridge that does not list `profiles`
writes none of the selectors' answers or those fields.

## Private rooms

Decided 2026-12-05: a bridge may count private rooms' games for points, FP and
BP only. Rating, class, ranking boards, the pair's record and the award
counters stay public rooms' alone. Nothing a player sees changes except the
points.

**Who vouches.** No room host sees a private room, so each of a game's two
players reports it, and the bridge counts it only when both reports agree; the
host's report alone, or either player's, counts nothing. Each player's game
sends its report when the room confirms the game's result as a win
(`netplay/PrivateGames.hxx`, `PrivateGameOf`): this PC played it (a spectator
reports nothing), the room is a private one and no Practice room, and the
result is P1 or P2 (a draw, a cancel or an abort earns nothing). A report names
the game by what both players' rooms share (the room's random 128-bit
identity, its epoch, the table, the set's generation and the game's number in
that set), the reporter's seat, the winning seat, and player 1's and player 2's
fighters when the room knew both. It also names the product's game (`usf4`,
`sfv`, `sfxt`), and goes to the product's own service only
(`netplay/AccountRoutes.hxx` `GameServiceFor`, `Ask::PrivateGame`): a PC's
Ember ID trusts every product's service the player used, and an SFxT game must
never land on SF4's bridge. Only a product on the Own rule
(`ProductIdentity::gameService`, SFxT Ember) reports them; SF4 Ember and SFV
Ember, on the Selected rule, report none (two players' selected services may
differ, so their reports could never meet). A bridge refuses
a report of another game than its own (400), so even a misrouted report is
never counted as its game.

**Agreement** (`skill::private_games`, migration 075). The first report waits
up to 15 minutes. The second closes the game, counted or not: it counts when
it comes from another Ember ID on another Discord account, from the other
seat, with the same winning seat and the same starting fighters. Then the winner and
the loser earn points exactly as in a public game (`count_points`: 1 each, the
winner's class bonus, each fighter's when both were named), inside the pair's
sitting, which public and private games share: past 8 games between the two
accounts in one sitting a game earns nothing, wherever it was played. Reports
that disagree count nothing, and a report sent again or a third one finds the
game closed (closed games are kept two days). Both players need a Discord
account on the bridge, as points belong to one.

**SFxT 1v1 teams.** The optional `partners` pair follows `fighters` in the
same order: winner first for a public host, seat order for private reports.
The `points.sfxt_partners` capability and migration 079 let private games
credit partners when both players name the same pair. Conflicting pairs
disagree. If either helper sends no partners, only the agreed leads and
accounts count, regardless of arrival order. A partner cannot be the lead on
the same side. Each player earns AP once, not once per fighter. A 2v2, Tag
2v1 or co-op training game is not a 1v1 and earns no points.

**What it does not stop.** A private room's members know its identity, so a
member with a modified game could report a game they watched as if they sat in
it; the real player's report then finds the game closed. The room does not
tell its members each other's Ember IDs, so the bridge cannot check who sat
where. The cost is bounded as public games' is: points are a grind value, and
the sitting cap holds a pair to 8 games in three hours. Naming both players'
Ember IDs in the report (shared through the room's member profile) would close
it.

**Wire.** `POST /v1/points/private-games` with a `PrivateGameReport`
(`ember_protocol::levels`), answered `{"outcome": "waiting" | "counted" |
"capped" | "disagreed" | "closed"}` (`capped`: both reports agreed, but the
pair's sitting was past its cap, so the game earned nothing); the helper's `private_game` op sends it only to a
bridge that lists `points_private_games`. A bridge that does not count them
answers 404, a caller without a Discord account 403 (`no_account`).

**The setting.** `rooms.private_room_points` in `bridge.json`, off when absent.
SFxT Ember's own bridge has it on (`server/sfxt-bridge`). The client half is in
every product's build already and reports only to a bridge that lists the
feature, so turning it on anywhere is configuration alone.

### Turning it on for usf4 and sfv

1. Deploy a bridge build that has migration 075 (`075_private_game_reports.sql`)
   to the instance: SF4 Ember's production `ember-bridge`, or SFV Ember's
   `ember-bridge-sfv`, with its usual setup or upgrade script.
2. Add `"private_room_points": true` to the instance's `rooms` block: in its
   tenants file (`tenants.json`, `tenants.sfv.json`), which the setup lays over
   `bridge.json`, then run the setup again (it restarts the bridge). Check
   `rooms.door` afterwards, as after any change to the `rooms` block.
3. Check `GET /v1/capabilities` lists `points_private_games`.

Players' builds need nothing: the next private game each plays reports itself.
Turning it off is the same key set to `false`; points already counted stay.

## Who sees what

- Your own points: always, to you.
- A card is how players find each other to add friends, so it is public to
  every player with a Discord account. Others' points are shown to a room
  member (through the card token) and to a friend, whether or not that player
  takes part in ranking (`ranking_choices.ranked` is not read). A card is
  `null` for an account with no Discord account connected, for a player who
  blocked the caller (`FRIENDS.md`), and for a caller with no Discord account:
  a block is between Discord accounts, and only a caller with one can be
  checked against it.
- Others see the account's and each fighter's points and tier. A card also
  carries the counts behind the awards (`awards`, `PROFILE.md`, Privacy): the
  account's counted games, wins and best win run as they are, its peak class,
  and a milestone for rivals and opponents. A fighter's own games and wins are
  never served, and no win rate is sent or shown to others.
- No private room shows points: its host writes its own snapshot, so a token
  there is dropped like a class.
- On embernetplay.link a player who takes part in ranking and is listed has
  their account's and each fighter's points and tier on the points boards,
  which anyone reads (`SITE_PLAYER_CARDS.md`); their card there opens only to
  a signed-in player, by the rules above.
- A card token says nothing by itself; it is unreadable without the bridge's
  key and unlinkable between joins. It is no more than a room member can see.

## Client

- `netplay::levels::Own` (`src/netplay/Levels.hxx`): `unavailable`,
  `no_account` or counted, with an array of 44 `{points, games, wins, tier,
  floor, next, since}` (points 0 for unplayed) and the account's own count of the
  same fields. Read on Profile's open, at
  start, and twice after each set this PC fought (8 and 20 seconds after the
  set's end, since the bridge polls rooms every 5 seconds,
  `routes/rooms/poll.rs` `POLL_SECS`). Kept per bridge and Ember ID, as
  rankings are (`RankingRequests.hxx`).
- `netplay::levels::Cards`: token to card, looked up when a member with a
  token joins, and a set's two fighters' cards 8 seconds after that set ends
  (nobody else's changed), at most one look-up of up to 16 tokens every 10
  seconds. The look-ups, the own-points read and the ranking requests go
  through `BridgeFlights`, which routes each answer to its request and ends a
  lost one after a minute.
- A tier change is found by comparing the new `Own` with the one before the set;
  `PLAYER_CARD.md` draws it.

### Drawing points

Points are drawn as the game draws its own PP and BP: in the game's digits, read
from the player's installed game at runtime and never shipped, as the class
emblems are. They replace the flame digits Ember once drew (the packaged atlas
and its generator are gone).

- **The sheet.** `resource/ui/net_result/CMN/net_result.tex.emz` in the game
  folder holds the ranked result screen's number art: the EMB entry
  `net_vs_number.dds`, 256 by 256, uncompressed 32-bit BGRA with alpha, the same
  in every language. It has three sets of 0 to 9: white, gold (the "rank up"
  numbers) and blue ("rank down"), in rows of glyphs. `SelectionArt::PointDigits()`
  opens it the way `RankingEmblem` opens `Ranking.emz` (`src/ui/SelectionArt.cxx`)
  and returns the texture with a `point_digits::Sheet`.
- **Measuring.** `src/common/PointDigits.hxx` finds each glyph's ink box from the
  sheet's alpha: it scans the columns inside each row's known band (`kBands`, a
  couple of rows of slack) and takes every run of columns with ink (alpha 16 or
  more) as one glyph. Inside each box it also finds the face, the rows of light
  fill (opaque, brightest channel 128 or more) inside the dark outline and
  shadow; the face is what reads as the digit's height. A sheet that is not 256 by 256, or a row that does not hold
  the glyphs expected, is refused as an unusable file (retried, then logged
  once), so a changed game file never draws wrong digits. The result is a table
  of boxes, never numbers written in code.
- **Laying out a number.** `src/ui/LevelMark.cxx` places the digits of one set on
  one baseline (the bottom of their ink), left to right, with a 2 px gap
  between ink boxes at the sheet's scale. The tallest digit stands the height
  asked for; positions are rounded to whole pixels at the drawn scale; the width
  runs from the first digit's ink to the last's, so a number centres on what is
  painted. Points need up to six digits (the largest shown is 999,999); the same
  code lays out any count. A band over a small picture shrinks the digits until
  the number fits the picture's width.
- **The label.** After the number and a space (about a third of the digits'
  height) comes a two-letter label in the game's own lettering: FOT-RodinNTLG
  Pro B, the font the game sets its PP and BP in. Its outlines are a Scaleform
  font library in the player's game, `resource/ui/fonts/ENG/fonts.gfx` (zlib
  deflated SWF tags; the font is a DefineFont3), read at runtime and never
  shipped. `src/common/GameLettering.hxx` reads the capitals, digits and plus
  and draws them white into a 512 by 512 sheet at capital heights of 16, 32 and
  64 px; `SelectionArt::GameLetters()` uploads it, and a label is drawn from the
  smallest size at least as tall as it. The label is white with a dark outline
  (drawn offset by about a fourteenth of the digits' height in the eight
  directions in near black, then white on top). Its capitals (measured on the
  F) stand exactly as tall as the digits' faces, their top and baseline level
  with the faces', on every line. Stacked lines (`v2::LevelLines`) put the
  numbers right-aligned in one column and start every label at one x. A library
  without that font, a glyph missing or an outline that does not read is
  refused (retried, then logged once), and the label is set in the kit's bold
  heading font by the same rule, its capitals measured from the font's F glyph.
  It is `points.label` (English "FP", a fighter's points) or
  `points.account_label` ("BP", the account's), Latin letters in every catalog,
  as the game keeps "PP" and "BP" in every language; a label with a character
  the lettering lacks is set in the heading font.
- **A gain.** `v2::LevelGain(d, at, height, gain)` draws "+16" with the gold set
  on no ground. The sheet has no plus, so the plus is the game lettering's (the
  heading font's without it, centred on the digits' faces), in the same gold.
- **The line.** The owner's reference is SF4's own versus screen: under a
  player's name two plain lines, `2331 PP / [trophy] 6555` and
  `1606 BP / [trophy] 189`, the number first, then the label, both white with a
  dark outline at the same height, with no plate, box, background or coloured
  frame. Ember draws `<number> FP` and `<number> BP` the same way. The tier
  never colours the number; it may still colour a picture's own outer frame
  where a caller already draws one.
- **Fallback.** While the sheet has not loaded, or the game has none or it does
  not match, the number is drawn in the heading font's digits, white (gold for a
  gain), outlined the same way, and its label in the heading font too, the
  digits and the capitals one size on one baseline.
- **Kit.** `V2.hxx` declares `v2::Level(d, at, height, points, labelId)` (the
  line, the digits `height` tall, returning its width), `v2::LevelWidth(points,
  height, labelId)`, `v2::LevelGain` and `v2::FrameTier(tier)` (the award tier a
  bridge tier names), with the two parts built on them in `PLAYER_CARD.md`
  (`LevelBand`, `Meter`). `LevelBand` is the line `<number> FP` on a short dark
  shade across a fighter's picture's foot, shrunk to fit its width; the shade is
  only there to read over art, with no frame stroke round the picture. Speech
  and the text probe read the row's words ("1986 points"), never the art or the
  label.
- **Lab.** `UiLab --levels` shows 0, 7, 86, 412, 1986, 12840 and 999999 as FP and
  BP at three heights with a gain, and again without art, then bands with 0, 1,
  4, 86, 1986 and six digits on a narrow picture; the digits are the game's when
  `SF4E_GAME_DIR` names a game folder.

## Work packages

Shared by the three documents; each owns the files listed, no two at once.
The order: P0; then P1, P2 and P5 in parallel; P4 once P1 is in, P3 once P2
is in; then the interface P6, P7, P8 in that order (they share
`locales/*.po`, the `sf4e_ui` source line and `ApplicationShell` files).
Servers deploy before the Nightly that carries P1 is published (The games
cap).

| Package | Owns | Depends | Tests | Only in the game |
|---|---|---|---|---|
| P0 Contracts | `server/ember/protocol/src/{levels.rs,friends.rs,lib.rs}`, `rooms/mod.rs` (`TicketRequest::card`), `rooms/ticket.rs` (`RoomTicket::card`) | none | shapes, `check`, requests refuse unknown fields and answers ignore them, tickets without `card` byte-identical | none |
| P1 Room host | `src/common/{SkillBadge.hxx,SkillBadgeJson.hxx}`, `src/session/{RoomAuthority.hxx,RoomModelServerOwned.cxx,RoomModelActions.cxx,RoomModel.cxx,RoomTypes.hxx,RoomModelJson.cxx,Admission.hxx,IrohRoomPeers.cxx}`, `server/roomhost/{RoomHostStatus.hxx,README.md}`, `server/ember-rooms/src/protocol.rs`, `server/ember/bridge/src/routes/rooms/supervisor.rs` (the limit only), `rust/sf4-net/src/{control.rs,service/controls.rs,service/protocol.rs}` | P0 | `room_server_owned_test` (fighters, game index across a rematch in place, old checkpoint restores), `room_host_config_test` (largest line), `session_server_moderation_test` (card admitted, forged card ignored), ember-rooms limits test, helper `connected` with `card` | two 1.6.0 PCs in a public room: a set of three games in place reaches the bridge as three games |
| P2 Bridge levels | `migrations/060_fighter_levels.sql`, `src/db/migrations.rs` (one line), `src/skill/{mod.rs,levels.rs}`, `src/cards.rs`, `src/routes/{levels.rs,mod.rs,discovery.rs}`, `src/routes/rooms/ticket.rs`, `tests/levels.rs`, `tests/levels_migrations.rs` | P0 | migration from 056 keeps rated games and pairs; three games of one generation count three times; cap at nine; a game without fighters rates and earns account points but no fighter points; opted-out player earns points and shows them; token round trip, 7-day expiry, wrong purpose; 404 shape | none |
| P3 Bridge friends | `FRIENDS.md` | P2 | there | there |
| P4 Helper and runtime | `rust/sf4-net/src/tournament/{levels.rs,friends.rs,mod.rs,play.rs,rooms.rs}`, `src/netplay/{Levels.hxx,LevelRequests.hxx,Friends.hxx,FriendRequests.hxx,TournamentStatus.hxx}`, `src/session/SocialAnswers.{hxx,cxx}`, `src/sf4e/{sf4e__NetplayRuntime__Social.cxx,sf4e__NetplayRuntime.hxx,sf4e__NetplayRuntime__Status.cxx}` (publishing levels and friends; dropping `card` outside public rooms), the answer hook beside `TakeRankingsAnswer`, the netplay and session library lines of `CMakeLists.txt`, `src/tests/{social_answers_test.cxx,tournament_fuzz_test.cxx}` | P0; P1 for `Member::card` | ops round-trip, `card` asked only with `levels` listed, decoders ignore unknown members and keep known keys exact, request cadence | none |
| P5 Digits and points parts | `src/common/PointDigits.hxx`, `src/ui/LevelMark.{hxx,cxx}`, `src/ui/V2.hxx` (declarations of `Level`, `LevelWidth`, `FrameTier`, `LevelBand`, `Meter`, `PLAYER_CARD.md`), `src/ui/SelectionArt.{hxx,cxx}`, the `sf4e_ui` source line of `CMakeLists.txt`, the lab case | none | glyph measuring on a synthetic sheet; layout from a synthetic glyph set | the digits against the game's own PP and BP at three sizes |
| P6 to P8 Interface | `PLAYER_CARD.md`, `FRIENDS.md` | P4, P5 (P8 also P3) | there | there |

**Smallest slice that ships something visible.** P0 (points types and
`TicketRequest`/`RoomTicket` untouched), P1 without the card token, P2 without
`cards.rs` and the look-up, P4's `points_me` alone, P5, and P6's Card and
Fighters tabs: points are recorded and the player sees their own on their
card and Fighters tab. The card token, points in rooms and friends follow
without changing anything that slice stored.

## Open questions

| Question | Recommendation | Cost to change later |
|---|---|---|
| Do a player's games count while they do not take part in ranking? Do others see their points? | Count always, and show always: a card is how players find each other to add friends, so it is public (decided for 1.6.0, replacing the earlier "only while they take part"). | Hiding again is a read filter: one line. Not counting could never be undone, which is why counting is the default. |
| Rate rematch-in-place games too (the `game` key)? | Yes: today games 2 and 3 of a set played in place are silently not rated. | Ignoring `game` again is one line; ratings moved meanwhile stay moved. |
| Are the tier thresholds right? | Shipped 0, 200, 700, 1,500 and 2,500; lowered on 2026-11-28 to 0, 50, 200, 500 and 1,000 (account 0, 100, 400, 1,200, 3,000) because nearly every player was still Ash. Read real `games` and `wins` again and retune. | None: only the bridge knows them, stored data is games, wins and the wins without a bonus. |
| Should a player who does not take part in ranking count as without a class for the bonus? | No: the stored class is read as it is. Counting them as without a class would give a strong player the bonus on every win just for stepping out of ranking. A new account has no class for its first games either way. | One condition in `levels::class_bonus`; points already counted stay. |
| Points in the match HUD? | No for 1.6.0: the HUD has no room, and the class is the skill mark there. | A HUD layout change and a settings row. |
| Points in private rooms? | Yes where a bridge turns them on (decided 2026-12-05, Private rooms): both players' reports must agree, FP and BP only. On for SFxT's bridge; SF4's and SFV's keep them off until Kate says otherwise. | Configuration: `rooms.private_room_points`. |
| Points on embernetplay.link? | Yes, since the site's player cards: a board for the account's points and one for each fighter's, and each player's card (`SITE_PLAYER_CARDS.md`). | None: the routes read what is stored. |
| Count games of a tournament's bound room? | The same games as the rating, whatever `RecordWonGame` counts. | None. |
