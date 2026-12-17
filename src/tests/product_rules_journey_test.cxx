// The shell's product rules (Branding::roomFacesArePicks and with it
// ember::UnsetMain, answersFromInput, postMatchConfirmOnly, rankingClasses), built twice: ProductRules under SF4 Ember's identity, where
// they are off and the shell is as it was, and ProductRulesOn under a product
// that turns them on (product_rules_product.cxx). Each run checks the
// behaviour its product's rules ask for.
#include "shell_journey_support.hxx"
#include "../common/ProductIdentity.hxx"
#include "../ui/MenuProbes.hxx"
#include "../ui/NameMarks.hxx"
#include "../ui/RoomPanelBoard.hxx"
#include <map>
#include <vector>

namespace {
using namespace sf4e;

// A joined Classic room, member 1 (this PC) and member 2 seated at table 0.
void SeatedPair(Harness& h,std::uint64_t epoch) {
 JoinedRoom(h,epoch);h.view.session.generation.room=1;h.view.session.control=netplay::Health::Healthy;
 h.view.room.host=1;h.view.room.revision=3;
 room::Member local;local.id=1;local.name="Local";local.table=0;local.seat=0;h.view.room.members.push_back(local);
 room::Member peer;peer.id=2;peer.name="Peer";peer.table=0;peer.seat=1;h.view.room.members.push_back(peer);
 auto& t=h.view.room.tables[0];t.p1=1;t.p2=2;t.revision=7;t.matchGeneration=5;t.phase=room::TablePhase::Waiting;
}
// The post-match prompt's Rematch row as the menu last drew it (empty: no such row).
std::string AgainDetail(const std::vector<MenuEntry>& rows) {
 for(const auto& row:rows)if(row.id=="again")return row.detail;
 return {};
}
std::vector<FighterPicture> Drawn(Harness& h) {
 std::vector<FighterPicture> drawn;SetPortraitProbe([&](const FighterPicture& picture,ImVec2,ImVec2){drawn.push_back(picture);});
 h.Frame();SetPortraitProbe({});
 return drawn;
}
std::vector<int> Fighters(const std::vector<FighterPicture>& drawn) {
 std::vector<int> fighters;for(const auto& picture:drawn)fighters.push_back(picture.fighter);return fighters;
}

// The Members rows and the seats. Off, the rows show each member's main and
// an unpicked seat the main; on, both show the pick shared, else no fighter.
// This PC always holds a pick of its own (a default Pick is fighter 0), which
// its own row shows as its seat does; only the peer is unpicked here.
void RoomFaces() {
 const bool picks=ember::Product().branding.roomFacesArePicks;
 Harness h;SeatedPair(h,21);
 h.view.preferences.mainFighter=8;h.view.room.members[1].mainFighter=9;
 h.view.selectedPick=selection::Pick{};h.view.room.members[1].fighter=-1;
 h.Frame();h.Screen("room-members");
 {const auto faces=Fighters(Drawn(h));std::string drawn;for(int f:faces)drawn+=std::to_string(f)+" ";
 Check(faces==(picks?std::vector<int>{0,-1}:std::vector<int>{8,9}),
  (std::string(picks?"With picks only, an unpicked member's row drew a fighter: ":"An unpicked member's row did not show their main: ")+drawn).c_str());}
 h.Screen("room");
 {const auto seats=Fighters(Drawn(h));
  const auto has=[&](int fighter){return std::find(seats.begin(),seats.end(),fighter)!=seats.end();};
  Check(picks?(!has(8)&&!has(9)&&has(-1)):(has(8)&&has(9)),picks?"With picks only, an unpicked seat drew a main":"An unpicked seat did not show the main");}
 Check(SeatCaption(FaceOf(h.view,h.view.room.members[1],FacePlace::Seat))==loc::T("room.fighter_not_shared"),"An unpicked seat was not captioned as not shared");
 // Both pick: this PC's own pick before Ready shares it, the peer's as the room has it.
 h.view.selectedPick.fighter=0;h.view.selectedPick.costume=1;h.view.selectedPick.color=3;
 h.view.room.members[1].fighter=2;h.view.room.members[1].costume=2;h.view.room.members[1].color=4;
 h.Screen("room-members");
 const auto rows=Drawn(h);
 Check(Fighters(rows)==(picks?std::vector<int>{0,2}:std::vector<int>{8,9}),
  picks?"With picks only, the Members rows did not show the picks":"The Members rows did not keep each member's main over their pick");
 if(picks)Check(rows[0].costume==1&&rows[0].color==3&&rows[1].costume==2&&rows[1].color==4,"A Members row did not show the pick's costume and colour");
 else Check(rows[0].costume==0&&rows[0].color==0&&rows[1].costume==0&&rows[1].color==0,"A main's row was not drawn in the original outfit");
 h.Screen("room");
 {const auto seats=Fighters(Drawn(h));
  Check(std::find(seats.begin(),seats.end(),0)!=seats.end()&&std::find(seats.begin(),seats.end(),2)!=seats.end(),"A picked seat did not show the pick");}
}

// The main (ember::UnsetMain). SF4 Ember's players choose one on
// Profile and their card shows it; a product whose room faces are its picks
// has none, so Profile offers no Main character and the card shows the
// player's pick instead (no face for a Random pick).
void MainFighter() {
 const bool hasMain=ember::UnsetMain()>=0;
 Harness h;h.view.preferences.mainFighter=8;h.view.selectedPick.fighter=3;h.Frame();
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
 h.Screen("tab-player/profile");h.Frame();
 SetMenuEntriesProbe({});
 Check(!rows.empty(),"Profile drew no rows");
 const bool offered=std::any_of(rows.begin(),rows.end(),[](const MenuEntry& e){return e.id=="main-character";});
 Check(offered==hasMain,hasMain?"Profile did not offer Main character":"A product whose players have no main offered Main character");
 const auto& card=MenuPlayerCard().profile;
 const std::string badge=loc::T("profile.main_badge");
 const bool told=std::any_of(card.facts.begin(),card.facts.end(),[&](const auto& f){return f.key==badge;});
 Check(told==hasMain,hasMain?"The profile card did not show the main":"The profile card showed a main the product's players do not have");
 Check(card.fighter==(hasMain?8:3),hasMain?"The profile card did not draw the main":"The profile card did not draw the player's pick");
 if(!hasMain){
  h.view.selectedRandom=true;h.Frame();
  Check(MenuPlayerCard().profile.fighter==-1,"The profile card drew a face for a Random pick");
 }
}

// The opponent's answer over a WIN that goes on in place. Off, it reads
// Choosing until both chose; on, their Rematch and their decline show as soon
// as the battle's input carries them, and a decline stands once the battle
// has stopped reporting it.
void OpponentAnswer() {
 const bool fromInput=ember::Product().branding.answersFromInput;
 Harness h;SeatedPair(h,22);
 auto& t=h.view.room.tables[0];t.phase=room::TablePhase::Playing;
 h.Screen("room");
 std::map<std::string,std::string> words;SetMenuCardTextProbe([&](const std::string& id,const std::string& text){words[id]=text;});
 const auto win=[&]{h.view.rematchChoices=h.view.rematchDeclines=0;h.view.matchResult=false;h.Frame();
  h.view.session.match=netplay::MatchState::Playing;h.view.atMainMenu=false;h.view.foughtGame={0,t.matchGeneration,room::MatchResult::P1Win};
  h.view.matchResult=true;h.Frame();};
 const auto backInRoom=[&]{h.view.matchResult=false;h.view.rematchChoices=h.view.rematchDeclines=0;h.view.session.match=netplay::MatchState::PostMatch;
  h.view.atMainMenu=true;t.phase=room::TablePhase::Waiting;h.open=true;h.Frame();};
 const std::string choosing=loc::T("postmatch.state.choosing"),ready=loc::T("postmatch.state.ready"),back=loc::T("postmatch.back");
 win();
 Check(h.shell.Navigation().Screen()=="post-match"&&words["pm-opponent"]==choosing,"The WIN's prompt did not open with the opponent choosing");
 // The opponent (P2, bit 2) chose Rematch; this PC has not answered.
 h.view.rematchChoices=2;h.Frame();
 Check(words["pm-opponent"]==(fromInput?ready:choosing),fromInput?"The opponent's Rematch from the input was not shown":"The opponent's Rematch showed before the room had it");
 Check(words["pm-you"]==choosing,"The opponent's Rematch was shown as this PC's");
 // Then declined: the battle decides on it and stops reporting either.
 h.view.rematchChoices=0;h.view.rematchDeclines=2;h.Frame();
 Check(words["pm-opponent"]==(fromInput?back:choosing),fromInput?"The opponent's decline was not shown":"The opponent's decline showed in SF4 Ember");
 h.view.rematchDeclines=0;h.Frame();
 Check(words["pm-opponent"]==(fromInput?back:choosing),"The opponent's decline was lost when the battle stopped reporting it");
 backInRoom();h.Wait(11);
 Check(h.shell.Navigation().Screen()!="post-match","The prompt with no answer of this PC's did not close");
 // This PC chose Rematch, the opponent declined: in the room the Rematch is
 // this player's Ready, and the prompt has nothing left to wait for.
 win();h.Choose("again");
 Check(test::ReadyIs(h.actions.back(),true),"Rematch did not send the room's Ready");
 h.view.rematchChoices=1;h.Frame();
 Check(words["pm-you"]==ready&&words["pm-opponent"]==choosing,"This PC's own Rematch was read as the opponent's");
 h.view.rematchChoices=1;h.view.rematchDeclines=2;h.Frame();
 Check(h.shell.Navigation().Screen()=="post-match"&&words["pm-opponent"]==(fromInput?back:choosing),"The decline over a chosen Rematch was not shown as it should be");
 const auto sent=h.actions.size();
 backInRoom();h.Frame();
 // A confirmed decline ends the wait. A Back shortcut can be taken back on the results.
 const auto& rules=ember::Product().branding;
 const bool retry=rules.rematchOnResults&&!rules.postMatchConfirmOnly;
 Check((h.shell.Navigation().Screen()=="post-match")==(!fromInput||retry),
  fromInput&&!retry?"The prompt waited on over the room after the opponent's decline":"The prompt did not wait for the opponent's answer");
 if(retry)Check(words["pm-opponent"]==choosing,"The opponent's Back shortcut still stood on the results");
 Check(std::none_of(h.actions.begin()+static_cast<std::ptrdiff_t>(sent),h.actions.end(),[](const ShellAction& x){return test::Is<commands::RoomAction>(x,[](const commands::RoomAction& a){return a.roomAction.kind==room::ActionKind::Unqueue;});}),
  "A chosen Rematch gave up the seat");
 SetMenuCardTextProbe({});
}

// A shortcut to skip the WIN can be taken back. Confirming the Back to room
// row is deliberate. A game whose WIN asked nothing can ask on its results.
void ResultsRematch() {
 const bool onResults=ember::Product().branding.rematchOnResults;
 Harness h;SeatedPair(h,23);
 auto& t=h.view.room.tables[0];t.phase=room::TablePhase::Playing;
 h.Screen("room");
 const auto fight=[&]{h.view.rematchChoices=h.view.rematchDeclines=0;h.view.matchResult=false;
  h.view.session.match=netplay::MatchState::Playing;h.view.atMainMenu=false;h.view.foughtGame={0,t.matchGeneration,room::MatchResult::P1Win};h.Frame();};
 const auto backInRoom=[&]{h.view.matchResult=false;h.view.foughtGame={};h.view.session.match=netplay::MatchState::PostMatch;
  h.view.atMainMenu=true;t.phase=room::TablePhase::Waiting;h.open=true;h.Frame();h.Frame();};
 const auto unqueued=[&](std::size_t from){return std::any_of(h.actions.begin()+static_cast<std::ptrdiff_t>(from),h.actions.end(),
  [](const ShellAction& x){return test::Is<commands::RoomAction>(x,[](const commands::RoomAction& a){return a.roomAction.kind==room::ActionKind::Unqueue;});});};
 // Back over the WIN.
 fight();h.view.matchResult=true;h.Frame();
 Check(h.shell.Navigation().Screen()=="post-match","The WIN's prompt did not open");
 // Branding::leaveGuardSeconds: a Back or X pressed as the prompt opens (one
 // made to skip the WIN's scenes) declines nothing; after the guard it does.
 const double guard=ember::Product().branding.leaveGuardSeconds;
 if(guard>0){
  h.Press(MenuInput::Back);h.Press(MenuInput::Fighter);
  Check(!h.shell.PostMatchLeft()&&h.shell.Navigation().Screen()=="post-match","A Back or X pressed as the WIN's prompt opened declined the rematch");
  h.Wait(static_cast<float>(guard));
 }
 h.Choose("back");
 Check(h.shell.PostMatchLeft(),"Back over the WIN was not this fighter's decline");
 std::size_t sent=h.actions.size();
 // The game's main menu comes back while the match still reads Playing, as SFV's does.
 h.view.matchResult=false;h.view.atMainMenu=true;h.Frame();
 backInRoom();
 const bool retryBack=onResults&&!ember::Product().branding.postMatchConfirmOnly;
 Check((h.shell.Navigation().Screen()=="post-match")==retryBack,
  retryBack?"Rematch did not come up after a Back shortcut":"A confirmed Back to room asked again");
 Check(!unqueued(sent),"An explicit Back to room gave up the seat");
 if(retryBack){
  Check(!h.shell.PostMatchLeft()&&h.shell.Navigation().Focus()=="again","The results' prompt did not offer Rematch first");
  h.Wait(11);
  Check(h.shell.Navigation().Screen()!="post-match","The results' prompt did not end with its countdown");
  Check(!unqueued(sent),"A Back over the WIN taken back on the results gave up the seat");
 }
 // A continuing prompt keeps its original ten seconds, not ten more on
 // top of those the player already spent watching the WIN.
 if(onResults&&ember::Product().branding.postMatchConfirmOnly){
  h.Screen("room");++t.matchGeneration;t.phase=room::TablePhase::Playing;
  fight();h.view.matchResult=true;h.Frame();h.Wait(6);
  backInRoom();
  Check(h.shell.Navigation().Screen()=="post-match","The question ended with the WIN");
  h.Wait(5);
  Check(h.shell.Navigation().Screen()!="post-match","The results restarted the WIN countdown");
 }
 // A WIN that asked nothing: the game ends at once.
 h.Screen("room");++t.matchGeneration;t.phase=room::TablePhase::Playing;
 fight();sent=h.actions.size();
 backInRoom();
 Check((h.shell.Navigation().Screen()=="post-match")==onResults,
  onResults?"A game whose WIN asked nothing did not ask on its results":"SF4 Ember asked on the results");
 if(onResults){
  h.Choose("again");
  Check(test::ReadyIs(h.actions.back(),true),"Rematch on the results did not send the room's Ready");
  Check(!unqueued(sent),"Rematch on the results gave up the seat");
 }
 // A cancelled game (no result) asks nothing.
 h.Screen("room");++t.matchGeneration;t.phase=room::TablePhase::Playing;
 fight();h.view.foughtGame.result=room::MatchResult::Abort;h.Frame();
 backInRoom();
 Check(h.shell.Navigation().Screen()!="post-match","A cancelled game asked for a rematch");
}
}

