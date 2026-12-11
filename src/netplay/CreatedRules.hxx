#pragma once

#include "../session/RoomModel.hxx"
#include "TableSetup.hxx"

#include <array>
#include <cstdint>

namespace sf4e { namespace netplay {

// The tables chosen when creating a room. Once the creator is in it as its
// host, the runtime sets each table's rules with SetRules and its name with
// NameTable, whether or not Ember is on screen.
//
// One table at a time: the next is sent only once the committed room shows
// the last with the chosen rules, so a fenced room control parks one action,
// never several that replace each other. One refused as stale (the table's
// revision moved on without it) or lost (nothing came back within RetryMs) is
// sent again at the table's current revision.
//
// A table that shows the chosen rules is done for good. The operation ends
// when every table is done, after DeadlineMs in the room, when the room, the
// member or the host changes, and when the host edits any table's rules by
// hand (a SetRules or NameTable of their own, or a table that shows other
// rules than it had or was given): whatever is left is theirs. It also ends
// when the room cannot take the chosen table count yet (count_not_allowed).
//
// An Arcade room's type and rules (the first table's) go in one SetRoomType
// instead, while the creator is alone in it; a room that shows the type is done.
//
// A room of pairs (Create's 2v2) is made one with one SetTeams once the type is
// the room's, before anything else: a table's pair play needs a table of pairs.
// A private room is created one (room::RoomAuthority), so there it is done. A
// room that cannot take it yet (room::TeamsRefusal: someone already watches, or
// sits at a table it gives up) is left to the host (teams_not_allowed), and a
// host who switches it back has edited it.
//
// The seat rules chosen on Create, Wired players only and Max ping, go in one
// SetWiredOnly and one SetMaxPing once the type is the room's and before the
// tables, each until the room shows it. A Classic room's table count goes in
// one SetTableCount after the tables it opened with have their rules, so a
// room host that refuses it still gives every one of those its rules; the
// tables it adds then get theirs. A private room is created with all three
// (room::RoomAuthority), so there they are already done. The host's own
// SetWiredOnly, SetMaxPing or SetTableCount makes that rule theirs.
class CreatedRules {
public:
    // How long the room may take to admit the creator after the create.
    static constexpr std::uint64_t JoinMs = 60000;
    // How long the tables are given, from the creator's first sight of the room.
    static constexpr std::uint64_t DeadlineMs = 15000;
    // An action with no answer by then is sent again.
    static constexpr std::uint64_t RetryMs = 1500;

