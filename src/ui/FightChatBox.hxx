#pragma once
// The message box over a fight (docs/design/FIGHT_CHAT.md). The message key
// (Enter unless the player chose another) in a fight this PC plays or watches
// opens it where the feed is: the conversation so far
// over a message field. Enter sends what is written and closes the box; Escape
// closes it and keeps the draft, which is the Chat screen's own (ChatOutbox).
// While it is open Ember holds the window's keys and the game's input
// (FightCompose.hxx).
#include "ChatOutbox.hxx"
#include "FightChatFeed.hxx"
#include <string>
#include <vector>

namespace sf4e { namespace ui {
// Where the overlay's frame finds the fight, for fight chat (ApplicationShell::DrawFightChat).
struct FightChatSeat {
    // A fight this PC plays or watches is on.
    bool fighting = false;
    // Nothing of Ember's is drawn over it (its menu, the training controls) and the game is not paused: chat shows.
    bool clear = false;
    // The game's window has the focus, so the message key can open the box.
    bool focused = false;
    // This PC fights in it: the box says that the fighter stands still.
    bool fighter = false;
    // The message box is open (FightCompose).
    bool open = false;
    // Where the match strip's panel is drawn (not valid when there is none), which fight chat keeps off.
    MatchStripBox strip;
};
// Native Training entered from a room (`available` in a `joined` room) has fight chat as a fight this
// PC plays has: the feed, and the message key opening the box, with the fighter held while it is open.
// Not once the room calls the player back (`leavingIn` frames left): Enter is Go now's then.
inline bool RoomTrainingChat(bool available, int leavingIn, bool joined) { return available && joined && leavingIn <= 0; }
// What fight chat tells the message box's owner each frame: the virtual key that opens the box now
// (0: none does), and whether the open one closes.
struct FightChatTold {
    unsigned opener = 0;
    bool close = false;
};

struct FightChatBoxView {
    // The conversation so far, oldest first (RecentFightChat).
    std::vector<FightChatEntry> recent;
    // Who of the audience is writing a message. Its line over the field is kept when empty, so the field never moves.
    std::string typing;
    // Under the field: the box's keys, or that the message is on its way.
    std::string note;
    Tone noteTone = Tone::Neutral;
};
// The keys the box took this frame: Enter (send) and Escape (close).
struct FightChatBoxKeys {
    bool send = false, close = false;
};
// Draws the box, its field over `outbox`'s draft, which takes this frame's
// typing at `now`. `strip`: where the match strip's panel is drawn (PlaceFightChat).
FightChatBoxKeys DrawFightChatBox(const FightChatBoxView& view, ChatOutbox& outbox, double now, const MatchStripBox& strip);
} }