// The post-match prompt's single presses (Branding::postMatchConfirmOnly). Off,
// B is Back to room and Y Character select at once; on (SFxT, whose pad's MK
// is B), neither answers: a press made by habit after the KO stays in the
// prompt, and the buttons' confirm still answers.
void ConfirmOnly() {
 const bool direct=!ember::Product().branding.postMatchConfirmOnly;
 Harness h;SeatedPair(h,25);
 auto& t=h.view.room.tables[0];
 const auto win=[&](std::uint64_t generation){t.matchGeneration=generation;t.phase=room::TablePhase::Playing;h.Screen("room");
  h.view.rematchChoices=h.view.rematchDeclines=0;h.view.matchResult=false;h.Frame();
  h.view.session.match=netplay::MatchState::Playing;h.view.atMainMenu=false;h.view.foughtGame={0,generation,room::MatchResult::P1Win};
  h.view.matchResult=true;h.Frame();h.Wait(static_cast<float>(ember::Product().branding.leaveGuardSeconds));};
 for(const unsigned press:{MenuInput::Back,MenuInput::Fighter}){
  std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
  win(press==MenuInput::Back?5:6);
  SetMenuEntriesProbe({});
  Check(h.shell.Navigation().Screen()=="post-match","The WIN's prompt did not open");
  Check(AgainDetail(rows)==loc::T("postmatch.again.detail"),"A 1v1's Rematch lost the both-of-you wording");
  h.Press(press);
  Check(h.shell.PostMatchLeft()==direct,direct?"B or Y did not answer the prompt at once":"B or Y answered a prompt that takes only its buttons' confirm");
 }
 // The button's confirm answers either way.
 if(!direct){h.Choose("back");Check(h.shell.PostMatchLeft(),"Back to room's confirm did not answer the prompt");}
}

