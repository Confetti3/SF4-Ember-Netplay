#pragma once
// The room chat as this client keeps it: the messages in the order they
// arrived, with lines for what happened in the room between them. Most of it
// is built from the snapshots the client already receives (by message
// sequence number, and from snapshot-to-snapshot differences), so no other
// member sees it. What a snapshot cannot show, a fighter the room took out of
// a seat for not readying, arrives as a room event the runtime keeps as a
// RoomNotice. A member's messages stay after they leave, under the name they
// had.
#include "../session/RoomModel.hxx"
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace sf4e { namespace ui {
struct ChatLine {
    enum class Kind { Message, Joined, Left, NewHost, GameWon, SetWon, ReadyTimeout } kind = Kind::Message;
    // Messages: the room's sequence number, who sent it and under which name.
    std::uint64_t sequence = 0;
    room::MemberId sender = 0;
    std::string name;
    std::string text;
    // The text as the chat filter shows it (FilterChat), worked out once.
    std::string filtered;
    // The quick line this message is, shown in the reader's language; None for typed text.
    QuickLine quick = QuickLine::None;
    bool own = false;
    // Results and Ready timeouts: the table (from 0). Results: the score with
    // the winner's first.
    unsigned table = 0;
    std::uint32_t score[2] = {0, 0};
    // A set won in an Arcade or King of the hill room: the loser's name. The
    // cabinets move players between tables, so the table's number says little
    // there; the line names who the set was won against instead.
    std::string opponent;
    // A game or a set won: the lines Results in chat, off, hides.
    bool Result() const { return kind == Kind::GameWon || kind == Kind::SetWon; }
    // Whether the chat draws this line. A result with Results in chat off
    // (`results`) and a muted member's message are kept, so the switch or
    // unmuting shows them again, but never drawn.
    bool Drawn(bool results, const std::set<room::MemberId>& muted) const {
        return kind == Kind::Message ? !muted.count(sender) : results || !Result();
    }
};
// The line of a room event (any kind but Message), in the player's language now.
std::string ChatEventText(const ChatLine& line);
// What a chat line shows: a quick line in the reader's language (it skips the
// chat filter, being Ember's own words), other messages as written or
// filtered, and a room event as ChatEventText.
std::string ChatLineText(const ChatLine& line, bool filtered);
// The line above a message box: who else that `hears` lets through is typing
// in `room`, `elapsedMs` after the room stamped each member's time left to
// count as typing. Empty when nobody is.
std::string RoomTypingText(const room::Snapshot& room, std::uint64_t elapsedMs, const std::function<bool(room::MemberId)>& hears);
// A room event for the chat (Event::Kind::ReadyTimeout), numbered by the
// runtime from 1 in the order it arrived.
struct RoomNotice {
    std::uint64_t sequence = 0;
    room::Event event;
};
class ChatTranscript {
public:
    static constexpr std::size_t MaximumLines = 200;
    // Reads one snapshot and the runtime's recent notices. A different room
    // starts a new transcript from that snapshot's chat, with no event lines
    // and nothing unread. Returns true when it did.
    bool Update(const room::Snapshot& snapshot, const std::vector<RoomNotice>& notices);
    void Clear();
    const std::deque<ChatLine>& Lines() const { return lines_; }
    // The newest message sequence taken in, or 0 before any.
    std::uint64_t LastSequence() const { return lastSequence_; }
    // Messages from others, newer than the last MarkRead, that the player has
    // not muted. Counted again only when the lines, the read mark or the muted
    // set changed since the last call.
    unsigned Unread(const std::set<room::MemberId>& muted) const;
    void MarkRead() { readThrough_ = lastSequence_; }
private:
    void Append(ChatLine line);
    ChatLine EventLine(ChatLine::Kind kind, room::MemberId who) const;
    // The snapshot's member ids, sorted and without repeats, into `ids`.
    static void MemberIds(const room::Snapshot& snapshot, std::vector<room::MemberId>& ids);
    void Diff(const room::Snapshot& snapshot);
    struct SeenTable { room::MemberId p1 = 0, p2 = 0; std::uint32_t score[2] = {0, 0}; std::uint64_t setGeneration = 0; };
    std::deque<ChatLine> lines_;
    std::uint64_t epoch_ = 0, lastSequence_ = 0, readThrough_ = 0, lastNotice_ = 0;
    room::MemberId host_ = 0;
    // Every name seen in this room, so a result or a message can name a member who has since left.
    std::map<room::MemberId, std::string> names_;
    // The members of the last snapshot taken in, and of the one being taken
    // in, as sorted ids. Both keep their storage from frame to frame, so a
    // room's frames take its members in without allocating.
    std::vector<room::MemberId> present_, now_;
    std::array<SeenTable, room::TableCount> tables_;
    // Moves on every change to lines_; with readThrough_ and the muted set it
    // says whether unread_ still holds.
    std::uint64_t linesRevision_ = 0;
    mutable bool unreadKnown_ = false;
    mutable unsigned unread_ = 0;
    mutable std::uint64_t unreadRevision_ = 0, unreadThrough_ = 0;
    mutable std::set<room::MemberId> unreadMuted_;
};
} }
