#pragma once
// What this player is writing to the room's chat and what of it is on its way:
// the draft a message box edits (the Chat screen's box and the one over a
// fight, FightChatBox.hxx, are two views of it), the message held until the
// room can take it, and the one sent and not yet seen in the room's chat. The
// shell keeps one for the room it is in.
#include "ChatDraftField.hxx"
#include "ChatTranscript.hxx"
#include "../session/RoomTypes.hxx"
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace sf4e { namespace ui {
// Why the room chat can or cannot send now (ChatGateOf). Only Writable lets a message go; Recovering and
// CatchingUp hold one the player entered until the room can take it. ReadOnly is a tournament match's
// watcher: it reads the chat and has no box to write in.
enum class ChatGate { NotJoined, Recovering, CatchingUp, Writable, ReadOnly };
// The chat has a box this member can write in: every gate but the two without one.
inline bool ChatTypable(ChatGate gate) { return gate != ChatGate::NotJoined && gate != ChatGate::ReadOnly; }

class ChatOutbox {
public:
    // Hands `text` to the room as a chat message; false when it was not taken.
    using Send = std::function<bool(const std::string& text)>;
    static constexpr double MaximumRetrySeconds = 5;

    const char* Draft() const { return draft_; }
    // The draft has something to send: more than spaces.
    bool HasDraft() const;
    // The room left in the message, in bytes, which the boxes' counters say.
    int BytesLeft() const;
    // The draft is `text` from `now`: a message box's edit, or the menu's keyboard.
    void Edit(const char* text, double now);
    // A message field over the draft at the cursor (DrawChatDraftField), which takes this frame's
    // edit. The two boxes are never drawn in one frame, so one record of what a field last held
    // serves both: a draft changed since (sent, or a new room) is handed to the field again.
    // `writable`: the room has a box for this member now, so a draft written here counts as typing.
    ChatDraftField Field(const char* id, float width, bool takeKeyboard, bool writable, double now);
    // The menu's text editor holds the draft this frame (the board's message row, the message box a
    // shortcut opens over a menu): it is the draft as it is typed, so Back keeps what was written, and
    // it counts as typing as a writable field does. Only a change of the editor's is taken, as Field
    // takes only its own edit.
    void Follow(const std::string& text, double now);
    // The player is writing a message, which the room is told: a writable field or editor was drawn
    // this frame, over a draft edited in the last 4 seconds and not on its way.
    bool Typing(double now) const;

    // Enter: holds the draft for the room, which Flush sends. False, with nothing held, when there is
    // nothing written, a message is already held, or the same text is still on its way.
    bool Queue(double now);
    // The draft cannot go now: a message is held, or this same text is on its way.
    bool DraftHeld(double now) const { return queued_ || (InFlight(now) && pending_->text == draft_); }
    // A message is held or on its way, which the boxes say.
    bool Sending(double now) const { return queued_ || InFlight(now); }
    // Every frame that has the room: sends the held message once the room can take it. A room that is
    // gone or only read lets it go, with the draft left in the box. A submission `send` refuses is
    // tried again after a second, then after one more each time, to at most MaximumRetrySeconds;
    // false then, for the caller to say so. `lastSequence`: the transcript's newest message, after
    // which the sent one is looked for.
    bool Flush(ChatGate gate, double now, std::uint64_t lastSequence, const Send& send);
    // The transcript took in the room. The draft goes once the room's chat has the message, and not
    // before: a send the room refuses, or one that never arrives, leaves what was typed where it was.
    // One that arrives after its 8 seconds still takes it, so what was delivered is not sent again.
    void Observe(const ChatTranscript& transcript);
    // The room is gone or another: nothing is held or looked for any more, and the next room starts
    // with an empty box, whichever box opens first there.
    void LeaveRoom() { pending_.reset(); queued_.reset(); draft_[0] = 0; }
private:
    // A message sent and not yet seen in the room's chat; `after` is the newest message already
    // looked at. For 8 seconds from `since` the same text is not sent again (InFlight); after that
    // it may be, and is still looked for.
    struct Pending { std::string text; std::uint64_t after = 0; double since = 0; };
    // A message entered while the room could not take it, apart from the draft the player keeps
    // editing. It goes out once; a retry of text that arrives first is not sent.
    struct Queued { std::string text; double retryAt = 0; unsigned attempts = 0; };
    bool InFlight(double now) const { return pending_ && now - pending_->since <= 8; }
    char draft_[room::MaximumChatBytes + 1] = {};
    // When a box last edited the draft, and the ImGui frame a writable field was last drawn in.
    double editedAt_ = -1e9;
    int writableFrame_ = -1;
    // The text a message field last held. ImGui ignores the buffer it is given while a field has the keyboard.
    std::string fieldText_;
    // The menu editor's text as Follow last took it.
    std::string followedText_;
    std::optional<Pending> pending_;
    std::optional<Queued> queued_;
};
} }