// A table of pairs (room::Teams::Pairs): every fighter gets the prompt, here a
// partner (seat 2), with a row for each of the three others; the next game
// starts only once all four chose Rematch.
void PairPrompt() {
 const bool fromInput=ember::Product().branding.answersFromInput;
 Harness h;JoinedRoom(h,26);h.view.session.generation.room=1;h.view.session.control=netplay::Health::Healthy;
 h.view.room.host=2;h.view.room.revision=3;
 const char* names[]={"Local","Lead 1","Lead 2","Partner 2"};
 const int seats[]={2,0,1,3};
 for(int i=0;i<4;++i){room::Member m;m.id=static_cast<room::MemberId>(i+1);m.name=names[i];m.table=0;m.seat=static_cast<std::int8_t>(seats[i]);h.view.room.members.push_back(m);}
 auto& t=h.view.room.tables[0];t.teams=room::Teams::Pairs;t.p1=2;t.p2=3;t.partners.member[0]=1;t.partners.member[1]=4;
 t.revision=7;t.matchGeneration=5;t.phase=room::TablePhase::Playing;
 std::map<std::string,std::string> words;SetMenuCardTextProbe([&](const std::string& id,const std::string& text){words[id]=text;});
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
 h.Screen("room");h.Frame();
 h.view.session.match=netplay::MatchState::Playing;h.view.atMainMenu=false;h.view.foughtGame={0,5,room::MatchResult::P1Win};h.Frame();
 h.view.matchResult=true;h.Frame();
 const std::string choosing=loc::T("postmatch.state.choosing"),ready=loc::T("postmatch.state.ready");
 Check(h.shell.Navigation().Screen()=="post-match","A partner's WIN did not open the prompt");
 Check(words["pm-opponent"]==choosing&&words["pm-other-2"]==choosing&&words["pm-other-3"]==choosing,"The prompt did not show the three others choosing");
 Check(AgainDetail(rows)==loc::T("postmatch.again.detail_all"),"A table of pairs' Rematch did not say all four choose it");
 // Both leads (seats 0 and 1: bits 1 and 2) chose Rematch.
 h.view.rematchChoices=1|2;h.Frame();
 Check(words["pm-opponent"]==(fromInput?ready:choosing)&&words["pm-other-2"]==(fromInput?ready:choosing)&&words["pm-other-3"]==choosing,
  "The leads' Rematch was not shown on their rows alone");
 h.Choose("again");
 Check(test::ReadyIs(h.actions.back(),true),"A partner's Rematch did not send the room's Ready");
 h.view.rematchChoices=1|2|4;h.Frame();
 Check(words["pm-title"]!=loc::T("postmatch.starting"),"The next game started before the last partner chose");
 if(fromInput)Check(words["pm-title"]==loc::Tf("postmatch.waiting_for","Partner 2"),"The title did not name the fighter still choosing");
 h.view.rematchChoices=1|2|4|8;h.Frame();
 Check(words["pm-title"]==loc::T("postmatch.starting"),"All four chose Rematch and the next game did not start");
 SetMenuCardTextProbe({});SetMenuEntriesProbe({});
}

