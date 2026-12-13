#include "ChatTranscript.hxx"
#include "ChatFilter.hxx"
#include "Theme.hxx"
#include "../common/Localization.hxx"
#include <algorithm>

namespace sf4e { namespace ui {
std::string RoomTypingText(const room::Snapshot& room, std::uint64_t elapsedMs, const std::function<bool(room::MemberId)>& hears) {
    std::vector<std::string> names;
    for (const auto& member : room.members)
        if (elapsedMs < member.typingMs && member.id != room.localMember && hears(member.id))
            names.push_back(member.name.empty() ? std::string(loc::T("room.player")) : member.name);
    if (names.empty()) return {};
    if (names.size() == 1) return loc::Tf("chat.typing.one", names[0]);
    if (names.size() == 2) return loc::Tf("chat.typing.two", names[0], names[1]);
    return loc::T("chat.typing.many");
}

void ChatTranscript::Clear() {
    lines_.clear();
    epoch_ = lastSequence_ = readThrough_ = lastNotice_ = 0;
    host_ = 0;
    names_.clear();
    present_.clear();
    tables_ = {};
    ++linesRevision_;
}
void ChatTranscript::Append(ChatLine line) {
    lines_.push_back(std::move(line));
    while (lines_.size() > MaximumLines) lines_.pop_front();
    ++linesRevision_;
}
void ChatTranscript::MemberIds(const room::Snapshot& snapshot, std::vector<room::MemberId>& ids) {
    ids.clear();
    for (const auto& member : snapshot.members) ids.push_back(member.id);
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
}
ChatLine ChatTranscript::EventLine(ChatLine::Kind kind, room::MemberId who) const {
    ChatLine line;
    line.kind = kind;
    line.sender = who;
    const auto name = names_.find(who);
    if (name != names_.end()) line.name = name->second;
    return line;
}
bool ChatTranscript::Update(const room::Snapshot& snapshot, const std::vector<RoomNotice>& notices) {
    const bool fresh = snapshot.roomEpoch != epoch_;
    if (fresh) { Clear(); epoch_ = snapshot.roomEpoch; }
    if (!snapshot.roomEpoch) return fresh;
    for (const auto& member : snapshot.members) names_[member.id] = member.name;
    MemberIds(snapshot, now_);
    // What happened in the room comes first: a member who joined and spoke in
    // the same snapshot is announced before the words.
    if (!fresh) Diff(snapshot);
    // Notices already kept when this player arrived are another room's, or history.
    for (const auto& notice : notices) {
        if (notice.sequence <= lastNotice_) continue;
        lastNotice_ = notice.sequence;
        if (fresh || notice.event.kind != room::Event::Kind::ReadyTimeout) continue;
        auto line = EventLine(ChatLine::Kind::ReadyTimeout, notice.event.member);
        line.table = notice.event.table;
        Append(std::move(line));
    }
    // The room numbers its messages from 1 and keeps the newest hundred.
    for (const auto& message : snapshot.chat) {
        if (message.sequence <= lastSequence_) continue;
        ChatLine line;
        line.sequence = message.sequence;
        line.sender = message.sender;
        const auto name = names_.find(message.sender);
        if (name != names_.end()) line.name = name->second;
        line.text = message.text;
        line.filtered = FilterChat(line.text);
        line.quick = message.quick;
        line.own = snapshot.localMember && message.sender == snapshot.localMember;
        Append(std::move(line));
        lastSequence_ = message.sequence;
    }
    // What was already said when this player arrived is history, not news.
    if (fresh) readThrough_ = lastSequence_;
    host_ = snapshot.host;
    present_.swap(now_);
    for (std::size_t i = 0; i < snapshot.tables.size(); ++i) {
        const auto& table = snapshot.tables[i];
        auto& seen = tables_[i];
        seen.p1 = table.p1; seen.p2 = table.p2;
        seen.score[0] = table.score[0]; seen.score[1] = table.score[1];
        seen.setGeneration = table.lastSet.generation;
    }
    return fresh;
}
void ChatTranscript::Diff(const room::Snapshot& snapshot) {
    // now_ holds this snapshot's members (Update), present_ the last one's.
    const auto in = [](const std::vector<room::MemberId>& ids, room::MemberId id) { return std::binary_search(ids.begin(), ids.end(), id); };
    // A member who left and one who was removed read the same: the snapshot does not say which.
    for (const auto id : present_) if (!in(now_, id)) Append(EventLine(ChatLine::Kind::Left, id));
    for (const auto& member : snapshot.members) if (!in(present_, member.id)) Append(EventLine(ChatLine::Kind::Joined, member.id));
    // Only a member with the host's powers is announced, never a watcher left holding the field.
    const auto host = room::ActingHost(snapshot);
    if (host_ && host && host != host_) Append(EventLine(ChatLine::Kind::NewHost, host));
    for (std::size_t i = 0; i < snapshot.tables.size(); ++i) {
        const auto& table = snapshot.tables[i];
        const auto& seen = tables_[i];
        // A finished set names its winner and the set's score. Otherwise a game
        // won shows as one seat's score going up between two snapshots with the
        // same pair seated; a draw, a cancelled game or both seats moving say nothing.
        if (table.lastSet.generation && table.lastSet.generation != seen.setGeneration) {
            const auto winner = table.lastSet.Winner();
            if (!winner || !names_.count(winner)) continue;
            auto line = EventLine(ChatLine::Kind::SetWon, winner);
            line.table = static_cast<unsigned>(i);
            const int seat = table.lastSet.winnerSeat;
            line.score[0] = table.lastSet.score[seat]; line.score[1] = table.lastSet.score[1 - seat];
            if (room::RulesOf(snapshot).cabinets) {
                const auto loser = names_.find(table.lastSet.Loser());
                if (loser != names_.end()) line.opponent = loser->second;
            }
            Append(std::move(line));
        } else if (seen.p1 == table.p1 && seen.p2 == table.p2) {
            const bool first = table.score[0] > seen.score[0], second = table.score[1] > seen.score[1];
            const auto winner = first ? table.p1 : table.p2;
            if (first == second || !winner || !names_.count(winner)) continue;
            auto line = EventLine(ChatLine::Kind::GameWon, winner);
            line.table = static_cast<unsigned>(i);
            const int seat = first ? 0 : 1;
            line.score[0] = table.score[seat]; line.score[1] = table.score[1 - seat];
            Append(std::move(line));
        }
    }
}
unsigned ChatTranscript::Unread(const std::set<room::MemberId>& muted) const {
    if (unreadKnown_ && unreadRevision_ == linesRevision_ && unreadThrough_ == readThrough_ && unreadMuted_ == muted) return unread_;
    unsigned count = 0;
    for (const auto& line : lines_)
        if (line.kind == ChatLine::Kind::Message && line.sequence > readThrough_ && !line.own && !muted.count(line.sender)) ++count;
    unread_ = count; unreadKnown_ = true;
    unreadRevision_ = linesRevision_; unreadThrough_ = readThrough_;
    if (unreadMuted_ != muted) unreadMuted_ = muted;
    return count;
}
std::string ChatLineText(const ChatLine& line, bool filtered) {
    if (line.kind != ChatLine::Kind::Message) return ChatEventText(line);
    if (const auto* row = quickchat::FindRow(line.quick)) return loc::T(row->key);
    return filtered ? line.filtered : line.text;
}
// A line of what happened in the room, in the player's language now.
std::string ChatEventText(const ChatLine& line) {
    const std::string name = line.name.empty() ? std::string(loc::T("room.player")) : line.name;
    switch (line.kind) {
    case ChatLine::Kind::Joined: return loc::Tf("chat.event.joined", name);
    case ChatLine::Kind::Left: return loc::Tf("chat.event.left", name);
    case ChatLine::Kind::NewHost: return loc::Tf("chat.event.host", name);
    case ChatLine::Kind::GameWon: return loc::Tf("chat.event.game_won", name, line.table + 1, SetScoreText(line.score));
    case ChatLine::Kind::SetWon:
        if (!line.opponent.empty()) return loc::Tf("chat.event.set_won_against", name, line.opponent, SetScoreText(line.score));
        return loc::Tf("chat.event.set_won", name, line.table + 1, SetScoreText(line.score));
    case ChatLine::Kind::ReadyTimeout: return loc::Tf("chat.event.ready_timeout", name, line.table + 1);
    default: return {};
    }
}
} }
