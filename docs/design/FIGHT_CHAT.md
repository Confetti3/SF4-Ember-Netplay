# Fight chat: room chat over a fight and the message box

A room's chat already reaches the room during a fight (`SessionController` accepts room
actions mid-game), but a fighter never saw it and could not send. Fight chat shows the
room's chat briefly over the fight, lets a fighter or a watcher write a message without
leaving it.

1.7.0 to 1.7.2 also had quick lines: Back and a direction on a pad, or F1 to F4, sent one
of eight preset lines. They were removed: few used them, players sent lines by accident
(a fight button bound to Back), and while Back was down the chord held the directions back
from the game. What is left of them is under "Quick lines from older builds".

## What the player sees

- **The feed** (`ui/FightChatFeed`): over a fight this PC plays or watches, the newest
  three messages said since the fight began, each for six seconds and then a second's
  fade. A member's repeated line folds into one ("GG x2"); two members who share a name
  never fold together. A line is stamped once, when the feed first sees it, and never
  again after it fades. Each line is the sender's name in the accent (this player's own
  in the ready green) and then their words. Under the lines the feed says who of its
  audience is writing ("Player 2 is typing..."), which is also why a fighter may be
  standing still, and, where the message box is offered, which key opens it ("Press Enter to chat"). It sits
  under the life bar and the game's own name and Ultra badge on the left, or on the right when the match strip's panel, wherever
  the strip placed it (`MatchStripGeometry`), is in the way. It is never drawn over
  Ember's own windows.
- **The message box** (`ui/FightChatBox`): the message key, Enter unless the player chose
  another, opens it where the feed is. It shows the
  conversation so far (the newest five messages of the audience, whenever they were said,
  none fading), who is typing, a message field and the room left in the message. Enter
  sends what is written and closes the box; Escape closes it and keeps the draft. While
  it is open the fighter stands still, and the box says so.
- **Settings › Interface › Room layout** (with the chat filter, which a room leaves open):
  - Chat in matches: My table (default: the fighters, queue and watchers of the table
    this player has a place at), Everyone, or Off. Off is all of fight chat off: the feed
    and the message box, so Enter is the game's again.
  - Message key: Enter (default), T, Y or Off, for a player whose Enter is a game
    button. Off keeps the feed and takes the box away. The feed's prompt names the key.
    Every choice types a letter or sends: Tab is not one, since pressed again in the
    open box it would move the focus off the field.
- A muted member's lines never show, and typed lines follow the chat filter as in the
  Chat screen (`ChatLineText`).

## The message box

The box is another view of the Chat screen's message box: the same draft and the same
send, both kept by the shell's `ui::ChatOutbox`.

| Step | Where |
| --- | --- |
| Offer | `ApplicationShell::DrawFightChat`, every frame the overlay draws, with the view and submit the shell's own frame had (`sf4e::overlay::DrawFightChat`): the message key in effect (`FightChatPreferences::KeyInEffect`: none with Chat in matches Off) opens the box where a fight is on, nothing of Ember's is over it (its menu, the training controls, the game's pause), the game's window has the focus, and the room has a box for this member (`ChatTypable`: not a tournament match's watcher). The shell says so and the overlay tells the box: an open box closes the frame it stops being offered. |
| Key | `input::FightCompose::TakeMessage`, from the window procedure: while nothing of Ember's holds the window's keys, the message key going down opens the box (told the key each frame). The game's window and Ember's menu never see that press, and while the key is still held neither its repeats nor the character it types reach the box it opened (`FightCompose::TakeOpening`), so T opens a box with no "t" in it. The game reads its keyboard through Raw Input, so a game button the player bound to Enter is held back by the capture, from the first pad update after the box opened. Alt+Enter is a system key and stays the window's. |
| Capture | An open box is one of the three owners of the game's input (`input::CapturesInput`), with Ember's menu and the training controls: the window's keys go to Ember, and the pad update gives the game nothing, so no typed key moves the fighter. The box goes with the window's focus and with the overlay (a display reset), as the other two do. The netplay log counts those updates as withheld for the menu (`WithheldReason::Menu`). Buttons still held when the box closes wait for their release, as after the menu (`MenuInputCapture`). |
| Draw | `ui::DrawFightChatBox` draws the box from a `FightChatBoxView` over the outbox's draft and gives back the keys it took: Enter, Escape. The field is the Chat screen's own (`ChatOutbox::Field`, `ui/ChatDraftField`). |
| Send | Enter is the Chat screen's Send (`ChatOutbox::Queue`, then `FlushChat`), from the hidden frame Ember draws over a fight, and closes the box. A message the room cannot take yet is held and goes from a later frame, hidden or shown. The draft goes once the room's chat has the message, so one the room refused is still there when the box opens again. |
| Typing | A draft edited in the last four seconds is told to the room as the Chat screen's is (`ChatTyping`), on hidden frames too. |

## Quick lines from older builds

This build sends no quick line and takes no key or button for one. The room model still
takes a quick line from 1.7.0 to 1.7.2 clients while room hosts serve those builds
(`RoomAuthority::ApplyChat` keeps every chat rule and takes one only with its own English
text, and the message keeps `quick`), and a reader still shows one in its own language
(`common/QuickChat.hxx`, `ChatLineText`). The field and the catalog can go once those
builds are retired, with a room host redeploy. A profile saved by those builds keeps
`quickLines` and `slots` in its fight chat object; they are not read, and the next save
drops them.

Chat in matches is one table (`netplay::FightChatScopes`: saved word and catalog key, in
the enum's order, which is the order Right steps through) that the saved file, the
Settings row and the validity check all read. The message key is another
(`netplay::FightChatKeys`: saved word, name and virtual key). Both are read through
`common/ChoiceTable.hxx`, and `FightChatPreferences::KeyInEffect` is the one place that
says Off leaves no key. The scope and key the preferences hold are rows of their tables;
only `Valid` takes an unchecked value.

## Training from a room

Native Training entered from a room has fight chat as a fight this PC plays
(the overlay's chat seat, beside the call it reads for Go now): the feed, the message
key opening the box, and the fighter held while it is open, with the same Chat in matches
and Message key settings. It stops when the room calls the player back (the battle's
leave countdown), since Enter is Go now's then. The training controls (F6) and the
game's pause are over it as Ember's menu is over a fight: no feed, no box.

## Room chat outside a fight

Between games the menu's text editor (`GameMenu`, the on-screen keyboard on a pad)
writes the outbox's draft from three rows (`ApplicationShell__ChatEditor.cxx`): the Chat
screen's empty `compose` row, the board's message row (`room-say`) and the message box
the Chat shortcut (View, C) opens over any screen other than the board and Chat
(`quick-chat`, a shell row there only while the box is open). Each keystroke is the
draft (`ChatOutbox::Follow`, which takes only the editor's own changes), so Back keeps it
and it counts as typing; Accept sends it through `SendChatDraft`, as every box's Enter
does. The rows are shut while the draft is on its way, so the room's echo empties it and
it is not sent twice.

## Not done here

- Typing on a pad over a fight or Training. The message box needs a keyboard, which every
  PC has beside the pad; the on-screen keyboard is the menu's (`GameMenu`), which a fight
  keeps away. A pad has the room board's message row and the box over a menu between
  games.
- A typed message inside the room's one-a-second rule is refused by the room, as on the
  Chat screen: the draft stays, and Enter sends it again.
- A Chat row on the post-match prompt: that prompt is a ten-second rematch decision, and
  the room board's chat is there between games.
- Messages from watchers of a tournament match, whose rooms take no chat
  from them (`MATCH_WATCH.md`).