// The eyebrow over an Unlimited set: the members in the room with no place to
// play from, two by name and the rest counted, only where the set never ends
// (room::SetNeverEnds). An Arcade room ends every set and rotates (setAlwaysEnds),
// so it names nobody.
void UnplacedEyebrow() {
 for(const auto type:{room::RoomType::Classic,room::RoomType::Arcade}){
  Harness h;SeatedPair(h,27);h.view.room.type=type;
  for(int i=0;i<4;++i){room::Member m;m.id=static_cast<room::MemberId>(3+i);m.name="Watcher "+std::to_string(i+1);h.view.room.members.push_back(m);}
  auto& t=h.view.room.tables[0];t.rules.format=room::SetFormat::Unlimited;t.phase=room::TablePhase::Playing;
  std::string eyebrow="unset";SetMenuCardTextProbe([&](const std::string& id,const std::string& text){if(id=="pm-eyebrow")eyebrow=text;});
  h.Screen("room");h.Frame();
  h.view.session.match=netplay::MatchState::Playing;h.view.atMainMenu=false;h.view.foughtGame={0,5,room::MatchResult::P1Win};
  h.view.matchResult=true;h.Frame();
  SetMenuCardTextProbe({});
  Check(h.shell.Navigation().Screen()=="post-match","The WIN's prompt did not open");
  const std::string named="Watcher 1"+std::string(loc::T("postmatch.room_unplaced.separator"))+"Watcher 2"+loc::Tf("postmatch.room_unplaced.more",2);
  if(type==room::RoomType::Classic)Check(eyebrow==loc::Tf("postmatch.room_unplaced",named),"A set that never ends did not name who has no place");
  else Check(eyebrow.empty(),"An Arcade room's Unlimited set, which ends anyway, named members as not playing");
 }
}

