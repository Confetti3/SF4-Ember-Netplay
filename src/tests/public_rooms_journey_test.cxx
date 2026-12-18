// The public room journeys: the list a player opens from Online play, a ticket
// for the room they press, the join that follows its admission, a refusal in
// words, Create on Public, the order, the filter, Quick join and the refresh by
// itself. The runtime's answers are the view's fields. The setup and room link
// journeys are in public_rooms_setup_journey_test.cxx.
#include "public_rooms_journey_support.hxx"
#include "../netplay/CreatedRules.hxx"
namespace {
// Online play offers Public rooms; opening it waits for the Ember ID's services
// and then asks the service for the list; rooms show their name, players and
// whether a match is on; an empty list and a failed one say so.
void ListJourney(){
 Journey j;auto& h=j.h;
 h.Screen("online");Check(j.row("public-rooms")&&j.row("public-rooms")->enabled,"Online play does not offer Public rooms");
 Check(j.row("relay")&&j.row("relay")->info&&j.row("network")&&j.row("network")->info,"The route rows lost their information role");
 h.Choose("public-rooms");h.Frame(0,2);
 // Home already asks for the trusted services in the background; Public rooms
 // waits for that answer rather than asking again.
 Check(j.identity().size()==1&&j.identity().back()->op==IdentityOp::BridgeList,"Opening Public rooms did not wait for the Ember ID's services");
 Check(j.row("pr-checking")&&!j.row("pr-create"),"A list was offered before the Ember ID answered");
 Check(j.requests().empty(),"The list was asked for before a service was known");
 j.answerIdentityUntilIdle();
 Check(j.requests().size()==1&&j.requests().back()->op==Op::RoomList&&j.requests().back()->bridgeId=="brg_1",
  "Opening Public rooms did not ask the trusted service for the list");
 h.view.publicRooms.bridge="brg_1";h.view.publicRooms.loading=true;h.Frame();
 Check(j.status==loc::T("public.loading"),"A refresh in flight is not shown");
 // Nothing is listed yet: the toolbar waits, and the loading card stands in for the rooms.
 Check(j.row("pr-loading")&&j.row("pr-loading")->wide&&j.row("pr-quick")&&!j.row("pr-quick")->enabled&&!j.row("pr-room:a"),"The first load has no loading card");
 auto friday=MakeRoom("a","Friday Night",3,8);friday.hostName="Ken";friday.createdAt=100;
 auto match=MakeRoom("b","金曜ルーム",2,4,1);match.createdAt=200;
 // Full House's creator hid their area: its row names no place.
 auto full=MakeRoom("c","Full House",4,4);full.area=Area::None;
 j.List({friday,match,full});
 // The toolbar is three grid cells: Quick join, Create room, Paste room link; the filter's four rows and the rooms follow, full width.
 std::vector<std::string> order;for(const auto& r:j.rows)order.push_back(r.id);
 Check(order==std::vector<std::string>({"pr-quick","pr-create","pr-paste","pr-filters","pr-room:a","pr-room:b","pr-room:c"}),"The list is not Quick join, Create room, Paste room link, Filters and then the rooms");
 Check(!j.row("pr-refresh")&&!j.row("pr-needs-id"),"The list kept a Refresh or needs-ID row");
 for(const char* cell:{"pr-quick","pr-create","pr-paste"})Check(j.row(cell)&&!j.row(cell)->wide&&j.row(cell)->enabled&&!j.row(cell)->hint.empty(),"A toolbar cell is missing, wide or disabled");
 // Friday Night came from a bridge without room details, so its card is the short one.
 Check(j.row("pr-room:a")->wide&&j.row("pr-room:a")->height==72,"A room without details is not the short full-width card");
 for(const char* room:{"pr-room:b","pr-room:c"})Check(j.row(room)->wide&&j.row(room)->height==100,"A room is not a full-width card");
 Check(j.row("pr-quick")->label==loc::T("public.quick")&&j.row("pr-create")->label==loc::T("public.create_room")&&j.row("pr-paste")->label==loc::T("public.paste_link"),"A toolbar cell has the wrong label");
 Check(j.row("pr-filters")&&j.row("pr-filters")->wide&&j.row("pr-filters")->enabled&&!j.row("pr-filters")->adjustable&&j.row("pr-filters")->label==loc::T("public.filters")&&
  j.row("pr-filters")->value==loc::T("public.filter_summary_all"),"The Filters row does not start on all rooms");
 const auto* first=j.row("pr-room:a");const auto* second=j.row("pr-room:b");
 Check(first->label=="Friday Night"&&first->userText&&first->value.empty()&&first->hint==loc::T("online.join"),"A room does not show its name and Join");
 Check(second->label=="金曜ルーム"&&second->userText,"A room name is not drawn as player text");
 // With details the row names the host and seats, without them the name and seats; then the creator's area, when they gave one.
 const std::string area=" "+loc::Tf("public.room_detail_area",loc::T("area.nae"));
 Check(first->detail==loc::Tf("public.room_detail_host","Ken",3u,8u)+area&&first->detailText==DetailText::Name,"A room's detail does not name its host, seats and area");
 Check(second->detail==loc::Tf("public.room_detail_seats","金曜ルーム",2u,4u)+area+"\n"+loc::Tf("public.room_detail_matches",1u)&&second->detailText==DetailText::Name,
  "A room with a match on and no details does not say so");
 Check(j.row("pr-room:c")->detail==loc::Tf("public.room_detail_seats","Full House",4u,4u)&&!j.row("pr-room:c")->enabled,"A full room without an area is not shown disabled and without a place");
 // Options refreshes by hand: Updating... while it is in flight; a failed refresh is said once.
 const auto before=j.lists();
 h.Press(MenuInput::Options);
 Check(j.lists()==before+1&&j.requests().back()->op==Op::RoomList,"Options did not ask for the list");
 h.view.publicRooms.loading=true;h.Frame();
 Check(j.status==loc::T("public.updating"),"A refresh the player asked for does not say Updating");
 Check(j.row("pr-room:a"),"A refresh emptied the list");
 h.view.publicRooms.loading=false;h.view.publicRooms.error="bridge_unreachable";++h.view.publicRooms.listed;h.Frame(0,2);
 Check(j.status==loc::T("public.failure.unavailable"),"A failed refresh was not put in words");
 Check(j.row("pr-room:a")&&!j.row("pr-error"),"A failed refresh took the listed rooms away");
 // No rooms: the empty state, not a bare list; its action is Create room.
 h.view.publicRooms.error.clear();h.view.publicRooms.rooms.clear();++h.view.publicRooms.listed;h.Frame(0,2);
 Check(j.row("pr-none")&&!j.row("pr-none")->info&&j.row("pr-none")->wide&&j.row("pr-none")->label==loc::T("public.none_all")&&j.row("pr-none")->hint==loc::T("public.create_room")&&!j.row("pr-room:a"),"An empty list has no empty state");
 // Nothing listed and the refresh failed: the failure is the card, with its action Try again, and no notice besides.
 h.Wait(7); // the earlier failure's notice has run out
 h.view.publicRooms.error="bridge_unreachable";++h.view.publicRooms.listed;h.Frame(0,2);
 Check(j.row("pr-error")&&j.row("pr-error")->label==loc::T("public.failure.unavailable")&&j.row("pr-error")->hint==loc::T("public.try_again")&&!j.row("pr-none"),"A failed refresh with nothing listed has no error card");
 Check(j.status!=loc::T("public.failure.unavailable"),"A failure with an error card was also said as a notice");
 const auto asked=j.lists();h.Choose("pr-error");
 Check(j.lists()==asked+1,"The error card did not ask for the list again");
 // Back leaves the list without sending anything.
 h.Press(MenuInput::Back);Check(h.shell.Navigation().Screen()=="online","Back did not leave Public rooms");
}

// Pressing a room asks for its ticket; the admission that answers joins with
// the room host's invitation and the ticket as received; a refusal is a
// sentence and joins nothing; a hidden overlay does not join later.
void JoinJourney(){
 Journey j;auto& h=j.h;j.OpenList();
 j.List({MakeRoom("a","Friday Night",3,8),MakeRoom("b","Open Mic",2,4)});
 h.Choose("pr-room:b");
 Check(j.requests().back()->op==Op::RoomTicket&&j.requests().back()->roomId=="b"&&j.requests().back()->bridgeId=="brg_1",
  "Pressing a room did not ask for its ticket");
 Check(j.status==loc::T("room.joining_status")&&j.row("pr-room:b")->value==loc::T("public.joining_value")&&!j.row("pr-room:a")->enabled&&!j.row("pr-create")->enabled&&!j.row("pr-quick")->enabled,
  "A room being joined is not shown as pending");
 // Stop joining is the first wide row; it drops the request, so its answer joins nothing.
 {std::vector<std::string> wide;for(const auto& r:j.rows)if(r.wide)wide.push_back(r.id);
  Check(!wide.empty()&&wide.front()=="pr-stop","Stop joining is not the first wide row while a room is asked for");}
 h.Choose("pr-stop");
 Check(!j.row("pr-stop")&&j.row("pr-room:b")&&j.row("pr-room:b")->enabled&&j.row("pr-room:b")->value.empty(),"Stop joining left the list blocked");
 j.Admit();Check(j.joins()==0,"A stopped request joined");
 h.Choose("pr-room:b");
 const auto asked=j.requests().size();h.Choose("pr-room:a");
 Check(j.requests().size()==asked,"A second room was asked for while one is pending");
 Check(j.joins()==0,"A room was joined before its admission arrived");
 j.Admit();
 Check(j.joins()==1&&Is<commands::JoinRoom>(h.actions.back(),[&](const commands::JoinRoom& join){return join.invitation=="sf4e3:host-invitation"&&
  join.publicTicket=="{\"ticket\":{\"room_id\":\"b\"},\"kid\":\"k1\",\"signature\":\"sig\"}"&&
  join.generation==h.view.session.generation;}),"The admission did not join with the invitation and the ticket");
 const auto joined=j.joins();h.Frame(0,5);Check(j.joins()==joined,"An admission joined twice");
 // The room opens: the controller's own opening state takes over the screen.
 h.view.session.room=netplay::RoomState::Opening;h.view.session.generation.room=1;h.Frame(0,2);
 Check(j.row("cancel-open")&&j.status==loc::T("room.joining_status"),"A room being joined has no Stop row");
 Check(j.row("pr-opening")&&j.row("pr-opening")->label=="Open Mic"&&j.row("pr-opening")->value==loc::T("public.connecting")&&j.rows.back().id=="cancel-open"&&!j.row("pr-quick"),
  "A room being joined has no card of its own");
 Check(h.shell.Navigation().Focus()=="cancel-open","The cursor does not wait on Stop joining");
 // Back from Home returns to this screen, not the Join screen: a public room is joined from here.
 h.Screen("home");h.Press(MenuInput::Back);Check(h.shell.Navigation().Screen()=="public-rooms","An opening public room did not return to Public rooms");
 // In the room, then out of it: the player is back on the list they joined it from, not Home.
 h.view.session.room=netplay::RoomState::Joined;h.view.room.roomEpoch=9;h.view.room.localMember=1;h.view.room.serverOwned=true;
 {room::Member local;local.id=1;local.name="Local";h.view.room.members.push_back(local);}
 h.Frame(0,2);Check(h.shell.Navigation().Screen()=="room","The public room joined did not open");
 // Leave passes through Closing for a few frames, as the session does.
 h.view.session.room=netplay::RoomState::Closing;h.Frame(0,2);
 h.view.session.room=netplay::RoomState::Idle;h.view.session.generation.room=0;h.view.room=room::Snapshot();h.Frame(0,2);
 Check(h.shell.Navigation().Screen()=="public-rooms","Leaving a public room did not return to Public rooms");
 // Each refusal, in words, and none joins.
 const std::pair<const char*,const char*> refusals[]={
  {"room_full","public.failure.room_full"},{"banned","public.failure.banned"},{"room_not_found","public.failure.room_not_found"},{"room_not_open","public.failure.room_not_open"},
  {"room_limit","public.failure.room_limit"},{"room_limit_own_room","public.failure.room_limit_own_room"},{"room_limit_network","public.failure.room_limit_network"},{"unsupported_build","public.failure.unsupported_build"},{"invalid_name","public.failure.invalid_name"},{"rooms_unavailable","public.failure.rooms_unavailable"},
  {"room_locked","public.failure.room_locked"},{"unavailable","public.failure.unavailable"},{"untrusted_signature","public.failure.untrusted"},{"binding_mismatch","public.failure.untrusted"},
  {"internal","public.failure.internal"},{"helper_unavailable","public.failure.helper"}};
 for(const auto& refusal:refusals){
  h.Choose("pr-room:b");j.Admit(refusal.first);
  Check(j.status==loc::T(refusal.second),"A refused ticket did not say why");
  Check(!j.row("pr-room:b")||j.row("pr-room:b")->enabled,"A refusal left the list blocked");
 }
 h.Choose("pr-room:b");j.Admit("bridge_unreachable");Check(j.status==loc::T("public.failure.unavailable"),"A failure from the helper was not put in words");
 h.Choose("pr-room:b");j.Admit("something_new");Check(j.status==loc::Tf("identity.failure.other","something_new"),"An unknown refusal has no fallback sentence");
 Check(j.joins()==joined,"A refusal joined a room");
 // The overlay is hidden while the ticket is asked for: it joins nothing when it returns.
 h.Choose("pr-room:b");h.shell.Conceal();j.Admit();
 Check(j.joins()==joined,"An admission that arrived while Ember was hidden joined later");
}

// Every create and ticket request has its own identity, and only its own answer
// acts. A request abandoned by hiding the overlay is not joined when it
// completes, even after the player has chosen another room; the later choice
// is accepted and joins with its own invitation and ticket.
void AbandonedRequestJourney(){
 Journey j;auto& h=j.h;j.OpenList();
 j.List({MakeRoom("a","Friday Night",3,8),MakeRoom("b","Open Mic",2,4)});
 h.Choose("pr-room:a");
 const auto first=j.lastAdmission();
 Check(first!=0&&j.requests().back()->roomId=="a","Pressing a room did not send a request with an identity");
 h.shell.Conceal();
 // The overlay returns: the player is not waiting any more, and picks the other room.
 h.Frame(0,2);
 Check(j.status!=loc::T("room.joining_status")&&j.row("pr-room:b")&&j.row("pr-room:b")->enabled,"Reopening left the abandoned request blocking the list");
 h.Choose("pr-room:b");
 const auto second=j.lastAdmission();
 Check(second>first&&j.requests().back()->roomId=="b","The room chosen after reopening was not sent as a newer request");
 Check(j.status==loc::T("room.joining_status")&&j.row("pr-room:b")->value==loc::T("public.joining_value"),"The new choice is not shown as pending");
 // The abandoned request completes first: nothing joins, and the new choice still waits.
 j.AdmitAs(first,"","a","sf4e3:room-a-invitation","{\"ticket\":{\"room_id\":\"a\"},\"kid\":\"k1\",\"signature\":\"a\"}");
 Check(j.joins()==0,"An abandoned admission was joined");
 Check(j.status==loc::T("room.joining_status"),"A stale answer ended the wait for the room chosen later");
 h.Frame(0,5);Check(j.joins()==0,"An abandoned admission joined on a later frame");
 // The chosen room's own answer joins with its invitation and ticket.
 j.AdmitAs(second,"","b","sf4e3:room-b-invitation","{\"ticket\":{\"room_id\":\"b\"},\"kid\":\"k1\",\"signature\":\"b\"}");
 Check(j.joins()==1&&Is<commands::JoinRoom>(h.actions.back(),[](const commands::JoinRoom& join){return join.invitation=="sf4e3:room-b-invitation"&&
  join.publicTicket=="{\"ticket\":{\"room_id\":\"b\"},\"kid\":\"k1\",\"signature\":\"b\"}";}),"The chosen room was not joined with its own admission");
 // A request that was never abandoned still joins once, and an old answer replayed does not join again.
 h.Frame(0,5);Check(j.joins()==1,"An admission joined twice");
 j.AdmitAs(first);Check(j.joins()==1,"A replayed answer to an old request joined");
}

// The same for a created room: hiding the overlay abandons it. The room it
// made is never entered, and the service closes a room nobody enters; the next
// create is a new request that joins with its own admission.
void AbandonedCreateJourney(){
 Journey j;auto& h=j.h;j.OpenList();
 j.List({MakeRoom("a","Friday Night",3,8)});
 h.view.preferences.roomName="Open Mic";h.view.preferences.roomCapacity=6;h.Frame(0,2);
 h.Choose("pr-create");h.Frame(0,40);
 const auto* saved=Last<commands::SavePreferences>(h.actions);
 Check(saved,"The visibility was not saved");
 h.view.preferences=saved->preferences;h.Frame(0,2);
 h.Choose("host");
 const auto first=j.lastAdmission();
 Check(first!=0&&j.requests().back()->op==Op::RoomCreate&&j.status==loc::T("room.creating_status"),"Create did not send a request");
 h.shell.Conceal();h.Frame(0,2);
 Check(j.status!=loc::T("room.creating_status")&&j.row("host")&&j.row("host")->enabled,"Reopening left the abandoned create pending");
 j.AdmitAs(first,"","b","sf4e3:abandoned-room");
 Check(j.joins()==0,"A room created before the overlay was hidden was joined");
 h.Choose("host");
 const auto second=j.lastAdmission();
 Check(second>first,"A create after reopening was not a newer request");
 j.AdmitAs(first,"","b","sf4e3:abandoned-room");
 Check(j.joins()==0,"The abandoned create's answer joined while the new one waited");
 j.AdmitAs(second,"","c","sf4e3:second-room");
 Check(j.joins()==1&&Is<commands::JoinRoom>(h.actions.back(),[](const commands::JoinRoom& join){return join.invitation=="sf4e3:second-room";}),"The new create did not join with its own admission");
}

// Create on Public sends room_create with the room's name and capacity, never
// a private host; its rules are offered, apart from a private room's; the
// admission joins; Private is unchanged.
void CreateJourney(){
 Journey j;auto& h=j.h;j.OpenList();
 j.List({MakeRoom("a","Friday Night",3,8)});
 h.view.preferences.roomName="Open Mic";h.view.preferences.roomCapacity=6;h.Frame(0,2);
 h.Choose("pr-create");
 Check(h.shell.Navigation().Screen()=="create"&&j.row("visibility")&&j.row("visibility")->value==loc::T("public.visibility.public"),
  "Create public room did not open Create on Public");
 Check(j.row("set-length")&&j.row("set-length")->value==SetLengthText(room::SetFormat::Ft2)&&j.row("rotation")&&
  j.row("rotation")->value==RotationText(room::RotationMode::WinnerStays)&&j.row("rounds")&&j.row("room-name")&&j.row("capacity"),
  "Create on Public did not offer the rules at the public default");
 Check(j.row("host")&&j.row("host")->label==loc::T("public.create")&&j.row("host")->enabled,"Create is not Create public room");
 // The choice is saved with the other room defaults.
 h.Frame(0,40);
 const auto* saved=Last<commands::SavePreferences>(h.actions);
 Check(saved&&saved->preferences.roomPublic,"The visibility was not saved with the room defaults");
 h.view.preferences=saved->preferences;h.Frame(0,2);
 h.Choose("host");
 Check(j.requests().back()->op==Op::RoomCreate&&j.requests().back()->roomName=="Open Mic"&&j.requests().back()->capacity==6&&
  j.requests().back()->bridgeId=="brg_1","Create did not send the name and capacity");
 Check(j.hosts()==0,"A public room opened a private room");
 Check(j.status==loc::T("room.creating_status")&&!j.row("host")->enabled,"A room being created is not shown as pending");
 j.Admit("","b");
 Check(j.joins()==1&&Is<commands::JoinRoom>(h.actions.back(),[](const commands::JoinRoom& join){return join.invitation=="sf4e3:host-invitation"&&!join.publicTicket.empty();}),"The new room's admission did not join");
 // A refusal says why on Create and the player can try again.
 h.Choose("host");j.Admit("room_limit");
 Check(j.status==loc::T("public.failure.room_limit")&&j.row("host")->enabled&&j.joins()==1,"A refused create did not say why");
 // A room of the player's own still open is told apart from a full room server.
 h.Choose("host");j.Admit("room_limit_own_room");
 Check(j.status==loc::T("public.failure.room_limit_own_room")&&j.status!=loc::T("public.failure.room_limit")&&j.row("host")->enabled&&j.joins()==1,
  "A create refused for the player's own open room did not say so");
 // Without a trusted service Create cannot send, and says why.
 h.view.identity.bridges.clear();h.Screen("home");h.Screen("create");j.answerIdentityUntilIdle();
 Check(j.row("host")&&!j.row("host")->enabled&&j.row("host")->detail==loc::T("public.create_needs_id"),"Create public room was offered without an Ember ID");
 h.view.identity.bridges={{"brg_1","https://bridge.example","Example"}};
 // Private again: the rules return and Create hosts as before.
 h.Screen("home");h.Screen("create");j.answerIdentityUntilIdle();
 h.FocusOn("visibility");h.Press(MenuInput::Left);
 Check(j.row("visibility")->value==loc::T("public.visibility.private")&&j.row("rounds")&&j.row("host")->label==loc::T("online.create"),"Private did not bring the rules back");
 const auto asked=j.requests().size();h.Choose("host");
 Check(j.hosts()==1&&j.requests().size()==asked,"A private room did not host as before");
}

// Opens Create on Public, picks first to 3, loser stays, and creates the room.
// The new room's join carries those rules; the shell sends nothing else.
static const commands::JoinRoom& CreateWithChosenRules(Journey& j){
 auto& h=j.h;j.OpenList();
 j.List({});
 h.view.preferences.roomName="Open Mic";h.Frame(0,2);
 h.Choose("pr-none");
 Check(h.shell.Navigation().Screen()=="create","Create room did not open Create");
 h.FocusOn("set-length");h.Press(MenuInput::Right);
 h.FocusOn("rotation");h.Press(MenuInput::Right);
 Check(j.row("set-length")->value==SetLengthText(room::SetFormat::Ft3)&&j.row("rotation")->value==RotationText(room::RotationMode::LoserStays),
  "The public rules did not step");
 // Each save is acknowledged, as the runtime does, so the next one follows.
 bool savedAny=false;
 for(int i=0;i<4;++i){
  h.Frame(0,40);
  const auto* last=Last<commands::SavePreferences>(h.actions);
  if(last){savedAny=true;h.view.preferences=last->preferences;}
 }
 const auto& saved=h.view.preferences;
 Check(savedAny&&saved.publicTableRules.format==room::SetFormat::Ft3&&
  saved.publicTableRules.rotation==room::RotationMode::LoserStays&&saved.tableRules==room::Rules(),
  "The public rules were not saved apart from a private room's");
 h.Frame(0,2);
 h.Choose("host");j.Admit("","b");
 Check(j.joins()==1,"The new room's admission did not join");
 const auto* join=Last<commands::JoinRoom>(h.actions);
 Check(join&&join->createdRules&&*join->createdRules==netplay::TableSetup::Same(saved.publicTableRules),"The created room's join did not carry the chosen rules");
 return *join;
}

// Create on Public with rules of the player's own: the runtime sets them on
// the new room's tables, one at a time, each confirmed by the room before the
// next. It goes on with Ember hidden right after the first is sent, and the
// shell sends no rules of its own, shown or hidden. A room joined from the
// list carries no rules.
// Create on Public carries the room's delay policy: nothing for the shared delay,
// own_delay for each player's own, which an older service refuses in words; and
// a listed room that has it shows more than the short card.
// Create › Template sets the rows from a saved room, and the new room's join
// carries each table's rules and name from it.
void TemplateJourney(){
 Journey j;auto& h=j.h;
 netplay::RoomTemplate saved;saved.name="Friday casuals";saved.roomName="Casuals";saved.capacity=12;saved.isPublic=true;
 saved.tables=netplay::TableSetup::Same(room::PublicRoomRules());
 saved.tables.rules[0].format=room::SetFormat::Ft3;saved.tables.rules[1].format=room::SetFormat::Ft5;saved.tables.names[0]="Beginners";
 h.view.preferences.roomTemplates={saved};
 j.OpenList();j.List({});h.Frame(0,2);
 h.Choose("pr-none");
 Check(j.row("template")&&j.row("template")->value==std::string(loc::T("room.template.none"))&&!j.row("delete-template"),"Create did not start without a template");
 h.FocusOn("template");h.Press(MenuInput::Right);
 Check(j.row("template")->value=="Friday casuals"&&j.row("room-name")->value=="Casuals"&&j.row("capacity")->value=="12"&&
  j.row("set-length")->value==SetLengthText(room::SetFormat::Ft3)&&j.row("delete-template"),"The template did not set Create's rows");
 // The rows' save is acknowledged, as the runtime does.
 h.Frame(0,40);
 const auto* save=Last<commands::SavePreferences>(h.actions);
 if(save)h.view.preferences=save->preferences;
 h.Frame(0,2);
 h.Choose("host");j.Admit("","b");
 const auto* join=Last<commands::JoinRoom>(h.actions);
 Check(join&&join->createdRules&&*join->createdRules==saved.tables,"The room's join did not carry the template's tables");
}
// Create keeps its rows as a template without opening a room: the same name
// saves over it, and the new template is offered on the next visit.
void SaveTemplateFromCreateJourney(){
 Journey j;auto& h=j.h;
 h.view.preferences.roomName="Casuals";h.view.preferences.roomCapacity=12;h.view.preferences.publicTableRules.format=room::SetFormat::Ft5;
 // A player whose private rooms are Hidden; the template saved on Public keeps that choice.
 h.view.preferences.roomFriendsHidden=true;
 j.OpenList();j.List({});h.Frame(0,2);
 h.Choose("pr-none");
 Check(j.row("save-template")&&!j.row("template"),"Create offered no way to save before any template exists");
 const auto save=[&](const char* name){
  h.Choose("save-template");
  Check(h.shell.Navigation().Editing(),"Save as template did not open its editor");
  h.shell.Navigation().Draft(name);
  auto* editor=ImGui::FindWindowByName("###EditText");Check(editor!=nullptr,"The template editor was not drawn");
  if(auto* input=ImGui::GetInputTextState(editor->GetID("##Draft")))input->ReloadUserBufAndMoveToEnd();
  h.Frame();h.Press(MenuInput::Select);
  h.Frame(0,40);
  const auto* saved=Last<commands::SavePreferences>(h.actions);
  Check(saved!=nullptr,"Saving a template did not save the preferences");
  if(saved)h.view.preferences=saved->preferences;
  h.Frame(0,2);
 };
 save("Friday casuals");
 const auto& templates=h.view.preferences.roomTemplates;
 Check(templates.size()==1&&templates[0].name=="Friday casuals"&&templates[0].roomName=="Casuals"&&templates[0].capacity==12&&templates[0].isPublic&&
  templates[0].tables==netplay::TableSetup::Same(templates[0].tables.rules[0])&&templates[0].tables.rules[0].format==room::SetFormat::Ft5,"The template did not keep Create's rows");
 Check(j.joins()==0&&!Last<commands::HostRoom>(h.actions),"Saving a template opened a room");
 Check(j.row("template")&&j.row("template")->value==std::string(loc::T("room.template.none")),"The saved template was not offered on Create");
 Check(templates[0].friendsHidden,"A template saved on Public lost the Hidden choice");
 // The same name, with a changed row, saves over the template instead of being refused.
 h.FocusOn("capacity");h.Press(MenuInput::Left);
 const int capacity=std::stoi(j.row("capacity")->value);
 Check(capacity!=12,"The capacity row did not change");
 save("Friday casuals");
 Check(h.view.preferences.roomTemplates.size()==1&&h.view.preferences.roomTemplates[0].capacity==capacity,"The same name did not save over the template");
 // The row shows the template just saved. Picking it again leaves the player's Hidden default as it was.
 Check(j.row("template")&&j.row("template")->value=="Friday casuals","The template saved was not the one shown");
 h.FocusOn("template");h.Press(MenuInput::Right);h.Press(MenuInput::Right);
 Check(j.row("template")->value=="Friday casuals","The template could not be picked again");
 h.Frame(0,40);
 const auto* picked=Last<commands::SavePreferences>(h.actions);
 Check(picked&&picked->preferences.roomFriendsHidden&&picked->preferences.roomCapacity==capacity,"Picking a public template reset the Hidden default");
}
void OwnDelayJourney(){
 Journey j;auto& h=j.h;j.OpenList();
 j.List({MakeRoom("a","Friday Night",3,8)});
 // A player who chose the same delay for both (each player's own is the default).
 h.view.preferences.roomName="Open Mic";h.view.preferences.roomCapacity=6;h.view.preferences.roomDelayPolicy=room::DelayPolicy::Shared;h.Frame(0,2);
 h.Choose("pr-create");
 // Create on Public saves its visibility with the room defaults; the runtime has that save before the next one is sent.
 const auto settle=[&]{
  h.Frame(0,40);
  const auto* last=Last<commands::SavePreferences>(h.actions);
  Check(last,"The room defaults were not saved");
  if(!last)return room::DelayPolicy::Shared;
  h.view.preferences=last->preferences;h.Frame(0,2);return last->preferences.roomDelayPolicy;
 };
 Check(settle()==room::DelayPolicy::Shared,"Create on Public saved a delay policy nobody chose");
 Check(j.row("delay-policy")&&j.row("delay-policy")->value==loc::T("room.delay_policy.shared"),"Create on Public did not offer the delay policy as the same for both");
 h.Choose("host");
 Check(j.requests().back()->op==Op::RoomCreate&&!j.requests().back()->ownDelay,"A room with the shared delay asked for each player's own");
 j.Admit("unavailable");
 h.FocusOn("delay-policy");h.Press(MenuInput::Right);
 Check(j.row("delay-policy")->value==loc::T("room.delay_policy.own"),"The delay policy did not turn to each player's own");
 // The choice is saved with the room defaults, and the room asks for it.
 Check(settle()==room::DelayPolicy::Own,"The delay policy was not saved with the room defaults");
 h.Choose("host");
 Check(j.requests().back()->op==Op::RoomCreate&&j.requests().back()->ownDelay&&j.requests().back()->roomName=="Open Mic"&&
  j.hosts()==0,"A room for each player's own delay did not ask for it");
 // A service that predates the option refuses it, and says so: the player may choose again.
 j.Admit("own_delay_unsupported");
 Check(j.status==loc::T("public.failure.own_delay_unsupported")&&j.row("host")->enabled&&j.joins()==0,"A refusal of each player's own delay did not say why");
 Check(std::string(loc::T("public.failure.own_delay_unsupported"))!=std::string(loc::T("public.failure.unavailable")),"The refusal reads as a general failure");
 // A listed room with its own delay is not the short card: it says so.
 h.Screen("public-rooms");h.Frame(0,2);
 auto own=MakeRoom("o","Own Delay Room",2,4);own.ownDelay=true;
 j.List({MakeRoom("a","Friday Night",3,8),own});
 Check(j.row("pr-room:a")->height==72&&j.row("pr-room:o")->height==100,"A room with its own delay was drawn as the short card");
}

void CreateWithRulesJourney(){
 {
  Journey other;other.OpenList();other.List({MakeRoom("a","Friday Night",3,8)});
  other.h.Choose("pr-room:a");other.Admit("","a");
  const auto* join=Last<commands::JoinRoom>(other.h.actions);
  Check(join&&!join->createdRules,"A room joined from the list carried created rules");
 }
 Journey j;auto& h=j.h;
 const auto rules=*CreateWithChosenRules(j).createdRules;
 // The service opened the room at the public default; the creator is in it first, as host.
 room::RoomAuthority authority("Open Mic",8,9,room::PublicRoomRules());
 Check(authority.SetServerOwned(),"The room is not server owned");
 room::MemberProfile profile;profile.admission.account="emb1-creator";
 const auto joined=authority.Join("Player",room::ConnectionRef{"host","1"},false,profile);
 Check(joined.accepted,"The creator could not join");
 const auto creator=joined.snapshot.members.back().id;
 auto& s=h.view.session;s.room=netplay::RoomState::Joined;s.control=netplay::Health::Healthy;s.recovery=netplay::Recovery::None;
 // The runtime's side, ticked whether or not Ember is drawn.
 netplay::CreatedRules runtime;std::uint64_t now=1000,actionId=1;
 runtime.Start(rules,now);
 const auto tick=[&]{
  room::Action action;
  if(!runtime.Next(authority.SnapshotFor(creator),true,now,action))return std::optional<room::Action>();
  action.protocolVersion=room::ProtocolVersion;action.actionId=actionId++;runtime.Sent(action,now);
  return std::optional<room::Action>(action);
 };
 const auto shellRules=[&]{return std::count_if(h.actions.begin(),h.actions.end(),[](const ShellAction& a){
  return RoomActionIs(a,room::ActionKind::SetRules);});};
 h.view.room=authority.SnapshotFor(creator);h.Frame(0,4);
 const auto first=tick();
 Check(first&&first->table==0,"Table 1's rules were not sent first");
 // Ember is hidden now; the room confirms each table while it is.
 h.shell.Conceal();
 const auto hidden=[&]{h.view.room=authority.SnapshotFor(creator);ImGui::NewFrame();
  h.shell.Background(h.view,h.view.room,[&](ShellAction a){h.actions.push_back(a);return true;});ImGui::Render();};
 Check(authority.Apply(creator,*first).accepted,"Table 1's rules were refused");
 for(int table=1;table<static_cast<int>(room::ClassicTableCount);++table){
  hidden();now+=100;
  const auto sent=tick();
  Check(sent&&sent->table==table,"The next table's rules were not sent while Ember was hidden");
  Check(!tick(),"A second table was sent before the last was confirmed");
  Check(authority.Apply(creator,*sent).accepted,"A table's rules were refused");
 }
 hidden();now+=100;
 Check(!tick()&&!runtime.Active()&&std::string(runtime.Ended())=="done","The rules did not finish while Ember was hidden");
 for(std::size_t table=0;table<room::ClassicTableCount;++table)Check(authority.SnapshotView().tables[table].rules==rules.rules[0],"A table did not end up with the chosen rules");
 h.Frame(0,120);
 Check(shellRules()==0,"The shell sent rules of its own");
}

// After a restart with Public saved, going straight to Create waits for the
// Ember ID's services, which Home reads by itself: the host row waits, then
// enables and creates on the approved service. With Private saved nothing more
// is asked, and choosing Public waits for the same read.
void RestoredCreateJourney(){
 {
  Journey j;auto& h=j.h;
  h.view.preferences.roomPublic=true;h.view.preferences.roomName="Open Mic";h.view.preferences.roomCapacity=6;h.Frame(0,2);
  h.Screen("create");h.Frame(0,2);
  Check(j.identity().size()==1&&j.identity().back()->op==IdentityOp::BridgeList,"Create on a saved Public did not wait for the Ember ID's services");
  Check(j.row("host")&&!j.row("host")->enabled&&j.row("host")->detail==loc::T("public.create_needs_id"),"Create public room was offered before the service was known");
  j.answerIdentityUntilIdle();
  Check(h.shell.Navigation().Screen()=="create"&&j.row("host")&&j.row("host")->enabled&&j.row("host")->label==loc::T("public.create"),
   "Create public room stayed disabled after the Ember ID answered");
  const auto asked=j.identity().size();h.Frame(0,10);
  Check(j.identity().size()==asked,"Create asked the Ember ID again while it was selected");
  Check(j.requests().empty(),"Create sent a service request before it was pressed");
  h.Choose("host");
  Check(j.requests().size()==1&&j.requests().back()->op==Op::RoomCreate&&j.requests().back()->bridgeId=="brg_1"&&
   j.requests().back()->roomName=="Open Mic"&&j.requests().back()->capacity==6,"Create did not send room_create to the approved service");
  Check(j.hosts()==0,"A public room opened a private room");
 }
 Journey k;auto& h=k.h;
 k.h.view.preferences.roomPublic=false;h.Frame(0,2);
 h.Screen("create");h.Frame(0,10);
 // Only Home's own read of the services is in flight.
 Check(k.identity().size()==1&&k.requests().empty(),"Create on Private asked the Ember ID or the service");
 // Choosing Public here waits for that read rather than asking again.
 h.FocusOn("visibility");h.Press(MenuInput::Right);h.Frame(0,2);
 Check(k.row("visibility")->value==loc::T("public.visibility.public")&&k.identity().size()==1&&k.identity().back()->op==IdentityOp::BridgeList,
  "Choosing Public did not wait for the Ember ID's services");
 k.answerIdentityUntilIdle();h.Frame(0,10);
 Check(k.row("host")&&k.row("host")->enabled&&k.requests().empty(),"Choosing Public did not select the service");
}

// Whether the status is the list's own count of `rooms` open, with whatever age it gives.
bool CountsRooms(const std::string& status,std::size_t rooms){
 const std::string sample=loc::Tf("public.status_listed",rooms,std::string(""));
 const auto cut=sample.find('');
 return cut!=std::string::npos&&status.size()>cut&&status.compare(0,cut,sample,0,cut)==0;
}
// Launcher --host-public-room: from Home, once the Ember ID's service is
// known, the public room Create would open is asked for with no press; a
// refusal waits 30 s before the next ask, and an admission joins.
// The room creates asked for so far.
std::size_t Creates(Journey& j){
 const auto& sent=j.requests();
 return static_cast<std::size_t>(std::count_if(sent.begin(),sent.end(),[](const auto& r){return r->op==Op::RoomCreate;}));
}
void HostedRoomJourney(){
 Journey j;auto& h=j.h;
 h.view.preferences.roomName="Stream";h.view.preferences.roomCapacity=8;h.Frame(0,2);
 j.answerIdentityUntilIdle();h.Frame(0,10);
 Check(j.requests().empty(),"A public room was asked for without --host-public-room");
 // With the flag Public rooms opens, and asks for the room once the Ember ID's services answer.
 h.view.hostPublicRoom=true;h.Frame(0,2);j.answerIdentityUntilIdle();h.Frame(0,2);
 Check(h.shell.Navigation().Screen()=="public-rooms"&&Creates(j)==1&&j.requests().back()->op==Op::RoomCreate&&j.requests().back()->bridgeId=="brg_1"&&
  j.requests().back()->roomName=="Stream"&&j.requests().back()->capacity==8,"--host-public-room did not ask for its room from Public rooms");
 j.Admit("unavailable");h.Frame(0,60);
 Check(Creates(j)==1,"A refused hosted room was asked for again at once");
 h.Wait(31);h.Frame(0,2);
 Check(Creates(j)==2&&j.requests().back()->op==Op::RoomCreate,"A refused hosted room was not asked for again after 30 s");
 j.Admit();
 Check(j.joins()==1&&j.hosts()==0,"The hosted room's admission did not join it");
}
// A stream PC opens the last public room created here: a one-table King room
// made from a template comes back as one, with that template's tables.
void HostedLastRoomJourney(){
 Journey j;auto& h=j.h;
 netplay::RoomTemplate saved;saved.name="Stream";saved.roomName="Stream room";saved.capacity=8;saved.isPublic=true;
 saved.tables=netplay::TableSetup::Same(room::PublicRoomRules());saved.tables.names[0]="Main stage";
 h.view.preferences.roomTemplates={saved};h.view.preferences.publicRoomType=room::RoomType::King;h.view.preferences.publicRoomTemplate="Stream";h.view.preferences.publicArcadeTables=1;
 h.view.hostPublicRoom=true;h.Frame(0,2);j.answerIdentityUntilIdle();h.Frame(0,2);
 Check(Creates(j)==1&&j.requests().back()->roomName=="Stream room"&&j.requests().back()->capacity==8,"A stream PC did not open its template's room");
 j.Admit();
 const auto* join=Last<commands::JoinRoom>(h.actions);
 Check(join&&join->charter.type==room::RoomType::King&&join->charter.tableCount==1&&join->createdRules&&*join->createdRules==saved.tables,"A stream PC did not open the last room's type and tables");
}

// The list refreshes by itself every 15 s while the screen is open and nothing else
// is going on, and 30 s after a failed refresh; it says so only when the player
// asked, and states how many rooms are open and how long ago they were heard of.
void AutoRefreshJourney(){
 Journey j;auto& h=j.h;j.OpenList();
 Check(j.lists()==1,"Opening Public rooms did not ask for the list once");
 const std::vector<netplay::publicrooms::Room> rooms={MakeRoom("a","Friday Night",3,8),MakeRoom("b","Open Mic",2,4)};
 j.List(rooms);
 auto count=j.lists();
 h.Wait(14);Check(j.lists()==count,"The list was refreshed before 15 s");
 h.Wait(2);Check(j.lists()==count+1&&j.requests().back()->op==Op::RoomList&&j.requests().back()->bridgeId=="brg_1","The list was not refreshed after 15 s");
 // A refresh by itself is silent: no Updating, and the rooms stay.
 h.view.publicRooms.loading=true;h.Frame();
 Check(j.status!=loc::T("public.updating")&&j.status!=loc::T("public.loading")&&j.row("pr-room:a")&&!j.row("pr-loading"),"A refresh nobody asked for was announced or emptied the list");
 j.Answer(rooms);count=j.lists();
 // The status when nothing else speaks: how many rooms, and how long ago.
 Check(j.status==loc::Tf("public.status_listed",std::size_t(2),loc::T("public.updated_now")),"The list's own status is missing");
 h.Wait(5);Check(j.status==loc::Tf("public.status_listed",std::size_t(2),loc::T("public.updated_now")),"Five seconds old is not just now");
 h.Wait(6);Check(j.status==loc::Tf("public.status_listed",std::size_t(2),loc::Tf("public.updated_seconds",11)),"Eleven seconds old is not said in seconds");
 j.Answer(rooms);count=j.lists();
 h.Wait(50);h.Wait(10);Check(j.status==loc::Tf("public.status_listed",std::size_t(2),loc::Tf("public.updated_minutes",1)),"A minute old is not said in minutes");
 // Paused while a request is waiting: joining a room ...
 j.Answer(rooms);count=j.lists();
 h.Choose("pr-room:a");
 h.Wait(20);h.Wait(20);Check(j.lists()==count,"The list was refreshed while a room was being asked for");
 h.Choose("pr-stop");h.Frame();
 Check(j.lists()==count+1,"The list was not refreshed once the room request was dropped");
 // ... while a room is being opened ...
 j.Answer(rooms);count=j.lists();
 h.view.session.room=netplay::RoomState::Opening;h.view.session.generation.room=1;h.Frame(0,2);
 h.Wait(20);Check(j.lists()==count,"The list was refreshed while a room was opening");
 h.view.session.room=netplay::RoomState::Idle;h.view.session.generation.room=0;h.Frame(0,2);
 Check(j.lists()==count+1,"The list was not refreshed once the room was gone");
 // ... while a refresh is on its way ...
 j.Answer(rooms);count=j.lists();
 h.view.publicRooms.loading=true;h.Wait(20);Check(j.lists()==count,"A refresh was asked for over one in flight");
 h.view.publicRooms.loading=false;h.Frame();Check(j.lists()==count+1,"The refresh that waited was not asked for");
 // ... and off the screen, and hidden: reopening asks at once.
 j.Answer(rooms);count=j.lists();
 h.Screen("online");h.Wait(20);Check(j.lists()==count,"The list was refreshed from another screen");
 h.Choose("public-rooms");h.Frame(0,2);Check(j.lists()==count+1,"Reopening Public rooms did not refresh at once");
 j.Answer(rooms);count=j.lists();
 h.shell.Conceal();h.Frame(0,2);Check(j.lists()==count+1,"Showing Ember again did not refresh at once");
 // A failed refresh is said once and the next one waits 30 s; the notice outranks the list's own status.
 j.Answer(rooms);count=j.lists();
 h.view.publicRooms.loading=true;h.Frame();j.Answer(rooms,"bridge_unreachable");
 Check(j.status==loc::T("public.failure.unavailable"),"A failed refresh did not outrank the list's status");
 h.Wait(7);Check(CountsRooms(j.status,2),"The list's status did not return after the notice");
 h.Wait(22);Check(j.lists()==count,"The list was refreshed before the failure's 30 s");
 h.Wait(2);Check(j.lists()==count+1,"The list was not refreshed 30 s after a failure");
 // A room link waiting in the list holds the refresh too.
 j.Answer(rooms);count=j.lists();
 OpenLink(j,LinkBridge,LinkRoom,false);
 Check(j.row("pr-link"),"A waiting room link is not a row");
 h.Wait(20);h.Wait(20);Check(j.lists()==count,"The list was refreshed while a room link waited");
}

// A public room that is created says Creating, not Joining, and returns to
// Create; one pressed in the list returns to Public rooms. The default name is
// the host's, only while the name was never chosen.
void CreateOpeningJourney(){
 {
 Journey j;auto& h=j.h;h.view.preferences.displayName="Ken";h.Frame(0,2);j.OpenList();
 j.List({MakeRoom("a","Friday Night",3,8)});
 h.Choose("pr-create");
 Check(h.shell.Navigation().Screen()=="create"&&j.row("room-name")&&j.row("room-name")->value==loc::Tf("public.default_name","Ken"),"A new public room is not named for its host");
 h.Frame(0,40);
 const auto* saved=Last<commands::SavePreferences>(h.actions);
 Check(saved&&saved->preferences.roomPublic&&saved->preferences.roomName==loc::Tf("public.default_name","Ken"),"The host's name for the room was not saved with the defaults");
 h.view.preferences=saved->preferences;h.Frame(0,2);
 h.Choose("host");
 Check(j.requests().back()->op==Op::RoomCreate&&j.requests().back()->roomName==loc::Tf("public.default_name","Ken")&&j.status==loc::T("room.creating_status"),"Create did not send the host's name or say Creating");
 j.Admit("","b");
 h.view.session.room=netplay::RoomState::Opening;h.view.session.generation.room=1;h.view.session.isHost=false;h.Frame(0,2);
 Check(j.status==loc::T("room.creating_status")&&j.row("cancel-open")&&j.row("cancel-open")->label==loc::T("room.stop_creating_action"),"A room being created says Joining");
 h.Screen("home");
 Check(j.row("online")&&j.row("online")->detail==loc::T("room.creating_status"),"Home does not say the room is being created");
 h.Press(MenuInput::Back);
 Check(h.shell.Navigation().Screen()=="create","An opening public create did not return to Create");
 }
 {
  // A name the player chose is kept, here and when Public is chosen on Create.
  Journey k;auto& g=k.h;g.view.preferences.displayName="Ken";g.view.preferences.roomName="Open Mic";g.Frame(0,2);
  g.Screen("create");g.FocusOn("visibility");g.Press(MenuInput::Right);
  Check(k.row("visibility")->value==loc::T("public.visibility.public")&&k.row("room-name")->value=="Open Mic","Choosing Public renamed a room the player named");
 }
 Journey m;auto& f=m.h;f.view.preferences.displayName="Ken";f.Frame(0,2);
 f.Screen("create");Check(m.row("room-name")->value==netplay::PlayerPreferences{}.roomName,"A private room lost its default name");
 f.FocusOn("visibility");f.Press(MenuInput::Right);
 Check(m.row("room-name")->value==loc::Tf("public.default_name","Ken"),"Choosing Public did not name the room for its host");
 f.Press(MenuInput::Left);
 Check(m.row("visibility")->value==loc::T("public.visibility.private")&&m.row("room-name")->value==loc::Tf("public.default_name","Ken"),"Choosing Private again changed the name");
}

// The panel remembers the public room it joined (for its link and its words) from
// the admission until the session is Idle again: hiding Ember does not forget it,
// and a join that never starts is forgotten after a few seconds.
void CurrentRoomJourney(){
 PublicRoomsPanel panel;ShellView v;std::vector<ShellAction> sent;
 const auto submit=[&](ShellAction a){sent.push_back(std::move(a));return true;};
 v.identity.known=true;v.identity.state="ready";
 double now=0;
 const auto update=[&](double step=.1){now+=step;panel.Update(v,"public-rooms",LinkBridge,false,submit,now);};
 const auto lastRequest=[&]{std::uint64_t id=0;for(const auto& a:sent)if(TournamentIs(a,Op::RoomTicket)||TournamentIs(a,Op::RoomCreate))id=As<commands::Tournament>(a)->tournament.request;return id;};
 const auto admit=[&](const char* roomId,const char* name){
  auto& list=v.publicRooms;list.failure.clear();
  list.admission=netplay::publicrooms::Admission{{roomId,name,Area::NaEast,1,8,0},"sf4e3:inv","{\"ticket\":{}}"};
  list.admitting=0;list.answered=lastRequest();update();
 };
 update();
 Check(!panel.OpeningKind()&&panel.RoomLink().empty(),"A panel in no room has a room link");
 Check(panel.Join({LinkRoom}),"The panel did not take a room to join");update();
 Check(!panel.OpeningKind(),"A room not yet admitted is the panel's room");
 admit(LinkRoom,"Open Mic");
 Check(panel.OpeningKind()==PublicRoomsPanel::OpenKind::Join&&panel.RoomLink()==tournament_link::RoomPageUrl(LinkBridge,LinkRoom),"A joined public room has no link");
 const auto link=tournament_link::ParseRoomPasted(panel.RoomLink());
 Check(link.bridgeId==LinkBridge&&link.roomId==LinkRoom,"The room's link does not read back as the room");
 // Idle before the room has opened is the join not having started yet: it stays through Opening, hiding and Joined.
 update();Check(panel.OpeningKind().has_value(),"The room was forgotten before it opened");
 v.session.room=netplay::RoomState::Opening;update();
 panel.Conceal();update();Check(panel.OpeningKind().has_value()&&!panel.RoomLink().empty(),"Hiding Ember forgot the room being opened");
 v.session.room=netplay::RoomState::Joined;update();Check(panel.OpeningKind().has_value()&&!panel.RoomLink().empty(),"The room was forgotten while the player was in it");
 v.session.room=netplay::RoomState::Idle;update();
 Check(!panel.OpeningKind()&&panel.RoomLink().empty(),"The room was kept after the session ended");
 // A created room is the same, of its own kind, and the link names the room the admission gave.
 panel.Create("Open Mic",6,netplay::TableSetup::Same(room::PublicRoomRules()),room::Charter());update();admit(LinkRoom,"Open Mic");
 Check(panel.OpeningKind()==PublicRoomsPanel::OpenKind::Create&&panel.RoomLink()==tournament_link::RoomPageUrl(LinkBridge,LinkRoom),"A created room is not the panel's room");
 // A room another way of opening replaces it; a join that never started lapses.
 panel.ForgetCurrent();Check(!panel.OpeningKind(),"The room was kept after another room was opened");
 Check(panel.Join({LinkRoom}),"The panel did not take a second room");update();admit(LinkRoom,"Open Mic");
 Check(panel.OpeningKind().has_value(),"The second room was not kept");
 update(3);Check(panel.OpeningKind().has_value(),"A join that was starting was forgotten at once");
 update(3);Check(!panel.OpeningKind(),"A join that never started was kept");
}

// Quick join's pick is read-only: QuickPick names the room and asks for nothing, and Join of it asks for the room and,
// when the pick is not near the player's class, says so while it waits. One request waits at a time.
void QuickPickJourney(){
 PublicRoomsPanel panel;ShellView v;std::vector<ShellAction> sent;
 const auto submit=[&](ShellAction a){sent.push_back(std::move(a));return true;};
 v.identity.known=true;v.identity.state="ready";
 v.publicRooms.bridge=LinkBridge;v.publicRooms.rooms={MakeRoom("a","Open Mic",2,8)};
 panel.Update(v,"public-rooms",LinkBridge,false,submit,.1);
 const auto asked=sent.size();
 const auto pick=panel.QuickPick(v,netplay::publicrooms::Seeker{Area::None,5},netplay::publicrooms::RoomFilter());
 Check(pick&&pick->room=="a"&&!pick->widened&&!panel.Busy()&&sent.size()==asked,"Picking a room for Quick join asked for it or kept it waiting");
 Check(panel.Join(netplay::publicrooms::QuickJoinPick{"a",true})&&panel.Busy(),"The panel did not take Quick join's pick");
 std::string status;Tone tone=Tone::Neutral;
 Check(panel.Status(v,"public-rooms",status,tone,.2,netplay::publicrooms::RoomFilter())&&status==loc::T("public.quick_wider"),"A pick not near the player's class does not say so while it waits");
 Check(!panel.Join({"a"}),"A second join was taken while one waits");
 panel.Abandon();
 Check(panel.Join({"a"})&&panel.Status(v,"public-rooms",status,tone,.3,netplay::publicrooms::RoomFilter())&&status==loc::T("room.joining_status"),"A plain join says it looked wider");
}

// A public room says so on its board and offers no invitation to copy, since
// its admission is by ticket; locked says so too.
void RoomJourney(){
 Journey j;auto& h=j.h;
 h.view.session.generation.room=1;h.view.session.room=netplay::RoomState::Joined;h.view.session.control=netplay::Health::Healthy;
 h.view.room.roomEpoch=10;h.view.room.localMember=1;h.view.room.host=1;h.view.room.name="Open Mic";h.view.room.revision=3;
 for(int i=0;i<4;++i){h.view.room.tables[i].id=i;h.view.room.tables[i].revision=7;}
 room::Member local;local.id=1;local.name="Local";local.table=0;local.seat=0;h.view.room.members.push_back(local);
 h.view.invitation="sf4e3:host-invitation";
 h.Screen("room");h.Frame(0,2);
 Check(j.status.empty()&&j.row("invite")&&j.row("invite")->enabled,"A private room lost its Invite button, or its line repeated the access chip");
 h.view.room.serverOwned=true;h.Frame(0,2);
 Check(j.status==std::string(loc::T("room.type.classic"))+" · "+loc::T("room.public_status")&&j.row("leave"),"A public room reads like a private one");
 // Its Invite hands out no invitation (which would admit nobody): its friends and its page link only.
 if(const auto* invite=j.row("invite"))Check(std::none_of(invite->choices.begin(),invite->choices.end(),[](const MenuChoice& c){return c.id=="copy"||c.id=="copy-short";}),
  "A public room offered an invitation to copy");
 // A public room's line starts with its type.
 h.view.room.type=room::RoomType::Arcade;h.Frame(0,2);
 Check(j.status==std::string(loc::T("room.type.arcade"))+" · "+loc::T("room.public_status"),"A public Arcade room's status line does not say Arcade");
 h.view.room.type=room::RoomType::Classic;
 h.view.room.locked=true;h.Frame(0,2);Check(j.status==std::string(loc::T("room.type.classic"))+" · "+loc::T("room.public_locked_status"),"A locked public room does not say so");
}

// A room whose control is lost offers a replacement, except a public room: its
// host cannot be replaced, so the room closes instead.
void RoomLostJourney(){
 Journey j;auto& h=j.h;
 h.view.session.generation.room=1;h.view.session.room=netplay::RoomState::Joined;h.view.session.control=netplay::Health::Lost;
 h.view.session.recovery=netplay::Recovery::ReplacementOffered;h.view.session.fault=netplay::Fault::ControlRecovering;
 h.view.room.roomEpoch=10;h.view.room.localMember=1;h.view.room.host=1;h.view.room.name="Open Mic";h.view.room.revision=3;
 for(int i=0;i<4;++i){h.view.room.tables[i].id=i;h.view.room.tables[i].revision=7;}
 room::Member local;local.id=1;local.name="Local";local.table=0;local.seat=0;h.view.room.members.push_back(local);
 h.Screen("room");h.Frame(0,2);
 Check(j.row("replace-room"),"A private room lost its offer to replace the room");
 h.view.room.serverOwned=true;h.view.session.recovery=netplay::Recovery::Recovering;h.Frame(0,2);
 Check(j.status==loc::T("room.control_unavailable")||j.status==loc::T("room.control_recovering"),"A public room did not say it was reconnecting");
 h.view.session.recovery=netplay::Recovery::ReplacementOffered;h.Frame(0,2);
 Check(!j.row("replace-room")&&j.row("leave"),"A public room offered to replace its room");
}
}
// Games count for rank and points only with a Discord account linked: without one the list leads with a notice
// that opens Connect Discord and gets in the way of nothing, and Create on Public says it in one line.
void RankedNoticeJourney(){
 Journey j;auto& h=j.h;j.OpenList();
 j.List({MakeRoom("a","Friday Night",3,8)});
 Check(!j.row("pr-ranked")&&!j.row("ranked-note"),"The notice shows before anything says there is no Discord account");
 auto& standing=h.view.rankings;standing.bridge="brg_1";standing.emberId=h.view.identity.emberId;
 standing.standing.loaded=true;standing.standing.value.kind=netplay::rankings::Standing::Kind::NoAccount;h.Frame(0,2);
 std::vector<std::string> order;for(const auto& r:j.rows)order.push_back(r.id);
 Check(order==std::vector<std::string>({"pr-quick","pr-create","pr-paste","pr-filters","pr-ranked","pr-room:a"}),"The notice is not above the rooms, under the toolbar and filters");
 const auto* notice=j.row("pr-ranked");
 Check(notice->label==loc::T("public.ranked_needs_discord")&&notice->detail==loc::T("public.ranked_needs_discord_detail")&&notice->wide&&notice->enabled&&!notice->info,
  "The notice does not say what ranked needs, or cannot be reached");
 Check(j.row("pr-quick")->enabled&&j.row("pr-create")->enabled&&j.row("pr-room:a")->enabled,"The notice blocked joining or creating");
 // An empty list keeps the notice above its own card.
 j.List({});
 order.clear();for(const auto& r:j.rows)order.push_back(r.id);
 Check(order==std::vector<std::string>({"pr-quick","pr-create","pr-paste","pr-filters","pr-ranked","pr-none"}),"An empty list lost the notice");
 // Select opens Connect Discord, and Back returns to the list.
 h.Choose("pr-ranked");
 Check(h.shell.Navigation().Screen()==DiscordConnectScreen,"The notice did not open Connect Discord");
 h.Press(MenuInput::Back);
 Check(h.shell.Navigation().Screen()=="public-rooms","Back from Connect Discord did not return to the list");
 // Create on Public says it as one info row.
 h.Choose("pr-create");
 Check(h.shell.Navigation().Screen()=="create"&&j.row("ranked-note")&&j.row("ranked-note")->info&&j.row("ranked-note")->label==loc::T("public.ranked_needs_discord"),
  "Create on Public did not say that ranked needs Discord");
 Check(j.row("host")&&j.row("host")->enabled,"The Create line blocked creating");
 // Once an account is linked the notice is gone from both.
 h.Press(MenuInput::Back);
 standing.standing.value.kind=netplay::rankings::Standing::Kind::Ranked;h.Frame(0,2);
 Check(!j.row("pr-ranked"),"The notice stayed once a Discord account was linked");
 h.Choose("pr-create");
 Check(!j.row("ranked-note"),"Create kept the line once a Discord account was linked");
}
int main(){try{ListJourney();RankedNoticeJourney();JoinJourney();CreateJourney();TemplateJourney();SaveTemplateFromCreateJourney();OwnDelayJourney();CreateWithRulesJourney();RestoredCreateJourney();AbandonedRequestJourney();AbandonedCreateJourney();RoomJourney();RoomLostJourney();RunPublicRoomsFilterJourneys();AutoRefreshJourney();CreateOpeningJourney();CurrentRoomJourney();QuickPickJourney();HostedRoomJourney();HostedLastRoomJourney();RunPublicRoomsSetupJourneys();RunPublicRoomsModerationJourneys();std::cout<<"Public rooms journeys passed.\n";return 0;}
catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
