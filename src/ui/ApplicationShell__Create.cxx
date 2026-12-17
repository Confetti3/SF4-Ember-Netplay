#include "ApplicationShell.hxx"
#include "MenuRows.hxx"
#include "Theme.hxx"
#include "V2.hxx"
#include "../common/Localization.hxx"
#include <algorithm>
#include <cstdint>

namespace sf4e { namespace ui {
namespace {
// `text` cut to at most `limit` bytes, never inside a character.
std::string CutUtf8(std::string text,std::size_t limit) {
    if(text.size()<=limit)return text;
    while(limit>0&&(static_cast<unsigned char>(text[limit])&0xC0)==0x80)--limit;
    text.resize(limit);return text;
}
}
// Create and Defaults edit the same room settings, so their rows are built together.
std::vector<MenuEntry> ApplicationShell::RoomSetupRows(const ShellView& v,const std::string& screen,bool opening,const char* reason,std::string& title) {
 using namespace netplay;
 std::vector<MenuEntry> rows;
 title=screen=="create"?loc::T("room.create_title"):loc::T("settings.gameplay_defaults_title");const bool can=screen=="create"?v.canOpenRoom:v.canEditPreferences;
 // A public room is made by the service with the public default rules; the
 // ones chosen here follow once the creator is in it as host (netplay::CreatedRules).
 const bool publicRoom=screen=="create"&&preferences_.roomPublic;
 const std::string bridge=publicRoom?identity_.ServiceFor(v,netplay::Ask::PublicRooms):std::string();
 // A saved template sets the rows below; they can still be changed after.
 const auto& templates=preferences_.roomTemplates;
 if(screen=="create"&&!templates.empty()){
  const bool chosen=createTemplate_>=0&&createTemplate_<static_cast<int>(templates.size());
  rows.push_back(Value("template",loc::T("room.template"),chosen?templates[createTemplate_].name:std::string(loc::T("room.template.none")),loc::T("room.template.detail"),can));
  rows.back().userText=chosen;
  if(chosen){rows.push_back(ConfirmRow("delete-template",loc::T("room.template.delete"),loc::Tf("room.template.delete.detail",templates[createTemplate_].name),can));rows.back().detailText=DetailText::Name;}
 }
 if(screen=="defaults")rows.push_back(preferences_.autoInputDelay?Value("delay",loc::T("settings.input_delay"),loc::T("settings.input_delay.auto"),
  AutoDelayDetail(preferences_.autoDelayStyle)+"\n"+reason,can):
  Value("delay",loc::T("settings.input_delay"),std::to_string(preferences_.inputDelay),loc::Tf("room.selected_delay.detail",MinimumInputDelay,MaximumInputDelay)+"\n"+reason,can));
 // Auto's style, under the delay row while Auto is chosen.
 if(screen=="defaults"&&preferences_.autoInputDelay)
  rows.push_back(Value("auto-style",loc::T("settings.auto_delay_style"),AutoDelayStyleName(preferences_.autoDelayStyle),loc::T("settings.auto_delay_style.detail"),can));
 if(screen=="create")rows.push_back(Value("visibility",loc::T("public.visibility"),loc::T(publicRoom?"public.visibility.public":"public.visibility.private"),loc::T("public.visibility_detail"),can));
 // A private room's friends can join it, or are shown only that it is private; the choice goes with Visibility.
 if(screen=="create"&&!publicRoom)rows.push_back(PrivacyRow("privacy",preferences_.roomFriendsHidden,loc::T("room.privacy.detail"),can));
 // Rank and points need a Discord account linked (Public rooms has the row that opens its connect flow).
 if(publicRoom&&identity_.Discord(v).state==netplay::DiscordLink::State::None)rows.push_back(InfoRow("ranked-note",loc::T("public.ranked_needs_discord"),{},loc::T("public.ranked_needs_discord_detail")));
 rows.push_back(TextRow("room-name",loc::T("room.name"),preferences_.roomName,64,can));
 rows.push_back(Value("capacity",loc::T("room.capacity"),std::to_string(preferences_.roomCapacity),loc::T("room.capacity_detail"),can));
 // Any new room has a type; only a private one can be a Practice room, which
 // has no round time to choose, and only in a game that plays its round time.
 const bool privateCreate=screen=="create"&&!publicRoom&&ember::PlayableRoundTime(room::PracticeRoundTime),practice=privateCreate&&createPractice_;
 const room::TypeRules& typeRules=room::RulesOf(screen=="create"?createType_:room::RoomType::Classic);
 if(screen=="create")rows.push_back(RoomTypeRow(createType_,can));
 // In a game that plays pairs: 1v1 or 2v2, beside the type it needs. The words say what 2v2 takes, that choosing it
 // here sets that (CreateAdjust) while this room could not be one, and that its games are not ranked (GameCounted).
 if(screen=="create"&&room::PairsOfferedFor(room::RoomType::Classic))rows.push_back(TeamsRow("teams",CreateTeams(),
  loc::T(CreatePairsFit()?"room.teams.classic":"room.teams.makes_classic"),can));
 if(privateCreate)rows.push_back(PracticeRoomRow(practice,can));
 // A Classic room's tables, kept with the room defaults; an Arcade or King
 // of the hill room's chosen here each time. Private or public alike.
 if(screen=="create")rows.push_back(Value("tables",loc::T("room.tables"),
  std::to_string(CreateTableCount(createType_)),
  loc::Tf(createType_!=room::RoomType::Classic?"room.tables_arcade_detail":"room.tables_detail",static_cast<int>(room::TableLimitFor(CreateTeams()))),can));
 rows.push_back(WiredOnlyRow("wired-only",preferences_.roomWiredOnly,loc::T("room.wired_only.detail"),can));
 rows.push_back(MaxPingRow("max-ping",preferences_.roomMaxPingMs,loc::T("room.max_ping.detail"),can));
 // Private rooms only, and only in a game that draws tiny fighters.
 if(privateCreate&&v.offersTinyFighters)rows.push_back(TinyFightersRow("tiny-fighters",createTinyFighters_,loc::T("room.tiny_fighters.detail"),can));
 // The defaults keep the choice for the private rooms created later, beside Wired players only.
 if(screen=="defaults")rows.push_back(PrivacyRow("privacy",preferences_.roomFriendsHidden,loc::T("room.privacy.detail"),can));
 rows.push_back(DelayPolicyRow(preferences_.roomDelayPolicy,can));
 // Pair play with 2v2: Create's Teams, or on the defaults screen the saved one.
 const room::Rules& rules=publicRoom?preferences_.publicTableRules:preferences_.tableRules;
 PairPlayRows(rows,screen=="create"?CreateTeams():preferences_.roomTeams,rules.pairPlay,can,reason);
 RuleRows(rows,rules,can,reason,practice);
 // An Arcade pair rematches after every set, so nobody stays or rotates; the
 // room may keep its winners on their fighters instead.
 if(typeRules.cabinets)rows.erase(std::find_if(rows.begin(),rows.end(),[](const MenuEntry& e){return e.id=="rotation";}));
 if(typeRules.keeperOption)rows.push_back(WinnerKeepsFighterRow(rules.winnerKeepsFighter,can,reason));
 if(screen=="create"){rows.push_back(opening?ConfirmRow("cancel-open",loc::T("room.stop_creating_action"),loc::T("room.stop_creating"),true):
  Row("host",loc::T(publicRoom?"public.create":"online.create"),loc::T(!publicRoom?"room.create_requirements":bridge.empty()?"public.create_needs_id":"public.create_requirements"),
   can&&preferences_.Valid()&&!publicRooms_.Busy()&&(!publicRoom||!bridge.empty())));
  if(!opening)rows.back().hint=loc::T(publicRoom?"public.create":"online.create");
  // Down from the foot of the Rules panel is the button, even where the Room
  // panel beside it reaches lower (a Practice room's has no round time).
  if(rows.size()>=2)rows[rows.size()-2].down=rows.back().id;}
 return rows;
}
// Opening Create, and the rows on it that start a room.
void ApplicationShell::CreateActivate(const MenuAction& a,const ShellView& v,const Submit& submit) {
 using namespace netplay;
 if(a.id=="create")OpenCreate();
 else if(a.id=="pr-create"||a.id=="pr-none")OpenPublicCreate();
 else if(a.id=="host"&&preferences_.roomPublic){error_.clear();CreatePublicRoom(createType_);}
 else if(a.id=="delete-template"&&createTemplate_>=0&&createTemplate_<static_cast<int>(preferences_.roomTemplates.size())){
  if(preferences_.publicRoomTemplate==preferences_.roomTemplates[createTemplate_].name)preferences_.publicRoomTemplate.clear();
  preferences_.roomTemplates.erase(preferences_.roomTemplates.begin()+createTemplate_);
  createTemplate_=-1;createTables_.reset();preferencesDirty_=true;saveAt_=clock_.Now()+.45;
 }
 else if(a.id=="host"){
  commands::HostRoom host;host.generation=v.session.generation;host.preferences=PreferencesToSend();
  host.charter.type=createType_;host.charter.delayPolicy=preferences_.roomDelayPolicy;
  host.charter.tableCount=static_cast<std::uint8_t>(CreateTableCount(createType_));host.charter.wiredOnly=preferences_.roomWiredOnly;host.charter.friendsHidden=preferences_.roomFriendsHidden;
  host.charter.maxPingMs=static_cast<std::uint16_t>(preferences_.roomMaxPingMs);host.charter.teams=CreateTeams();
  // A Practice room only in a game that plays its round time (the Create row is shown on the same terms).
  host.charter.practice=createPractice_&&ember::PlayableRoundTime(room::PracticeRoundTime);
  // A private room only, in a game that draws tiny fighters (the Create row is shown on the same terms).
  host.charter.tinyFighters=createTinyFighters_&&v.offersTinyFighters;
  // A game with no prompt over its result screen plays no rematch in place:
  // the room it opens sends every game back to the room. The saved defaults
  // keep the player's choice, so a save still reads back as sent.
  if(!ember::Catalog().rematchInPlace)host.preferences.tableRules.instantRematch=false;
  // Opened from a template: the runtime sets its tables once the room is up. A room Create opens as one of singles
  // (another type, say, than the 2v2 the defaults keep) plays no pair play (room::RulesAt; the room makes its own
  // defaults the same way, RoomAuthority).
  if(createTables_)host.createdRules=CreateTables(room::RulesAt(preferences_.tableRules,host.charter.teams));
  // A room opened here is not the public one the panel joined.
  publicRooms_.ForgetCurrent();
  Send(std::move(host),submit);
 }
}
// Create's own choice, never one of the saved preferences.
bool ApplicationShell::CreateAdjust(const MenuAction& a) {
 if(a.id=="template"){
  // None, then each saved template in turn.
  const int count=static_cast<int>(preferences_.roomTemplates.size());
  ApplyRoomTemplate((createTemplate_+1+(a.delta>0?1:count))%(count+1)-1);
  return true;
 }
 if(a.id=="tiny-fighters"){createTinyFighters_=a.delta>0;return true;}
 if(a.id=="room-type"){createType_=static_cast<room::RoomType>((std::max)(0,(std::min)(static_cast<int>(room::RoomType::King),static_cast<int>(createType_)+a.delta)));return true;}
 if(a.id=="tables"&&createType_!=room::RoomType::Classic){createArcadeTables_=(std::max)(1,(std::min)(static_cast<int>(room::TableCount),createArcadeTables_+a.delta));return true;}
 // 2v2 is played in a room of a type that offers it, public or private: choosing it makes Create's room Classic where
 // its type does not (the Room type row shows it). The defaults switch with it (WithRoomTeams): 1v1 keeps no pair
 // play, 2v2 newly chosen starts at Tag.
 if(a.id=="teams"){
  const room::Teams teams=a.delta>0?room::Teams::Pairs:room::Teams::Singles;
  if(teams==room::Teams::Pairs&&!CreatePairsFit())createType_=room::RoomType::Classic;
  preferences_=netplay::WithRoomTeams(std::move(preferences_),teams);
  preferencesDirty_=true;saveAt_=clock_.Now()+.45;
  return true;
 }
 if(a.id!="practice-room")return false;
 createPractice_=a.delta>0;
 return true;
}
void ApplicationShell::ApplyRoomTemplate(int index) {
 createTemplate_=-1;createTables_.reset();
 if(index<0||index>=static_cast<int>(preferences_.roomTemplates.size()))return;
 // A copy: preferences_ is replaced below.
 const auto saved=preferences_.roomTemplates[index];
 auto next=netplay::WithRoomTemplate(preferences_,saved);
 if(!next.Valid()){error_=loc::T("error.invalid_value");return;}
 preferences_=std::move(next);preferencesDirty_=true;saveAt_=clock_.Now()+.45;error_.clear();
 createTemplate_=index;createTables_=saved.tables;createPractice_=saved.practice;
}
// The template's tables while the rows still show its rules; rules changed
// on the rows since go to every table, and the template's names stay.
netplay::TableSetup ApplicationShell::CreateTables(const room::Rules& rules) const {
 // The first table may match public defaults while another holds a private drill.
 if(createTables_&&createTables_->rules[0]==rules&&(!preferences_.roomPublic||
    std::none_of(createTables_->rules.begin(),createTables_->rules.end(),[](const room::Rules& r){return room::PrivatePairPlay(r.pairPlay);})))return *createTables_;
 auto tables=netplay::TableSetup::Same(rules);
 if(createTables_)tables.names=createTables_->names;
 return tables;
}
// It keeps the room's type and template for a stream PC (UpdateHostedPublicRoom).
void ApplicationShell::CreatePublicRoom(room::RoomType type) {
 const auto& templates=preferences_.roomTemplates;
 const std::string made=createTemplate_>=0&&createTemplate_<static_cast<int>(templates.size())?templates[createTemplate_].name:std::string();
 if(preferences_.publicRoomType!=type||preferences_.publicRoomTemplate!=made||preferences_.publicArcadeTables!=createArcadeTables_){
  preferences_.publicRoomType=type;preferences_.publicRoomTemplate=made;preferences_.publicArcadeTables=createArcadeTables_;preferencesDirty_=true;saveAt_=clock_.Now()+.45;
 }
 // A room of pairs is made one by its creator once in it (netplay::CreatedRules sends the Teams); one of singles plays
 // no pair play (room::RulesAt), as a private room's do.
 room::Charter charter;
 charter.type=type;charter.delayPolicy=preferences_.roomDelayPolicy;charter.tableCount=static_cast<std::uint8_t>(CreateTableCount(type));
 charter.wiredOnly=preferences_.roomWiredOnly;charter.maxPingMs=static_cast<std::uint16_t>(preferences_.roomMaxPingMs);charter.teams=CreateTeams(type);
 publicRooms_.Create(preferences_.roomName,preferences_.roomCapacity,CreateTables(room::RulesAt(preferences_.publicTableRules,charter.teams)),charter);
}
void ApplicationShell::SaveRoomTemplate(const room::Snapshot& room,const std::string& name) {
 netplay::RoomTemplate saved;
 saved.name=CutUtf8(name,32);saved.roomName=room.name;saved.capacity=room.capacity;saved.isPublic=room.serverOwned;saved.practice=room.practice;saved.delayPolicy=room.delayPolicy;saved.wiredOnly=room.wiredOnly;saved.maxPingMs=room.maxPingMs;saved.friendsHidden=room.friendsHidden;saved.teams=room.teams;
 saved.tableCount=room.type!=room::RoomType::Classic?static_cast<int>(room::ClassicTableCount):static_cast<int>(room::TablesInPlay(room));
 for(const auto& table:room.tables)if(table.id<room::TableCount){saved.tables.rules[table.id]=table.rules;saved.tables.names[table.id]=table.name;}
 if(!saved.Valid()){error_=loc::T("error.invalid_value");return;}
 auto& templates=preferences_.roomTemplates;
 // The same name is saved over; a new one needs a free place.
 const auto same=std::find_if(templates.begin(),templates.end(),[&](const netplay::RoomTemplate& t){return t.name==saved.name;});
 if(same!=templates.end())*same=saved;
 else if(templates.size()>=netplay::MaxRoomTemplates){error_=loc::Tf("room.template.full",static_cast<int>(netplay::MaxRoomTemplates));return;}
 else templates.push_back(saved);
 preferencesDirty_=true;saveAt_=clock_.Now()+.45;error_.clear();
 notice_=loc::Tf("room.template.saved",saved.name);noticeTone_=Tone::Success;noticeUntil_=clock_.Now()+4;
}

// The public-room service is the one the Ember ID panel selects when its
// service list arrives. Public rooms, and Create while Visibility is Public
// (restored from the preferences or just chosen), both need it, so this is the
// one place that asks: once per stay in such a state, when no service is
// selected, and not over a request the panel is still waiting on.
void ApplicationShell::UpdatePublicBridge(const ShellView& v,const std::string& screen) {
 const bool needed=PublicRoomsPanel::Owns(screen)||RankingsPanel::Owns(screen)||screen==ArchiveTab::Screen||(screen=="create"&&preferences_.roomPublic);
 if(!needed){publicBridgeAsked_=false;return;}
 if(publicBridgeAsked_)return;
 // Every game's ask there resolves alike (netplay::GameServiceFor: only private games differ), so public rooms' stands for them.
 if(identity_.ServiceFor(v,netplay::Ask::PublicRooms).empty()){
  if(identity_.Waiting())return;
  identity_.Probe();
 }
 publicBridgeAsked_=true;
}

// Create public room opens Create on Public, which stays the default until changed.
void ApplicationShell::OpenCreate() {
 createPractice_=false;createTinyFighters_=false;createType_=room::RoomType::Classic;createArcadeTables_=static_cast<int>(room::TableCount);createTemplate_=-1;createTables_.reset();menu_.navigation.Push("create");
}
void ApplicationShell::OpenPublicCreate() {
 if(!preferences_.roomPublic){preferences_.roomPublic=true;preferencesDirty_=true;saveAt_=clock_.Now()+.45;}
 ApplyPublicDefaultName();
 error_.clear();OpenCreate();
}
// The room still has the private default name, which would list as "Private room":
// a public room is named for its host instead, within the name's own limit.
void ApplicationShell::ApplyPublicDefaultName() {
 if(preferences_.roomName!=netplay::PlayerPreferences{}.roomName)return;
 const std::size_t overhead=loc::Tf("public.default_name","").size();
 const std::string name=CutUtf8(preferences_.displayName,overhead<64?64-overhead:0);
 if(name.empty())return;
 preferences_.roomName=loc::Tf("public.default_name",name);
 preferencesDirty_=true;saveAt_=clock_.Now()+.45;
}

// Create, as the design's board: the room's settings and the table's rules
// in two panels (one above the other on a narrow screen), the focused row's
// words under them and the button that opens the room. The rows and their
// order are RoomSetupRows'. Left and Right change most rows' values, so where
// nothing is drawn that way the pad goes on in row order (MenuEdge::Flow):
// from the foot of the Room panel to the top of the Rules panel.
void ApplicationShell::DrawCreateBoard(const std::vector<MenuEntry>& rows,MenuNavigation& nav,MenuAction& action,float height,const MenuVisualFeedback& feedback) {
 const float s=Scale(),width=ImGui::GetContentRegionAvail().x;
 auto* d=ImGui::GetWindowDrawList();
 nav.SetEdge(MenuEdge::Flow);
 const auto focus=nav.Focus();
 const bool changed=focus!=createFocus_;
 createFocus_=focus;
 // Room: up to its delay policy; Rules: the rest; the button: Create or Stop.
 std::vector<const MenuEntry*> panels[2];const MenuEntry* button=nullptr;
 for(std::size_t i=0,p=0;i<rows.size();++i){
  if(rows[i].id=="host"||rows[i].id=="cancel-open")button=&rows[i];
  else{panels[p].push_back(&rows[i]);if(rows[i].id=="delay-policy")p=1;}
 }
 const auto origin=ImGui::GetCursorScreenPos();
 const bool across=!v2::Narrow(ImGui::GetWindowWidth(),s);
 const float panelWidth=across?(width-24*s)*.5f:width,rowWidth=panelWidth-24*s;
 const char* names[]={loc::T("screen.room"),loc::T("room.table_rules")};
 float bottom=origin.y;
 for(int i=0;i<2;++i){
  const ImVec2 at(origin.x+(across?i*(panelWidth+24*s):0),across||!i?origin.y:bottom+12*s);
  float inner=0;
  for(const MenuEntry* row:panels[i])inner+=BoardRowHeight(*row,rowWidth)+4*s;
  const v2::Box panel{at,ImVec2(at.x+panelWidth,at.y+40*s+12*s+inner)};
  const v2::Box column{panel.min,ImVec2(panel.max.x,origin.y+height)};
  float y=v2::Panel(d,panel,names[i]).min.y+8*s;
  for(const MenuEntry* row:panels[i])
   y=menu_.DrawBoardRow(rows,*row,ImVec2(at.x+12*s,y),rowWidth,action,{column,feedback.Enabled(*row),changed}).box.max.y+4*s;
  bottom=(std::max)(bottom,panel.max.y);
 }
 // The focused row's words, then the button.
 const auto shown=std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& e){return e.id==focus;});
 // Wrapped, in as many lines as the detail takes.
 const std::string detail=shown!=rows.end()?shown->detail:std::string();
 const v2::Box words{ImVec2(origin.x,bottom+12*s),ImVec2(origin.x+width,bottom+12*s+(std::max)(52*s,v2::WordsHeight(width,detail)))};
 v2::Words(d,words,shown!=rows.end()?shown->label:std::string(),detail,true);
 float end=words.max.y;
 if(button){
  const auto& e=*button;
  const float w=(std::min)(width,(std::max)(260*s,ImGui::CalcTextSize(e.label.c_str()).x+48*s));
  const v2::Box b{ImVec2(origin.x+width-w,end+12*s),ImVec2(origin.x+width,end+12*s+48*s)};
  v2::Button(d,b,e.label,v2::ButtonKind::Primary,e.id==focus,PressEntry(nav,rows,e,b,action,changed).hovered,feedback.Enabled(e));
  end=b.max.y;
 }
 ImGui::SetCursorScreenPos(ImVec2(origin.x,end));
 ImGui::Dummy(ImVec2(width,0));
}
} }
