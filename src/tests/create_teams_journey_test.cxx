// Create's Teams row, built twice: CreateTeams under SF4's catalog, which plays no pairs, so Create has no Teams row
// and every room it opens plays singles; CreateTeamsOn under a catalog that plays them (team_seat_catalog.cxx, as
// SFxT's does), where Create offers 1v1 and 2v2 beside the room's type.
//
//   - Create opens on 1v1; 2v2 is carried by Create room (HostRoom's charter) and kept with the room defaults, so
//     Create opens on 2v2 again after, until 1v1 is chosen. Only 2v2 has the Pair play row (Tag, or Scramble), whose
//     choice the room's table rules carry: choosing 2v2 starts it at Tag, a Scramble chosen after is kept, and
//     choosing 1v1 sets it back to Scramble.
//   - Tag is a rule of a table of pairs (ember::PlayableRules): never at a table of singles, nowhere in a game that
//     plays no pairs; a room opened singles from defaults that keep Tag plays Scramble.
//   - Table options at a table of pairs: the host steps Pair play and Apply rules sends it; a guest reads it; a table
//     of singles has no Pair play row.
//   - 2v2 needs a Classic room, public or private: choosing it from a public King of the hill room makes the room
//     Classic and keeps it public, and the row's words say so and that its games are not ranked; another type after
//     shows 1v1, and the room opens singles.
//   - A room of 2v2 has at most half the tables: the Tables row stops there and Create room asks for no more.
#include "shell_journey_support.hxx"
#include "../common/GameCatalog.hxx"
#include "../common/Localization.hxx"
#include "../session/RoomModel.hxx"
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
 Check(teams->detail.find(loc::T("room.teams.classic"))!=std::string::npos,"Teams did not say a 2v2 room is Classic");
 Check(teams->detail.find(loc::T("rules.teams.unrated"))!=std::string::npos,"Teams did not say a 2v2 game is not ranked");
 c.Step("teams",MenuInput::Right);
 Check(c.Row("teams")->value==loc::T("rules.teams.pairs"),"Teams did not turn to 2v2");
 const auto charter=c.Host();
 Check(charter.teams==room::Teams::Pairs&&charter.type==room::RoomType::Classic,"Create room did not ask for a Classic room of pairs");
 Check(charter.tableCount<=room::TableLimitFor(room::Teams::Pairs),"Create room asked for more tables than a room of pairs has");
 c.Open();
 Check(c.Row("teams")->value==loc::T("rules.teams.pairs"),"2v2 was not kept when Create opened again");
 const auto* play=c.Row("pair-play");
 Check(play&&play->value==loc::T("rules.pair_play.tag"),"A room of pairs did not offer Pair play at Tag");
 // Scramble, chosen, is the room defaults' until 1v1.
 c.Step("pair-play",MenuInput::Left);
 Check(c.Row("pair-play")->value==loc::T("rules.pair_play.scramble"),"Pair play did not turn to Scramble");
 c.Host();
 Check(std::get<commands::HostRoom>(c.h.actions.back()).preferences.tableRules.pairPlay==room::PairPlay::Scramble,"Create room's tables did not play Scramble");
 c.Open();
 Check(c.Row("pair-play")&&c.Row("pair-play")->value==loc::T("rules.pair_play.scramble"),"A chosen Scramble was not kept");
 c.Step("teams",MenuInput::Right);
 Check(c.Row("pair-play")->value==loc::T("rules.pair_play.scramble"),"2v2 chosen again moved a chosen Scramble");
 c.Step("teams",MenuInput::Left);
 Check(c.Row("teams")->value==loc::T("rules.teams.singles")&&!c.Row("pair-play"),"1v1 still offered Pair play");
 Check(c.Host().teams==room::Teams::Singles,"A room created on 1v1 asked for pairs");
 Check(std::get<commands::HostRoom>(c.h.actions.back()).preferences.tableRules.pairPlay==room::PairPlay::Scramble,"1v1 kept Tag in the room defaults");
 c.Open();
 Check(c.Row("teams")->value==loc::T("rules.teams.singles"),"1v1 was not kept when Create opened again");
 c.Step("teams",MenuInput::Right);
 Check(c.Row("pair-play")&&c.Row("pair-play")->value==loc::T("rules.pair_play.tag"),"2v2 after 1v1 did not start at Tag");
}

void TagOnlyAtATableOfPairs() {
 room::Rules tag;tag.pairPlay=room::PairPlay::Tag;tag.roundCount=5;
 Check(!ember::PlayableRules(tag,room::Teams::Singles),"A table of singles took Tag");
 Check(ember::PlayableRules(tag,room::Teams::Pairs)==pairs,"Tag at a table of pairs did not follow whether the game plays pairs");
 Check(room::RulesAt(tag,room::Teams::Pairs)==tag&&ember::PlayableRules(room::RulesAt(tag,room::Teams::Singles),room::Teams::Singles),"RulesAt did not make Tag a rule of pairs only");
 room::Charter asked;asked.teams=room::Teams::Pairs;
 const room::RoomAuthority made("Pairs",16,1,tag,asked);
 const room::Table& table=made.SnapshotView().tables[0];
 Check(table.teams==(pairs?room::Teams::Pairs:room::Teams::Singles)&&table.rules.roundCount==5&&
  table.rules.pairPlay==(pairs?room::PairPlay::Tag:room::PairPlay::Scramble),"A room opened from Tag defaults did not play them as its tables can");
}

