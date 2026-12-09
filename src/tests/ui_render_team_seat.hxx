#pragma once
// The team seat's shots (docs/design/TEAM_SEAT.md) for UiRenderTeam: this program built with a catalog whose pick is a
// team of two (team_seat_catalog.cxx) and a product whose room faces are picks (product_rules_product.cxx), which shoots
// these and nothing else. SF4's UiRender, whose picks are one fighter, never draws them, so none of its shots changes.
//   team-room       a Classic room of teams: a pair waiting (left seat, and the right one mirrored), a pair playing whose
//                   second has shared only the point, and the Members column (one member has picked nothing)
//   team-room-grid  the same with Room layout's Grid on, two cards across: stacked cards
//   team-members    the Members screen's rows
//   team-parts      the seat screen at each table card step (48, 84, 124 and 172 px), facing right and left, a lineup of
//                   one beside each and a point alone; Members rows (a team, a point alone, one fighter); post-match rows
//   pair-empty, pair-half, pair-ready, pair-match
//                   a room of pairs (docs/design/PAIR_TABLES.md): its first table empty (four "Sit here"), half full
//                   (P1 and P2's partner), all four Ready, and in a match; each table two tables tall, each player a row
//                   of their own with their own face; pair-match-grid the same in Room layout's Grid
//   pair-settings   Room settings with the room's Teams row
//   team-arcade...  the Arcade and King of the hill units floor (ui_render_arcade_units.hxx), and at 1280x720 the room
//                   in each translation (team-arcade-<tag>)
// at 1280x720, 1600x900 and 1920x1080, each written as <output><shot>-<width>x<height>.bmp. SF4E_TEAM_FACES names a
// selection folder to draw the fighters from instead of SF4's packaged one (the maintainer's look at SFxT's own faces:
// a folder of them under SF4's codes, its brand, input and flags beside it).
#include "../ui/ApplicationShell.hxx"
#include "../ui/Lineup.hxx"
#include "../ui/PostMatchRows.hxx"
#include "../ui/RoomCards.hxx"
#include "../ui/RoomPanelBoard.hxx"
#include "../ui/TableCardShape.hxx"
#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
namespace {
// SF4's ids: each team is a point and the partner its Ultra names.
struct TeamPick { int point, partner; };
// Ryu & Ken against Chun-Li & Guile waiting, Sagat & Dhalsim against Rufus (his partner not shared) playing; M. Bison &
// Vega, Cammy & Blanka, Akuma & Sakura in the room; one member who has picked nothing.
constexpr TeamPick RoomTeams[] = {{0, 1}, {2, 6}, {10, 7}, {13, -1}, {11, 9}, {20, 4}, {17, 23}, {-1, -1}};

void TeamRoom(sf4e::ui::ShellView& view) {
    using namespace sf4e;
    view.session.room=netplay::RoomState::Joined;view.session.control=netplay::Health::Healthy;view.session.generation.room=1;
    view.room.roomEpoch=42;view.room.name="Team room";view.room.capacity=16;view.room.host=view.room.localMember=1;
    view.canEditPreferences=false;view.canReady=true;view.localSlot=0;view.invitation="sf4://test-only";
    for(int i=0;i<4;++i){auto& t=view.room.tables[i];t.id=i;t.revision=1;t.phase=i==0?room::TablePhase::Waiting:i==1?room::TablePhase::Playing:room::TablePhase::Idle;
        if(i<2){t.p1=i*2+1;t.p2=i*2+2;}}
    view.room.tables[0].ready[1]=true;view.room.tables[1].score[0]=1;
    for(int i=1;i<=8;++i){
        room::Member m;m.id=i;m.name="player"+std::to_string(i);m.host=i==1;m.link=static_cast<NetworkLink>(i%3);
        const TeamPick team=RoomTeams[i-1];m.fighter=team.point;m.costume=team.point<0?-1:0;m.color=team.point<0?-1:0;m.ultra=team.partner;
        if(i<=4){m.table=(i-1)/2;m.seat=(i-1)%2;m.status=i<3?room::MemberStatus::Seated:room::MemberStatus::Playing;}
        view.room.members.push_back(m);
    }
    // This PC's own pick is the view's.
    view.selectedPick=selection::Pick{};view.selectedPick.fighter=RoomTeams[0].point;view.selectedPick.ultra=RoomTeams[0].partner;
    view.fighterName=ember::Catalog().fighterName(RoomTeams[0].point);
}

// A room of pairs (Snapshot::teams, docs/design/PAIR_TABLES.md): its first table `state`, the others empty; members 1 and
// 2 lead, 5 and 6 partner. This PC is member 5, the room's host: P1's partner where it sits, else standing.
enum class PairState { Empty, Half, Ready, Match };
void PairRoom(sf4e::ui::ShellView& view, PairState state) {
    using namespace sf4e;
    view.room.members.clear();
    TeamRoom(view);
    // Two tables: a room of four singles tables that became one of pairs (SetTeams halves them).
    view.room.tableCount = 2;
    view.room.host=view.room.localMember=5;
    for(auto& m:view.room.members)m.host=m.id==5;
    view.room.teams=room::Teams::Pairs;
    for(auto& table:view.room.tables){table.teams=room::Teams::Pairs;table.p1=table.p2=0;table.phase=room::TablePhase::Idle;table.score[0]=table.score[1]=0;
        table.ready[0]=table.ready[1]=false;}
    auto& t=view.room.tables[0];
    // Half: P1 and P2's partner, so each side has one open place.
    if(state==PairState::Half){t.p1=1;t.partners.member={0,6};}
    if(state==PairState::Ready||state==PairState::Match){t.p1=1;t.p2=2;t.partners.member={5,6};}
    if(state==PairState::Ready){t.phase=room::TablePhase::Ready;t.ready[0]=t.ready[1]=true;t.partners.ready={true,true};}
    if(state==PairState::Match){t.phase=room::TablePhase::Playing;t.score[0]=1;}
    for(auto& m:view.room.members){
        m.status=room::MemberStatus::Idle;m.table=-1;m.seat=-1;
        const int seat=room::SeatOfMember(t,m.id);
        if(seat<0)continue;
        m.table=0;m.seat=static_cast<std::int8_t>(seat);
        m.status=state==PairState::Match?room::MemberStatus::Playing:room::Seat(t,seat).ready?room::MemberStatus::Ready:room::MemberStatus::Seated;
    }
    view.localSlot=room::SeatOfMember(t,5);
    view.selectedPick=selection::Pick{};view.selectedPick.fighter=RoomTeams[4].point;view.selectedPick.ultra=RoomTeams[4].partner;
    view.fighterName=ember::Catalog().fighterName(RoomTeams[4].point);
}

// The parts on the shell's ground: the seat screen at each step, the Members rows, the post-match rows.
void DrawTeamParts(const sf4e::ui::ShellView& view, float s) {
    using namespace sf4e; using namespace sf4e::ui;
    const auto* vp=ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);ImGui::SetNextWindowSize(vp->Size);
    ImGui::Begin("Team seat parts",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoBackground);
    auto* d=ImGui::GetWindowDrawList();const auto& c=v2::Colors();
    d->AddRectFilled(vp->Pos,ImVec2(vp->Pos.x+vp->Size.x,vp->Pos.y+vp->Size.y),c.panel);
    selection::Pick teamPick;teamPick.fighter=0;teamPick.ultra=1;
    selection::Pick pointPick;pointPick.fighter=13;pointPick.ultra=-1;
    const ember::Lineup team=HeldLook(teamPick).lineup,pointOnly=HeldLook(pointPick).lineup;
    const ember::Lineup one=ember::OneFighter(2,0,0);
    float x=vp->Pos.x+24*s;const float top=vp->Pos.y+24*s;
    for(const float step:{table_card::Face,table_card::MediumSeat,table_card::RoomySeat,table_card::Cap-table_card::Head-table_card::Foot}){
        const float side=step*s;float y=top;
        v2::Text(d,ImVec2(x,y),side*2,std::to_string(static_cast<int>(step))+" px",13*s,c.muted);y+=20*s;
        const float pair=table_card::FacesWidth(side,2,s);
        for(const Facing facing:{Facing::Right,Facing::Left}){
            DrawSeatScreen(d,{ImVec2(x,y),ImVec2(x+pair,y+side)},team,FighterArt::Character,c.muted,-1,s,facing);
            y+=side+8*s;
        }
        DrawSeatScreen(d,{ImVec2(x,y),ImVec2(x+side,y+side)},one,FighterArt::Character,c.accent,-1,s,Facing::Right);
        y+=side+8*s;
        DrawSeatScreen(d,{ImVec2(x,y),ImVec2(x+pair,y+side)},pointOnly,FighterArt::Character,c.muted,-1,s,Facing::Right);
        x+=pair+24*s;
    }
    // Members rows: a team, a point whose partner is not shared, one fighter.
    float y=top;const float rowWidth=360*s;int row=0;
    for(const auto& lineup:{team,pointOnly,one}){
        MemberCardView card;card.label="player"+std::to_string(++row);card.status="Seated / Table 1";card.lineup=lineup;card.art=FighterArt::Character;
        const v2::Box place{ImVec2(x,y),ImVec2(x+rowWidth,y+50*s)};
        v2::RowGround(d,place,false,false);DrawMemberRow(card,place.min,place.max);
        y+=54*s;
    }
    // The post-match rows of the room's first pair.
    y+=16*s;
    const post_match_rows::Player players[]={{"pm-you",&view.room.members[0],true,true,false,"Rematch"},{"pm-opponent",&view.room.members[1],false,true,false,"Choosing"}};
    for(const auto& player:players){
        post_match_rows::DrawPlayer(view,d,{ImVec2(x,y),ImVec2(x+rowWidth+120*s,y+post_match_rows::RowHeight*s)},player,{});
        y+=(post_match_rows::RowHeight+8)*s;
    }
    ImGui::End();
}

