#pragma once
// PROTOTYPE shots for the maintainer's choice of the Arcade board for team games (ArcadeOptions.hxx), included by
// ui_render_test.cxx only when SF4E_ARCADE_OPTIONS is defined (UiRenderArcadeOptionsTest). A full room of sixteen in
// eight matches, drawn by today's board and by each option, at 1280x720 and 1920x1080: Members open and folded, one
// match focused, King of the hill, and the narrowest board each option keeps its faces at LeastFace without scrolling.
// Written as <output><option>-<shot>-<width>x<height>.bmp. SF4E_ARCADE_FACES names the selection folder to draw the
// fighters from (SFxT's faces under SF4's codes; arcade_options_catalog.cxx names them as SFxT does).
#include "ArcadeOptions.hxx"
#include "../../ui/ApplicationShell.hxx"
#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>

namespace {
// Each player's team (arcade_options_catalog.cxx's ids, SFxT's order): point, partner. -1: nothing picked.
struct ArcadeTeam { int point, partner; };
constexpr ArcadeTeam ArcadeTeams[16] = {
    {2, 3},   // player1, this PC: Chun-Li & Cammy, the point rolled by Random
    {25, 26}, // Kazuya & Nina
    {0, 1},   // Ryu & Ken
    {39, 40}, // Jin & Xiaoyu
    {4, 5},   // Guile & Abel
    {28, 27}, // Lili & Asuka
    {7, 6},   // Sagat & Dhalsim
    {33, 34}, // King & Marduk
    {8, 9},   // Rolento & Ibuki
    {11, 10}, // Hugo & Poison
    {31, 32}, // Paul & Law
    {35, 36}, // Hwoarang & Steve
    {15, 20}, // Juri & M. Bison
    {-1, -1}, // player14: nothing picked yet
    {29, 30}, // Heihachi & Kuma
    {16, 17}, // Akuma & Sakura
};
const char* const ArcadeCountries[16] = {"US", "JP", "GB", "FR", "BR", "KR", "DE", "MX", "CA", "ES", "IT", "AU", "SE", "PL", "NL", "CL"};

// The room: tables 1 and 2 in game (1 - 0, 2 - 1), 3 this PC's pair with its Ready in, 4 both Ready (preparing), 5 a
// pair with a player who picked nothing, 6 deciding Rematch after a set, 7 waiting, 8 open; two watching table 1. The
// cabinets scattered as first come, first paired leaves them. King of the hill: the same with streaks, the top slot
// player3's, and table 8 one player waiting alone.
void ArcadeOptionsRoom(sf4e::ui::ShellView& view, bool king) {
    using namespace sf4e;
    view.session.room = netplay::RoomState::Joined; view.session.control = netplay::Health::Healthy; view.session.generation.room = 1;
    view.room = room::Snapshot{};
    view.room.roomEpoch = 42; view.room.name = king ? "King of the hill" : "Arcade night"; view.room.capacity = 16;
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
    // table: (cabinet, member) for each side.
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
        // player15 sits down at the open pair's cabinet and waits alone; player16 still watches.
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

int ShootArcadeOptions(Renderer& renderer, sf4e::ui::SelectionArt* art, const std::string& output) {
    using namespace sf4e; using namespace sf4e::ui;
    namespace ap = arcade_proto;
    std::unique_ptr<SelectionArt> faces;
    if (const char* folder = std::getenv("SF4E_ARCADE_FACES")) {
        const std::string root = folder;
        faces.reset(new SelectionArt(D3D9TextureUploader(renderer.device), L"", std::wstring(root.begin(), root.end())));
        art = faces.get(); SetMenuArt(art);
    }
    struct Size { int w, h; };
    struct Look { ap::Option option; const char* name; };
    const Look looks[] = {{ap::Option::Base, "0-today"}, {ap::Option::Versus, "A-versus"}, {ap::Option::Floor, "B-floor"}, {ap::Option::Units, "C-units"}};
    const char* only = std::getenv("SF4E_ARCADE_ONLY");
    for (const Size size : {Size{1280, 720}, Size{1920, 1080}}) {
        renderer.Resize(size.w, size.h); ImGui::CreateContext();
        auto& io = ImGui::GetIO(); io.IniFilename = nullptr; io.DisplaySize = ImVec2(static_cast<float>(size.w), static_cast<float>(size.h)); io.DeltaTime = 1.f / 60;
        ApplyTheme(1); renderer.Init();
        ApplicationShell shell; ShellView view; bool open = true;
        view.controllerReady = view.canChangeController = view.canEditPreferences = view.canEditSelection = view.canOpenRoom = view.helperReady = true;
        view.controller = "Assigned controller"; view.preferences.displayName = "player1";
        const std::string dims = std::to_string(size.w) + "x" + std::to_string(size.h);
        const auto draw = [&](int frames) {
            for (int i = 0; i < frames; ++i) {
                if (art) art->Pump();
                renderer.NewFrame(); ImGui::NewFrame();
                shell.Draw(view, &open, [](ShellAction) { return true; }, [] {});
                CheckStacks(); ImGui::Render(); renderer.Draw();
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
            }
        };
        const auto shoot = [&](const char* look, const std::string& shot) {
            draw(24);
            const ap::Fit fit = ap::LastFit();
            std::printf("%s %s %s: board %.0f x %.0f, least face %.0f, %s\n", look, shot.c_str(), dims.c_str(), fit.width, fit.height, fit.face, fit.scrolls ? "scrolls" : "fits");
            std::fflush(stdout);
            if (!output.empty()) renderer.Capture(output + look + "-" + shot + "-" + dims + ".bmp", size.w, size.h);
        };
        const auto at = [&](const char* focus) { shell.Navigation().Home(); shell.Navigation().Push("room"); draw(2); shell.Navigation().Prefer(focus); };
        for (const Look& look : looks) {
            if (only && std::string(only).find(look.name[0]) == std::string::npos) continue;
            ap::Choose(look.option);
            view.preferences.roomShowMembers = true; view.preferences.roomColumn = netplay::DefaultRoomColumn;
            ArcadeOptionsRoom(view, false);
            at("room-more"); draw(40); shoot(look.name, "room");
            // One match focused: player7's (table 2, in game).
            at("cabinet-1"); shoot(look.name, "focus");
            at("room-more");
            view.preferences.roomShowMembers = false; shoot(look.name, "members-folded");
            view.preferences.roomShowMembers = true;
            ArcadeOptionsRoom(view, true); shoot(look.name, "king");
            ArcadeOptionsRoom(view, false);
            if (look.option != ap::Option::Base && size.w == 1280) {
                // The narrowest board at which the option still keeps LeastFace without scrolling: Members widened
                // step by step (the column grip's steps) until it no longer does.
                int widest = -1;
                for (int column = netplay::MinRoomColumn; column <= netplay::MaxRoomColumn; column += netplay::RoomColumnStep) {
                    view.preferences.roomColumn = column; draw(6);
                    const ap::Fit fit = ap::LastFit();
                    std::printf("%s column %d: board %.0f x %.0f, face %.0f %s\n", look.name, column, fit.width, fit.height, fit.face, fit.scrolls ? "scrolls" : "fits");
                    if (!fit.scrolls && fit.face >= ap::LeastFace - .5f) widest = column;
                }
                if (widest >= 0) { view.preferences.roomColumn = widest; shoot(look.name, "least-column" + std::to_string(widest)); }
                view.preferences.roomColumn = netplay::DefaultRoomColumn;
            }
        }
        renderer.Shutdown(); ImGui::DestroyContext();
    }
    ap::Choose(ap::Option::Base);
    if (faces) SetMenuArt(nullptr);
    std::printf("Arcade option shots drawn.\n");
    return 0;
}
}