// The classes' names: USF4's letters and crowns, or the product's own ranks
// (Branding::rankingClasses), by the game's name or the catalog's.
void ClassNames() {
 const auto* ranks=ember::Product().branding.rankingClasses;
 if(ranks){
  const auto named=ember::Product().branding.rankingClassName;
  for(std::uint8_t band=1;band<=SkillBadge::Classes;++band){
   const auto& rank=ranks[band-1];
   const char* game=named?named(band):nullptr;
   const std::string expected=game&&*game?std::string(game):rank.name?std::string(rank.name):std::string(loc::T(rank.msgid));
   Check(ui::ClassName(band)==expected,"A product's rank was not named as the game or the product names it");
  }
  // The game's own name leads; one it has not given yet (empty) falls back.
  if(named)Check(ui::ClassName(3)=="Game rank 3"&&ui::ClassName(4)=="Rank 4","The game's own rank name did not lead, or an empty one did not fall back");
  Check(ui::ClassName(1)=="Rank 1"&&ui::ClassName(SkillBadge::Classes)==std::string(loc::T("class.grand_master")),"A product's ranks were not its own");
 }else{
  Check(ui::ClassName(1)=="D"&&ui::ClassName(2)=="D+"&&ui::ClassName(8)=="A+","USF4's classes lost their letters");
  Check(ui::ClassName(9)==std::string(loc::T("class.master"))&&ui::ClassName(10)==std::string(loc::T("class.grand_master")),"USF4's crowns lost their names");
 }
 Check(ui::ClassName(0).empty()&&ui::ClassName(SkillBadge::Classes+1).empty(),"A band past the classes was named");
}

