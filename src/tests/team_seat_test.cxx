// A pick's lineup on screen (docs/design/TEAM_SEAT.md), built twice: TeamSeat under SF4's catalog, whose pick is one
// fighter, where every seat, row and caption is as it was; TeamSeatOn under a catalog whose pick is a team
// (team_seat_catalog.cxx) and a product whose room faces are picks (product_rules_product.cxx), where each shows the
// partner too: two equal faces side by side, the point outermost on each seat, and named lead first.
#include "shell_journey_support.hxx"
#include "../ui/Lineup.hxx"
#include "../ui/MenuProbes.hxx"
#include "../ui/PostMatchRows.hxx"
#include "../ui/RoomControls.hxx"
#include "../ui/RoomPanelBoard.hxx"
#include "../ui/SelectionLabels.hxx"
#include <cmath>
#include <vector>

namespace {
using namespace sf4e;

const bool teams=ember::Catalog().lineup!=nullptr;
// Ryu with Ken for this PC, Chun-Li with Guile for the peer (SF4's ids).
constexpr int Ryu=0,Ken=1,ChunLi=2,Guile=5;
std::string Name(int fighter){return ember::Catalog().fighterName(fighter);}

struct Drawn { FighterPicture picture; v2::Box box; };
std::vector<Drawn> Pictures(const std::function<void()>& frame) {
 std::vector<Drawn> drawn;
 SetPortraitProbe([&](const FighterPicture& picture,ImVec2 min,ImVec2 max){drawn.push_back({picture,{min,max}});});
 frame();SetPortraitProbe({});
 return drawn;
}
const Drawn* Of(const std::vector<Drawn>& drawn,int fighter) {
 for(const auto& one:drawn)if(one.picture.fighter==fighter)return &one;
 return nullptr;
}
bool Near(float a,float b){return std::fabs(a-b)<=.5f;}
bool Inside(const v2::Box& in,const v2::Box& out,float slack){
 return in.min.x>=out.min.x-slack&&in.max.x<=out.max.x+slack&&in.min.y>=out.min.y-slack&&in.max.y<=out.max.y+slack;
}
// The pictures drawn inside the window whose name has `fragment` (the board's tables, say), drawn this frame.
std::vector<Drawn> In(const std::vector<Drawn>& drawn,const char* fragment) {
 for(const auto* window:GImGui->Windows)
  if(window->Active&&std::string(window->Name).find(fragment)!=std::string::npos){
   const v2::Box area{window->Pos,ImVec2(window->Pos.x+window->Size.x,window->Pos.y+window->Size.y)};
   std::vector<Drawn> in;
   for(const auto& one:drawn)if(Inside(one.box,area,0))in.push_back(one);
   return in;
  }
 throw std::runtime_error(std::string("No window ")+fragment+" was drawn");
}
// The first picture of `fighter` level with `other` (the same top and size), if any: its pair.
const Drawn* Beside(const std::vector<Drawn>& drawn,int fighter,const Drawn& other) {
 for(const auto& one:drawn)
  if(one.picture.fighter==fighter&&Near(one.box.min.y,other.box.min.y)&&Near(one.box.H(),other.box.H())&&Near(one.box.W(),other.box.W()))return &one;
 return nullptr;
}
bool Apart(const Drawn& a,const Drawn& b){return a.box.max.x<=b.box.min.x+.5f||b.box.max.x<=a.box.min.x+.5f;}

// A lineup's squares: one fills its picture; two are equal, FaceBetween apart, the lead where the seat starts.
void FaceSquares() {
 namespace c=table_card;
 const auto box=[](float x0,float y0,float x1,float y1){return v2::Box{ImVec2(x0,y0),ImVec2(x1,y1)};};
 const auto same=[](const v2::Box& a,const v2::Box& b){return Near(a.min.x,b.min.x)&&Near(a.min.y,b.min.y)&&Near(a.max.x,b.max.x)&&Near(a.max.y,b.max.y);};
 Check(c::FacesWidth(48,1,1)==48&&c::FacesWidth(48,2,1)==102&&c::FacesWidth(48,2,1.5f)==105,"A lineup's picture is not its faces and the gap between them");
 const v2::Box one=box(10,20,58,68),pair=box(10,20,112,68);
 Check(same(FaceSquare(one,0,1,Facing::Left,1),one),"A lineup of one is not its whole picture");
 Check(same(FaceSquare(pair,0,2,Facing::Right,1),box(10,20,58,68))&&same(FaceSquare(pair,1,2,Facing::Right,1),box(64,20,112,68)),"Facing right, the point is not first from the left");
 Check(same(FaceSquare(pair,0,2,Facing::Left,1),box(64,20,112,68))&&same(FaceSquare(pair,1,2,Facing::Left,1),box(10,20,58,68)),"Facing left, the point is not outermost on the right");
 Check(c::VersusLeastFor(1)==c::VersusLeast&&c::VersusLeastFor(2)==c::VersusLeast+2*(c::Face+c::FaceBetween),"A team's least versus card is not one more face and gap each side");
 // A versus card of teams lays each seat's pair out at its outer end, the faces as tall as one seat's would be.
 TableCardInput in;in.card={0,0,800,140};in.lead=120;
 const auto shape=ShapeTableCards(800,1,false,1,2);
 Check(shape.versus&&shape.faces==2,"A card wide enough for two teams is not a versus card");
 const auto at=LayOutTableCard(shape,in);
 const float face=at.faces[0].y1-at.faces[0].y0;
 Check(Near(at.faces[0].x1-at.faces[0].x0,c::FacesWidth(face,2,1))&&Near(at.faces[1].x1,800-c::Pad)&&Near(at.faces[0].x0,c::Pad),"A team's pair does not stand at the seat's outer end");
 Check(ShapeTableCards(c::VersusLeastFor(2),1,false,1,2).versus&&!ShapeTableCards(c::VersusLeastFor(2)-1,1,false,1,2).versus,"The least versus card for teams is not where a card stops being one");
}

// A member as the room shares their pick (Member::fighter and the fields after it).
room::Member Shared(int fighter,int costume,int color,int ultra){
 room::Member m;m.fighter=fighter;m.costume=costume;m.color=color;m.ultra=ultra;return m;
}

// What a seat shows of a pick: a team once shared, else the one fighter that stands for them.
void Lineups() {
 const auto main=StandIn(8).lineup;
 Check(main.size==1&&main.fighters[0].fighter==8&&main.fighters[0].costume==0&&main.fighters[0].color==0,"An unpicked seat's fighter is not its one fighter in the original outfit");
 Check(!SharedLook(Shared(-1,-1,-1,-1)).picked&&SharedLook(Shared(-1,-1,-1,-1)).lineup.size==1,"A member who shared no fighter showed a pick");
 const auto picked=SharedLook(Shared(Ryu,1,2,Ken)).lineup;
 Check(picked.fighters[0].fighter==Ryu&&picked.fighters[0].costume==1&&picked.fighters[0].color==2,"A pick's lead is not its fighter in its costume and colour");
 Check(picked.size==(teams?2:1),teams?"A team's seat did not show two fighters":"A one-fighter pick showed more than its fighter");
 Check(SharedLook(Shared(Ryu,-1,-1,-1)).lineup.fighters[0].costume==0,"A costume not shared was not read as the original");
 Check(NamesUltra(picked)!=teams,teams?"A team's words name an Ultra beside its partner":"A one-fighter pick's words lost its Ultra");
 if(!teams)return;
 Check(picked.fighters[1].fighter==Ken,"A team's partner is not the fighter its pick names");
 const auto pointOnly=SharedLook(Shared(Ryu,1,2,-1)).lineup;
 Check(pointOnly.size==2&&pointOnly.fighters[1].fighter==-1,"A seat with only its point shared lost its partner's place, or drew a fighter there");
 // This PC's own pick is held whole: its partner's look is the pick's.
 selection::Pick own;own.fighter=Ryu;own.ultra=Ken;own.personalAction=2;own.winQuote=7;
 const auto held=HeldLook(own).lineup;
 Check(held.fighters[1].fighter==Ken&&held.fighters[1].costume==2&&held.fighters[1].color==7,"This PC's own partner was not shown in its own costume and colour");
}

// The words: a team by both names, lead first, with the lead's costume; brief, the names alone.
void Captions() {
 selection::Pick pick;pick.fighter=Ryu;pick.costume=1;pick.color=2;pick.ultra=Ken;
 const SeatLook look=SharedLook(Shared(Ryu,1,2,Ken));
 const std::string costume=ShortCostumeLabel(pick);
 if(!teams){
  Check(SeatCaption(look)==loc::Tf("room.seat_look",Name(Ryu),costume,UltraLabel(Ken)),"A one-fighter pick's caption changed");
  Check(LineupName(look.lineup)==Name(Ryu),"A one-fighter pick is not named by its fighter");
  return;
 }
 const std::string team=loc::Tf("room.lineup_names",Name(Ryu),Name(Ken));
 Check(team==Name(Ryu)+" & "+Name(Ken),"room.lineup_names is not \"{0} & {1}\" in English");
 Check(LineupName(look.lineup)==team,"A team is not named lead first");
 Check(SeatCaption(look)==team+" \xC2\xB7 "+costume,"A team's caption is not its names and its lead's costume");
 Check(SeatCaption(look,true)==team,"A team's brief caption is not its names alone");
 SeatLook random=look;random.random=true;
 Check(SeatCaption(random).rfind(loc::Tf("selection.random_fighter",team),0)==0,"A Random point's caption does not say Random before the team");
 Check(SeatCaption(SharedLook(Shared(Ryu,1,2,-1)))==Name(Ryu),"A seat with only its point shared is not named by its point");
}

// A joined Classic room, this PC (member 1) and a peer (member 2) at table 0, each with a pick.
void SeatedTeams(Harness& h) {
 JoinedRoom(h,31);h.view.session.generation.room=1;h.view.session.control=netplay::Health::Healthy;
 h.view.room.host=1;h.view.room.revision=3;
 // Mains no pick names, so a main drawn (SF4 Ember's rows) is never taken for a fighter of a team.
 h.view.preferences.mainFighter=8;
 room::Member local;local.id=1;local.name="player1";local.table=0;local.seat=0;h.view.room.members.push_back(local);
 room::Member peer;peer.id=2;peer.name="player2";peer.table=0;peer.seat=1;peer.mainFighter=9;
 peer.fighter=ChunLi;peer.costume=0;peer.color=3;peer.ultra=Guile;h.view.room.members.push_back(peer);
 auto& t=h.view.room.tables[0];t.p1=1;t.p2=2;t.revision=7;t.phase=room::TablePhase::Waiting;
 h.view.selectedPick=selection::Pick{};h.view.selectedPick.fighter=Ryu;h.view.selectedPick.costume=1;h.view.selectedPick.ultra=Ken;
}

// The seats: a team's two fighters on equal screens side by side, the point outermost: the left seat [point][partner],
// the right seat [partner][point], so both partners meet the score.
void Seats() {
 Harness h;SeatedTeams(h);h.Screen("room");
 const auto drawn=In(Pictures([&]{h.Frame();}),"Room tables");
 const auto* ryu=Of(drawn,Ryu);const auto* chunLi=Of(drawn,ChunLi);
 Check(ryu&&chunLi,"A seat did not draw its lead");
 const auto* ken=Of(drawn,Ken);const auto* guile=Of(drawn,Guile);
 if(!teams){Check(!ken&&!guile&&drawn.size()==2,"A one-fighter pick's seat drew more than its fighter");return;}
 Check(ken&&guile&&drawn.size()==4,"A team's seat did not draw its partner");
 Check(Beside(drawn,Ken,*ryu)&&Beside(drawn,Guile,*chunLi)&&Apart(*ken,*ryu)&&Apart(*guile,*chunLi),"A team's faces are not equal and side by side");
 Check(ryu->box.max.x<=ken->box.min.x,"The left seat's point is not outermost");
 Check(guile->box.max.x<=chunLi->box.min.x,"The right seat's point is not outermost (mirrored)");
}

// The Members rows: a team's two faces at the row's height, side by side, the point first.
void Rows() {
 Harness h;SeatedTeams(h);h.Screen("room-members");
 const auto drawn=Pictures([&]{h.Frame();});
 const bool picks=ember::Product().branding.roomFacesArePicks;
 const auto* ken=Of(drawn,Ken);const auto* guile=Of(drawn,Guile);
 if(!teams||!picks){
  Check(!ken&&!guile,"A row drew a partner where the room shows no team");
  return;
 }
 Check(ken&&guile,"A Members row did not draw its team");
 // The page's card may show the same fighters elsewhere: some point and partner of a row stand so.
 const auto paired=[&](int point,int partner){
  for(const auto& p:drawn)if(p.picture.fighter==partner)for(const auto& q:drawn)
   if(q.picture.fighter==point&&Near(p.box.min.y,q.box.min.y)&&Near(p.box.W(),q.box.W())&&Near(p.box.min.x-q.box.max.x,table_card::FaceBetween*Scale()))return true;
  return false;
 };
 Check(paired(Ryu,Ken)&&paired(ChunLi,Guile),"A row's partner is not an equal face right of its point, FaceBetween apart");
}

// The post-match rows: the fighters each played, a team side by side.
void PostMatch() {
 Harness h;SeatedTeams(h);h.Frame();
 const post_match_rows::Player player{"pm-opponent",&h.view.room.members[1],false,true,false,"Choosing"};
 const auto drawn=Pictures([&]{
  h.imgui.Use();ImGui::NewFrame();ImGui::Begin("post-match rows");
  post_match_rows::DrawPlayer(h.view,ImGui::GetWindowDrawList(),{ImVec2(0,0),ImVec2(600,post_match_rows::RowHeight)},player,{});
  ImGui::End();ImGui::Render();
 });
 const auto* lead=Of(drawn,ChunLi);
 Check(lead!=nullptr,"A post-match row did not draw the fighter played");
 const auto* partner=Of(drawn,Guile);
 Check(teams==(partner!=nullptr),teams?"A post-match row did not draw the team's partner":"A post-match row drew a partner for a one-fighter pick");
 if(partner)Check(Near(partner->box.W(),lead->box.W())&&Near(partner->box.min.y,lead->box.min.y)&&Near(partner->box.min.x-lead->box.max.x,table_card::FaceBetween),
  "A post-match row's partner is not a face of its own beside the one played");
}

// The Ready line names the opponent's whole pick.
void ReadyLine() {
 Harness h;SeatedTeams(h);h.view.fighterName=Name(Ryu);
 const std::string line=room_controls::ReadyWithText(h.view,h.view.room.tables[0],0);
 const std::string opponent=teams?loc::Tf("room.lineup_names",Name(ChunLi),Name(Guile)):Name(ChunLi);
 Check(line.find(opponent)!=std::string::npos,teams?"The Ready line did not name the opponent's team":"The Ready line's opponent changed");
}
}

int main() {
 try {
  FaceSquares();
  Lineups();
  Captions();
  Seats();
  Rows();
  PostMatch();
  ReadyLine();
  std::cout<<"Team seat ("<<(teams?"teams":"one fighter")<<") passed.\n";
  return 0;
 } catch (const std::exception& e) {
  std::cerr<<e.what()<<'\n';
  return 1;
 }
}
