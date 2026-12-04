// The units floor (docs/design/ARCADE_TEAMS.md) under a catalog whose pick is a team (team_seat_catalog.cxx) and a
// product whose room faces are picks (product_rules_product.cxx), as SFxT Ember's are:
//   - where Sit down is offered (arcade_units::SeatingOf), against the room authority's own seating on random rooms;
//   - each row and what a press on it asks for, on rooms built by hand, Arcade and King of the hill: none waiting,
//     one waiting, full, half full with a line, in the line, a match in progress, a rematch, a fighter asking for a
//     new opponent;
//   - the board as drawn: two across and down by table, every row a box, faces never under 40 px, the top slot
//     banner only where it fits, and the pad's moves between units, Members and the action bar.
#include "shell_journey_support.hxx"
#include "../session/RoomAuthority.hxx"
#include "../ui/ArcadeUnits.hxx"
#include "../ui/MenuProbes.hxx"
#include "../ui/RoomCards.hxx"
#include "../ui/RoomControls.hxx"
#include "../ui/RowId.hxx"
#include <cmath>
#include <vector>

namespace {
using namespace sf4e;
namespace au = sf4e::ui::arcade_units;
using Kind = FloorPress::Kind;

// ---- The room's own seating.

room::RoomAuthority ArcadeAuthority(room::RoomType type, std::size_t tables) {
    room::Rules rules; rules.format = room::SetFormat::Ft1;
    return room::RoomAuthority("Arcade", 16, 1, rules, room::Charter{type, false, room::DelayPolicy::Shared, static_cast<std::uint8_t>(tables)});
}
room::Action At(const room::RoomAuthority& a, room::MemberId member, std::size_t table, room::ActionKind kind) {
    const auto& r = a.SnapshotView();
    room::Action action; action.kind = kind; action.roomEpoch = r.roomEpoch; action.revision = r.revision;
    action.table = static_cast<std::uint8_t>(table); action.tableRevision = r.tables[table].revision;
    action.actionId = member * 1000 + r.revision + 1;
    return action;
}
int TableOf(const room::Snapshot& r, room::MemberId member) {
    for (const auto& t : r.tables) if (t.p1 == member || t.p2 == member) return t.id;
    return -1;
}
// The pair at `table` plays one game, which `p1Wins` decides, and every recipient acknowledges it.
void PlaySet(room::RoomAuthority& a, std::size_t table, bool p1Wins) {
    const auto seated = a.SnapshotView().tables[table];
    for (const auto fighter : {seated.p1, seated.p2}) Check(a.Apply(fighter, At(a, fighter, table, room::ActionKind::Ready)).accepted, "A seated fighter could not ready");
    const auto stage = static_cast<std::uint8_t>(table);
    Check(a.BeginMatch(stage, seated.p1, seated.p2, room::MatchStage::Unsent()).accepted, "A ready pair's game did not begin");
    const auto generation = a.SnapshotView().tables[table].matchGeneration;
    Check(a.EndMatch(stage, generation, p1Wins ? room::MatchResult::P1Win : room::MatchResult::P2Win).accepted, "A game's result was refused");
    for (const auto recipient : a.TerminalMembers(stage, generation)) {
        auto ack = At(a, recipient, table, room::ActionKind::AcknowledgeTerminal); ack.matchGeneration = generation;
        Check(a.Apply(recipient, ack).accepted, "A game's result was not acknowledged");
    }
}

// Random rooms: members join, leave, sit, stand up, sets end and deciding pairs answer. Before each sit the floor's
// Seating for that member is read from the room as they see it; the room then seats them exactly there, at a table or
// in the line, whichever free cabinet the Queue names.
void SeatingIsTheRooms(room::RoomType type, std::size_t tables) {
    std::uint32_t rng = 4049u + static_cast<std::uint32_t>(type) * 31u + static_cast<std::uint32_t>(tables);
    const auto roll = [&](int n) { rng = rng * 1664525u + 1013904223u; return static_cast<int>((rng >> 8) % static_cast<std::uint32_t>(n)); };
    int checked = 0, lines = 0, askers = 0;
    for (int round = 0; round < 40; ++round) {
        auto a = ArcadeAuthority(type, tables);
        int joined = 0;
        std::vector<room::MemberId> members;
        const auto join = [&] {
            const auto result = a.Join("player" + std::to_string(++joined), room::ConnectionRef{"host", std::to_string(joined)}, members.empty());
            Check(result.accepted, "A member could not join"); members.push_back(result.snapshot.members.back().id);
        };
        join();
        for (int step = 0; step < 250; ++step) {
            const auto& r = a.SnapshotView();
            std::vector<room::MemberId> unseated;
            for (const auto m : members) if (room::CabinetOf(r, m) < 0) unseated.push_back(m);
            std::vector<std::size_t> pairs, deciding;
            for (std::size_t t = 0; t < room::TablesInPlay(r); ++t)
                if (r.tables[t].p1 && r.tables[t].p2) (r.tables[t].deciding ? deciding : pairs).push_back(t);
            const bool freeCabinet = std::find(r.cabinets.begin(), r.cabinets.end(), room::MemberId{}) != r.cabinets.end();
            const int op = roll(100);
            if (op < 12 && members.size() < 16) join();
            else if (op < 16 && members.size() > 1) { const auto m = members[1 + roll(static_cast<int>(members.size()) - 1)]; Check(a.Leave(m).accepted, "A member could not leave"); members.erase(std::find(members.begin(), members.end(), m)); }
            else if (op < 45 && !unseated.empty() && freeCabinet) {
                const auto m = unseated[roll(static_cast<int>(unseated.size()))];
                room::Snapshot seen = r; seen.localMember = m;
                const auto seating = au::SeatingOf(seen);
                Check(seating.kind != au::Seating::Kind::None, "A member at no cabinet with one free was offered nowhere to sit");
                // Any free cabinet does: the room pairs by waiting.
                std::size_t cabinet = seating.cabinet;
                if (roll(2)) { std::vector<std::size_t> open; for (std::size_t c = 0; c < room::CabinetCount; ++c) if (!r.cabinets[c]) open.push_back(c); cabinet = open[roll(static_cast<int>(open.size()))]; }
                auto sit = At(a, m, cabinet % room::TableCount, room::ActionKind::Queue); sit.seat = static_cast<std::int8_t>(cabinet / room::TableCount);
                Check(a.Apply(m, sit).accepted, "The room refused a sit at a free cabinet");
                const auto& after = a.SnapshotView();
                if (seating.kind == au::Seating::Kind::Line) { Check(room::ArcadeLinePlace(after, m) > 0, "Seating said the line, and the room seated them"); ++lines; }
                else Check(TableOf(after, m) == seating.table, "The room seated a member somewhere Seating did not offer");
                askers += seating.asker != 0;
                ++checked;
            } else if (op < 52 && !unseated.empty() && !freeCabinet) {
                room::Snapshot seen = r; seen.localMember = unseated.front();
                Check(au::SeatingOf(seen).kind == au::Seating::Kind::None, "Sit down was offered with every cabinet taken");
            } else if (op < 58) {
                std::vector<room::MemberId> standing;
                for (const auto m : members) { const int t = TableOf(r, m); if (room::CabinetOf(r, m) >= 0 && (t < 0 || !room::GameUnderWay(r.tables[t]))) standing.push_back(m); }
                if (!standing.empty()) { const auto m = standing[roll(static_cast<int>(standing.size()))]; Check(a.Apply(m, At(a, m, room::CabinetOf(r, m) % room::TableCount, room::ActionKind::Unqueue)).accepted, "A member could not stand up"); }
            } else if (op < 85 && !pairs.empty()) PlaySet(a, pairs[roll(static_cast<int>(pairs.size()))], roll(2) != 0);
            else if (!deciding.empty()) {
                const auto t = deciding[roll(static_cast<int>(deciding.size()))];
                const auto m = roll(2) ? r.tables[t].p1 : r.tables[t].p2;
                a.Apply(m, At(a, m, t, roll(3) ? room::ActionKind::NewOpponent : room::ActionKind::Rematch));
            }
        }
    }
    std::printf("seating %s, %zu tables: %d sits as offered (%d to the line, %d beside a fighter asking for a new opponent)\n",
        type == room::RoomType::King ? "King of the hill" : "Arcade", tables, checked, lines, askers);
    Check(checked > 1000 && (tables == room::TableCount || lines > 0), "The random rooms seated too few members to say anything");
}

// ---- Rows and presses on rooms built by hand.

// A joined room of `type` playing at `tables` tables, with `members` players (member 1 this PC), each with a team.
ShellView Room(room::RoomType type, std::size_t tables, int members) {
    ShellView v;
    v.session.room = netplay::RoomState::Joined; v.session.control = netplay::Health::Healthy; v.session.generation.room = 1;
    v.room.roomEpoch = 9; v.room.localMember = 1; v.room.host = 1; v.room.capacity = 16; v.room.revision = 3;
    v.room.type = type; v.room.tableCount = static_cast<std::uint8_t>(tables);
    for (std::size_t t = 0; t < v.room.tables.size(); ++t) { v.room.tables[t].id = static_cast<std::uint8_t>(t); v.room.tables[t].revision = 1; }
    for (int i = 1; i <= members; ++i) {
        room::Member m; m.id = static_cast<room::MemberId>(i); m.name = "player" + std::to_string(i);
        m.fighter = (2 * i) % 40; m.costume = 0; m.color = 0; m.ultra = (2 * i + 1) % 40;
        v.room.members.push_back(m);
    }
    v.selectedPick.fighter = 2; v.selectedPick.ultra = 3; v.canReady = v.canEditSelection = true;
    return v;
}
// `member` sits at `cabinet`, at `table` on `side`.
void Sit(ShellView& v, room::MemberId member, std::size_t cabinet, int table, int side) {
    v.room.cabinets[cabinet] = member;
    auto& m = v.room.members[member - 1]; m.table = static_cast<std::int8_t>(table); m.seat = static_cast<std::int8_t>(side);
    m.status = room::MemberStatus::Seated;
    auto& t = v.room.tables[table]; (side ? t.p2 : t.p1) = member;
    t.phase = t.p1 && t.p2 ? room::TablePhase::Waiting : room::TablePhase::Idle;
}
// Members `first`, `first`+1 ... as pairs at tables `from` to `to` (cabinets 15 downwards, as late arrivals leave them).
void Pairs(ShellView& v, room::MemberId first, int from, int to) {
    std::size_t cabinet = room::CabinetCount - 1 - static_cast<std::size_t>(from) * 2;
    for (int t = from; t <= to; ++t) { Sit(v, first, cabinet--, t, 0); Sit(v, first + 1, cabinet--, t, 1); first += 2; }
}
std::vector<MenuEntry> RowsOf(const ShellView& v) {
    std::vector<MenuEntry> rows;
    UnitFloor().Rows(rows, v, true, -1);
    return rows;
}
const MenuEntry& RowOf(const std::vector<MenuEntry>& rows, const std::string& id) {
    const auto found = std::find_if(rows.begin(), rows.end(), [&](const MenuEntry& e) { return e.id == id; });
    if (found == rows.end()) throw std::runtime_error("No floor row " + id);
    return *found;
}
// The units that offer Sit down.
std::vector<std::string> Offers(const std::vector<MenuEntry>& rows) {
    std::vector<std::string> offers;
    for (const auto& e : rows) if (e.hint == loc::T("room.arcade_sit")) offers.push_back(e.id);
    return offers;
}
FloorPress Press(const ShellView& v, const std::string& id, MenuAction::Kind kind = MenuAction::Activate, std::string text = {}) {
    MenuAction a{kind, id}; a.text = std::move(text);
    const auto press = UnitFloor().Pressed(v, a);
    if (!press) throw std::runtime_error("The floor did not take a press on " + id);
    return *press;
}

void Rows(room::RoomType type) {
    // The layout is the catalog's: units where a pick is a team, the table cards in a Classic room.
    {
        ShellView v = Room(type, room::TableCount, 1);
        Check(ArcadeFloorOf(v.room) == &UnitFloor(), "An Arcade room of a team game did not lay out units");
        v.room.type = room::RoomType::Classic;
        Check(ArcadeFloorOf(v.room) == nullptr, "A Classic room laid out an Arcade floor");
    }
    // None waiting: two pairs; this PC sits down at the first empty table, and nowhere else is offered.
    {
        ShellView v = Room(type, room::TableCount, 5); Pairs(v, 2, 0, 1);
        const auto rows = RowsOf(v);
        Check(rows.size() == room::TableCount && rows[0].id == "match-0" && rows[7].id == "match-7", "A unit row per table in play, in table order, and no line");
        Check(Offers(rows) == std::vector<std::string>{"match-2"}, "Sit down was not offered at the first empty table alone");
        Check(RowOf(rows, "match-2").enabled && RowOf(rows, "match-0").hint == loc::T("room.table_options"), "The other units do not open their table");
        const auto sit = Press(v, "match-2");
        Check(sit.kind == Kind::Sit && !v.room.cabinets[sit.cabinet], "Sit down did not name a free cabinet");
        Check(Press(v, "match-0").kind == Kind::Options && Press(v, "match-0").table == 0, "A press on a pair's unit did not open its table");
        Check(Press(v, "match-5").kind == Kind::Options, "An empty unit the room would not seat this PC at offered a seat");
        Check(UnitFloor().OpeningRow(v.room, rows) == "match-2" && UnitFloor().OwnRow(v.room).empty(), "The board did not open where this PC would sit");
        Check(UnitFloor().TableOf(v.room, "match-3") == 3 && UnitFloor().TableOf(v.room, "match-9") < 0 && UnitFloor().TableOf(v.room, "matchup-3") < 0, "A unit's row did not stand for its table");
    }
    // One waiting, and another who has waited longer: the seat is beside the one who waited longest.
    {
        ShellView v = Room(type, room::TableCount, 7); Pairs(v, 2, 0, 1);
        Sit(v, 6, 9, 4, 0); v.room.tables[4].waitingSince = 5;
        Sit(v, 7, 10, 6, 1); v.room.tables[6].waitingSince = 3;
        Check(Offers(RowsOf(v)) == std::vector<std::string>{"match-6"}, "Sit down was not offered beside whoever has waited longest");
        Check(RowOf(RowsOf(v), "match-6").value == "player7", "A unit with one player does not name them");
    }
    // Full: sixteen in eight pairs, this PC at table 1's left side; no seat anywhere, its own unit readies.
    {
        ShellView v = Room(type, room::TableCount, 16); Pairs(v, 1, 0, 7);
        const auto rows = RowsOf(v);
        Check(Offers(rows).empty() && UnitFloor().OpeningRow(v.room, rows).empty(), "A full room offered a seat");
        Check(RowOf(rows, "match-0").hint == ui::room_controls::DescribeReady(v, v.room.tables[0], 0).label, "This PC's own unit did not ready");
        Check(RowOf(rows, "match-0").value == "player1 vs player2  0 - 0", "A pair's unit is not named by its two players and its score");
        Check(Press(v, "match-0").kind == Kind::Ready && Press(v, "match-0").table == 0, "A press on this PC's own unit did not ready");
        Check(Press(v, "match-0", MenuAction::Chosen, TableAsk::LeaveSeat).kind == Kind::LeaveSeat, "Leave seat asked on the unit did not leave");
        Check(UnitFloor().OwnRow(v.room) == "match-0" && UnitFloor().NumberedCabinet(v.room, 1) < 0, "This PC's own place is not its unit, or the units number cabinets");
        Check(RowOf(rows, "match-0").key == 0 && RowOf(rows, "match-7").key == 7, "A unit's row is not keyed by its table");
    }
    // Half full at four tables, every one a pair, two in line: the line offers this PC a place in it, after them.
    {
        ShellView v = Room(type, 4, 11); Pairs(v, 2, 0, 3);
        v.room.cabinets[0] = 10; v.room.cabinets[1] = 11; v.room.line = {10, 11};
        const auto rows = RowsOf(v);
        Check(rows.size() == 5 && rows.back().id == au::LineRow, "Four units and the line");
        Check(Offers(rows) == std::vector<std::string>{au::LineRow}, "Sit down was not offered in the line alone");
        Check(RowOf(rows, au::LineRow).value == "1 player10  \xC2\xB7  2 player11", "The line does not list who waits, front first");
        Check(Press(v, au::LineRow).kind == Kind::Sit, "The line's Sit down did not sit down");
        Check(UnitFloor().OpeningRow(v.room, rows) == au::LineRow, "The board did not open on the line");
        // This PC in the line: the line's row leaves it.
        v.room.cabinets[2] = 1; v.room.line.push_back(1);
        const auto inLine = RowsOf(v);
        Check(Offers(inLine).empty() && RowOf(inLine, au::LineRow).hint == ui::room_controls::ExitFromPlace(v).label, "In the line, its row did not leave it");
        Check(Press(v, au::LineRow).kind == Kind::Leave && UnitFloor().OwnRow(v.room) == au::LineRow, "In the line, a press on it did not leave");
        // Seated, the line is something to read.
        ShellView seated = Room(type, 4, 10); Pairs(seated, 1, 0, 3); seated.room.cabinets[0] = 9; seated.room.cabinets[1] = 10; seated.room.line = {9, 10};
        Check(RowOf(RowsOf(seated), au::LineRow).info && Press(seated, au::LineRow).kind == Kind::Nothing, "A seated player's line row offered something");
    }
    // A match in progress at this PC's table: its unit still readies (Ready says why not); the others open.
    {
        ShellView v = Room(type, room::TableCount, 6); Pairs(v, 1, 0, 2);
        v.room.tables[0].phase = room::TablePhase::Playing; v.room.tables[0].score[0] = 1;
        const auto rows = RowsOf(v);
        Check(RowOf(rows, "match-0").value == "player1 vs player2  1 - 0", "A unit in game does not carry its score");
        Check(Press(v, "match-0").kind == Kind::Ready && Press(v, "match-1").kind == Kind::Options, "Presses on units in game");
    }
    // A rematch: after a set this PC's unit asks Rematch or New opponent, as its cabinet did.
    {
        ShellView v = Room(type, room::TableCount, 6); Pairs(v, 1, 0, 2);
        v.room.tables[0].deciding = true; v.room.tables[0].score[0] = 1;
        const auto rows = RowsOf(v);
        const auto& own = RowOf(rows, "match-0");
        Check(own.choices.size() == 2 && own.choices[0].id == "rematch" && own.choices[1].id == "new-opponent", "A deciding unit did not ask Rematch or New opponent");
        const auto answer = Press(v, "match-0", MenuAction::Chosen, "rematch");
        Check(answer.kind == Kind::Answer && answer.answer == "rematch", "Rematch on the unit was not the pair's answer");
        Check(Press(v, "match-0", MenuAction::Chosen, "stay").kind == Kind::Nothing, "Cancel on the unit did something");
    }
    // Every table a pair, one of them waiting for a new opponent: sitting down parts it, and this PC plays the asker.
    {
        ShellView v = Room(type, 2, 5); Pairs(v, 2, 0, 1);
        v.room.tables[1].deciding = true; v.room.tables[1].wantsNew[0] = true;
        const auto rows = RowsOf(v);
        Check(Offers(rows) == std::vector<std::string>{"match-1"}, "Sit down was not offered at the table of the fighter asking for a new opponent");
        Check(RowOf(rows, "match-1").detail.find("player4") != std::string::npos, "The offer does not name the fighter this PC would play");
    }
}

// ---- The board as drawn.

struct Board {
    Harness h;
    std::map<std::string, v2::Box> boxes;
    std::vector<std::pair<FighterPicture, v2::Box>> pictures;
    Board(room::RoomType type, ImVec2 size) {
        h.view = Room(type, room::TableCount, 14); JoinedRoom(h, 9);
        h.view.canEditPreferences = false; h.view.canOpenRoom = h.view.helperReady = h.view.controllerReady = true;
        Pairs(h.view, 3, 0, 5);  // members 3 to 14 at tables 1 to 6
        Sit(h.view, 2, 0, 6, 0);  // member 2 waits alone at table 7
        h.view.room.tables[6].waitingSince = 1;
        if (type == room::RoomType::King) { h.view.room.streaks[15] = 3; h.view.room.topSlot = 15; }
        h.imgui.Use(); ImGui::GetIO().DisplaySize = size;
        SetMenuCardProbe([&](const char* id, ImVec2 min, ImVec2 max) { boxes[id] = {min, max}; });
        SetPortraitProbe([&](const FighterPicture& picture, ImVec2 min, ImVec2 max) { pictures.push_back({picture, {min, max}}); });
        h.Screen("room"); h.Frame(0, 2);
    }
    ~Board() { SetMenuCardProbe({}); SetPortraitProbe({}); }
    void Draw() { boxes.clear(); pictures.clear(); h.Frame(); }
    std::string At() { return h.shell.Navigation().Focus(); }
    void Focus(const char* id) { h.shell.Navigation().Prefer(id); h.Frame(); }
};
bool Level(const v2::Box& a, const v2::Box& b) { return std::fabs(a.min.y - b.min.y) < .5f && std::fabs(a.H() - b.H()) < .5f; }

void Drawn(room::RoomType type, ImVec2 size) {
    // Where the first unit stands without a top slot banner over the units.
    float bare = 0;
    { Board arcade(room::RoomType::Arcade, size); arcade.Draw(); bare = arcade.boxes["match-0"].min.y; }
    Board b(type, size);
    b.Draw();
    for (int t = 0; t < 8; ++t) Check(b.boxes.count("match-" + std::to_string(t)) == 1, "A unit was not drawn as a box the pad and pointer reach");
    const auto& first = b.boxes["match-0"];
    // Two across, down each column in table order, equal gutters.
    Check(Level(first, b.boxes["match-4"]) && b.boxes["match-4"].min.x > first.max.x, "Table 5 does not stand beside table 1");
    Check(std::fabs(b.boxes["match-1"].min.x - first.min.x) < .5f && b.boxes["match-1"].min.y > first.max.y, "Table 2 does not stand under table 1");
    const float across = b.boxes["match-4"].min.x - first.max.x, down = b.boxes["match-1"].min.y - first.max.y;
    Check(std::fabs(across - down) < .5f && std::fabs(across - table_card::Between) < .5f, "The gutters between units are not the cards' own, across and down");
    // Faces: never under 40 px (each face's glass, inside its 2 px bezel, at least 36), two to a side.
    const v2::Box units{first.min, b.boxes["match-7"].max};
    float least = 1e9f; int faces = 0;
    for (const auto& [picture, box] : b.pictures)
        if (box.min.x >= units.min.x && box.max.x <= units.max.x && box.min.y >= units.min.y && box.max.y <= units.max.y) { least = (std::min)(least, box.H()); ++faces; }
    std::printf("%s %.0fx%.0f: %d faces, the least glass %.1f px, units %.0f wide\n", type == room::RoomType::King ? "King" : "Arcade", size.x, size.y, faces, least, first.W());
    Check(faces >= 4 * 6 + 2 && least >= 36 - .5f, "A unit's face was drawn under 40 px, or the teams were not drawn");
    // King of the hill's top slot banner: over the units at 1080p, the gold unit alone at 720p (between, the units'
    // least faces decide, and the faces held above).
    if (type == room::RoomType::King) {
        const bool banner = first.min.y > bare + 30;
        std::printf("King %.0fx%.0f: top slot %s\n", size.x, size.y, banner ? "banner over the units" : "on the gold unit alone");
        if (size.y != 900) Check(banner == (size.y >= 1000), size.y >= 1000 ? "The top slot banner did not stand over the units at 1080p" : "The top slot banner took the units' faces at 720p");
    } else Check(std::fabs(first.min.y - bare) < .5f, "An Arcade room drew something over its units");
    // The pad: Down to the next table, Right to the unit beside, Right again to Members; Up from the top stays.
    b.Focus("match-0"); b.h.Press(MenuInput::Down); Check(b.At() == "match-1", "Down from table 1 did not reach table 2");
    b.Focus("match-0"); b.h.Press(MenuInput::Right); Check(b.At() == "match-4", "Right from table 1 did not reach table 5 beside it");
    b.h.Press(MenuInput::Right); Check(RowKey(b.At(), "member-").has_value() || b.At() == "room-members", "Right from the right column did not reach Members");
    b.Focus("match-0"); b.h.Press(MenuInput::Up); Check(b.At() == "match-0", "Up from the top unit moved the focus");
    b.Focus("match-3"); b.h.Press(MenuInput::Down); Check(BoardAreaOf(b.At()) == BoardArea::Bar, "Down from the bottom unit did not reach the action bar");
    // Select on the unit where the room would seat this PC sits down at a free cabinet; on another, opens its table.
    b.Focus("match-6"); const auto sent = b.h.actions.size(); b.h.Press(MenuInput::Select);
    Check(b.h.actions.size() == sent + 1 && RoomActionIs(b.h.actions.back(), room::ActionKind::Queue), "Sit down on the unit did not ask the room for a seat");
    const auto& queue = As<commands::RoomAction>(b.h.actions.back())->roomAction;
    Check(!b.h.view.room.cabinets[queue.table + static_cast<std::size_t>(queue.seat) * room::TableCount], "Sit down named a taken cabinet");
    b.Focus("match-2"); b.h.Press(MenuInput::Select);
    Check(b.h.shell.Navigation().Screen() == "room-table", "Select on another pair's unit did not open its table");
}
}

int main() {
    try {
        for (const auto type : {room::RoomType::Arcade, room::RoomType::King}) {
            for (const std::size_t tables : {room::TableCount, std::size_t{4}, std::size_t{1}}) SeatingIsTheRooms(type, tables);
            Rows(type);
            for (const ImVec2 size : {ImVec2(1280, 720), ImVec2(1600, 900), ImVec2(1920, 1080)}) Drawn(type, size);
        }
        std::cout << "Arcade units passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
