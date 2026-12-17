#pragma once
#include "RoomModel.hxx"
#include "TableSeats.hxx"
#include <array>
#include <cstdint>

namespace sf4e { namespace room {
// The table the local player sits at, and which seat is theirs (-1 when none).
inline const Table* LocalSeatTable(const Snapshot& room, int& seat) {
    seat = -1;
    if (!room.localMember) return nullptr;
    for (const auto& table : room.tables) {
        seat = SeatOfMember(table, room.localMember);
        if (seat >= 0) return &table;
    }
    return nullptr;
}
// Says when to call out that the other fighter at the local player's table
// readied while the local player has not: someone is waiting on them. Once
// per ready; a ready taken back and given again calls out again after a quiet
// time, so a player flicking it cannot spam the other.
class ReadyChime {
public:
    static constexpr std::uint64_t QuietMs = 4000;
    bool Update(const Snapshot& room, std::uint64_t nowMs) {
        int seat = -1;
        const Table* at = LocalSeatTable(room, seat);
        // Every other seat of the layout is taken and ready: this player's
        // Ready is the last one the table waits for.
        const bool ready = at && SeatsFilled(*at) && OthersReady(*at, seat);
        std::array<MemberId, 4> others{};
        if (at) for (int other = 0; other < SeatCount(*at); ++other)
            if (other != seat) others[static_cast<std::size_t>(other)] = Seat(*at, other).member;
        const bool fresh = ready && (!othersReady_ || others != others_ || at->id != table_);
        const bool ring = fresh && !Seat(*at, seat).ready && (!rangAtMs_ || nowMs - rangAtMs_ >= QuietMs);
        others_ = others; table_ = at ? at->id : NoTable; othersReady_ = ready;
        if (ring) rangAtMs_ = nowMs;
        return ring;
    }
private:
    static constexpr std::uint8_t NoTable = 0xff;
    std::array<MemberId, 4> others_{};
    std::uint8_t table_ = NoTable;
    bool othersReady_ = false;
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
        int seat = -1;
        const Table* at = LocalSeatTable(room, seat);
        const Member* other = at ? SeatOpponent(room, at->id, room.localMember) : nullptr;
        const bool between = at && (at->phase == TablePhase::Waiting || at->phase == TablePhase::Ready);
        const int fighter = other ? ShownFighter(*other) : -1;
        const bool sameMatchup = other && other->id == opponent_ && at->id == table_;
        const bool changed = between && sameMatchup && fighter_ >= 0 && fighter >= 0 && fighter != fighter_;
        if (changed) pending_ = fighter;
        else if (!between || !sameMatchup) pending_ = -1;
        if (at && Seat(*at, seat).ready) pending_ = -1;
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