// The links are the product's own table (ProductIdentity::links): Help & About lists it in order, Home's corner the
// ones placed there too (LinkPlaces), and Settings > Discord ends with its Discord link, if it has one. A product that
// names none lists none anywhere.
void ProductLinks() {
 std::vector<std::string> expected,home;
 bool discord=false;
 for(const ember::Link* link=ember::Product().links;link&&link->id;++link){
  expected.push_back(std::string("link-")+link->id);discord=discord||std::string(link->id)=="discord";
  if(link->places==ember::LinkPlaces::HomeAndAbout)home.push_back(expected.back());
 }
 std::vector<std::string> shown;
 SetMenuEntriesProbe([&](const std::vector<MenuEntry>& rows){
  shown.clear();for(const auto& row:rows)if(row.id.compare(0,5,"link-")==0)shown.push_back(row.id);});
 Harness h;
 h.Screen("home");h.Frame(0,3);
 Check(shown==home,"Home's links are not the product's table placed there, in its order");
 h.Screen("tab-about/about");h.Frame(0,3);
 Check(shown==expected,"Help & About's links are not the product's table, in its order");
 h.Screen("tab-online/discord");h.Frame(0,3);
 Check(shown==(discord?std::vector<std::string>{"link-discord"}:std::vector<std::string>{}),"Settings > Discord does not end with the product's Discord link, or has one the product does not name");
 SetMenuEntriesProbe({});
}

int main() {
 try {
  RoomFaces();
  ProductLinks();
  MainFighter();
  OpponentAnswer();
  ResultsRematch();
  ConfirmOnly();
  PairPrompt();
  UnplacedEyebrow();
  ClassNames();
  std::cout<<"Product rules ("<<(ember::Product().branding.roomFacesArePicks?"on":"off")<<") passed.\n";
  return 0;
 } catch (const std::exception& e) {
  std::cerr<<e.what()<<'\n';
  return 1;
 }
}
