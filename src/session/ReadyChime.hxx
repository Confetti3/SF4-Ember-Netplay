#pragma once
#include "RoomModel.hxx"
#include "TableSeats.hxx"
#include <cstdint>

namespace sf4e { namespace room {
// Says when to call out that the other fighter at the local player's table
// readied while the local player has not: someone is waiting on them. Once
// per ready; a ready taken back and given again calls out again after a quiet
// time, so a player flicking it cannot spam the other.
class ReadyChime {
public:
    static constexpr std::uint64_t QuietMs = 4000;
    bool Update(const Snapshot& room, std::uint64_t nowMs) {
        const Table* at = nullptr;
        int seat = -1;
        for (const auto& table : room.tables) {
            if (!room.localMember) break;
            seat = SeatOfMember(table, room.localMember);
            if (seat >= 0) { at = &table; break; }
        }
        // The seat across, and the moment every other seat is ready: this player's Ready is the last one the table waits for.
        const MemberId opponent = at ? Seat(*at, seat ^ 1).member : 0;
        const bool ready = opponent && OthersReady(*at, seat);
        const bool fresh = ready && !(opponentReady_ && opponent == opponent_ && at->id == table_);
        const bool ring = fresh && !Seat(*at, seat).ready && (!rangAtMs_ || nowMs - rangAtMs_ >= QuietMs);
        opponent_ = opponent; table_ = at ? at->id : NoTable; opponentReady_ = ready;
        if (ring) rangAtMs_ = nowMs;
        return ring;
    }
private:
    static constexpr std::uint8_t NoTable = 0xff;
    MemberId opponent_ = 0;
    std::uint8_t table_ = NoTable;
    bool opponentReady_ = false;
    std::uint64_t rangAtMs_ = 0;
};

// Says when the other fighter at the local player's table shows a different
// fighter than before (ShownFighter: a first pick over the profile's main
// counts), between games, so the player can check their Ultra before readying.
// Pending() holds that fighter until the local player readies or the matchup
// ends; -1 when there is nothing to say.
class OpponentFighterWatch {
public:
    // True on the snapshot that first shows the change.
    bool Update(const Snapshot& room) {
        const Table* at = nullptr;
        int seat = 0;
        for (const auto& table : room.tables) {
            if (!room.localMember) break;
            if (table.p1 == room.localMember || table.p2 == room.localMember) { at = &table; seat = table.p2 == room.localMember; break; }
        }
        const Member* other = at ? SeatOpponent(room, at->id, room.localMember) : nullptr;
        const bool between = at && (at->phase == TablePhase::Waiting || at->phase == TablePhase::Ready);
        const int fighter = other ? ShownFighter(*other) : -1;
        const bool sameMatchup = other && other->id == opponent_ && at->id == table_;
        const bool changed = between && sameMatchup && fighter_ >= 0 && fighter >= 0 && fighter != fighter_;
        if (changed) pending_ = fighter;
        else if (!between || !sameMatchup) pending_ = -1;
        if (at && at->ready[seat]) pending_ = -1;
        opponent_ = other ? other->id : 0; table_ = at ? at->id : NoTable; fighter_ = fighter;
        return changed;
    }
    int Pending() const { return pending_; }
private:
    static constexpr std::uint8_t NoTable = 0xff;
    MemberId opponent_ = 0;
    std::uint8_t table_ = NoTable;
    int fighter_ = -1;
    int pending_ = -1;
};
} }