    // `charter`: the room as it was created; its type, its Teams, its seat
    // rules and how many tables it plays at are what is set here.
    void Start(const TableSetup& setup, std::uint64_t nowMs, const room::Charter& charter = room::Charter()) {
        *this = CreatedRules();
        active_ = true; setup_ = setup; type_ = charter.type; teams_ = charter.teams; tableCount_ = charter.tableCount; armedAtMs_ = nowMs;
        wiredOnly_ = charter.wiredOnly; maxPingMs_ = charter.maxPingMs;
    }
    void Cancel(const char* why) { if (active_) { active_ = false; ended_ = why; } }
    bool Active() const { return active_; }
    // Why the last operation ended: "done", "deadline", "edited" and so on.
    const char* Ended() const { return ended_; }
    const TableSetup& Setup() const { return setup_; }
    // A room action the player sent: their own SetRules or NameTable ends the operation.
    void ObservePlayer(const room::Action& action) {
        if (action.kind == room::ActionKind::SetRules || action.kind == room::ActionKind::NameTable) Cancel("edited");
        if (action.kind == room::ActionKind::SetWiredOnly) wiredOnly_ = false;
        if (action.kind == room::ActionKind::SetMaxPing) maxPingMs_ = 0;
        if (action.kind == room::ActionKind::SetTableCount) { tableCount_ = action.tableCount; hostSetTableCount_ = true; }
        if (action.kind == room::ActionKind::SetTeams) teams_ = action.teams;
    }
    // The committed room as this member sees it. True, with `action` filled
    // in, when a table's rules or name are to be sent now; `canSend` says the room
    // control can take an action. Sent() records it once it is queued.
    bool Next(const room::Snapshot& room, bool canSend, std::uint64_t nowMs, room::Action& action) {
        if (!active_) return false;
        if (!roomEpoch_) {
            if (!room.roomEpoch || !room::FindMember(room, room.localMember)) {
                if (nowMs - armedAtMs_ >= JoinMs) Cancel("never_joined");
                return false;
            }
            // Some other room, or someone else got in first and moderates it.
            if (room.host != room.localMember) { Cancel("not_host"); return false; }
            roomEpoch_ = room.roomEpoch; host_ = room.localMember; deadlineMs_ = nowMs + DeadlineMs;
        }
        if (room.roomEpoch != roomEpoch_ || room.localMember != host_ || room.host != host_) { Cancel("room_changed"); return false; }
        if (nowMs >= deadlineMs_) { Cancel("deadline"); return false; }
        if (type_ != room::RoomType::Classic && room.type != type_) {
            if (room.type != room::RoomType::Classic) { Cancel("edited"); return false; }
            if (!RoomRuleDue(room::ActionKind::SetRoomType, canSend, nowMs)) return false;
            action = ActionAt(room, room::ActionKind::SetRoomType);
            action.rules = setup_.rules[0];
            action.roomType = type_;
            action.tableCount = tableCount_;
            return true;
        }
        if (room.teams != teams_) {
            if (teamsShown_) { Cancel("edited"); return false; }
            if (room::TeamsRefusal(room, teams_) != room::RejectReason::None) { Cancel("teams_not_allowed"); return false; }
            if (!RoomRuleDue(room::ActionKind::SetTeams, canSend, nowMs)) return false;
            action = ActionAt(room, room::ActionKind::SetTeams);
            action.teams = teams_;
            return true;
        }
        // The tables' rules once the room has its Teams (which switches their pair play: room::RulesSwitchedTo) are
        // the ones the chosen rules are set over.
        if (!teamsShown_) {
            teamsShown_ = true;
            for (const auto& table : room.tables) before_[table.id] = table.rules;
        }
        if (wiredOnly_ && room.wiredOnly) wiredOnly_ = false;
        if (maxPingMs_ && room.maxPingMs == maxPingMs_) maxPingMs_ = 0;
        if (wiredOnly_ || maxPingMs_) {
            const auto kind = wiredOnly_ ? room::ActionKind::SetWiredOnly : room::ActionKind::SetMaxPing;
            if (!RoomRuleDue(kind, canSend, nowMs)) return false;
            action = ActionAt(room, kind);
            action.wiredOnly = wiredOnly_;
            if (!wiredOnly_) action.maxPingMs = maxPingMs_;
            return true;
        }
        // An Arcade room's tables are the room's: nothing is left once it has its type.
        if (type_ != room::RoomType::Classic) { Cancel("done"); return false; }
        int next = -1;
        // Only the tables a room plays at take rules; the others stay as they are.
        for (std::size_t i = 0; i < room::TablesInPlay(room); ++i) {
            const auto& table = room.tables[i];
            auto& done = confirmed_[table.id];
            const bool set = table.rules == setup_.rules[table.id] && table.name == setup_.names[table.id];
            if (done) {
                if (!set) { Cancel("edited"); return false; }
                continue;
            }
            if (set) { done = true; continue; }
            // Rules are set first, then the name; rules that moved anywhere else are the host's.
            if (!(table.rules == before_[table.id]) && !(table.rules == setup_.rules[table.id])) { Cancel("edited"); return false; }
            if (next < 0) next = table.id;
        }
        if (next < 0) {
            if (hostSetTableCount_ || room.tableCount == tableCount_) { Cancel("done"); return false; }
            // A count the room refuses while someone is at a table it takes away is left to the host.
            if (!room::TableCountAllowed(room, tableCount_)) { Cancel("count_not_allowed"); return false; }
            if (!RoomRuleDue(room::ActionKind::SetTableCount, canSend, nowMs)) return false;
            action = ActionAt(room, room::ActionKind::SetTableCount);
            action.tableCount = tableCount_;
            return true;
        }
        if (sentTable_ >= 0) {
            const auto& sent = room.tables[sentTable_];
            if (!confirmed_[sentTable_] && sent.revision == sentRevision_ && nowMs - sentAtMs_ < RetryMs) return false;
            sentTable_ = -1;
        }
        if (!canSend) return false;
        const auto& table = room.tables[next];
        const bool rules = !(table.rules == setup_.rules[table.id]);
        action = ActionAt(room, rules ? room::ActionKind::SetRules : room::ActionKind::NameTable);
        action.table = table.id;
        action.tableRevision = table.revision;
        if (rules) action.rules = setup_.rules[table.id];
        else action.text = setup_.names[table.id];
        return true;
    }
    void Sent(const room::Action& action, std::uint64_t nowMs) {
        if (!active_) return;
        if (action.kind != room::ActionKind::SetRules && action.kind != room::ActionKind::NameTable) {
            roomRuleSent_ = action.kind; roomRuleSentAtMs_ = nowMs;
        } else if (action.table < room::TableCount) {
            sentTable_ = action.table; sentRevision_ = action.tableRevision; sentAtMs_ = nowMs;
        }
    }

private:
    // A room-wide action of `kind` (the type, a seat rule, the table count) is
    // sent now: the room control takes it, and the last one of that kind has
    // had RetryMs to show.
    bool RoomRuleDue(room::ActionKind kind, bool canSend, std::uint64_t nowMs) const {
        return canSend && !(roomRuleSentAtMs_ && roomRuleSent_ == kind && nowMs - roomRuleSentAtMs_ < RetryMs);
    }
    // An action of `kind` at the room's current revision.
    static room::Action ActionAt(const room::Snapshot& room, room::ActionKind kind) {
        room::Action action;
        action.kind = kind;
        action.roomEpoch = room.roomEpoch;
        action.revision = room.revision;
        return action;
    }
    bool active_ = false;
    const char* ended_ = "";
    TableSetup setup_;
    room::RoomType type_ = room::RoomType::Classic;
    // The room's Teams, and whether the room has shown it: a room that shows
    // another after that was switched by its host.
    room::Teams teams_ = room::Teams::Singles;
    bool teamsShown_ = false;
    // How many tables the room plays at: an Arcade type's goes with its
    // SetRoomType, a Classic room's in a SetTableCount. The host's own
    // SetTableCount replaces the count chosen on Create.
    std::uint8_t tableCount_ = room::TableCount;
    // The host set the count themselves, so no SetTableCount is sent for it.
    bool hostSetTableCount_ = false;
    // The seat rules still to be sent; off once the room shows them or the
    // host sets them.
    bool wiredOnly_ = false;
    std::uint16_t maxPingMs_ = 0;
    // The last room-wide action sent and when, which is sent again after RetryMs.
    room::ActionKind roomRuleSent_ = room::ActionKind::SetWiredOnly;
    std::uint64_t roomRuleSentAtMs_ = 0;
    std::uint64_t armedAtMs_ = 0;
    // Set at the creator's first sight of the room as its host.
    std::uint64_t roomEpoch_ = 0;
    room::MemberId host_ = 0;
    std::uint64_t deadlineMs_ = 0;
    std::array<room::Rules, room::TableCount> before_{};
    std::array<bool, room::TableCount> confirmed_{};
    // The table whose SetRules is on its way, and the revision it was sent for.
    int sentTable_ = -1;
    std::uint64_t sentRevision_ = 0;
    std::uint64_t sentAtMs_ = 0;
};

} }