// The shots, in their own sizes and frames; true when every one was drawn.
int ShootTeamSeats(Renderer& renderer, sf4e::ui::SelectionArt* art, const std::string& output) {
    using namespace sf4e; using namespace sf4e::ui;
    std::unique_ptr<SelectionArt> faces;
    if (const char* folder = std::getenv("SF4E_TEAM_FACES")) {
        const std::string root = folder;
        faces.reset(new SelectionArt(D3D9TextureUploader(renderer.device), L"", std::wstring(root.begin(), root.end())));
        art = faces.get(); SetMenuArt(art);
    }
    struct Size { int w, h; float dpi; };
    for (const Size size : {Size{1280, 720, 1}, Size{1600, 900, 1}, Size{1920, 1080, 1}}) {
        std::printf("Team seats %dx%d\n", size.w, size.h); std::fflush(stdout);
        renderer.Resize(size.w, size.h); ImGui::CreateContext();
        auto& io = ImGui::GetIO(); io.IniFilename = nullptr; io.DisplaySize = ImVec2(static_cast<float>(size.w), static_cast<float>(size.h)); io.DeltaTime = 1.f / 60;
        ApplyTheme(size.dpi); renderer.Init();
        ApplicationShell shell; ShellView view; bool open = true;
        view.controllerReady = view.canChangeController = view.canEditPreferences = view.canEditSelection = view.canOpenRoom = view.helperReady = true;
        view.controller = "Assigned controller"; view.preferences.displayName = "player1";
        TeamRoom(view);
        bool parts = false;
        // Enough frames for every picture the shot asks for to load, then the shot.
        const auto shoot = [&](const char* shot) {
            for (int i = 0; i < 40; ++i) {
                if (art) art->Pump();
                renderer.NewFrame(); ImGui::NewFrame();
                if (parts) DrawTeamParts(view, Scale());
                else shell.Draw(view, &open, [](ShellAction) { return true; }, [] {});
                CheckStacks(); ImGui::Render(); renderer.Draw();
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            if (!output.empty()) renderer.Capture(output + shot + "-" + std::to_string(size.w) + "x" + std::to_string(size.h) + ".bmp", size.w, size.h);
        };
        const auto page = [&](const char* screen, const char* shot) { shell.Navigation().Home(); shell.Navigation().Push(screen); shoot(shot); };
        page("room", "team-room");
        view.preferences.roomTableGrid = true; page("room", "team-room-grid"); view.preferences.roomTableGrid = false;
        page("room-members", "team-members");
        struct PairShot { PairState state; const char* shot; };
        for (const PairShot pair : {PairShot{PairState::Empty, "pair-empty"}, PairShot{PairState::Half, "pair-half"},
                                    PairShot{PairState::Ready, "pair-ready"}, PairShot{PairState::Match, "pair-match"}}) {
            PairRoom(view, pair.state); page("room", pair.shot);
        }
        view.preferences.roomTableGrid = true; page("room", "pair-match-grid"); view.preferences.roomTableGrid = false;
        page("room-admin", "pair-settings");
        view = ShellView();
        view.controllerReady = view.canChangeController = view.canEditPreferences = view.canEditSelection = view.canOpenRoom = view.helperReady = true;
        view.controller = "Assigned controller"; view.preferences.displayName = "player1";
        TeamRoom(view);
        // The parts at the size they all fit.
        if (size.w >= 1920) { parts = true; shoot("team-parts"); parts = false; }
        const auto frames = [&](int count) {
            for (int i = 0; i < count; ++i) {
                if (art) art->Pump();
                renderer.NewFrame(); ImGui::NewFrame();
                shell.Draw(view, &open, [](ShellAction) { return true; }, [] {});
                CheckStacks(); ImGui::Render(); renderer.Draw();
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        };
        const auto capture = [&](const std::string& shot) {
            if (!output.empty()) renderer.Capture(output + shot + "-" + std::to_string(size.w) + "x" + std::to_string(size.h) + ".bmp", size.w, size.h);
        };
        ShootArcadeUnits(shell, view, size.w, frames, capture);
        // The units' words in every translation, at the tightest size: team-arcade-<tag>.
        if (size.w == 1280) {
            for (int i = 1; i < static_cast<int>(loc::Locale::Count); ++i) {
                loc::SetActive(static_cast<loc::Locale>(i));
                if (ApplyTheme(size.dpi)) renderer.Invalidate();
                ArcadeUnitsRoom(view, false); shell.Navigation().Home(); shell.Navigation().Push("room"); frames(30);
                capture(std::string("team-arcade-") + loc::Tag(static_cast<loc::Locale>(i)));
            }
            loc::SetActive(loc::Locale{});
        }
        renderer.Shutdown(); ImGui::DestroyContext();
    }
    if (faces) SetMenuArt(nullptr);
    std::printf("Team seat shots drawn.\n");
    return 0;
}
}
