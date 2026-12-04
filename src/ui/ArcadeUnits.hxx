#pragma once
// The units floor (ArcadeFloor.hxx, docs/design/ARCADE_TEAMS.md) of an Arcade or King of the hill room whose game's
// pick is a team: each table in play is one head-to-head unit, its left side the table's first seat and its right
// side the second, and under the units the room's line while anyone waits in it. A unit is the pair: no pair colours,
// lines or matchups. Its model, rows and presses (ArcadeUnits.cxx) and its drawing (RoomPanelArcadeUnits.cxx).
#include "ArcadeFloor.hxx"
#include "Lineup.hxx"
#include <string>
#include <vector>

namespace sf4e { namespace ui { namespace arcade_units {

// The floor's rows: one per table in play, then the line.
std::string UnitRow(int table);
constexpr const char* LineRow = "arcade-line";

// One side of a unit: who sits there, what they show, and in King of the hill their cabinet's streak and whether
// it holds the top slot.
struct Side {
    const room::Member* member = nullptr;
    SeatLook look;
    bool ready = false;
    int streak = 0;
    bool crowned = false;
};
// A table in play as the room has it: a pair, one player waiting alone, or nobody.
struct Unit {
    int table = 0;
    const room::Table* t = nullptr;
    Side side[2];
    bool Paired() const { return side[0].member && side[1].member; }
    bool Empty() const { return !side[0].member && !side[1].member; }
    // A game on between the pair: playing, or its result not in yet.
    bool InGame() const { return Paired() && (t->phase == room::TablePhase::Playing || t->phase == room::TablePhase::Paused); }
};
std::vector<Unit> UnitsOf(const ShellView& v);

// Where sitting down now puts this PC's member, as the room seats someone at no cabinet (RoomAuthority::PairArcade):
// beside whoever has waited alone longest (room::WaitingAlone; a newcomer has parted from nobody), else at the first
// empty table in play, else, every table a pair, at the table of a fighter waiting for a new opponent, whose pair
// parts for them (`asker`), else in the line. None while they hold a cabinet or none is free. Which free cabinet the
// Queue names (`cabinet`, the first) changes nothing: the room pairs by waiting, not by cabinet.
struct Seating {
    enum class Kind { None, Table, Line } kind = Kind::None;
    int table = -1;
    room::MemberId asker = 0;
    std::size_t cabinet = 0;
};
Seating SeatingOf(const room::Snapshot& s);

class UnitLayout final : public ArcadeFloor {
public:
    // ArcadeUnits.cxx: a unit's row offers Sit down only where Seating puts the member, readies on their own unit
    // (Rematch or New opponent after a set), and opens the table's options anywhere else, to look or to watch. The
    // line's row leaves the line for one in it, or sits down while every table is a pair.
    void Rows(std::vector<MenuEntry>& rows, const ShellView& v, bool mutableRoom, int leaveAsk) const override;
    std::optional<FloorPress> Pressed(const ShellView& v, const MenuAction& a) const override;
    int TableOf(const room::Snapshot& s, const std::string& id) const override;
    std::string OwnRow(const room::Snapshot& s) const override;
    std::string OpeningRow(const room::Snapshot& s, const std::vector<MenuEntry>& rows) const override;
    int NumberedCabinet(const room::Snapshot&, room::MemberId) const override { return -1; }
    // RoomPanelArcadeUnits.cxx.
    float LeastHeight(const ShellView& v, const std::vector<MenuEntry>& rows, float width) const override;
    void Draw(const RoomBoardFrame& f, ImVec2 size, bool scrolled) const override;
};

} } }
