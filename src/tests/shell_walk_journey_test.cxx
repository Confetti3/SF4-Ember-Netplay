#include "shell_journey_support.hxx"
#include "shell_additional_journeys.hxx"
#include "../ui/MenuWalk.hxx"
#include <string>
#include <vector>
// The menu self-test's walk (MenuWalk) plays a room's board by the keys a pad has: it
// reaches the first member's popout through RB and Leave room along the action bar. A
// walk that only pressed Up, Down, Left and Right never left the table cards and the bar.
void MenuWalkPlaysTheRoom() {
 using namespace sf4e;
 Harness h;h.Frame();
 MenuWalk walk;Check(walk.StartAt("online"),"The walk has no online step");
 std::vector<std::string> said;std::string failure;
 std::size_t seen=0;bool left=false;
 for(int frame=0;frame<60*400&&!walk.Done();++frame){
  const unsigned held=walk.Frame(h.shell.Navigation(),[&](bool pass,const std::string& step,const std::string& detail){
   if(pass)said.push_back(step);else failure=step+": "+detail;});
  h.Frame(held);
  for(;seen<h.actions.size();++seen){
   if(std::holds_alternative<commands::HostRoom>(h.actions[seen])){
    // The room opens at once: this player hosts it, seated against a peer, with four tables.
    JoinedRoom(h,7);h.view.session.generation.room=1;h.view.session.control=netplay::Health::Healthy;h.view.room.host=1;h.view.room.revision=3;
    room::Member local;local.id=1;local.name="Local";local.host=true;local.table=0;local.seat=0;local.status=room::MemberStatus::Seated;
    room::Member peer;peer.id=2;peer.name="Peer";peer.table=0;peer.seat=1;peer.status=room::MemberStatus::Seated;
    h.view.room.members={local,peer};h.view.room.tables[0].p1=1;h.view.room.tables[0].p2=2;h.view.room.tables[0].phase=room::TablePhase::Waiting;
    h.view.canReady=true;h.view.invitation="sf4://lab";
   }
   if(std::holds_alternative<commands::LeaveRoom>(h.actions[seen])){
    left=true;h.view.session.room=netplay::RoomState::Idle;h.view.invitation.clear();h.view.room=room::Snapshot{};h.view.canEditPreferences=true;
   }
  }
 }
 Check(failure.empty(),failure.c_str());
 Check(walk.Done()&&!walk.Failed(),"The walk did not finish");
 const auto said_=[&](const char* step){return std::find(said.begin(),said.end(),step)!=said.end();};
 Check(said_("member popout open")||said_("member popout"),"The walk did not reach a member's popout");
 Check(left&&said_("leave room"),"The walk did not leave the room by its Leave room row");
}
