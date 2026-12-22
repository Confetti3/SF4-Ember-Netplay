# Private custom rooms

A room supports up to 16 members and four independent versus tables. A member can
play or watch one table at a time, or remain idle after joining. Each table can
hold two fighters and up to 14 spectators. Everyone must use the same Ember
release.

## Open a room

1. Start the game through the launcher, wait for networking to become ready,
   and assign your gameplay controller.

   ![Assign controller asking for a button press](../images/guides/user_netplay/assign-controller.webp)

2. At the main menu, open **Online play > Create room**, choose the room name,
   capacity, and default battle rules, then select **Create room** again.

   ![Create room settings](../images/guides/user_netplay/create-room.webp)

3. Use **Invite**, then **Copy invitation**, to share the private invitation with your players. **Invite** also lists friends you can invite directly.

   ![The room board with Invite among the room's actions](../images/ember-room.png)

4. Guests open **Online play > Join room**, select **Paste invitation**, then
   **Join room**. Joining a room leaves them idle until they explicitly choose a
   table and take a seat, queue or watch.

   ![Join room with Paste invitation highlighted](../images/guides/user_netplay/join-room.webp)

   ![The room board once a guest has joined: two members and the join line in chat](../images/guides/custom_rooms/room-two-players.webp)

While the room opens, the row reads **Stop creating** or **Stop joining**. If
it has not opened after about 30 seconds, Ember says so; check your connection,
or stop and try again. A room that is still opening is not in recovery and
offers no Replace room.

The host manages the room independently of the P1 seat. The host may stay idle,
play at any table, or watch.

## Play and rematch

Private 1v1 games earn fighter points (FP) and account points (BP) when
both players are signed in with distinct Discord-linked Ember IDs and both
games report the same winner and fighters. Public and private games share
the first eight games per pair in a sitting. Three hours apart resets it.
Practice, draws and watching earn nothing. Private wins never change your
rating or class.

With no seat or queue place yet, a table's open seats are its buttons:
**Play as P1** or **Play as P2** while that seat is open and nobody is queued
ahead. Click one, or move to the card (it lights the seat nearest the side
you came from), light the other with Left or Right and press A. A full table
offers **Join queue** the same way, and any table with a player **Watch**, at
the right of its line. While you watch a game, an offer that would end the
view asks first, on the card. Open seats fill
in queue order. If you already hold a seat or queue place at another table, A
on its card opens that table's Table options instead, and joining there waits
until you leave your current place.
Seated fighters choose their characters and both select **Ready up** (A on your
own card) before each game. Before preparation begins, a fighter can withdraw
readiness with **Unready / unlock fighter**.

![An open table's seats on its card: Play as P1 and Play as P2](../images/guides/user_netplay/seat-chooser.webp)

Battle setup, opened from **Table options** (Y on an Xbox pad, T on the
keyboard), starts with Ready, then your **Change fighter** and **Ultra Combo**
(Left and Right step the Ultra in place; Select shows the Ultra cards), then **Input delay**. Its value is
your own delay, and its detail names the recommended delay and the match delay.
A new profile is on **Auto**: the connection check runs by itself for each
new opponent, and a Ready pressed meanwhile waits for it to end, for about
twelve seconds at most. A check that fails is tried once more. You ready with
its recommendation held between one and three frames, or with two frames if it
produced none. A rematch, or a change of fighter, keeps the measurement, and
after each game Auto follows the ping that game reported, up or down, by the
same bands as below, when the game gave at least ten seconds of it; spectators
and the queue are never checked or held. **Check
connection** runs the same five-second measurement by hand. Left and Right
choose a delay of your own instead, from one to five (two to five with Lower
input lag on), with Auto one step below the lowest. There is no zero: a game
that plays below one frame, or one with Lower input lag on and below two,
makes every opponent stutter, so a delay of 0 saved by an earlier build loads
as the lowest, and turning Lower input lag on raises a delay of one to two.
A chosen delay is saved, Select applies a valid recommendation to it,
and you can Ready without a usable probe.

**Opponent's delay**, under it, is the least delay your opponent plays at.
Your opponent's delay is how late their inputs may reach you, so the less they
play with, the more you roll back. It starts on **Safe**: one frame, or two
when both fighters have Lower input lag on. Left and Right choose the lowest
delay to five frames instead, with Safe one step below it, and Select goes back
to Safe. Your opponent plays at the higher of their own delay and what you
asked, and you at the higher of yours and what they asked, never below Safe's
frame. Ready locks both rows. Ready locks your own delay for that
game; Unready unlocks it. A route change or a new
recommendation never changes delay during a fight. The table's rules follow on
the same page: the host changes Rounds, Round time and Edition Select in place
and presses **Apply rules**, which appears once something changed; everyone
else sees them on one line.

![Battle setup's Input delay on Auto, with the recommended and match delays](../images/guides/user_netplay/check-connection.webp)

Both fighters play each game at the higher of their two Ready delays, each
raised to what the other asked under Opponent's delay. A fighter's delay
decides how much rollback the other fighter sees, so separate values favored
the fighter who chose less. Input delay's detail shows the
match delay in use; before your opponent readies it shows "At least" your own
choice. Each fighter's own delay is kept for the next game.

The room can choose otherwise when it is created. **Room input delay** on
Create (private or public) is **Each player's own** to begin with (since
1.5.3); **Same for both** works as above. With
**Each player's own** every fighter plays at the delay they readied with, and
the other side's rollback makes up the difference; Input delay's detail then
reads "Your delay" instead of the match delay. The choice is kept with the room
defaults, is fixed for as long as the room is open, and shows as "Own delay" in
the room's rules and on its table cards and, for a public room, in the list.

Advice requires at least 80 valid replies out of 100 probes from the current
connection and path. It follows the median round-trip time, the ping the check
shows: up to 80 ms is one frame, 81 to 150 ms two, 151 to 220 ms three, 221 to 290 ms four, and
291 ms and up five, the most it recommends.
If the 95th percentile round trip lands more than one step worse than the
median's, the recommendation rises to one step below it. These are tuning
assumptions, not a guarantee about frame timing or network quality.

Each table has a **Set length** and, once it has one, an **After a set** rule.
The host sets both with the other table rules. With no set length the same two
fighters keep playing until one of them leaves, and results count their wins
against each other. With a set length of first to 1 through 10, the set ends
when a fighter reaches that many wins and the seats rotate:

- **Winner stays** (king of the hill): the winner keeps the seat and the loser
  goes to the back of the queue.
- **Loser stays**: the loser keeps the seat and the winner goes to the back.
- **Both rotate**: both go to the back of the queue, winner first, and the next
  two sit down.

Only members who chose **Join queue** are ever given a seat. Watching a table
never puts anyone in its queue, and a fighter rotated out can leave the queue
at any time to just watch. When nobody is waiting, the same two start a new set.
A fighter who wins two or more sets in a row at the table has the streak shown
under their fighter on the table card. Changing the set length or rotation starts a new set; the
other rules apply from the next game and keep the score.

The running count, such as 2 - 1, replaces "vs" between the players on the table card and on
the match HUD, and the HUD keeps the final count on the screen of the game that
ended the set. Both fighters must ready again after returning to the room. When
a fighter leaves their seat, the next queued member takes that seat and the new
pair starts with fresh win counts. B on your own table card, or
**Leave seat** in the table options, leaves your seat at once. It asks first
only when the pair has wins on the board or a queued member would take the seat;
the question starts on staying. A game in progress or an unresolved result holds
the seat, and B says why. While a start is held for a locked-in spectator, B
cancels the start by taking Ready back. An unresolved game does not award a win or erase earlier
wins for the same pair.

After a game you fought, Ember asks over the WIN screen for ten seconds:
**Rematch** (**Next game** inside a set), **Character select** (X, or F) or
**Back to room** (B). Rematch is your Ready, so when both of you choose it the
next game starts without a stop on the board; the WIN screen waits while
either of you is still being asked, so an answer in the last second counts. When a set ends with someone
waiting in the queue there is nothing to choose: the prompt says who plays next, without buttons or the
ten seconds, and the room rotates the seats as the set ends. When a set ends with nobody waiting and the
next set would seat you both as you sat, Rematch starts that set at 0 - 0 in the
same battle, as a game inside a set does, with no trip to the room and no VS
load. A member who queues over that WIN takes it back (the set ends as usual);
one who queues once the next set has started sits at that set's end. A
tournament table, an Arcade or King room, **Both rotate** after the right-side
player wins (the sides would swap), or a changed fighter or Ultra goes back to
the room as before. **Back to room** keeps your seat, not ready,
so a B pressed through the WIN costs nothing; you leave a seat only with Leave
seat. No answer keeps the seat inside a set; after a set it gives the seat up,
so whoever waits gets it, unless the table's rotation keeps you there (the
winner where the winner stays, the loser where the loser stays). When an Arcade set ends with nobody waiting, the pair
decides: the prompt asks **Rematch** or **New opponent** (Y), with **Character
select** and **Back to room** beside them, so a stick without X or Y reaches
every answer with the D-pad.

### Changing your Ultra

Your Ultra is one press away wherever you choose it, and is always named by
the game's own name for it, such as Ultra I: Metsu Hadoken.

- **On the board:** while you are seated, the Ultra button beside Ready up
  shows a card for each of your fighter's Ultras, with its picture and its
  input, such as QCF x2 + PPP. Choose one and you are back in the room,
  without opening Table options. The button names only Ultra I, Ultra II or
  Ultra Double.
- **After a game:** the post-match prompt shows your Ultra under your answer.
  Left and Right change it before you choose Rematch or Next game. The ten
  seconds keep running. A game that goes on in place keeps the Ultras it
  loaded, so with a new Ultra the next game loads first and starts with it.
- **Ready names it:** Ready's line reads, for example, Ready with Ryu, Metsu
  Hadoken, against Ken, once your opponent has picked.
- **When the opponent picks:** until a player picks, their seat shows their
  profile's main fighter. If they pick another fighter, or change fighter
  later, a Ready you gave is taken back, the table card says so, and the
  focus moves to your Ultra, so one press opens the choice.

Queued members automatically watch each game while retaining their queue
positions. B on your queue card, or **Leave queue**, leaves the queue at once.
Leaving the queue during a game lets you finish watching it; the place ends with
that game unless you press **Watch next game**. Between games, leaving the queue
returns you to the room. A queued member has no Watch or Stop watching action of
its own; during a game, Start or F10 opens Ember over it, where **Leave this
game** stops watching that game and keeps the queue place.

## Watch

**Watch next game** (**Watch** on a full table's card) reserves a spectator place
without joining the queue. A game already in progress cannot be joined halfway
through. **Stop watching** returns the spectator to the room; the fighters
continue playing. During a game, Start or F10 opens Ember over it on the room
board at **Stop watching**; Queue, Watch, Leave queue and Leave room there say what
happens to the view. Your view runs a little behind the room, so the room may
have finished the game while you still watch it: Stop watching then only ends
the rest of the view, and your place at the table stays as it is.

![A table you watch: Join queue and Unwatch on its card](../images/guides/custom_rooms/watching.webp)

A spectator by choice can also use **Lock in to watch** in Table options
(**Release lock-in** undoes it). If both fighters ready while a locked-in
spectator is still leaving the last game, the start waits for them for up to 10
seconds, then goes ahead regardless. The table reads "Waiting for spectators",
and its card names who the start waits for and counts down ("Waiting for Alex
to return. Starts in 7 s."); the spectator it waits for is told the game is
waiting for them. Either fighter can take Ready back during the wait with
Unready or Cancel the start, and then the game does not start. Without lock-in
the fighters do not wait: a spectator still closing out the previous game joins
the game after that. Lock-in ends when you stop watching, move to another table
or seat, or your view of a game fails, so it cannot hold up the fighters again;
a short notice says which. Only your own Release lock-in, while you keep
watching the same table, ends it without one.

![Battle setup while the game waits for you, with Release lock-in](../images/guides/custom_rooms/lock-in.webp)

A spectator whose connection is still being set up when the fighters are ready
(after a short grace period) misses that game and watches the next one. A
spectator that was away from the main menu when the game started is told so and
watches the next one. A spectator whose connection leaves about half a second of
network frames unacknowledged, sustained for about a second, is dropped from that
game, keeps its place and watches the next game at the table; it is told so.
Slow playback alone does not drop anyone: the spectator plays
extra frames to catch up and can trail by up to 1024 frames (about 17 seconds).

## Manage the room

The host can rename the room, lock admission and change its capacity in **Room
settings** on the room board, edit a waiting table's battle rules, and kick
members. Capacity cannot be reduced below current membership. A kicked peer
cannot rejoin the same room under another name.

**Wired players only**, on Create (private or public) and in Room settings, is
off to begin with. While it is on, a player whose PC is on Wi-Fi cannot take a
seat, join a queue or sit at an Arcade cabinet; they can still join the room,
watch and chat, and the closed seat says why. A connection Ember cannot tell
(Linux, Steam Deck, a VPN) is never kept out. Turning it on moves nobody: a
fighter already seated plays on, and a rotation that sends them to the queue
ends their turn at the table. A player on Wi-Fi who was already queued is
passed over when their turn comes and leaves the queue. Ember reads the
connection when you join, so after plugging in a cable, leave and join the
room again. The choice is kept with the room defaults and in templates, and
shows on the room's status line, as "Wired only" on table cards and, for a
public room, in the list.

![Room settings](../images/guides/custom_rooms/room-settings.webp)

Room chat retains the latest 100 messages, with a limit of 256 UTF-8 bytes per
message. The room removes a member's messages when they leave, but your own Chat screen keeps the messages it has already received (the latest 200 lines, with the room's join, leave, host and result lines among them) under the name the member had. **Mute member** hides that member's messages on your screen only. **Results in chat**, in More… and under Settings > Interface > Room layout, shows or hides the lines for games and sets won, on your screen only; the lines are kept, so turning it back on shows them again.

![Room chat](../images/guides/custom_rooms/chat.webp)

Both fighters report the game's native outcome. A win is counted only when the
reports agree. Conflicting reports, or missing reports after the result deadline,
leave the game unresolved. The host can **Cancel unresolved game** to allow the
fighters to ready again without awarding a win or removing previously counted
wins. This keeps a disagreement from becoming an automatic result.

![Battle setup after an unresolved result](../images/guides/custom_rooms/unresolved.webp)

To hand the room to another member:

1. Open **Members** and select the member.

   ![Members list](../images/guides/custom_rooms/members.webp)

2. Choose **Transfer host** and confirm; the question starts on Cancel.

   ![Transfer host confirmation](../images/guides/custom_rooms/transfer-host.webp)

Normal host departure transfers moderation to the oldest eligible remaining
member. The room's technical coordination leader is separate from that moderation role.

## Recover room control

Room mutations pause immediately when coordination becomes unavailable. A
healthy game can continue on its existing gameplay connection while room
control reconnects. Native results wait for committed matching fighter reports;
the result deadline pauses while room control is recovering.

After 15 seconds, **Replace room** is offered. It remains unavailable while
local gameplay owns its sockets. If preparation is incomplete, selecting it
explicitly cancels preparation and waits for its local connections to close.
It then opens a fresh room with new invitations and authority. Saved preferences and
local records remain. The confirmation defaults to Cancel, and recovery of the
old room continues while you decide.

![Replace room on a room whose control is unavailable](../images/guides/user_netplay/replace-room.webp)

A two-member room needs both voters. Unexpected loss of either member cannot
recover the old quorum; use the replacement action after gameplay has retired.
Larger rooms can recover when their existing voter majority is available.
The minority never recreates the old room.

New room invitations use `sf4e3:` and Discord invitations use compact `emd2:`
secrets. Copy a fresh invitation after an authority change; old authority
references and expired invitations are rejected.

## The room board

The room is one board: tables on
the left, members and chat on the right, and Ready up and your Ultra (while
seated), Table options, Wait in Training, Copy invite and Copy link (a private
room), More… and Leave room along the bottom.
A table card has its own Ready up and Leave seat buttons: a click on your own
card selects it, and its buttons act. Members are grouped as Playing, At a table,
Watching and In the room, each with a ping such as Direct 46 ms or Relay
59 ms.

- **Member actions:** select a member with A (Enter, or a click). Mute
  member, Steam profile and, for the host, Kick member and Transfer host open
  as a popout. Kick and Transfer host still ask first.
- **Moving:** the D-pad and arrows go where the board draws things: the
  cards as the grid they stand in, Right past the last card to the members,
  Down from the tables to the actions under them. On a narrow screen the board
  shows Board, Members or Chat under tabs; LB and RB (Page Up and Page Down)
  step them, round again at either end.
- **Table options** are a button on the bar (and Y, or T). **More…** holds a
  public room's Copy room link, Controllers and Room settings, at every
  screen size.
- **Chat:** typing goes straight into the message box. With a pad, select the
  empty box for the on-screen keyboard; accepting it sends the message.
- **Chat without the Chat screen:** the board's Chat panel has a message row
  under the conversation. Select it (A, Enter or a click) to write; Accept
  sends the message and the board stays where it was, Back keeps what you
  wrote for later. Its heading opens Chat. On any other Ember screen in a room,
  View (or C) opens the same message box over that screen. Between Training
  and the room, the message key opens fight chat's box over Training as it
  does over a fight.
- **Layout:** drag the grip on the line between the tables and the right
  column to change the column's width, and the grip between members and chat
  to share the column. With a pad or the keyboard, use Settings > Interface >
  Room layout: Column width, Members and chat, Ready-made layout, Tables,
  Pictures (each player's fighter in their costume, or the game's
  portraits), Results in chat, Picture and Restore defaults. These, each panel's Hide and
  Show, and the watched game's picture (Picture here or in More…, and its
  corner and size under Settings > Interface > Watched game) are saved while you are in the
  room and not fighting, watching a game included; the rest of Settings is
  locked until you leave.
- **Watching:** with the watched game's picture on, the board shows it large
  over one row of table cards. The column grip makes it bigger.

See [V2 menus](V2_MENUS.md#the-room-board).

## Validation status

See [CUSTOM_ROOMS_STATUS.md](../validation/CUSTOM_ROOMS_STATUS.md) for the exact build and test
evidence. Local
component and synthetic helper tests do not establish native gameplay,
multi-machine acceptance, or installation acceptance.
