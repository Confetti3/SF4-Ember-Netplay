#include "shell_journey_support.hxx"
#include "shell_additional_journeys.hxx"
#include "shell_action_support.hxx"
#include "../ui/MenuProbes.hxx"
#include <algorithm>
#include <map>

// The post-match prompt when someone waits in the table's queue. After a set
// the room's rotation hands the seats over, so the prompt asks nothing: it
// names who plays next, with no buttons, and B and X answer nothing. With no
// set length Rematch is still a row, greyed out, as Back to room keeps the seat.
// The notice shows whether the room's record of the set or the WIN comes first,
// and only while the queue really takes a seat.
void PostMatchQueueJourney() {
 using namespace sf4e;
 Harness h;JoinedRoom(h,12);h.view.session.generation.room=1;h.view.session.control=netplay::Health::Healthy;
 h.view.room.host=1;h.view.room.revision=3;
 room::Member local;local.id=1;local.name="Local";local.table=0;local.seat=0;h.view.room.members.push_back(local);
 room::Member peer;peer.id=2;peer.name="Peer";peer.table=0;peer.seat=1;h.view.room.members.push_back(peer);
 room::Member queued;queued.id=3;queued.name="Queued";queued.table=0;h.view.room.members.push_back(queued);
 auto& t=h.view.room.tables[0];t.p1=1;t.p2=2;t.revision=7;t.queue={3};
 h.Screen("room");
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
 std::map<std::string,std::string> words;SetMenuCardTextProbe([&](const std::string& id,const std::string& text){words[id]=text;});
 std::vector<std::string> said;SetMenuSpeechProbe([&](const std::vector<std::string>& parts){said=parts;});
 const auto win=[&](std::uint64_t generation,room::MatchResult result){
  t.matchGeneration=generation;t.phase=room::TablePhase::Playing;h.view.matchResult=false;h.Frame();
  h.view.session.match=netplay::MatchState::Playing;h.view.atMainMenu=false;h.view.foughtGame={0,{generation,0},result};h.view.matchResult=true;h.Frame();
 };
 const auto gameOver=[&]{h.view.matchResult=false;h.view.session.match=netplay::MatchState::PostMatch;h.view.atMainMenu=true;
  t.phase=room::TablePhase::Waiting;h.open=true;h.Frame();};
 const auto again=[&]{return std::find_if(rows.begin(),rows.end(),[](const MenuEntry& e){return e.id=="again";});};
 // The game that ends a first to 2: the winner stays, the loser leaves the seat for the queue.
 t.rules.format=room::SetFormat::Ft2;t.rules.rotation=room::RotationMode::WinnerStays;t.score[0]=1;
 win(8,room::MatchResult::P1Win);
 Check(h.shell.Navigation().Screen()=="post-match"&&rows.empty()&&std::find(said.begin(),said.end(),loc::Tf("postmatch.queue_next","Queued"))!=said.end()&&
  words["pm-you"]==loc::T("postmatch.king.stays")&&words["pm-opponent"]==loc::T("postmatch.state.queued"),
  "A finished set with someone queued did not show the notice without buttons");
 {const auto pressed=h.actions.size();h.Press(MenuInput::Back);h.Press(MenuInput::Fighter);
  Check(h.shell.Navigation().Screen()=="post-match"&&rows.empty()&&h.actions.size()==pressed,"B or X answered the queue's notice");}
 // The game over, the prompt closes and leaves the seats to the room's rotation.
 gameOver();h.Wait(11);
 Check(h.shell.Navigation().Screen()!="post-match"&&std::none_of(h.actions.begin(),h.actions.end(),
  [](const ShellAction& x){return RoomActionIs(x,room::ActionKind::Unqueue);}),"The queue's notice stayed, or left a seat the rotation hands over");
 // The room's record of the set before the WIN: its rotation has already
 // seated the queued member in this PC's place, and the queue is empty.
 t.lastSet.generation=9;t.lastSet.p1=1;t.lastSet.p2=2;t.lastSet.winnerSeat=1;t.p1=3;t.queue.clear();
 win(9,room::MatchResult::P2Win);
 Check(h.shell.Navigation().Screen()=="post-match"&&rows.empty()&&std::find(said.begin(),said.end(),loc::Tf("postmatch.queue_next","Queued"))!=said.end()&&
  words["pm-you"]==loc::T("postmatch.state.queued")&&words["pm-opponent"]==loc::T("postmatch.king.stays"),
  "A set the room had already rotated did not show the queue's notice");
 gameOver();h.Wait(11);
 t.p1=1;t.lastSet={};t.queue={3};
 // Inside the set the queue waits: Next game.
 t.score[0]=0;win(10,room::MatchResult::P1Win);
 Check(again()!=rows.end()&&again()->label==loc::Tf("postmatch.next_game",2,2)&&again()->enabled,"A set's game showed the queue's notice");
 h.Press(MenuInput::Back);gameOver();
 // No set length: Rematch greyed out, saying why.
 t.rules.format=room::SetFormat::Unlimited;win(12,room::MatchResult::P1Win);
 Check(again()!=rows.end()&&!again()->enabled&&again()->detail==loc::T("postmatch.queue_waiting"),"A game with no set length and a queue showed the notice");
 h.Press(MenuInput::Back);gameOver();
 // Both rotate with one queued: the winner sits again against them, but the
 // rotation does not keep the winner (KeepsSeatAfterGame), so a winner who
 // gave no answer leaves the seat once the game is over, as without a queue.
 t.rules.format=room::SetFormat::Ft2;t.rules.rotation=room::RotationMode::BothRotate;t.score[0]=1;
 win(13,room::MatchResult::P1Win);
 Check(rows.empty()&&std::find(said.begin(),said.end(),loc::Tf("postmatch.queue_next","Queued"))!=said.end()&&
  words["pm-you"]==loc::T("postmatch.king.stays"),"Both rotate with one queued did not show the notice");
 {h.Wait(11);const auto before=h.actions.size();gameOver();h.Frame();
  Check(h.actions.size()==before+1&&RoomActionIs(h.actions.back(),room::ActionKind::Unqueue),"A winner who gave no answer kept a seat the rotation does not keep");}
 // The opponent leaves over the WIN: the room seats the queued member and
 // the game is no longer live, so the prompt says the opponent left.
 t.rules.rotation=room::RotationMode::WinnerStays;t.score[0]=1;t.queue={3};
 win(14,room::MatchResult::P1Win);
 t.p2=3;t.queue.clear();t.phase=room::TablePhase::Idle;h.Frame();
 Check(!rows.empty()&&std::find(said.begin(),said.end(),loc::Tf("postmatch.opponent_left","Peer"))!=said.end(),
  "An opponent who left over the WIN still showed the queue's notice");
 h.Press(MenuInput::Back);gameOver();t.p2=2;
 // A room for wired players whose rotation passed over a queued Wi-Fi member
 // and seated the pair again: nobody takes a seat, so Rematch is offered.
 h.view.room.wiredOnly=true;for(auto& m:h.view.room.members)if(m.id==3)m.link=NetworkLink::Wireless;
 t.score[0]=0;t.queue={3};t.lastSet.generation=15;t.lastSet.game=0;t.lastSet.p1=1;t.lastSet.p2=2;t.lastSet.winnerSeat=0;
 win(15,room::MatchResult::P1Win);
 Check(again()!=rows.end()&&again()->label==loc::Tf("postmatch.new_set",2)&&again()->enabled,"A queue that seats nobody refused Rematch");
 h.Press(MenuInput::Back);gameOver();
 h.view.room.wiredOnly=false;t.lastSet={};t.queue={3};
 SetMenuSpeechProbe({});SetMenuEntriesProbe({});SetMenuCardTextProbe({});
}
