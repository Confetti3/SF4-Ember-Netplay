// The moderation journeys at the door of public rooms (docs/design/MODERATION.md,
// "Client"): a ticket refused for the code of conduct opens it, and accepting
// asks for the ticket again; a warning is read from the standing, shown, and
// acknowledged before the ticket goes again; a timeout is shown with its end and
// asks for nothing more; and leaving the gate drops the refused request, by Back
// or by Later. An acceptance left unanswered for 65 s or refused is said and frees
// the list; a refused create keeps its tables and charter through the gate. The
// doors that take a Steam account are said in their own words. Each of the gate's
// screens is a page over its actions: what a page says of the code and of each
// kind of case is checked on its own.
#include "public_rooms_journey_support.hxx"
#include "../common/LocalTime.hxx"
namespace {
using ui::ModerationGate;
using netplay::moderation::Case;
using netplay::moderation::Kind;

// The moderation requests sent so far, of `op`.
std::vector<const Command*> Sent(const Journey& j, Op op) {
 std::vector<const Command*> out;
 for(const auto& a:j.h.actions)if(const auto* t=As<commands::Tournament>(a))if(t->tournament.op==op)out.push_back(&t->tournament);
 return out;
}
// The runtime has answered the newest request of `op`.
void Answer(Journey& j, Op op, netplay::moderation::Standing standing={}, const char* failure="") {
 const auto sent=Sent(j,op);Check(!sent.empty(),"No moderation request to answer");
 j.h.view.publicRooms.moderation={sent.back()->request,failure,std::move(standing)};j.h.Frame(0,2);
}
// Selects a confirming row and confirms it.
void Confirm(Journey& j, const char* id) {j.h.Choose(id);j.h.Press(MenuInput::Right);j.h.Press(MenuInput::Select);}
const std::string& Screen(Journey& j) {return j.h.shell.Navigation().Screen();}
// Whether the frame just drawn shows the gate's page.
bool PageDrawn(Journey& j) {j.cards.clear();j.h.Frame();return j.cards.count("moderation-notice")>0;}

Journey& Listed(Journey& j) {
 j.OpenList();j.List({MakeRoom("a","Friday Night",3,8),MakeRoom("b","Open Mic",2,4)});
 return j;
}

void ConductAndWarningJourney() {
 Journey j;Listed(j);auto& h=j.h;
 h.Choose("pr-room:b");const auto first=j.lastAdmission();j.Admit("conduct_required");
 Check(Screen(j)==ModerationGate::ConductScreen,"A conduct refusal did not open the code of conduct");
 Check(PageDrawn(j)&&!j.rows.empty()&&j.rows.front().id=="conduct-accept"&&j.row("conduct-later")&&!j.row("conduct-intro"),"The code of conduct is not a page over Accept and Not now, Accept first");
 Check(j.row("conduct-accept")&&j.row("conduct-accept")->enabled&&j.joins()==0,"The code of conduct cannot be accepted, or a room was joined");
 Confirm(j,"conduct-accept");
 const auto accepted=Sent(j,Op::ConductAccept);
 Check(accepted.size()==1&&accepted.back()->bridgeId=="brg_1"&&Screen(j)=="public-rooms","Accepting did not return to the list and send the acceptance");
 Check(j.status==loc::T("moderation.saving")&&j.lastAdmission()==first,"The acceptance in flight is not shown, or the ticket went before it was saved");
 Answer(j,Op::ConductAccept);
 Check(j.lastAdmission()>first&&lastTicketIs(j,"brg_1","b"),"The ticket was not asked for again once the code was accepted");
 // A warning is read from the standing and shown before anything else.
 j.Admit("warning_pending");
 Check(Sent(j,Op::ModerationStanding).size()==1&&j.status==loc::T("moderation.reading"),"A warning refusal did not read the standing");
 netplay::moderation::Standing standing;
 standing.warning=Case{7,Kind::Warning,"Slurs in chat",0};
 standing.muted=Case{8,Kind::Mute,"Spam",4102444800};
 const auto retried=j.lastAdmission();
 Answer(j,Op::ModerationStanding,standing);
 Check(Screen(j)==ModerationGate::CaseScreen,"The warning was not shown");
 Check(PageDrawn(j)&&!j.rows.empty()&&j.rows.front().id=="case-acknowledge"&&j.rows.size()==2&&j.rows.back().id=="case-back","The warning is not a page over I understand and Back alone, I understand first");
 Confirm(j,"case-acknowledge");
 const auto acknowledged=Sent(j,Op::WarningAcknowledge);
 Check(acknowledged.size()==1&&acknowledged.back()->caseId==7&&Screen(j)=="public-rooms","Acknowledging did not send the warning's case");
 Answer(j,Op::WarningAcknowledge);
 Check(j.lastAdmission()>retried,"The ticket was not asked for again once the warning was acknowledged");
 j.Admit();
 Check(j.joins()==1,"The room was not joined once the door let the player through");
}

void SanctionJourney() {
 Journey j;Listed(j);auto& h=j.h;
 h.Choose("pr-room:b");j.Admit("sanctioned");
 netplay::moderation::Standing standing;
 standing.barred=Case{9,Kind::Timeout,"Harassment",4102444800};
 const auto refused=j.lastAdmission();
 Answer(j,Op::ModerationStanding,standing);
 Check(Screen(j)==ModerationGate::CaseScreen&&PageDrawn(j)&&j.row("case-back")&&!j.row("case-acknowledge")&&!j.row("case-ends"),"A timeout is not a page over Back, or offers an acknowledgement");
 h.Choose("case-back");
 Check(Screen(j)=="public-rooms"&&j.lastAdmission()==refused,"Back from a timeout asked for the room again");
 Check(j.row("pr-room:b")&&j.row("pr-room:b")->enabled,"The list stayed blocked after the timeout was read");
 // A case lifted between the refusal and the read lets the ticket go again.
 h.Choose("pr-room:b");j.Admit("sanctioned");
 const auto lifted=j.lastAdmission();
 Answer(j,Op::ModerationStanding);
 Check(j.lastAdmission()>lifted,"A refusal whose case had ended did not ask for the room again");
 // A standing the bridge cannot give is said, and the list is free again.
 j.Admit("sanctioned");Answer(j,Op::ModerationStanding,{},"moderation_unavailable");
 Check(j.status==loc::T("public.failure.moderation_unavailable")&&j.row("pr-room:b")->enabled,"A failed read was not said, or left the list blocked");
}

void LeaveGateJourney() {
 Journey j;Listed(j);auto& h=j.h;
 h.Choose("pr-room:b");const auto refused=j.lastAdmission();j.Admit("conduct_required");
 h.Press(MenuInput::Back);
 Check(Screen(j)=="public-rooms"&&Sent(j,Op::ConductAccept).empty(),"Back from the code of conduct accepted it");
 h.Frame(0,2);
 Check(j.lastAdmission()==refused&&j.row("pr-room:b")->enabled,"Leaving the code of conduct kept the refused request");
 // Hidden on the code of conduct: shown again, the dropped gate's screen is not left behind.
 h.Choose("pr-room:b");j.Admit("conduct_required");
 Check(Screen(j)==ModerationGate::ConductScreen,"The second conduct refusal did not open the code of conduct");
 h.shell.Conceal();h.Frame(0,2);
 Check(Screen(j)=="public-rooms","A dropped gate left its screen open");
}

// Later on the code of conduct leaves it unaccepted and drops the refused ticket.
void ConductLaterJourney() {
 Journey j;Listed(j);auto& h=j.h;
 h.Choose("pr-room:b");const auto refused=j.lastAdmission();j.Admit("conduct_required");
 Check(Screen(j)==ModerationGate::ConductScreen,"A conduct refusal did not open the code of conduct");
 h.Choose("conduct-later");
 Check(Screen(j)=="public-rooms"&&Sent(j,Op::ConductAccept).empty(),"Later on the code of conduct accepted it, or stayed on it");
 h.Frame(0,2);
 Check(j.lastAdmission()==refused&&j.row("pr-room:b")&&j.row("pr-room:b")->enabled,"Later on the code of conduct kept the refused request");
}

// An acceptance the runtime never answers is given up after 65 s and said; the
// list is free again, and the answer that comes late asks for nothing.
void UnansweredAcceptJourney() {
 Journey j;Listed(j);auto& h=j.h;
 h.Choose("pr-room:b");const auto refused=j.lastAdmission();j.Admit("conduct_required");
 Confirm(j,"conduct-accept");
 Check(Sent(j,Op::ConductAccept).size()==1&&Screen(j)=="public-rooms","Accepting did not send the acceptance");
 h.Wait(60);h.Frame(0,2);
 Check(j.row("pr-room:b")&&!j.row("pr-room:b")->enabled,"The acceptance was given up before 65 s");
 h.Wait(6);h.Frame(0,2);
 Check(j.status==ui::PublicRoomsPanel::FailureText("unavailable")&&j.row("pr-room:b")->enabled,
  "An unanswered acceptance was not given up after 65 s and said, or left the list blocked");
 Answer(j,Op::ConductAccept);
 Check(j.lastAdmission()==refused,"An acceptance answered after it was given up asked for the room again");
}

// An acceptance the service could not save is said, and the list is free again with nothing asked for.
void FailedAcceptJourney() {
 Journey j;Listed(j);auto& h=j.h;
 h.Choose("pr-room:b");const auto refused=j.lastAdmission();j.Admit("conduct_required");
 Confirm(j,"conduct-accept");
 Answer(j,Op::ConductAccept,{},"moderation_unavailable");
 Check(j.status==loc::T("public.failure.moderation_unavailable")&&j.row("pr-room:b")&&j.row("pr-room:b")->enabled,
  "A failed acceptance was not said, or left the list blocked");
 Check(j.lastAdmission()==refused,"A failed acceptance asked for the room again");
}

// A door that takes a Steam account says what it needs in its own words, apart
// from Discord's, and opens no gate: the list stays free and nothing more is asked.
void SteamDoorJourney() {
 Journey j;Listed(j);auto& h=j.h;
 for(const char* refusal:{"steam_required","account_required"}){
  h.Choose("pr-room:b");const auto refused=j.lastAdmission();j.Admit(refusal);
  const std::string key=std::string("public.failure.")+refusal;
  Check(j.status==loc::T(key.c_str())&&j.status!=key&&j.status!=loc::T("public.failure.discord_required"),"A Steam door refusal is not said in its own words");
  Check(Screen(j)=="public-rooms"&&Sent(j,Op::ModerationStanding).empty()&&j.lastAdmission()==refused,"A Steam door refusal opened a gate or asked again");
  h.Frame(0,2);
  Check(j.row("pr-room:b")&&j.row("pr-room:b")->enabled,"A Steam door refusal left the list blocked");
 }
 Check(std::string(loc::T("public.failure.steam_required"))!=loc::T("public.failure.account_required"),"The two Steam door refusals say the same");
}

// A create refused for the code of conduct is held with its tables and the room
// it is created as (its type, Wired players only and Max ping): accepting on
// Create asks for it again, and the room it makes is joined with them.
void RefusedCreateJourney() {
 Journey j;Listed(j);auto& h=j.h;
 auto& wanted=h.view.preferences;wanted.roomName="Open Mic";wanted.roomCapacity=6;wanted.roomWiredOnly=true;wanted.roomMaxPingMs=120;h.Frame(0,2);
 h.Choose("pr-create");h.Frame(0,40);
 const auto* saved=Last<commands::SavePreferences>(h.actions);
 Check(saved&&saved->preferences.roomPublic,"Create on Public did not save its visibility");
 h.view.preferences=saved->preferences;h.Frame(0,2);
 h.FocusOn("room-type");h.Press(MenuInput::Right);
 const auto creates=[&]{std::vector<const Command*> out;for(const auto* c:j.requests())if(c->op==Op::RoomCreate)out.push_back(c);return out;};
 h.Choose("host");
 const auto first=j.lastAdmission();
 Check(creates().size()==1&&creates().back()->request==first,"Create did not send a request");
 j.Admit("conduct_required");
 Check(Screen(j)==ModerationGate::ConductScreen,"A create refused for the code of conduct did not open it");
 Confirm(j,"conduct-accept");
 Check(Screen(j)=="create"&&Sent(j,Op::ConductAccept).size()==1&&j.lastAdmission()==first,
  "Accepting did not return to Create and send the acceptance, or the create went before it was saved");
 Answer(j,Op::ConductAccept);
 Check(creates().size()==2&&creates().back()->request==j.lastAdmission()&&j.lastAdmission()>first&&
  creates().back()->roomName=="Open Mic"&&creates().back()->capacity==6,"The held create was not asked for again once the code was accepted");
 j.Admit("","b");
 const auto* join=Last<commands::JoinRoom>(h.actions);
 Check(j.joins()==1&&join&&join->createdRules&&*join->createdRules==netplay::TableSetup::Same(h.view.preferences.publicTableRules),
  "The room the held create made was not joined with its tables");
 Check(join&&join->charter.type==room::RoomType::Arcade&&join->charter.wiredOnly&&join->charter.maxPingMs==120,
  "The room the held create made was not joined as the room chosen");
}

// What each page says (ModerationGate::ConductNotice, CaseNotice): the code's four parts under Accept; a case's
// heading and effect by its kind, the moderator's reason in their words, when it ends, and the acknowledgement
// only a warning asks for.
void NoticePages() {
 using Severity=ui::ModerationNotice::Severity;
 const std::uint64_t until=4102444800;
 const auto conduct=ModerationGate::ConductNotice();
 Check(conduct.severity==Severity::Notice&&conduct.heading==loc::T("conduct.intro")&&conduct.lead==loc::T("conduct.intro_detail")&&conduct.primary=="conduct-accept",
  "The code of conduct's page does not open on its introduction, or Accept is not its button");
 Check(conduct.parts.size()==4&&conduct.parts.front().heading==loc::T("conduct.respect")&&conduct.parts.back().text==loc::T("conduct.consequences_detail")&&
  !conduct.reason&&!conduct.ends&&!conduct.appeal,"The code of conduct's page does not say its four parts, or says a case's");
 const auto warning=ModerationGate::CaseNotice(Case{7,Kind::Warning,"Slurs in chat",0});
 Check(warning.severity==Severity::Warning&&warning.heading==loc::T("moderation.warning_title")&&warning.lead==loc::T("moderation.warning_detail"),
  "A warning's page does not say it is a warning and what it asks");
 Check(warning.reason&&warning.reason->heading==loc::T("moderation.reason")&&warning.reason->text=="Slurs in chat","A warning's page does not show the moderator's reason in their words");
 Check(!warning.ends&&warning.appeal&&warning.primary=="case-acknowledge","A warning's page shows an end, no way to appeal, or cannot be acknowledged");
 const auto mute=ModerationGate::CaseNotice(Case{8,Kind::Mute,"Spam",until});
 Check(mute.severity==Severity::Notice&&mute.heading==loc::T("moderation.mute_title")&&mute.lead==loc::T("moderation.mute_detail")&&mute.primary.empty(),
  "A mute's page does not say what a mute does, or asks for an acknowledgement");
 Check(mute.ends&&mute.ends->label==loc::T("moderation.ends")&&mute.ends->value==LocalTime(until)&&mute.ends->note==loc::T("moderation.ends_detail"),
  "A mute's page does not say when it ends, in this PC's time");
 const auto timeout=ModerationGate::CaseNotice(Case{9,Kind::Timeout,"Harassment",until});
 Check(timeout.severity==Severity::Barred&&timeout.heading==loc::T("moderation.timeout_title")&&timeout.lead==loc::T("moderation.timeout_detail")&&timeout.ends&&timeout.primary.empty(),
  "A timeout's page does not say what keeps the player out and until when");
 const auto ban=ModerationGate::CaseNotice(Case{10,Kind::Ban,"",0});
 Check(ban.severity==Severity::Barred&&ban.heading==loc::T("moderation.ban_title")&&ban.ends&&ban.ends->value==loc::T("moderation.never_ends")&&ban.ends->note.empty(),
  "A ban with no end does not say so, or names a time zone for no time");
 Check(!ban.reason,"A case with no reason shows an empty one");
 // Speech reads a page from its heading on, the reason among it, and nothing empty.
 const auto words=warning.Words();
 Check(!words.empty()&&words.front()==warning.heading&&std::find(words.begin(),words.end(),"Slurs in chat")!=words.end()&&
  std::find(words.begin(),words.end(),std::string())==words.end(),"A page's words for speech are out of order, lack the reason, or hold an empty part");
 // A ban with no reason and no end still says every part it shows, the empty ones left out.
 const auto banWords=ban.Words();
 Check(banWords.front()==ban.heading&&std::find(banWords.begin(),banWords.end(),loc::T("moderation.never_ends"))!=banWords.end()&&
  std::find(banWords.begin(),banWords.end(),ban.appeal->text)!=banWords.end()&&std::find(banWords.begin(),banWords.end(),std::string())==banWords.end(),
  "A ban's words for speech lack its end or its appeal, or hold an empty part");
}
}

void RunPublicRoomsModerationJourneys() {
 NoticePages();
 ConductAndWarningJourney();
 SanctionJourney();
 LeaveGateJourney();
 ConductLaterJourney();
 UnansweredAcceptJourney();
 FailedAcceptJourney();
 RefusedCreateJourney();
 SteamDoorJourney();
}
