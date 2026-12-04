#pragma once
// An Arcade or King of the hill room's floor (ARCADE_CABINET_MODE.md) in the layout its game's pick calls for
// (ArcadeFloorOf): sixteen one-player cabinets where a pick is one fighter (RoomPanelArcade.cxx), a head-to-head unit
// per match where it is a team (RoomPanelArcadeUnits.cxx, docs/design/ARCADE_TEAMS.md). Each layout owns its rows,
// how they are drawn and what a press on them asks for; the board, the room's controls and the shell reach it only
// through this, and neither layout knows the other.
#include "MenuNavigation.hxx"
#include "../common/GameCatalog.hxx"
#include "../session/RoomQueries.hxx"
#include <imgui.h>
#include <optional>
#include <string>
#include <vector>

namespace sf4e { namespace ui {
struct ShellView;
struct RoomBoardFrame;

// What a press on one of the floor's rows asks for; the shell carries it out (ApplicationShell::RoomAction).
struct FloorPress {
    enum class Kind {
        Nothing,    // the row's, with nothing to do
        Sit,        // sit down at `cabinet` (room::CabinetQueueAction)
        Ready,      // ready or unready at `table`, the member's own seat
        Options,    // open `table`'s options
        Answer,     // the deciding pair's answer `answer` (rematch, new-opponent)
        LeaveSeat,  // the Leave seat the row asked about
        Leave,      // leave the member's place (OwnPlace::Leave)
    } kind = Kind::Nothing;
    int table = -1;
    std::size_t cabinet = 0;
    std::string answer;
};

class ArcadeFloor {
public:
    virtual ~ArcadeFloor() = default;
    // The floor's rows, in the order it draws them. `leaveAsk`: the table whose Leave seat is being asked about.
    virtual void Rows(std::vector<MenuEntry>& rows, const ShellView& v, bool mutableRoom, int leaveAsk) const = 0;
    // The height the floor needs `width` wide with every row at its least size: on a shorter board the room's action
    // bar follows it in one scroll (DrawRoomBoard).
    virtual float LeastHeight(const ShellView& v, const std::vector<MenuEntry>& rows, float width) const = 0;
    // The floor `size` big at the cursor. `scrolled`: it stands in a scroll of the board's with the room's actions
    // after it, which then follows the focus to the floor's rows as to the actions.
    virtual void Draw(const RoomBoardFrame& f, ImVec2 size, bool scrolled) const = 0;
    // What a press `a` asks for, none for a row that is not the floor's.
    virtual std::optional<FloorPress> Pressed(const ShellView& v, const MenuAction& a) const = 0;
    // The table the row `id` stands for, else -1.
    virtual int TableOf(const room::Snapshot& s, const std::string& id) const = 0;
    // The row that is the local member's own place, empty while they have none.
    virtual std::string OwnRow(const room::Snapshot& s) const = 0;
    // The row a room opens on for a member with no place: where they would sit, empty for none.
    virtual std::string OpeningRow(const room::Snapshot& s, const std::vector<MenuEntry>& rows) const = 0;
    // The cabinet the floor numbers `member` by ("Seated / Cabinet 3"), -1 where it numbers their table instead.
    virtual int NumberedCabinet(const room::Snapshot& s, room::MemberId member) const = 0;
};
const ArcadeFloor& CabinetFloor();
const ArcadeFloor& UnitFloor();

// The floor of a room that seats by cabinet, null for any other: the units where the game's pick shows a team
// (ember::LineupSize), the cabinets where it shows one fighter. The one place the layout is chosen.
inline const ArcadeFloor* ArcadeFloorOf(const room::Snapshot& s) {
    if (!room::RulesOf(s).cabinets) return nullptr;
    return ember::LineupSize() > 1 ? &UnitFloor() : &CabinetFloor();
}

} }
