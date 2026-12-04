#pragma once
// The units floor's shots (docs/design/ARCADE_TEAMS.md) for UiRenderTeam, with the team seat's (ui_render_team_seat.hxx):
// a full Arcade room of sixteen players in eight matches, drawn as head-to-head units. Tables 1 and 2 are in game
// (1 - 0, 2 - 1). Table 3 is this PC's pair: a Random point, its Ready in. Table 4 is both Ready (preparing). On table 5
// one player has picked nothing. Table 6 decides a Rematch. Table 7 waits. Table 8 is open. Two members watch table 1.
//   team-arcade          the room, Members open
//   team-arcade-focus    table 2 focused
//   team-arcade-folded   Members hidden (folded into its heading)
//   team-king            King of the hill: streaks, the top slot player3's, a player waiting alone at table 8
//   team-arcade-least    1280x720 only: the narrowest board (Members widened by its grip's steps) whose units keep
//                        their least faces without scrolling
// Each shot says the least face it drew and the units' width, and the least board, on stdout.
#include "../ui/ApplicationShell.hxx"
#include "../ui/MenuProbes.hxx"
#include <imgui_internal.h>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <map>
#include <string>

namespace {
// Each player's team, SF4's ids standing in: point, partner. -1: nothing picked.
struct ArcadeTeam { int point, partner; };
constexpr ArcadeTeam ArcadeTeams[16] = {
    {2, 3}, {25, 26}, {0, 1}, {39, 40}, {4, 5}, {28, 27}, {7, 6}, {33, 34},
    {8, 9}, {11, 10}, {31, 32}, {35, 36}, {15, 20}, {-1, -1}, {29, 30}, {16, 17},
};
const char* const ArcadeCountries[16] = {"US", "JP", "GB", "FR", "BR", "KR", "DE", "MX", "CA", "ES", "IT", "AU", "SE", "PL", "NL", "CL"};

// The room the shots show (above); `king` makes it King of the hill. The cabinets lie as first come, first paired
// leaves them, which the units never show.
void ArcadeUnitsRoom(sf4e::ui::ShellView& view, bool king) {
    using namespace sf4e;
    view.session.room = netplay::RoomState::Joined; view.session.control = netplay::Health::Healthy; view.session.generation.room = 1;
    view.room = room::Snapshot{};
    view.room.roomEpoch = 43; view.room.name = king ? "King of the hill" : "Arcade night"; view.room.capacity = 16;
    view.room.host = view.room.localMember = 1;
    view.room.type = king ? room::RoomType::King : room::RoomType::Arcade;
    view.room.tableCount = static_cast<std::uint8_t>(room::TableCount);
    view.canEditPreferences = false; view.canReady = true; view.localSlot = 0; view.invitation = "sf4://test-only";
    for (int i = 1; i <= 16; ++i) {
        room::Member m; m.id = static_cast<room::MemberId>(i); m.name = "player" + std::to_string(i); m.host = i == 1;
        m.link = static_cast<NetworkLink>(1 + i % 2);
        CountryCode::Parse(ArcadeCountries[i - 1], m.country);
        const ArcadeTeam team = ArcadeTeams[i - 1];
        m.fighter = team.point; m.costume = team.point < 0 ? -1 : 0; m.color = team.point < 0 ? -1 : 0; m.ultra = team.partner;
        view.room.members.push_back(m);
    }
    for (std::size_t t = 0; t < view.room.tables.size(); ++t) { view.room.tables[t].id = static_cast<std::uint8_t>(t); view.room.tables[t].revision = 1; }
    const auto seat = [&](int cabinet, int member, int table, int side) {
        view.room.cabinets[cabinet] = static_cast<room::MemberId>(member);
        auto& t = view.room.tables[table]; (side ? t.p2 : t.p1) = static_cast<room::MemberId>(member);
        auto& m = view.room.members[member - 1]; m.table = static_cast<std::int8_t>(table); m.seat = static_cast<std::int8_t>(side);
        m.status = room::MemberStatus::Seated;
    };
    // Each table's (cabinet, member) on each side.
    const int pairs[7][4] = {{0, 3, 9, 4}, {1, 7, 12, 8}, {2, 1, 3, 2}, {4, 5, 13, 6}, {5, 9, 14, 14}, {6, 10, 8, 11}, {10, 12, 11, 13}};
    for (int t = 0; t < 7; ++t) { seat(pairs[t][0], pairs[t][1], t, 0); seat(pairs[t][2], pairs[t][3], t, 1); }
    auto& tables = view.room.tables;
    for (int t = 0; t < 7; ++t) tables[t].phase = room::TablePhase::Waiting;
    tables[0].phase = tables[1].phase = room::TablePhase::Playing;
    tables[0].score[0] = 1; tables[1].score[0] = 2; tables[1].score[1] = 1;
    for (const int member : {3, 4, 7, 8}) view.room.members[member - 1].status = room::MemberStatus::Playing;
    tables[2].ready[0] = true;
    tables[3].phase = room::TablePhase::Ready; tables[3].ready[0] = tables[3].ready[1] = true;
    tables[5].deciding = true; tables[5].rematch[0] = true; tables[5].score[0] = 2;
    for (const int member : {15, 16}) { tables[0].spectators.push_back(static_cast<room::MemberId>(member)); view.room.members[member - 1].status = room::MemberStatus::Watching; }
    if (king) {
        // player15 sits down at the open table and waits alone; player16 still watches.
        tables[0].spectators = {16};
        seat(7, 15, 7, 0);
        const int streaks[][2] = {{0, 4}, {1, 1}, {2, 2}, {4, 1}, {6, 3}, {10, 1}};
        for (const auto& s : streaks) view.room.streaks[s[0]] = static_cast<std::uint16_t>(s[1]);
        view.room.topSlot = 0;
    }
    // This PC's own pick: Random rolled its point.
    view.selectedPick = selection::Pick{}; view.selectedPick.fighter = ArcadeTeams[0].point; view.selectedPick.ultra = ArcadeTeams[0].partner;
    view.selectedPick.costume = view.selectedPick.color = 0;
    view.selectedRandom = true;
    view.fighterName = ember::Catalog().fighterName(ArcadeTeams[0].point);
}

// What the units floor drew last frame: its least glass, the units' span, and whether they or the floor with the
// room's actions stood in a scroll of their own.
struct UnitsFit { float glass = 1e9f, left = 1e9f, right = 0; bool scrolls = false; };

// The units' shots in this size's shell, `shoot` writing each; `draw` runs frames.
void ShootArcadeUnits(sf4e::ui::ApplicationShell& shell, sf4e::ui::ShellView& view, int width, const std::function<void(int)>& draw,
                      const std::function<void(const std::string&)>& shoot) {
    using namespace sf4e; using namespace sf4e::ui;
    UnitsFit fit;
    std::map<std::string, std::pair<ImVec2, ImVec2>> units;
    SetMenuCardProbe([&](const char* id, ImVec2 min, ImVec2 max) {
        if (std::string(id).rfind("match-", 0) != 0) return;
        units[id] = {min, max};
        const std::string window = ImGui::GetCurrentWindow()->Name;
        fit.scrolls = fit.scrolls || window.find("Arcade units") != std::string::npos || window.find("Arcade floor") != std::string::npos;
    });
    SetPortraitProbe([&](const FighterPicture&, ImVec2 min, ImVec2 max) {
        // The faces on the units' glass, not the Members rows' portraits or the top slot's.
        for (const auto& [id, box] : units)
            if (min.x >= box.first.x && max.x <= box.second.x && min.y >= box.first.y && max.y <= box.second.y) { fit.glass = (std::min)(fit.glass, max.y - min.y); break; }
    });
    const auto measure = [&](int frames) {
        draw(frames); units.clear(); fit = UnitsFit{}; draw(1);
        for (const auto& [id, box] : units) { fit.left = (std::min)(fit.left, box.first.x); fit.right = (std::max)(fit.right, box.second.x); }
        draw(1);
    };
    const auto shot = [&](const std::string& name) {
        measure(24);
        std::printf("%s %d: units %.0f wide, least face glass %.0f px, %s\n", name.c_str(), width, fit.right - fit.left, fit.glass, fit.scrolls ? "scrolls" : "fits");
        std::fflush(stdout);
        shoot(name);
    };
    const auto at = [&](const char* focus) { shell.Navigation().Home(); shell.Navigation().Push("room"); draw(2); shell.Navigation().Prefer(focus); };
    view.preferences.roomShowMembers = true; view.preferences.roomColumn = netplay::DefaultRoomColumn;
    ArcadeUnitsRoom(view, false);
    at("room-more"); draw(40); shot("team-arcade");
    at("match-1"); shot("team-arcade-focus");
    at("room-more");
    view.preferences.roomShowMembers = false; shot("team-arcade-folded");
    view.preferences.roomShowMembers = true;
    ArcadeUnitsRoom(view, true); shot("team-king");
    ArcadeUnitsRoom(view, false);
    if (width == 1280) {
        // The narrowest board whose units keep their least faces without scrolling: Members widened step by step.
        int widest = -1;
        for (int column = netplay::MinRoomColumn; column <= netplay::MaxRoomColumn; column += netplay::RoomColumnStep) {
            view.preferences.roomColumn = column; measure(6);
            std::printf("team-arcade column %d: units %.0f wide, least face glass %.0f px, %s\n", column, fit.right - fit.left, fit.glass, fit.scrolls ? "scrolls" : "fits");
            if (!fit.scrolls && fit.glass >= 36 - .5f) widest = column;
        }
        if (widest >= 0) { view.preferences.roomColumn = widest; shot("team-arcade-least"); }
        view.preferences.roomColumn = netplay::DefaultRoomColumn;
    }
    SetMenuCardProbe({}); SetPortraitProbe({});
}
}
