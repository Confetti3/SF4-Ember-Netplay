# Fight chat: room chat over a fight, the message box and quick lines

A room's chat already reaches the room during a fight (`SessionController` accepts room
actions mid-game), but a fighter never saw it and could not send. Fight chat shows the
room's chat briefly over the fight, lets a fighter or a watcher write a message without
leaving it, and gives a pad a few preset lines.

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
    this player has a place at), Everyone, or Off. Off is all of fight chat off: the feed,
    the message box and the quick lines, so Enter, F1 to F4 and Back with a direction are
    the game's again (`FightChatPreferences::QuickLinesOn`).
  - Message key: Enter (default), T, Y or Off, for a player whose Enter is a game
    button. Off keeps the feed and takes the box away. The feed's prompt names the key.
    Every choice types a letter or sends: Tab is not one, since pressed again in the
    open box it would move the focus off the field.
  - Quick lines: on by default. The row reads off, and is not offered, while Chat in
    matches is Off.
  - Four quick slots, Back + Up/Right/Down/Left or F1 to F4, each one of eight lines
    (GG, One more?, Lag?, Sorry!, Nice!, Thanks!, Good luck!, Close one!). Defaults: GG,
    One more?, Sorry!, Lag?.
- A muted member's lines never show, and typed lines follow the chat filter as in the
  Chat screen (`ChatLineText`). Quick lines are Ember's words and skip the filter.

## The message box

The box is another view of the Chat screen's message box: the same draft and the same
send, both kept by the shell's `ui::ChatOutbox`.

| Step | Where |
| --- | --- |
| Offer | `ApplicationShell::DrawFightChat`, every frame the overlay draws, with the view and submit the shell's own frame had (`sf4e::overlay::DrawFightChat`): the message key in effect (`FightChatPreferences::KeyInEffect`: none with Chat in matches Off) opens the box where a fight is on, nothing of Ember's is over it (its menu, the training controls, the game's pause), the game's window has the focus, and the room has a box for this member (`ChatTypable`: not a tournament match's watcher). The shell says so and the overlay tells the box: an open box closes the frame it stops being offered. |
| Key | `input::FightChatInput::TakeKey`, from the window procedure, while nothing of Ember's holds the window's keys: the message key going down opens the box (`input::FightCompose`, told the key each frame). The game's window and Ember's menu never see that press, and while the key is still held neither its repeats nor the character it types reach the box it opened (`FightCompose::TakeOpening`), so T opens a box with no "t" in it. The game reads its keyboard through Raw Input, as for F1 to F4 below, so a game button the player bound to Enter is held back by the capture, from the first pad update after the box opened. Alt+Enter is a system key and stays the window's. |
| Capture | An open box is one of the three owners of the game's input (`input::CapturesInput`), with Ember's menu and the training controls: the window's keys go to Ember, and the pad update gives the game nothing, so no typed key moves the fighter. The box goes with the window's focus and with the overlay (a display reset), as the other two do. The netplay log counts those updates as withheld for the menu (`WithheldReason::Menu`). Buttons still held when the box closes wait for their release, as after the menu (`MenuInputCapture`). |
| Draw | `ui::DrawFightChatBox` draws the box from a `FightChatBoxView` over the outbox's draft and gives back the keys it took: Enter, Escape. The field is the Chat screen's own (`ChatOutbox::Field`, `ui/ChatDraftField`). |
| Send | Enter is the Chat screen's Send (`ChatOutbox::Queue`, then `FlushChat`), from the hidden frame Ember draws over a fight, and closes the box. A message the room cannot take yet is held and goes from a later frame, hidden or shown. The draft goes once the room's chat has the message, so one the room refused is still there when the box opens again. |
| Typing | A draft edited in the last four seconds is told to the room as the Chat screen's is (`ChatTyping`), on hidden frames too. |

## Quick lines

| Step | Where |
| --- | --- |
| Catalog | `common/QuickChat.hxx`: the eight lines, each with a saved code, a catalog key and its English text. |
| Pad | `common/QuickChatPad.hxx`: while Back is held in a fight this PC fights in, the directions belong to the chord, and one that goes down sends its slot once. The game sees neither Back nor the directions meanwhile: the fighter stands still while choosing. The pad update counts those updates as withheld by a gesture (`WithheldReason::Gesture`). |
| Keys | F1 to F4 down in such a fight (not repeats), kept from Ember's menu and the window's other keys. USF4 reads its own keyboard through Raw Input, so a game key the player bound to F1 to F4 still reaches the game. |
| Hand-off | Both post the slot into one bit mask (`input::FightChatInput::PostQuickLine`). Whether quick lines are live (a fight this PC fights in, the player's quick lines on and Chat in matches not Off) is decided once, by the pad update on the game thread (`SetQuickLinesLive`); the window procedure's keys follow that (`FightChatInput::TakeKey`). The overlay's frame takes the mask every frame and hands it to the shell (`ApplicationShell::SendQuickLines`) while Ember is hidden; while Ember is shown the lines are dropped. The shell applies only the room's rules. |
| Send | The slot's line goes as a room chat action with `quick` set and its English text, now or never: one the room cannot take at this moment, or a second inside the room's one-a-second rule, is dropped rather than sent after the moment it was for. |
| Room | `RoomAuthority::ApplyChat` keeps every chat rule and takes a quick line only with its own English text. The message keeps `quick`. |
| Readers | Each shows the line in their own language; anything that does not know the id reads the English text. |

Every peer in a room runs the same build (public rooms are listed per build, private
rooms check the sidecar hash), so a quick line never meets a reader without the field.

Chat in matches is one table (`netplay::FightChatScopes`: saved word and catalog key, in
the enum's order, which is the order Right steps through) that the saved file, the
Settings row and the validity check all read. The message key is another
(`netplay::FightChatKeys`: saved word, name and virtual key). Both are read through
`common/ChoiceTable.hxx`, and `FightChatPreferences::KeyInEffect` is the one place that
says Off leaves no key. Quick lines and scopes the preferences hold
are rows of their tables, looked up by index; only `FindRow` and `Valid` take an unchecked value.

## Not done here

- Typing on a pad. The message box needs a keyboard, which every PC has beside the pad;
  the on-screen keyboard is the menu's (`GameMenu`), which a fight keeps away. A pad has
  its quick lines in the fight and the room board's chat between games.
- A typed message inside the room's one-a-second rule (right after a quick line) is
  refused by the room, as on the Chat screen: the draft stays, and Enter sends it again.
- A Chat row on the post-match prompt: that prompt is a ten-second rematch decision, and
  the room board's chat is there between games.
- Quick lines and messages from watchers of a tournament match, whose rooms take no chat
  from them (`MATCH_WATCH.md`).
