// Create's Teams row, built twice: CreateTeams under SF4's catalog, which plays no pairs, so Create has no Teams row
// and every room it opens plays singles; CreateTeamsOn under a catalog that plays them (team_seat_catalog.cxx, as
// SFxT's does), where Create offers 1v1 and 2v2 beside the room's type.
//
//   - Create opens on 1v1; 2v2 is carried by Create room (HostRoom's charter) and kept with the room defaults, so
//     Create opens on 2v2 again after, until 1v1 is chosen. Only 2v2 has the Pair play row (Scramble, or Tag), whose
//     choice the room's table rules carry.
//   - 2v2 needs a private Classic room: choosing it from King of the hill and Public makes the room Classic and
//     Private, and the row's words say so; another type or Public after shows 1v1, and the room opens singles.
//   - A room of 2v2 has at most half the tables: the Tables row stops there and Create room asks for no more.
#include "shell_journey_support.hxx"
#include "../common/GameCatalog.hxx"
#include "../common/Localization.hxx"
#include <vector>

namespace {
using namespace sf4e;
const bool pairs=static_cast<bool>(ember::Catalog().validPair);

struct Create {
 Harness h;
 std::vector<MenuEntry> rows;
 Create(){h.Frame();SetMenuEntriesProbe([this](const std::vector<MenuEntry>& shown){rows=shown;});Open();}
 ~Create(){SetMenuEntriesProbe({});}
 void Open(){h.Screen("online");h.Choose("create");}
 const MenuEntry* Row(const char* id) const {
  const auto found=std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& r){return r.id==id;});
  return found==rows.end()?nullptr:&*found;
 }
 void Step(const char* id,unsigned button,int times=1){h.FocusOn(id);for(int i=0;i<times;++i)h.Press(button);}
 // Create room's charter.
 room::Charter Host(){h.Choose("host");Check(!h.actions.empty()&&Is<commands::HostRoom>(h.actions.back()),"Create room sent no HostRoom");return std::get<commands::HostRoom>(h.actions.back()).charter;}
};

void NoRowWithoutPairs() {
 Create c;
 Check(!c.Row("teams"),"Create offered Teams in a game that plays no pairs");
 Check(c.Host().teams==room::Teams::Singles,"A game without pairs opened a room of pairs");
}

void ChooseTwoOnTwo() {
 Create c;
 const auto* teams=c.Row("teams");
 Check(teams&&teams->value==loc::T("rules.teams.singles"),"Create did not open on 1v1");
 // Right under Room type, in the Room panel.
 Check(teams==c.Row("room-type")+1,"Teams is not right under Room type");
 Check(teams->detail.find(loc::T("room.teams.private_classic"))!=std::string::npos,"Teams did not say a 2v2 room is private and Classic");
 c.Step("teams",MenuInput::Right);
 Check(c.Row("teams")->value==loc::T("rules.teams.pairs"),"Teams did not turn to 2v2");
 const auto charter=c.Host();
 Check(charter.teams==room::Teams::Pairs&&charter.type==room::RoomType::Classic,"Create room did not ask for a Classic room of pairs");
 Check(charter.tableCount<=room::TableLimitFor(room::Teams::Pairs),"Create room asked for more tables than a room of pairs has");
 c.Open();
 Check(c.Row("teams")->value==loc::T("rules.teams.pairs"),"2v2 was not kept when Create opened again");
 const auto* play=c.Row("pair-play");
 Check(play&&play->value==loc::T("rules.pair_play.scramble"),"A room of pairs did not offer Pair play at Scramble");
 c.Step("pair-play",MenuInput::Right);
 Check(c.Row("pair-play")->value==loc::T("rules.pair_play.tag"),"Pair play did not turn to Tag");
 c.Host();
 Check(std::get<commands::HostRoom>(c.h.actions.back()).preferences.tableRules.pairPlay==room::PairPlay::Tag,"Create room's tables did not play Tag");
 c.Open();
 c.Step("teams",MenuInput::Left);
 Check(c.Row("teams")->value==loc::T("rules.teams.singles")&&!c.Row("pair-play"),"1v1 still offered Pair play");
 Check(c.Host().teams==room::Teams::Singles,"A room created on 1v1 asked for pairs");
 c.Open();
 Check(c.Row("teams")->value==loc::T("rules.teams.singles"),"1v1 was not kept when Create opened again");
}

void TwoOnTwoMakesPrivateClassic() {
 Create c;
 c.Step("room-type",MenuInput::Right,2);
 c.Step("visibility",MenuInput::Right);
 Check(c.Row("room-type")->value==loc::T("room.type.king")&&c.Row("visibility")->value==loc::T("public.visibility.public"),"Create did not step to a public King of the hill room");
 Check(c.Row("teams")&&c.Row("teams")->value==loc::T("rules.teams.singles"),"A public King of the hill room did not show Teams at 1v1");
 Check(c.Row("teams")->detail.find(loc::T("room.teams.makes_private_classic"))!=std::string::npos,"Teams did not say choosing 2v2 makes the room private and Classic");
 c.Step("teams",MenuInput::Right);
 Check(c.Row("teams")->value==loc::T("rules.teams.pairs")&&c.Row("room-type")->value==loc::T("room.type.classic")&&
  c.Row("visibility")->value==loc::T("public.visibility.private"),"2v2 did not make the room private and Classic");
 // Another type after it: 1v1, and the room opens singles.
 c.Step("room-type",MenuInput::Right);
 Check(c.Row("teams")->value==loc::T("rules.teams.singles"),"An Arcade room still showed 2v2");
 const auto arcade=c.Host();
 Check(arcade.teams==room::Teams::Singles&&arcade.type==room::RoomType::Arcade,"An Arcade room asked for pairs");
}

void TablesStopAtTheLimit() {
 Create c;
 c.Step("teams",MenuInput::Right);
 c.Step("tables",MenuInput::Right,static_cast<int>(room::TableCount));
 const std::string limit=std::to_string(room::TableLimitFor(room::Teams::Pairs));
 Check(c.Row("tables")->value==limit,"The Tables row of a room of pairs went past its limit");
 c.Step("tables",MenuInput::Left);
 Check(c.Row("tables")->value==std::to_string(room::TableLimitFor(room::Teams::Pairs)-1),"A step down from the limit went unseen");
 c.Step("tables",MenuInput::Right);
 Check(c.Host().tableCount==room::TableLimitFor(room::Teams::Pairs),"Create room asked for other tables than the row showed");
}
}

int main() {
 try {
  if(!pairs)NoRowWithoutPairs();
  else{ChooseTwoOnTwo();TwoOnTwoMakesPrivateClassic();TablesStopAtTheLimit();}
  std::cout<<"Create teams ("<<(pairs?"pairs":"singles only")<<") passed.\n";
  return 0;
 } catch (const std::exception& e) {
  std::cerr<<e.what()<<'\n';
  return 1;
 }
}
