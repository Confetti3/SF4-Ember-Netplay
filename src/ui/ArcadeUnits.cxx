// The units floor's model, rows and presses (ArcadeUnits.hxx).
#include "ArcadeUnits.hxx"
#include "MenuRows.hxx"
#include "RoomCards.hxx"
#include "RoomControls.hxx"
#include "RoomPanelBoard.hxx"
#include "RowId.hxx"
#include "Theme.hxx"
#include "../common/Localization.hxx"
#include <algorithm>

namespace sf4e { namespace ui { namespace arcade_units {
using namespace room_controls;

std::string UnitRow(int table) { return "match-" + std::to_string(table); }

std::vector<Unit> UnitsOf(const ShellView& v) {
    const auto& s = v.room;
    const bool king = room::RulesOf(s).winnerStays;
    std::vector<Unit> units;
    for (std::size_t i = 0; i < room::TablesInPlay(s); ++i) {
        Unit unit; unit.table = static_cast<int>(i); unit.t = &s.tables[i];
        const room::MemberId seated[2] = {unit.t->p1, unit.t->p2};
        for (int k = 0; k < 2; ++k) {
            Side& side = unit.side[k];
            side.member = room::FindMember(s, seated[k]);
            if (!side.member) continue;
            side.look = FaceOf(v, *side.member, FacePlace::Seat);
            side.ready = unit.t->ready[k];
            const int cabinet = room::CabinetOf(s, side.member->id);
            if (king && cabinet >= 0) { side.streak = s.streaks[cabinet]; side.crowned = s.topSlot == cabinet; }
        }
        units.push_back(unit);
    }
    return units;
}

Seating SeatingOf(const room::Snapshot& s) {
    Seating seating;
    if (!room::FindMember(s, s.localMember) || room::CabinetOf(s, s.localMember) >= 0) return seating;
    const auto free = std::find(s.cabinets.begin(), s.cabinets.end(), room::MemberId{});
    if (free == s.cabinets.end()) return seating;
    seating.cabinet = static_cast<std::size_t>(free - s.cabinets.begin());
    seating.kind = Seating::Kind::Table;
    if (const auto alone = room::WaitingAlone(s); !alone.empty())
        if (const auto* waiter = room::FindMember(s, alone.front()); waiter && waiter->table >= 0) { seating.table = waiter->table; return seating; }
    for (std::size_t i = 0; i < room::TablesInPlay(s); ++i)
        if (room::ArcadeEmpty(s.tables[i])) { seating.table = static_cast<int>(i); return seating; }
    if (const auto asker = room::ArcadeAsker(s, room::TableCount); asker.member) {
        seating.table = static_cast<int>(asker.table); seating.asker = asker.member;
        return seating;
    }
    seating.kind = Seating::Kind::Line;
    return seating;
}

void UnitLayout::Rows(std::vector<MenuEntry>& rows, const ShellView& v, bool mutableRoom, int leaveAsk) const {
    using room::Place;
    const auto& s = v.room;
    const auto mine = room::PlaceOf(s, s.localMember);
    const Seating seating = SeatingOf(s);
    // Sit down where the room would seat the member, or the reason a seat rule refuses it (the fence the room's
    // dispatch reads, for the table the Queue names).
    const auto offerSeat = [&](MenuEntry& row, std::string detail) {
        row.hint = loc::T("room.arcade_sit"); row.detail = std::move(detail); row.enabled = mutableRoom;
        if (auto fence = SeatFence(v, room::ActionKind::Queue, seating.cabinet % room::TableCount); !fence.empty()) { row.enabled = false; row.detail = std::move(fence); }
    };
    for (std::size_t i = 0; i < room::TablesInPlay(s); ++i) {
        const auto& table = s.tables[i];
        const int index = static_cast<int>(i);
        rows.push_back(Row(UnitRow(index), loc::Tf("room.table_occupancy", i + 1, (table.p1 ? 1 : 0) + (table.p2 ? 1 : 0), 2), {}));
        auto& row = rows.back(); row.detailText = DetailText::Name; row.key = table.id;
        if (table.p1 && table.p2) row.value = loc::Tf("room.matchup", SeatName(s, table.p1), SeatName(s, table.p2)) + (SetScoreText(table.score).empty() ? "" : "  " + SetScoreText(table.score));
        else if (table.p1 || table.p2) row.value = SeatName(s, table.p1 ? table.p1 : table.p2);
        const bool own = mine.kind == Place::Kind::Seat && mine.table == index;
        if (seating.kind == Seating::Kind::Table && seating.table == index) {
            offerSeat(row, seating.asker ? loc::Tf("room.arcade_sit_asker_detail", SeatName(s, seating.asker)) : std::string(loc::T("room.arcade_sit_detail")));
        } else if (own && table.deciding) {
            // The pair's two answers, as the bar and the post-match prompt offer them.
            const auto answer = DescribeArcadeChoice(v, i, mine.seat);
            row.choices = {{"rematch", loc::T("room.rematch"), answer.rematchDetail}, {"new-opponent", loc::T("room.new_opponent"), answer.newOpponentDetail}};
            row.choices[0].enabled = answer.rematchOpen;
            row.choices[1].enabled = answer.newOpponentOpen;
            row.detail = loc::T(ArcadeAnswerKey(table, mine.seat));
        } else if (own) {
            row.detail = OwnSeatRow(row, v, table, mine.seat, leaveAsk == index).detail;
        } else {
            row.hint = loc::T("room.table_options");
            const std::string counts = TableCountsText(table);
            row.detail = std::string(PhaseName(table)) + (counts.empty() ? "" : " \xC2\xB7 " + counts);
        }
        // What a table card's banner says (a held start, the Ready timeout, a Training call) leads, as on the unit.
        if (const auto banner = DescribeTableBanner(v, table); !banner.text.empty()) row.detail = banner.text + "\n" + row.detail;
    }
    // The line, front first, while anyone waits in it or sitting down would put the member there.
    if (s.line.empty() && seating.kind != Seating::Kind::Line) return;
    std::string waiting;
    for (std::size_t k = 0; k < s.line.size(); ++k) waiting += (k ? "  \xC2\xB7  " : "") + std::to_string(k + 1) + " " + SeatName(s, s.line[k]);
    rows.push_back(Row(LineRow, loc::T("room.arcade_line"), loc::T("room.arcade_line_detail")));
    auto& line = rows.back(); line.value = waiting; line.detailText = DetailText::Name;
    if (mine.kind == Place::Kind::Line) { line.hint = ExitFromPlace(v).label; line.detail = loc::Tf("room.arcade_in_line", mine.position); }
    else if (seating.kind == Seating::Kind::Line) offerSeat(line, loc::T("room.arcade_line_detail"));
    else line.info = true;
}

std::optional<FloorPress> UnitLayout::Pressed(const ShellView& v, const MenuAction& a) const {
    using Kind = FloorPress::Kind;
    const auto& s = v.room;
    const auto mine = room::PlaceOf(s, s.localMember);
    if (a.id == LineRow) {
        if (a.kind == MenuAction::Chosen) return FloorPress{};
        if (mine.kind == room::Place::Kind::Line) return FloorPress{Kind::Leave};
        const Seating seating = SeatingOf(s);
        return seating.kind == Seating::Kind::Line ? FloorPress{Kind::Sit, -1, seating.cabinet} : FloorPress{};
    }
    const int table = TableOf(s, a.id);
    if (table < 0) return std::nullopt;
    // Your own unit's question after a set, or Leave seat's: the row's choice.
    if (a.kind == MenuAction::Chosen) {
        if (a.text == TableAsk::LeaveSeat) return FloorPress{Kind::LeaveSeat};
        return a.text == "stay" ? FloorPress{} : FloorPress{Kind::Answer, -1, 0, a.text};
    }
    if (mine.kind == room::Place::Kind::Seat && mine.table == table) return FloorPress{Kind::Ready, table};
    const Seating seating = SeatingOf(s);
    if (seating.kind == Seating::Kind::Table && seating.table == table) return FloorPress{Kind::Sit, -1, seating.cabinet};
    return FloorPress{Kind::Options, table};
}

int UnitLayout::TableOf(const room::Snapshot& s, const std::string& id) const {
    const auto table = RowKey<int>(id, "match-");
    return table && *table < static_cast<int>(room::TablesInPlay(s)) ? *table : -1;
}

std::string UnitLayout::OwnRow(const room::Snapshot& s) const {
    const auto mine = room::PlaceOf(s, s.localMember);
    if (mine.kind == room::Place::Kind::Seat) return UnitRow(mine.table);
    return mine.kind == room::Place::Kind::Line ? std::string(LineRow) : std::string();
}

std::string UnitLayout::OpeningRow(const room::Snapshot& s, const std::vector<MenuEntry>& rows) const {
    const Seating seating = SeatingOf(s);
    if (seating.kind == Seating::Kind::None) return {};
    const std::string id = seating.kind == Seating::Kind::Line ? std::string(LineRow) : UnitRow(seating.table);
    const auto row = std::find_if(rows.begin(), rows.end(), [&](const MenuEntry& e) { return e.id == id; });
    return row != rows.end() && row->enabled ? id : std::string();
}

}

const ArcadeFloor& UnitFloor() {
    static const arcade_units::UnitLayout layout;
    return layout;
}

} }
