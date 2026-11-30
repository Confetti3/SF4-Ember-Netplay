// Reporting a player from a public room (docs/design/MODERATION.md, "Who was in a room, finding a player, reports"):
// Report is offered on another member's popout and page in a public room whose bridge takes reports, for a member with a
// card, and nowhere else; its page lists the reasons and Back; a reason asks once, with Cancel first, before anything goes;
// the report goes with the room, the member's card token and the reason, and the page waits while it is in flight; each
// answer is said in its own words, one that never comes is a report that could not be sent, and a member reported in
// this room is already reported without a second request.
#include "public_rooms_journey_support.hxx"
#include <optional>
namespace {
using netplay::moderation::ReportReason;

const std::vector<std::string> ReasonRows = {"report-hate", "report-harassment", "report-name", "report-spam", "report-cheating", "report-other"};

// A public room joined from the list, its admission saying whether its bridge takes reports: this player (1), Player 2
// with a card and Player 3 with none. `listed` false: the room the panel joined turned out a private one.
struct ReportJourney : Journey {
 explicit ReportJourney(bool reports=true,bool listed=true){
  OpenList();List({MakeRoom(LinkRoom,"Open Mic",2,8)});
  h.Choose((std::string("pr-room:")+LinkRoom).c_str());
  auto& list=h.view.publicRooms;list.failure.clear();
  list.admission=netplay::publicrooms::Admission{MakeRoom(LinkRoom,"Open Mic",2,8),"sf4e3:host-invitation","{\"ticket\":{}}",reports};
  list.admitting=0;list.answered=lastAdmission();h.Frame(0,2);
  Check(joins()==1,"The public room was not joined");
  JoinedRoom(h,10);
  h.view.session.generation.room=1;h.view.session.control=netplay::Health::Healthy;
  auto& s=h.view.room;s.host=1;s.capacity=8;s.name="Open Mic";s.serverOwned=listed;
  for(room::MemberId id:{1,2,3}){
   room::Member m;m.id=id;m.name="Player "+std::to_string(id);m.mainFighter=4;
   if(id!=3)m.card=CardToken::Parsed("c1.player_"+std::to_string(id));
   s.members.push_back(m);
  }
  h.Frame(0,2);
 }
 const std::string& screen(){return h.shell.Navigation().Screen();}
 // The row of `member` on the Members list, with its popout open.
 std::optional<MenuEntry> popout(const char* member){
  h.Screen("room-members");h.Choose(member);
  const auto* entry=row(member);
  return entry?std::optional<MenuEntry>(*entry):std::nullopt;
 }
 // The member's page, which Kick opens with its question; Back puts the question away.
 void page(const char* member){pick(member,"kick");h.Frame(0,2);h.Press(MenuInput::Back);}
 // Report from Player 2's popout: their Report page.
 void report(){pick("member-2","report-player");h.Frame(0,2);}
 // Chooses `choice` on `member`'s popout. Not the harness's Pick, which takes away the probe this journey's rows come from.
 void pick(const char* member,const char* choice){
  const auto entry=popout(member);
  std::size_t at=0;
  while(entry&&at<entry->choices.size()&&entry->choices[at].id!=choice)++at;
  Check(entry&&at<entry->choices.size(),"The popout does not offer the choice");
  for(std::size_t i=0;i<at;++i)h.Press(MenuInput::Down);
  h.Press(MenuInput::Select);
 }
 std::vector<const Command*> sent() const{
  std::vector<const Command*> out;
  for(const auto& a:h.actions)if(const auto* t=As<commands::Tournament>(a))if(t->tournament.op==Op::PlayerReport)out.push_back(&t->tournament);
  return out;
 }
 // Chooses `reason` and answers its question: Report, or Cancel (first and highlighted).
 void choose(const char* reason,bool report){
  h.Choose(reason);
  Check(h.shell.NoticeOpen(),"A reason did not ask before the report went");
  if(report)h.Press(MenuInput::Right);
  h.Press(MenuInput::Select);
  Check(!h.shell.NoticeOpen(),"The question stayed open after its answer");
 }
 // The runtime has answered the newest report.
 void answer(const char* failure){
  const auto reports=sent();Check(!reports.empty(),"No report to answer");
  h.view.publicRooms.report={reports.back()->request,failure};h.Frame(0,2);
 }
 bool reasonsEnabled() const{
  return std::all_of(ReasonRows.begin(),ReasonRows.end(),[&](const std::string& id){const auto* r=row(id);return r&&r->enabled;});
 }
};

bool Offers(const std::optional<MenuEntry>& entry,const char* id){
 return entry&&std::any_of(entry->choices.begin(),entry->choices.end(),[&](const MenuChoice& c){return c.id==id;});
}

// Another member with a card, in a public room whose bridge takes reports: Report is the popout's last choice and the
// page's last row. Not for a member with no card, not on this player's own row, not where the bridge takes none, and not
// in a private room.
void OfferedJourney(){
 {
  ReportJourney j;
  const auto member=j.popout("member-2");
  Check(member&&!member->choices.empty()&&member->choices.back().id=="report-player"&&member->choices.back().label==loc::T("report.action"),
   "Report is not the last choice of another member's popout");
  Check(!Offers(j.popout("member-3"),"report-player"),"A member with no card can be reported");
  j.h.Screen("room-members");
  Check(j.row("member-1")&&j.row("member-1")->choices.empty(),"This player's own row offers something");
  j.page("member-2");
  Check(j.screen()=="room-member"&&!j.rows.empty()&&j.rows.back().id=="report-player"&&j.rows.back().enabled,"Report is not the last row of the member's page");
  j.page("member-3");
  Check(j.screen()=="room-member"&&!j.row("report-player"),"The page of a member with no card offers Report");
 }
 {
  ReportJourney j(false);
  Check(!Offers(j.popout("member-2"),"report-player"),"A room whose bridge takes no reports offers Report");
 }
 {
  ReportJourney j(true,false);
  Check(!Offers(j.popout("member-2"),"report-player"),"A private room offers Report");
 }
}

// The page: its reasons in order and Back. A reason asks first, and Cancel sends nothing; Report sends the room, the
// card token and the reason, and the reasons wait while it is in flight. Each refusal is said, and the member can be
// reported again; Back returns to the list it was opened from.
void PageJourney(){
 ReportJourney j;
 j.report();
 Check(j.screen()=="room-report","Report did not open the Report page");
 std::vector<std::string> shown;for(const auto& r:j.rows)shown.push_back(r.id);
 auto expected=ReasonRows;expected.push_back("report-back");
 Check(shown==expected&&j.reasonsEnabled(),"The Report page is not the six reasons and Back");
 Check(j.row("report-hate")->label==loc::T("report.reason.hate")&&j.row("report-other")->label==loc::T("report.reason.other"),"A reason row is not in its words");
 j.choose("report-hate",false);
 j.h.Frame(0,2);
 Check(j.sent().empty()&&j.screen()=="room-report","Cancel sent the report or left the page");
 j.choose("report-hate",true);
 const auto first=j.sent();
 Check(first.size()==1&&first[0]->bridgeId=="brg_1"&&first[0]->roomId==LinkRoom&&first[0]->card=="c1.player_2"&&first[0]->reason==ReportReason::Hate,
  "Report did not send the room, the member's card token and the reason");
 Check(j.status==loc::T("report.sending")&&!j.row("report-spam")->enabled,"The report in flight is not shown, or the reasons can still be chosen");
 j.answer("not_together");
 Check(j.status==loc::T("report.not_together")&&j.screen()=="room-report"&&j.reasonsEnabled(),"A report of a player not met lately was not said, or left the page waiting");
 j.choose("report-spam",true);
 Check(j.sent().size()==2&&j.sent().back()->reason==ReportReason::Spam&&j.sent().back()->request>first[0]->request,"A refused member could not be reported again");
 j.answer("rate_limited");
 Check(j.status==loc::T("report.limited"),"Today's limit was not said");
 j.choose("report-cheating",true);
 j.answer("moderation_unavailable");
 Check(j.status==loc::T("report.failed"),"A bridge without reports was not said as a report that could not be sent");
 j.h.Choose("report-back");
 Check(j.screen()=="room-members","Back did not return to where the page was opened");
}

// No answer in 65 seconds is a report that could not be sent, and one that comes later changes nothing.
void TimeoutJourney(){
 ReportJourney j;
 j.report();
 j.choose("report-name",true);
 Check(j.sent().size()==1,"The report did not go");
 j.h.Wait(40);
 Check(j.status==loc::T("report.sending"),"The report stopped waiting before its time");
 j.h.Wait(30);j.h.Frame(0,2);
 Check(j.status==loc::T("report.failed")&&j.reasonsEnabled(),"A report never answered was not said as one that could not be sent");
 j.answer("");
 Check(j.status!=loc::T("report.sent")&&j.screen()=="room-report","An answer after the wait ended was taken");
}

// Taken, it is said and the page gives way; the same member again in this room is already reported, with no question and
// no second request.
void SentJourney(){
 ReportJourney j;
 j.report();
 j.choose("report-harassment",true);
 j.answer("");
 Check(j.status==loc::T("report.sent")&&j.screen()=="room-members","A report the bridge took was not said, or the page stayed");
 j.report();
 j.h.Choose("report-other");
 Check(!j.h.shell.NoticeOpen()&&j.status==loc::T("report.already")&&j.sent().size()==1,"A member reported in this room was asked about or sent again");
}
}

int main(){
 try{
  OfferedJourney();
  PageJourney();
  TimeoutJourney();
  SentJourney();
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
 std::cout<<"Room report journeys passed.\n";
 return 0;
}