// The host (this PC, member 1) of a joined room of pairs, at its first table's page.
struct PairTable {
 Harness h;
 std::vector<MenuEntry> rows;
 PairTable(){
  JoinedRoom(h,31);h.view.session.generation.room=1;h.view.session.control=netplay::Health::Healthy;
  h.view.room.host=1;h.view.room.revision=3;h.view.room.teams=room::Teams::Pairs;
  for(const std::uint64_t id:{1u,2u}){room::Member m;m.id=id;m.name="player"+std::to_string(id);h.view.room.members.push_back(m);}
  for(auto& t:h.view.room.tables){t.teams=room::Teams::Pairs;t.revision=7;}
  h.Frame();SetMenuEntriesProbe([this](const std::vector<MenuEntry>& shown){rows=shown;});h.Screen("room-table");
 }
 ~PairTable(){SetMenuEntriesProbe({});}
 const MenuEntry* Row(const char* id) const {
  const auto found=std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& r){return r.id==id;});
  return found==rows.end()?nullptr:&*found;
 }
};

void TableOptionsPairPlay() {
 PairTable p;
 const auto* play=p.Row("pair-play");
 Check(play&&play->enabled&&play->value==loc::T("rules.pair_play.scramble"),"The host's Table options at a table of pairs did not offer Pair play");
 p.h.FocusOn("pair-play");p.h.Press(MenuInput::Right);
 Check(p.Row("pair-play")->value==loc::T("rules.pair_play.tag")&&p.Row("apply-rules"),"Pair play did not step to Tag waiting for Apply rules");
 const auto before=p.h.actions.size();
 p.h.Choose("apply-rules");
 Check(p.h.actions.size()==before+1&&Is<commands::RoomAction>(p.h.actions.back()),"Apply rules sent nothing");
 const auto& sent=std::get<commands::RoomAction>(p.h.actions.back()).roomAction;
 Check(sent.kind==room::ActionKind::SetRules&&sent.rules.pairPlay==room::PairPlay::Tag,"Apply rules did not send Tag");
 auto& table=p.h.view.room.tables[0];
 table.rules=sent.rules;++table.revision;
 // A guest reads the table's pair play.
 p.h.view.room.host=2;p.h.Frame();
 Check(p.Row("pair-play")&&!p.Row("pair-play")->enabled&&p.Row("pair-play")->value==loc::T("rules.pair_play.tag"),"A guest did not read the table's Tag");
 // A table of singles has none.
 p.h.view.room.host=1;p.h.view.room.teams=room::Teams::Singles;
 for(auto& t:p.h.view.room.tables){t.teams=room::Teams::Singles;t.rules.pairPlay=room::PairPlay::Scramble;++t.revision;}
 p.h.Frame();
 Check(!p.Row("pair-play")&&p.Row("rounds"),"A table of singles offered Pair play");
}

void PrivateLineups() {
 Create c;
 c.Step("teams",MenuInput::Right);
 c.Step("pair-play",MenuInput::Right);
 Check(c.Row("pair-play")->value==loc::T("rules.pair_play.duo"),"Tag did not step to a 2v1");
 c.Step("pair-play",MenuInput::Right);
 Check(c.Row("pair-play")->value==loc::T("rules.pair_play.training"),"A private table could not choose co-op training");
 c.Step("visibility",MenuInput::Right);
 c.Step("pair-play",MenuInput::Right);
 Check(c.Row("pair-play")->value==loc::T("rules.pair_play.tag"),"Public settings offered a private layout");
 c.Step("visibility",MenuInput::Left);
 Check(c.Host().teams==room::Teams::Pairs,"Co-op training did not open a team room");
 Check(std::get<commands::HostRoom>(c.h.actions.back()).preferences.tableRules.pairPlay==room::PairPlay::CoopTraining,"Private training choice was lost");
}

void TwoOnTwoMakesClassic() {
 Create c;
 c.Step("room-type",MenuInput::Right,2);
 c.Step("visibility",MenuInput::Right);
 Check(c.Row("room-type")->value==loc::T("room.type.king")&&c.Row("visibility")->value==loc::T("public.visibility.public"),"Create did not step to a public King of the hill room");
 Check(c.Row("teams")&&c.Row("teams")->value==loc::T("rules.teams.singles"),"A public King of the hill room did not show Teams at 1v1");
 Check(c.Row("teams")->detail.find(loc::T("room.teams.makes_classic"))!=std::string::npos,"Teams did not say choosing 2v2 makes the room Classic");
 c.Step("teams",MenuInput::Right);
 Check(c.Row("teams")->value==loc::T("rules.teams.pairs")&&c.Row("room-type")->value==loc::T("room.type.classic")&&
  c.Row("visibility")->value==loc::T("public.visibility.public"),"2v2 did not make a public room Classic and keep it public");
 // A public room's pair play starts at Tag too (the public room defaults switch with Teams).
 Check(c.Row("pair-play")&&c.Row("pair-play")->value==loc::T("rules.pair_play.tag"),"A public room of pairs did not start at Tag");
 // Another type after it: 1v1, and the room opens singles.
 c.Step("visibility",MenuInput::Left);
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
   TagOnlyAtATableOfPairs();
  if(!pairs)NoRowWithoutPairs();
  else{ChooseTwoOnTwo();PrivateLineups();TwoOnTwoMakesClassic();TablesStopAtTheLimit();TableOptionsPairPlay();}
  std::cout<<"Create teams ("<<(pairs?"pairs":"singles only")<<") passed.\n";
  return 0;
 } catch (const std::exception& e) {
  std::cerr<<e.what()<<'\n';
  return 1;
 }
}
