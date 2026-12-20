#include "shell_journey_support.hxx"
#include "shell_additional_journeys.hxx"
#include "../session/TrainingCall.hxx"
#include "../ui/MusicPanel.hxx"
#include "../training/PracticeSettings.hxx"
#include "../training/RecordingFile.hxx"
#include "../netplay/RoomPreferences.hxx"
#include "../ui/MenuRows.hxx"
#include "../ui/TrainingInRoom.hxx"
#include "../ui/TrainingRows.hxx"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

// The Training settings have their own screen. Home has a Training row, and
// Play offline sends the game nowhere further.
void TrainingSettingsAndHome() {
 using namespace sf4e;
 Harness h;h.Frame();
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
 h.Choose("settings");
 Check(h.shell.Navigation().Screen()=="tab-account","Settings did not open on its Account tab");
 // The Controls and Interface tabs' panels, Audio's Sounds and the Player page, each with its rows in order.
 const std::pair<const char*,std::vector<std::string>> interfacePanels[]={{"tab-controls/controller",{"controllers","capture","keyboard","game-reads-pads"}},
  {"tab-controls/buttons",{"controls","game-buttons","button-prompts"}},{"tab-controls/advanced",{"lower-input-lag","lower-keyboard-lag"}},
  {"player",{"name","controllers","capture","keyboard","game-reads-pads","controls","game-buttons","button-prompts","lower-input-lag","lower-keyboard-lag",
    "borderless","actual-size","faster-display","background-play"}},{"tab-interface/screen",{"language","scale","tv","borderless","actual-size","faster-display","background-play","menu-artwork"}},{"tab-interface/game-themes",{"game-theme-main-menu","game-theme-title","game-theme-chara-select","game-theme-stage-select","game-theme-versus","game-theme-pause-menu","game-theme-network","game-theme-edition-marks","game-theme-buttons","game-theme-menu-sounds","game-theme-battle-hud"}},
  {"tab-interface/match-hud",{"hud","hud-layout","hud-name-offset","hud-size","hud-position","hud-spacing","match-frame-meter","class-emblems"}},
  {"tab-interface/room-layout",{"arrange-column","arrange-split","arrange-preset","arrange-members","arrange-chat","arrange-tables","arrange-pictures","chat-filter","chat-results","fight-chat","fight-chat-key",
    "arrange-reset"}},
  {"tab-interface/watched",{"watched-picture","picture-corner","picture-size"}},
  {"tab-audio/sounds",{"ready-sound","ready-volume","ready-test"}}};
 for(const auto& [screen,ids]:interfacePanels){
  h.Screen(screen);
  Check(rows.size()==ids.size()&&std::equal(ids.begin(),ids.end(),rows.begin(),[](const std::string& id,const MenuEntry& row){return row.id==id;}),
   "A Settings panel's rows changed");
 }
 // Audio's Music panel is the music player's own rows (the panel's Music settings), and a press there
 // goes to the game side as the panel's does.
 h.Screen("tab-audio/music");
 {const auto has=[&](const char* id){return std::any_of(rows.begin(),rows.end(),[&](const MenuEntry& row){return row.id==id;});};
  Check(has("now")&&has("volume")&&has("music-library")&&has("music-mix")&&has("music-menu")&&has("music-match")&&has("music-folder"),"Audio's Music panel lost a row of the music settings");}
 h.actions.clear();h.Choose("music-rescan");
 Check(!h.actions.empty()&&std::holds_alternative<commands::Music>(h.actions.back()),"A press on a music row was not sent to the game side");
 h.Choose("music-mix");
 Check(h.shell.Navigation().Screen()==ui::MusicMixScreen,"My mix did not open from Settings");
 h.Press(MenuInput::Back);
 // Y on Home opens that panel, for the pad (Home is a key a Steam Deck has not got).
 h.shell.Navigation().Home();h.Frame();
 h.Press(MenuInput::Options);
 h.Frame();
 Check(h.shell.Navigation().Screen()==ui::SettingsMusicScreen&&std::any_of(rows.begin(),rows.end(),[](const MenuEntry& row){return row.id=="music-library";}),
  "Y on Home did not open Settings' Music panel with the player's rows");
 h.shell.Navigation().Home();h.Frame();
 // The menus theme is off without themes. Right picks the first and saves it,
 // and its panel lists the game's own and the themes side by side.
 h.Screen("tab-interface/game-themes");
 Check(!rows.front().enabled&&!rows.back().enabled,"A part's theme was offered without any themes");
 h.view.gameThemes[netplay::GameThemeMainMenu]={"Neon","Blue"};h.Frame();
 // Every part's value makes room for the widest theme of any part, so the arrows stand in one line.
 Check(rows.front().widthWith&&rows.front().widthWith==rows.back().widthWith&&
  std::find(rows.back().widthWith->begin(),rows.back().widthWith->end(),"Neon")!=rows.back().widthWith->end(),"The theme rows do not share one value width");
 Check(!rows.back().enabled,"The battle HUD theme was offered with themes that have only a main menu");
 Check(rows.front().choices.size()==3&&rows.front().choices[1].label=="Neon"&&rows.front().chosen=="#0","The menus theme's panel did not list the game's own and the themes");
 h.FocusOn("game-theme-main-menu");h.Press(MenuInput::Right);h.Frame(0,45);
 Check(Is<commands::SavePreferences>(h.actions.back(),[&](const commands::SavePreferences& s){return s.preferences.gameThemes[netplay::GameThemeMainMenu]=="Neon";}),"Right on the menus theme did not save the first theme");
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();
 h.Press(MenuInput::Select);h.Press(MenuInput::Right);h.Press(MenuInput::Select);h.Frame(0,45);
 Check(Is<commands::SavePreferences>(h.actions.back(),[&](const commands::SavePreferences& s){return s.preferences.gameThemes[netplay::GameThemeMainMenu]=="Blue";}),"Picking a theme in the menus theme's panel did not save it");
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();
 // The battle HUD has its own themes and its own pick; the menus stay.
 h.view.gameThemes[netplay::GameThemeBattleHud]={"CvS2"};h.Frame();
 h.FocusOn("game-theme-battle-hud");h.Press(MenuInput::Right);h.Frame(0,45);
 Check(Is<commands::SavePreferences>(h.actions.back(),[&](const commands::SavePreferences& s){return s.preferences.gameThemes[netplay::GameThemeBattleHud]=="CvS2"&&s.preferences.gameThemes[netplay::GameThemeMainMenu]=="Blue";}),
  "Right on the battle HUD theme did not save it beside the menus theme");
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();
 // The chat filter starts on, and Left turns it off and saves it.
 h.Screen("tab-interface/room-layout");
 Check(h.view.preferences.chatFilter,"The chat filter did not start on");
 h.FocusOn("chat-filter");h.Press(MenuInput::Left);h.Frame(0,45);
 Check(Is<commands::SavePreferences>(h.actions.back(),[&](const commands::SavePreferences& s){return !s.preferences.chatFilter;}),"Turning the chat filter off did not save it");
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();
 h.Screen("tab-gameplay/training");
 Check(rows.size()==2&&rows[0].id=="training-auto-ready"&&rows[1].id=="training-width","Gameplay's Training panel rows changed");
 Check(rows[0].detail==loc::Tf("settings.training_auto_ready_detail",room::TrainingCall::ReadyWindowMs/1000),"Auto-ready detail lost runtime deadline");
 h.Screen("tab-interface/match-hud");h.FocusOn("match-frame-meter");h.Press(MenuInput::Right);h.Frame(0,45);
 Check(Is<commands::SavePreferences>(h.actions.back(),[&](const commands::SavePreferences& s){return s.preferences.matchFrameMeter;}),"Match frame meter did not save from new screen");
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Screen("tab-gameplay/training");h.Frame();h.FocusOn("training-auto-ready");h.Press(MenuInput::Right);h.Frame(0,45);
 Check(Is<commands::SavePreferences>(h.actions.back(),[&](const commands::SavePreferences& s){return s.preferences.trainingAutoReady;}),"Training auto-ready did not save from new screen");
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();
 // Speech starts off, and its other rows wait for it. (Turning it on here
 // would speak through the PC's voice.)
 h.Screen("tab-access/speech");
 Check(rows.size()==11&&rows[0].id=="speech"&&rows[0].enabled&&rows[0].adjustable&&!rows[1].enabled&&!rows[5].enabled,"Accessibility rows wrong while speech is off");
 // Country opens its picker on the saved choice; a country saves and goes back to Settings.
 h.Screen("tab-account/country");h.Choose("country");
 Check(h.shell.Navigation().Screen()=="country"&&h.shell.Navigation().Focus()=="country-auto","The country picker did not open on Automatic");
 // The board shows one letter's countries: typing J shows Japan's.
 ImGui::GetIO().AddInputCharactersUTF8("J");h.Frame();h.Frame();
 h.shell.Navigation().Focus("country-JP",rows);h.Press(MenuInput::Select);h.Frame(0,45);
 Check(Is<commands::SavePreferences>(h.actions.back(),[&](const commands::SavePreferences& s){return s.preferences.country==CountryPreference::Of(CountryCode::Parsed("JP"));}),"A picked country did not save");
 Check(h.shell.Navigation().Screen()=="tab-account/country","Choosing a country did not go back to Settings");
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();
 h.Screen("home");
 Check(std::any_of(rows.begin(),rows.end(),[](const MenuEntry& row){return row.id=="training";}),"Home lost its Training row");
 SetMenuEntriesProbe({});h.Choose("offline");
 Check(!h.actions.empty()&&Is<commands::StartOffline>(h.actions.back()),"Play offline asked for Training");
 // The game's own Training item opens Ember's select: your fighter, the dummy, the stage, then Start.
 SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
 h.shell.ShowTraining();h.Frame();
 Check(rows.size()==4&&rows[0].id=="training-fighter"&&rows[1].id=="training-dummy"&&rows[2].id=="training-stage"&&rows[3].id=="training-start","Training select rows changed");
 h.Choose("training-dummy");
 Check(h.shell.SelectingDummy(),"The dummy row did not open the fighter select for the dummy");
 h.Screen("training");h.Choose("training-fighter");
 Check(h.shell.Navigation().Screen()=="selection"&&!h.shell.SelectingDummy(),"The fighter row opened the select for the dummy");
 h.Screen("training");h.Choose("training-start");
 Check(Is<ui::StartTraining>(h.actions.back()),"Start did not hand over Training select's picks");
 SetMenuEntriesProbe({});
 // Private, then public, then private again, with the meter saved On: the choice survives the public room,
 // entering it saves nothing, and the row says why it is not offered only there.
 h.view.preferences.matchFrameMeter=true;
 const auto saves=[&]{return std::count_if(h.actions.begin(),h.actions.end(),[](const ShellAction& a){return Is<commands::SavePreferences>(a);});};
 const auto savedBefore=saves();
 for(const bool publicRoom:{false,true,false}){
  JoinedRoom(h,9);h.view.room.serverOwned=publicRoom;h.view.canEditPreferences=false;
  std::vector<MenuEntry> shown;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& entries){shown=entries;});
  h.Frame();h.Screen("tab-interface/match-hud");
  const auto meter=std::find_if(shown.begin(),shown.end(),[](const MenuEntry& e){return e.id=="match-frame-meter";});
  Check(meter!=shown.end()&&!meter->enabled,"Frame meter row changed in a room");
  Check(meter->value==loc::T("common.on")&&h.view.preferences.matchFrameMeter,"A public room lost the saved frame meter choice");
  Check(meter->detail==loc::T(publicRoom?"settings.match_frame_meter_private":"settings.match_frame_meter_detail"),"Frame meter detail ignores the room kind");
  Check(saves()==savedBefore,"Entering a room saved preferences");
 }
 SetMenuEntriesProbe({});
}
// Training from inside a room: the row sends no room command, and a player
// called back from Training lands on their table, readied for them only once
// the runtime allows a Ready.
void TrainingFromRoom() {
 using namespace sf4e;
 Harness h;h.Frame();
 room::Member me,other;me.id=1;me.name="Me";other.id=2;other.name="Other";
 JoinedRoom(h,9);h.view.session.control=netplay::Health::Healthy;
 h.view.room.members={me,other};h.view.canTrain=true;h.Frame();
 std::vector<MenuEntry> rows;std::string status;Tone tone=Tone::Neutral;
 SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
 SetMenuStatusProbe([&](const char* text,Tone value){status=text;tone=value;});h.Frame();
 const auto training=std::find_if(rows.begin(),rows.end(),[](const MenuEntry& row){return row.id=="room-training";});
 Check(training!=rows.end()&&training->label==loc::T("room.training")&&rows.back().id=="leave","Wait in Training label or position wrong");
 // The room's status line says it is a Practice room. Who may join is the
 // header's access chip alone, so a plain private room's line is empty and
 // never says "invitation only" while the chip says friends can join.
 Check(status.empty(),"A private room's status line repeated or contradicted the header's access chip");
 h.view.room.practice=true;h.Frame();
 Check(status==loc::T("room.practice"),"A Practice room's status did not say so");
 h.view.room.locked=true;h.Frame();
 Check(status==loc::T("room.practice"),"A locked Practice room's status line repeated the access chip");
 h.view.room.practice=h.view.room.locked=false;h.Frame();
 const auto before=h.actions.size();
 h.Choose("room-training");
 Check(h.actions.size()==before+1&&Is<commands::Training>(h.actions.back(),[](const commands::Training& t){return t.training==TrainingEntry::Room;}),"Training from the room did not ask for Training alone");
 // Seated opposite another fighter and called back: the table page, with the time to ready on its Ready row.
 me.table=0;me.seat=0;me.status=room::MemberStatus::Seated;other.table=0;other.seat=1;other.status=room::MemberStatus::Seated;
 h.view.room.members={me,other};h.view.room.tables[0].p1=1;h.view.room.tables[0].p2=2;h.view.room.tables[0].phase=room::TablePhase::Waiting;
 h.view.canTrain=false;h.view.trainingCallSequence=1;h.view.trainingReadySeconds=15;h.Frame();
 Check(h.shell.Navigation().Screen()=="room-table","A player called back from Training was not shown their table");
 Check(status==loc::Tf("room.training_call.ready_in",15)&&tone==Tone::Pending,"Training deadline missing from table status");
 h.Screen("room");Check(status==loc::Tf("room.training_call.ready_in",15)&&tone==Tone::Pending,"Training deadline missing from room status");h.Screen("room-table");
 // In a Practice room every game takes the longest round time, whatever the table's rules say.
 h.view.room.practice=true;h.Frame();
 const auto rules=std::find_if(rows.begin(),rows.end(),[](const MenuEntry& row){return row.id=="rules";});
 Check(rules!=rows.end()&&rules->value==loc::Tf("room.rules_summary_practice",3,room::PracticeRoundTime,loc::T("common.on")),"Non-host cannot see the Practice room's rules");
 // The host edits the other rules there, but has no round time to choose.
 const auto hasRow=[&](const char* id){return std::any_of(rows.begin(),rows.end(),[&](const MenuEntry& row){return row.id==id;});};
 h.view.room.host=1;h.Frame();
 Check(hasRow("rounds")&&!hasRow("time"),"A Practice room's host was offered a round time");
 h.view.room.practice=false;h.Frame();
 Check(hasRow("rounds")&&hasRow("time"),"A plain room's host lost the round time");
 h.view.room.host=0;h.view.room.practice=true;h.Frame();
 // Asked to be readied: nothing until the runtime's gate opens, then one Ready.
 const auto sent=h.actions.size();
 h.view.trainingReadySequence=1;h.Frame();h.Frame();
 Check(h.actions.size()==sent,"A Ready was sent before the runtime allowed one");
 h.view.canReady=true;h.Frame();
 Check(h.actions.size()==sent+1&&ReadyIs(h.actions.back()),"A player who asked for it was not readied after the call");
 h.Frame();h.Frame();
 Check(h.actions.size()==sent+1,"The call readied the player more than once");
 // A window that closed takes a waiting Ready with it.
 h.view.canReady=false;h.view.trainingReadySequence=2;h.Frame();h.view.trainingReadySeconds=0;h.Frame();h.view.canReady=true;h.Frame();
 Check(h.actions.size()==sent+1,"A Ready outlived its window");
 // A refused submit does not use up the request: it is tried again, and lands exactly once.
 h.view.trainingReadySeconds=15;h.view.trainingReadySequence=3;h.accept=false;h.Frame();
 const auto readies=[&]{return std::count_if(h.actions.begin()+sent,h.actions.end(),[](const ShellAction& a){return ReadyIs(a);});};
 Check(readies()==2,"A refused Ready was not attempted");
 h.accept=true;h.Frame();
 Check(readies()==3,"A refused Ready was not retried once the queue took it");
 h.Frame();h.Frame();
 Check(readies()==3,"A retried Ready was sent more than once");
 // A refusal does not outlast the window either.
 h.view.trainingReadySequence=4;h.accept=false;h.Frame();h.view.trainingReadySeconds=0;h.Frame();h.accept=true;h.Frame();h.Frame();
 Check(readies()==4,"A refused Ready kept retrying after its window closed");
 SetMenuEntriesProbe({});SetMenuStatusProbe({});
}
// Waiting in Training from a room: the line the HUD shows about the room, who
// the call's banner names, go now's press and glyph, and the round time a
// Practice match takes.
void TrainingInRoom() {
 using namespace sf4e;using loc::T;using loc::Tf;
 using Line=std::vector<std::string>;
 room::Snapshot s;s.roomEpoch=5;s.name="Friday Night";s.localMember=1;
 for(std::size_t i=0;i<s.tables.size();++i)s.tables[i].id=static_cast<std::uint8_t>(i);
 room::Member me,alex,sam;me.id=1;me.name="Me";alex.id=2;alex.name="Alex";alex.fighter=0;sam.id=3;sam.name="Sam";
 s.members={me,alex,sam};
 // The line as drawn with both names whole: the room, then Ember's words,
 // with the opponent's name kept apart so only it and the room's give way.
 const auto line=[&](unsigned unread){const auto status=ui::DescribeTrainingRoom(s,unread);
  Line all;const auto add=[&](const std::string& part){if(!part.empty())all.push_back(part);};
  add(status.room);add(status.table);add(status.opponent.empty()?status.place:Tf("training.room.opponent",status.opponent));add(status.unread);
  Check(ui::TrainingRoomLine(status,status.room,status.opponent)==[&]{std::string joined;for(const auto& part:all)joined+=(joined.empty()?"":"  \xC2\xB7  ")+part;return joined;}(),
   "The room line's parts were not joined in order");
  return all;};
 Check(ui::DescribeTrainingRoom(room::Snapshot{},2).Empty()&&!ui::DescribeTrainingRoom(room::Snapshot{},2).InRoom(),"Training showed a room line with no room");
 Check(ui::DescribeTrainingRoom(s,0).InRoom(),"A member of the room was not in a room's Training");
 Check(line(0)==Line({"Friday Night",T("training.room.not_queued")}),"A member with no place was not told so");
 // Second of three in table 2's queue, with chat waiting.
 s.tables[1].queue={3,1,2};
 Check(line(3)==Line({"Friday Night",Tf("training.room.table",2),Tf("training.room.queued",2,3),Tf("training.room.unread",3u)}),
  "A queued member's line did not give the table, the place in the queue and the unread chat");
 s.tables[1].queue={1};
 Check(line(0)==Line({"Friday Night",Tf("training.room.table",2),Tf("training.room.queued",1,1)}),"The first in the queue was not told so, or unread 0 was shown");
 // Seated alone, then with someone opposite.
 s.tables[1].queue.clear();s.tables[1].p1=1;s.members[0].table=1;s.members[0].seat=0;
 Check(line(0)==Line({"Friday Night",Tf("training.room.table",2),T("training.room.waiting")}),"A seated member alone was not told they wait for an opponent");
 input::CallIdentity called;called.roomEpoch=5;called.table=1;called.opponent=2;called.generation=12;
 Check(!ui::DescribeChallenger(s,input::CallIdentity{}).called,"The banner showed with no call");
 s.tables[1].p2=2;s.members[1].table=1;s.members[1].seat=1;
 Check(line(1)==Line({"Friday Night",Tf("training.room.table",2),Tf("training.room.opponent","Alex"),Tf("training.room.unread",1u)}),
  "A seated member did not see who sat down opposite");
 Check(ui::DescribeTrainingRoom(s,0).opponent=="Alex"&&ui::DescribeTrainingRoom(s,0).place.empty(),"The opponent's name was not kept apart");
 const auto call=ui::DescribeChallenger(s,called);
 Check(call.called&&call.opponent=="Alex"&&call.fighter==0&&!call.goNowGlyph,"The banner did not name the opponent and their fighter");
 // The call is who called, not whoever sits there now: Sam taking Alex's
 // seat is a new call, and the old one names Alex or nobody, never Sam.
 s.tables[1].p2=3;s.members[2].table=1;s.members[2].seat=1;
 Check(ui::DescribeChallenger(s,called).opponent=="Alex","The banner named the member who sits there now, not the one who called");
 called.roomEpoch=6;
 Check(!ui::DescribeChallenger(s,called).called,"A call from another room showed its banner");
 called.roomEpoch=5;s.tables[1].p2=2;
 s.localMember=9;
 Check(ui::DescribeTrainingRoom(s,1).Empty()&&!ui::DescribeTrainingRoom(s,1).InRoom(),"A client no longer in the room saw its line");
 // Go now's prompt names the device the training HUD's prompts show: View
 // for an Xbox pad, Enter for the keyboard and for a DirectInput pad, whose
 // buttons have no prompt art. The pad's press itself is the training pad
 // gesture's (ControllerNavigationTest: TrainingPadChord).
 Check(std::string(ui::GoNowGlyph(input::PadXInput,false))=="View","An Xbox pad was not offered View");
 Check(std::string(ui::GoNowGlyph(input::PadXInput,true))=="Enter","An Xbox pad whose Back is the fight's was offered View");
 Check(std::string(ui::GoNowGlyph(input::PadDirectInput,false))=="Enter","A DirectInput pad was offered a pad button");
 Check(std::string(ui::GoNowGlyph(input::PadKeyboard,false))=="Enter","A keyboard player was offered a pad button");
}
// A Practice room is chosen on the private Create screen only: off whenever
// Create opens, never saved with the defaults, carried by Create room, and
// with no round time to choose.
void PracticeRoomCreate() {
 using namespace sf4e;
 Harness h;h.Frame();
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
 const auto row=[&](const char* id){return std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& r){return r.id==id;});};
 h.Screen("online");h.Choose("create");
 Check(h.shell.Navigation().Screen()=="create"&&row("practice-room")!=rows.end()&&row("practice-room")->value==loc::T("common.off")&&
  row("time")!=rows.end(),"Create did not open with Practice room off");
 Check(row("practice-room")->detail==loc::Tf("room.practice.detail",room::PracticeRoundTime),"Practice room did not explain itself");
 h.FocusOn("practice-room");h.Press(MenuInput::Right);
 Check(row("practice-room")->value==loc::T("common.on")&&row("time")==rows.end(),"Practice room did not turn on, or left a round time to choose");
 h.Choose("host");
 Check(!h.actions.empty()&&Is<commands::HostRoom>(h.actions.back(),[](const commands::HostRoom& r){return r.charter.practice;}),"Create room did not ask for a Practice room");
 const auto saved=netplay::RoomPreferences(std::get<commands::HostRoom>(h.actions.back()).preferences);
 Check(!saved.contains("practice")&&!saved.contains("training"),"The Practice room choice reached the saved defaults");
 h.Screen("online");h.Choose("create");
 Check(row("practice-room")->value==loc::T("common.off"),"Practice room was still on when Create opened again");
 h.Choose("host");
 Check(Is<commands::HostRoom>(h.actions.back(),[](const commands::HostRoom& r){return !r.charter.practice;}),"A room created with Practice room off asked for one");
 // Room type: Classic unless Arcade is chosen, and back to Classic on the next visit.
 h.Screen("online");h.Choose("create");
 Check(row("room-type")!=rows.end()&&row("room-type")->value==loc::T("room.type.classic"),"Create did not open on a Classic room");
 h.FocusOn("room-type");h.Press(MenuInput::Right);
 Check(row("room-type")->value==loc::T("room.type.arcade")&&row("room-type")->detail==loc::T("room.type.arcade_detail"),"Room type did not turn to Arcade");
 Check(row("set-length")!=rows.end()&&row("rotation")==rows.end(),"An Arcade room offered who stays after a set");
 h.Choose("host");
 Check(Is<commands::HostRoom>(h.actions.back(),[](const commands::HostRoom& r){return r.charter.type==room::RoomType::Arcade;}),"Create room did not ask for an Arcade room");
 h.Screen("online");h.Choose("create");
 Check(row("room-type")->value==loc::T("room.type.classic"),"Arcade was still chosen when Create opened again");
 h.Choose("host");
 Check(Is<commands::HostRoom>(h.actions.back(),[](const commands::HostRoom& r){return r.charter.type==room::RoomType::Classic;}),"A Classic room asked to be an Arcade room");
 // King of the hill is the third type; nothing else about the layout is asked.
 h.Screen("online");h.Choose("create");h.FocusOn("room-type");h.Press(MenuInput::Right);h.Press(MenuInput::Right);h.Press(MenuInput::Right);
 Check(row("room-type")->value==loc::T("room.type.king")&&row("arcade-view")==rows.end(),"Room type did not step to King of the hill");
 h.Choose("host");
 Check(Is<commands::HostRoom>(h.actions.back(),[](const commands::HostRoom& r){return r.charter.type==room::RoomType::King;}),"Create room did not ask for King of the hill");
 // A public room may have any type but is never a Practice room; the gameplay defaults offer neither.
 h.Screen("online");h.Choose("create");h.FocusOn("visibility");h.Press(MenuInput::Right);
 Check(row("practice-room")==rows.end()&&row("room-type")!=rows.end()&&row("time")!=rows.end(),"Public Create offered Practice room, or no room type");
 h.Press(MenuInput::Left);
 h.Screen("tab-gameplay/defaults");
 Check(row("practice-room")==rows.end()&&row("room-type")==rows.end()&&row("time")!=rows.end(),"Gameplay defaults offered Practice room or a room type");
 SetMenuEntriesProbe({});
}
// Create offers the room's delay policy: Same for both to begin with, kept with
// the defaults once changed, carried by Create room, and offered to a public
// room and on the gameplay defaults too.
void DelayPolicyCreate() {
 using namespace sf4e;
 Harness h;h.Frame();
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
 const auto row=[&](const char* id){return std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& r){return r.id==id;});};
 h.Screen("online");h.Choose("create");
 // Each player's own delay is the default (1.5.3).
 Check(h.shell.Navigation().Screen()=="create"&&row("delay-policy")!=rows.end()&&row("delay-policy")->value==loc::T("room.delay_policy.own"),
  "Create did not open with each player's own delay");
 Check(row("delay-policy")->label==loc::T("room.delay_policy")&&row("delay-policy")->detail==loc::T("room.delay_policy.detail"),"The delay policy did not explain itself");
 h.Choose("host");
 Check(!h.actions.empty()&&Is<commands::HostRoom>(h.actions.back(),[](const commands::HostRoom& r){return r.charter.delayPolicy==room::DelayPolicy::Own;}),"Create room did not ask for each player's own delay");
 Check(netplay::RoomPreferences(std::get<commands::HostRoom>(h.actions.back()).preferences).at("delay")=="own","The default delay was not written to the saved defaults");
 h.Screen("online");h.Choose("create");
 h.FocusOn("delay-policy");h.Press(MenuInput::Left);
 Check(row("delay-policy")->value==loc::T("room.delay_policy.shared"),"The delay policy did not turn to the same for both");
 h.Choose("host");
 Check(Is<commands::HostRoom>(h.actions.back(),[](const commands::HostRoom& r){return r.charter.delayPolicy==room::DelayPolicy::Shared;}),"Create room did not ask for a Shared delay");
 Check(netplay::RoomPreferences(std::get<commands::HostRoom>(h.actions.back()).preferences).at("delay")=="shared","A Shared delay did not reach the saved defaults");
 // Kept with the defaults: it is still chosen when Create opens again, and a Practice room has it too.
 h.Screen("online");h.Choose("create");
 Check(row("delay-policy")->value==loc::T("room.delay_policy.shared"),"The delay policy was forgotten when Create opened again");
 h.FocusOn("practice-room");h.Press(MenuInput::Right);
 Check(row("delay-policy")!=rows.end(),"A Practice room's Create lost the delay policy");
 h.Press(MenuInput::Left);
 // A public room and the gameplay defaults offer it as well.
 h.FocusOn("visibility");h.Press(MenuInput::Right);
 Check(row("delay-policy")!=rows.end()&&row("practice-room")==rows.end(),"Public Create did not offer the delay policy");
 h.Press(MenuInput::Left);
 h.FocusOn("delay-policy");h.Press(MenuInput::Right);
 Check(row("delay-policy")->value==loc::T("room.delay_policy.own"),"The delay policy did not turn back");
 h.Choose("host");
 Check(Is<commands::HostRoom>(h.actions.back(),[](const commands::HostRoom& r){return r.charter.delayPolicy==room::DelayPolicy::Own;}),"Create room did not ask for each player's own delay again");
 h.Screen("tab-gameplay/defaults");
 Check(row("delay-policy")!=rows.end(),"Gameplay defaults did not offer the delay policy");
 SetMenuEntriesProbe({});
}
// An Own room says so on its table page and in its rules, and the delay row
// shows the player's own delay instead of a match value.
void DelayPolicyInRoom() {
 using namespace sf4e;
 Harness h;h.Frame();
 room::Member me,other;me.id=1;me.name="Me";other.id=2;other.name="Other";
 JoinedRoom(h,9);h.view.session.control=netplay::Health::Healthy;
 me.table=0;me.seat=0;me.status=room::MemberStatus::Seated;other.table=0;other.seat=1;other.status=room::MemberStatus::Seated;
 h.view.room.members={me,other};h.view.room.tables[0].p1=1;h.view.room.tables[0].p2=2;h.view.room.tables[0].phase=room::TablePhase::Waiting;
 h.view.room.host=0;h.view.room.tables[0].ready[1]=true;h.view.room.tables[0].inputDelay[1]=4;h.Frame();
 std::vector<MenuEntry> rows;
 SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
 h.Screen("room-table");
 const auto row=[&](const char* id){return std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& r){return r.id==id;});};
 const auto& rules=h.view.room.tables[0].rules;
 const auto shared=loc::Tf("room.rules_summary",static_cast<int>(rules.roundCount),static_cast<int>(rules.roundTime),loc::T(rules.editionSelect?"common.on":"common.off"));
 Check(row("rules")!=rows.end()&&row("rules")->value==shared,"A Shared room's rules summary changed");
 Check(row("input-delay")!=rows.end()&&row("input-delay")->detail.find(loc::Tf("room.input_delay.match",""))!=std::string::npos&&
  row("input-delay")->detail.find(loc::Tf("room.input_delay.own",""))==std::string::npos,"A Shared room's delay row lost its match value");
 h.view.room.delayPolicy=room::DelayPolicy::Own;h.Frame();
 Check(row("rules")->value==loc::Tf("room.rules_summary_own_delay",shared),"An Own room's rules summary did not say so");
 Check(row("input-delay")->detail.find(loc::Tf("room.input_delay.own",""))!=std::string::npos&&
  row("input-delay")->detail.find(loc::Tf("room.input_delay.match",""))==std::string::npos,"An Own room's delay row showed a match value");
 // The host edits the rules in place, so an Own room is named by its own read-only row.
 Check(row("delay-policy")==rows.end(),"A player who is not the host was shown the host's delay row");
 h.view.room.host=1;h.Frame();
 Check(row("delay-policy")!=rows.end()&&row("delay-policy")->value==loc::T("room.delay_policy.own"),"An Own room's host was not told so");
 h.view.room.delayPolicy=room::DelayPolicy::Shared;h.Frame();
 Check(row("delay-policy")==rows.end(),"A Shared room's host was shown the delay row");
 SetMenuEntriesProbe({});
}
// A private Classic room's tables: chosen on Create (four to begin with, kept
// with the defaults, carried by Create room), offered for no Arcade or public
// room, and changed in the room by its host, never past an occupied table.
void TableCountCreate() {
 using namespace sf4e;
 Harness h;h.Frame();
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
 const auto row=[&](const char* id){return std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& r){return r.id==id;});};
 h.Screen("online");h.Choose("create");
 Check(row("tables")!=rows.end()&&row("tables")->value=="4"&&row("tables")->label==loc::T("room.tables")&&
  row("tables")->detail==loc::Tf("room.tables_detail",static_cast<int>(room::TableCount)),"Create did not offer four tables");
 h.Choose("host");
 Check(!h.actions.empty()&&Is<commands::HostRoom>(h.actions.back(),[](const commands::HostRoom& r){return r.charter.tableCount==4;}),"Create room did not ask for four tables");
 Check(!netplay::RoomPreferences(std::get<commands::HostRoom>(h.actions.back()).preferences).contains("tableCount"),"Four tables were written to the saved defaults");
 h.Screen("online");h.Choose("create");h.FocusOn("tables");
 for(int i=0;i<6;++i)h.Press(MenuInput::Right);
 Check(row("tables")->value=="8","Tables did not stop at eight");
 h.Press(MenuInput::Left);h.Press(MenuInput::Left);
 h.Choose("host");
 Check(Is<commands::HostRoom>(h.actions.back(),[](const commands::HostRoom& r){return r.charter.tableCount==6;}),"Create room did not ask for six tables");
 Check(netplay::RoomPreferences(std::get<commands::HostRoom>(h.actions.back()).preferences).at("tableCount")==6,"The table count did not reach the saved defaults");
 // Kept: Create opens on six again. An Arcade room has its own count, all
 // eight until changed and not kept; one table is winner stays. A public
 // Classic room offers the kept count too.
 h.Screen("online");h.Choose("create");
 Check(row("tables")->value=="6","The table count was forgotten when Create opened again");
 h.FocusOn("room-type");h.Press(MenuInput::Right);
 Check(row("tables")->value=="8"&&row("tables")->detail==loc::Tf("room.tables_arcade_detail",static_cast<int>(room::TableCount)),
  "An Arcade room did not offer its own table count");
 h.FocusOn("tables");for(int i=0;i<8;++i)h.Press(MenuInput::Left);
 Check(row("tables")->value=="1","An Arcade room's tables did not stop at one");
 h.Choose("host");
 Check(Is<commands::HostRoom>(h.actions.back(),[](const commands::HostRoom& r){return r.charter.type==room::RoomType::Arcade&&r.charter.tableCount==1;}),"An Arcade room did not ask for one table");
 Check(netplay::RoomPreferences(std::get<commands::HostRoom>(h.actions.back()).preferences).at("tableCount")==6,"An Arcade room's count reached the Classic default");
 h.Screen("online");h.Choose("create");h.FocusOn("visibility");h.Press(MenuInput::Right);
 Check(row("tables")!=rows.end()&&row("tables")->value=="6","Public Create did not offer the kept table count");
 h.Press(MenuInput::Left);
 // In the room: the host's settings offer the count and send it.
 room::Member me,other;me.id=1;me.name="Me";me.host=true;other.id=2;other.name="Other";
 JoinedRoom(h,12);h.view.session.control=netplay::Health::Healthy;
 h.view.room.members={me,other};h.view.room.host=1;h.view.room.tableCount=6;
 other.table=5;other.status=room::MemberStatus::Queued;h.view.room.members[1]=other;h.view.room.tables[5].queue={2};
 h.Frame();h.Screen("room-admin");
 Check(row("room-tables")!=rows.end()&&row("room-tables")->value=="6"&&row("apply-tables")!=rows.end()&&!row("apply-tables")->enabled,
  "Room settings did not show six tables, or offered to apply the same count");
 // Fewer tables than the queued member's is not offered; one more is.
 h.FocusOn("room-tables");h.Press(MenuInput::Left);h.Press(MenuInput::Left);
 Check(row("room-tables")->value=="4"&&!row("apply-tables")->enabled,"Room settings offered to take away an occupied table");
 h.Press(MenuInput::Right);h.Press(MenuInput::Right);h.Press(MenuInput::Right);
 Check(row("room-tables")->value=="7"&&row("apply-tables")->enabled,"Room settings did not offer a seventh table");
 const auto before=h.actions.size();
 h.Choose("apply-tables");
 Check(h.actions.size()==before+1&&Is<commands::RoomAction>(h.actions.back(),[](const commands::RoomAction& sent){
  return sent.roomAction.kind==room::ActionKind::SetTableCount&&sent.roomAction.tableCount==7;}),"Apply tables did not send the count");
 // An Arcade room's host changes its count too, private or public.
 h.view.room.type=room::RoomType::Arcade;h.Frame();
 Check(row("room-tables")!=rows.end(),"A private Arcade room's settings did not offer a table count");
 h.view.room.serverOwned=true;h.Frame();
 Check(row("room-tables")!=rows.end()&&row("apply-tables")!=rows.end(),"A public Arcade room's settings did not offer a table count");
 SetMenuEntriesProbe({});
}
void TrainingJourneys() {
 using namespace sf4e;
 HeadlessImGui imgui;auto& io=imgui.io;
 training::View v;v.available=v.ready=v.checkpoint=true;v.generation=77;v.lengths[0]=20;v.on[0]=true;v.playable=v.replyable=1;
 std::vector<training::Command> commands;
 // The runtime's plans, and the first reversal that is on as it plays: when,
 // the stun it answers (0 with all off), and its values; order is the three's.
 struct RuntimePlan{int when=0,timing=0;std::vector<training::ReplyChoice> choices;training::Order order=training::Order::Random;};
 RuntimePlan runtimePlan;training::ReplyPlans lastPlans;
 bool queueOpen=true;
 const auto submit=[&](training::Command c){
  if(!queueOpen)return false;
  if(c.action==training::Action::DummyPlans){
   Check(training::ValidReplyPlans(c.plans),"Reply command failed the runtime validator");lastPlans=c.plans;runtimePlan={};runtimePlan.order=c.plans.order;
   for(int i=training::ReversalCount-1;i>=0;--i)if(c.plans.by[i].on)runtimePlan={training::ReversalWhen[i],c.plans.by[i].timing,c.plans.by[i].choices,c.plans.order};
  }
  commands.push_back(c);return true;
 };
 // A saved invalid reply remains an error and never submits an empty plan
 // that would select the recording slot. Also exercise the key decoder at
 // its real loader: Reset F11 must not leave Save on its F11 default.
 const auto folder=std::filesystem::temp_directory_path()/("sf4e-shell-training-"+
  std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 std::filesystem::create_directories(folder);
 {std::ofstream file(folder/"training.json");file<<R"({"reply":{"when":4,"moves":"not a move"},"keys":{"reset_position":10,"pad_back":false},"panel":{"tab":"display"}})";}
 // The game thread's View on the pad is the file's as soon as the folder is known, before anything else reads the lab.
 SetTrainingDirectory(folder.wstring());
 Check(!TrainingPadBackOn(),"View on the pad read its default before the lab was loaded");
 // A training.json from before the Replay tab's Takeover countdown counts a takeover in for the default, 1 s.
 Check(ui::TakeoverCountdown()==1,"An older training.json did not count a takeover in for 1 s");
 std::filesystem::create_directory(folder/"recordings");
 for(const char* name:{"First","Second"}){std::ofstream file(folder/"recordings"/(std::string(name)+".json"));
  file<<training::ExportRecording(std::vector<training::Input>(name[0]=='F'?3:7));}
 ImGui::NewFrame();
 TrainingHotkeys(v,submit);
 bool failed=false;const auto notice=TrainingNotice(failed);
 Check(commands.empty()&&failed&&!notice.empty(),"Invalid saved reply silently selected the recording slot");
 Check(TrainingHotkeyBound(10)&&TrainingHotkeyBound(1),"Loaded colliding position keys did not resolve the fallback pair");
 ImGui::Render();
 // Keys only: the pad's own journey is below. PgUp and PgDn step the tabs.
 ui::TrainingRoomStatus here;
 constexpr unsigned PgUp=64,PgDn=128;
 auto frame=[&](unsigned held=0){io.DeltaTime=1.f/60;SetMenuInput({0,0});
  const ImGuiKey keys[]={ImGuiKey_UpArrow,ImGuiKey_DownArrow,ImGuiKey_LeftArrow,ImGuiKey_RightArrow,ImGuiKey_Enter,ImGuiKey_Escape,ImGuiKey_PageUp,ImGuiKey_PageDown};
  for(unsigned i=0;i<8;++i)io.AddKeyEvent(keys[i],(held&(1u<<i))!=0);
  ImGui::NewFrame();
  DrawTrainingFlyout(v,submit,here);ImGui::Render();};
 auto press=[&](unsigned held){frame();frame(held);frame();};
 // A key the menu reads beside its own (Q, E, Delete, F).
 auto key=[&](ImGuiKey k){frame();io.AddKeyEvent(k,true);frame();io.AddKeyEvent(k,false);frame();};
 // The controls closed and opened again: a frame they are not drawn on, then one they are.
 auto reopen=[&]{io.DeltaTime=1.f/60;ImGui::NewFrame();ImGui::Render();frame();};
 auto reach=[&](const char* id){frame();for(int i=0;i<100&&TrainingNavigation().Focus()!=id;++i)press(MenuInput::Up);
  if(TrainingNavigation().TabsFocused())press(MenuInput::Down);
  for(int i=0;i<100&&TrainingNavigation().Focus()!=id;++i)press(MenuInput::Down);
  Check(TrainingNavigation().Focus()==id,(std::string("Training entry unreachable: ")+id).c_str());};
 auto choose=[&](const char* id){reach(id);press(MenuInput::Select);};
 auto tabTo=[&](const char* tab){frame();for(int i=0;i<7&&TrainingNavigation().Screen()!=tab;++i)press(PgDn);
  Check(TrainingNavigation().Screen()==tab,(std::string("Tab unreachable by PgDn: ")+tab).c_str());};
 frame();
 // The controls open on the tab training.json kept, and each tab changed to is kept there.
 const auto savedTab=[&]{std::ifstream file(folder/"training.json");nlohmann::json practice;file>>practice;return practice["panel"].value("tab",std::string());};
 Check(TrainingNavigation().Screen()=="display","The controls did not open on the tab training.json kept");
 press(PgDn);Check(TrainingNavigation().Screen()=="check"&&savedTab()=="check","The tab changed to was not kept in training.json");
 press(PgDn);
 Check(TrainingNavigation().Screen()=="basic"&&TrainingNavigation().Focus()=="basic.save-pos"&&savedTab()=="basic","The controls did not reach Basic Settings");
 // The six tabs, in the strip's order, wrap both ways.
 {
  const char* order[]={"basic","dummy","recording","reply","display","check"};
  for(int i=1;i<=6;++i){press(PgDn);Check(TrainingNavigation().Screen()==order[i%6],"PgDn did not step to the next tab");}
  press(PgUp);Check(TrainingNavigation().Screen()=="check","PgUp did not wrap to the last tab");
  press(PgDn);Check(TrainingNavigation().Screen()=="basic","PgDn did not wrap to the first tab");
  // Q and E step them too.
  key(ImGuiKey_E);Check(TrainingNavigation().Screen()=="dummy","E did not step to the next tab");
  key(ImGuiKey_Q);key(ImGuiKey_Q);Check(TrainingNavigation().Screen()=="check","Q did not wrap to the last tab");
  key(ImGuiKey_E);Check(TrainingNavigation().Screen()=="basic","E did not wrap to the first tab");
 }
 // Restore default (Delete) asks first, on Cancel; Back keeps the page as it
 // is, and confirmed it puts the page's settings back, the focus where it was.
 {
  tabTo("display");reach("disp.frames");press(MenuInput::Right);
  Check(TrainingMeterOptions().shown==90,"Frames shown did not step to 90");
  key(ImGuiKey_Delete);
  Check(TrainingNavigation().Confirming()&&!TrainingNavigation().ConfirmSelected(),"Delete did not ask before restoring the defaults");
  press(MenuInput::Back);frame();
  Check(!TrainingNavigation().Confirming()&&TrainingMeterOptions().shown==90&&TrainingNavigation().Focus()=="disp.frames","Cancelled Restore default changed the page or lost the focus");
  key(ImGuiKey_Delete);press(MenuInput::Right);press(MenuInput::Select);frame();
  Check(TrainingMeterOptions().shown==60&&TrainingNavigation().Focus()=="disp.frames","Restore default did not put the page's settings back");
  tabTo("basic");
 }
 // The pad drives the controls as the keys do: a press moves the highlight
 // and turns the prompts to the pad's, LB and RB step the tabs, Select opens
 // a page under a tab, Back returns to the tab, and Back on a tab closes the controls.
 {
  SetMenuGlyphs(3,0x40000,0x20000);
  const auto padFrame=[&](unsigned held){io.DeltaTime=1.f/60;SetMenuInput({held,0});ImGui::NewFrame();DrawTrainingFlyout(v,submit);ImGui::Render();};
  const auto padPress=[&](unsigned held){padFrame(0);padFrame(held);padFrame(0);};
  padPress(MenuInput::Down);
  Check(TrainingNavigation().Focus()=="basic.reset-pos"&&!KeyboardPrompts(),"The pad did not move the training controls or take their prompts");
  padPress(MenuInput::NextTab);Check(TrainingNavigation().Screen()=="dummy","RB did not step to the next tab");
  padPress(MenuInput::PrevTab);padPress(MenuInput::PrevTab);Check(TrainingNavigation().Screen()=="check","LB did not wrap to the last tab");
  padPress(MenuInput::NextTab);Check(TrainingNavigation().Screen()=="basic","RB did not wrap to the first tab");
  for(int i=0;i<20&&TrainingNavigation().Focus()!="basic.shortcuts";++i)padPress(MenuInput::Down);
  padPress(MenuInput::Select);Check(TrainingNavigation().Screen()=="shortcuts","Pad Select did not open Shortcut Settings");
  padPress(MenuInput::Back);Check(TrainingNavigation().Screen()=="basic","Pad Back did not return to its tab");
  TakeForwardedMenuAction();padPress(MenuInput::Back);
  Check(TakeForwardedMenuAction().kind==MenuAction::Close,"Pad Back on a tab did not close the training controls");
  SetMenuGlyphs(1,0,0);
 }
 // Opened again, the controls are on the tab last used.
 reopen();
 Check(TrainingNavigation().Screen()=="basic","The controls did not open again on the tab last used");
 // Back to the room: in a room's Training Basic Settings has a row for it,
 // its last, and outside one it has none. The row sends the same request as
 // F10 (TrainingBackToRoomPress) and closes the controls.
 {
  std::vector<MenuEntry> shown;
  SetMenuEntriesProbe([&](const std::vector<MenuEntry>& rows){shown=rows;});
  const auto has=[&](const char* id){return std::any_of(shown.begin(),shown.end(),[&](const MenuEntry& row){return row.id==id;});};
  frame();
  Check(!has("basic.back-to-room"),"Training outside a room offered the way back to a room");
  room::Snapshot joined;joined.roomEpoch=5;joined.name="Friday Night";joined.localMember=1;
  room::Member member;member.id=1;member.name="Me";joined.members={member};
  here=ui::DescribeTrainingRoom(joined,0);frame();
  Check(!shown.empty()&&shown.back().id=="basic.back-to-room","The way back to the room was not Basic's last row");
  const auto back=shown.back();
  Check(back.label==loc::T("training.back_to_room")&&back.detail.find("Friday Night")!=std::string::npos,"The way back did not name the room");
  commands.clear();TakeForwardedMenuAction();
  choose("basic.back-to-room");
  Check(commands.size()==1&&commands[0].action==training::Action::LeaveToRoom&&commands[0].generation==v.generation,"The row did not send the return to the room");
  Check(TakeForwardedMenuAction().kind==MenuAction::Close,"The row did not close the controls");
  // F10 sends the same request; a full queue is told, as the other presses are.
  commands.clear();TrainingBackToRoomPress(v,submit);
  Check(commands.size()==1&&commands[0].action==training::Action::LeaveToRoom&&commands[0].generation==v.generation,"F10 did not send the return to the room");
  queueOpen=false;commands.clear();TrainingBackToRoomPress(v,submit);queueOpen=true;
  bool refused=false;Check(commands.empty()&&!TrainingNotice(refused).empty()&&refused,"A refused return was not told");
  here={};SetMenuEntriesProbe({});reopen();
 }
 // A tab clicked on the strip opens it; one Back from it closes the controls.
 {
  ImVec2 stripMin{},stripMax{};
  SetMenuCardProbe([&](const char* id,ImVec2 min,ImVec2 max){if(!std::strcmp(id,"tabs")){stripMin=min;stripMax=max;}});
  tabTo("display");frame();
  // The strip's right end steps to the next tab (Combo Check).
  const ImVec2 next(stripMax.x-15,stripMin.y+22*Scale());
  io.AddMousePosEvent(next.x,next.y);frame();io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);frame();frame();
  SetMenuCardProbe({});
  Check(TrainingNavigation().Screen()=="check","The tab clicked on the strip did not open");
  io.AddMousePosEvent(-1,-1);frame();
  TakeForwardedMenuAction();press(MenuInput::Back);
  Check(TakeForwardedMenuAction().kind==MenuAction::Close,"Back from a clicked tab did not close the controls");
  reopen();
 }
 // A player's last move opens in its reader under Screen Display.
 tabTo("display");choose("disp.lastmove");Check(TrainingNavigation().Screen()=="last-move","Last move did not open its page");
 choose("lastmove.p1");Check(TrainingNavigation().Reading(),"A player's frame data did not open in its reader");
 press(MenuInput::Back);press(MenuInput::Back);Check(TrainingNavigation().Screen()=="display","Back from the reader did not reach its tab");
 // Recording: Select on the slot that records, already recorded, asks first, on Cancel.
 tabTo("recording");choose("rec.slot-0");press(MenuInput::Select);Check(commands.empty(),"Overwrite default not Cancel");
 choose("rec.slot-0");
 io.AddMousePosEvent(5,5);frame();io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);frame();
 Check(TrainingNavigation().Confirming()&&commands.empty()&&(TakeForwardedMenuAction().kind!=MenuAction::Close),"Outside click dismissed or submitted training confirmation");
 Check(io.WantCaptureKeyboard&&io.WantCaptureMouse,"Flyout lost input capture outside its bounds");
 io.AddMousePosEvent(-1,-1);frame();
 press(MenuInput::Right);press(MenuInput::Select);
 Check(commands.size()==1&&commands.back().action==training::Action::AdvanceRecording&&(TakeForwardedMenuAction().kind!=MenuAction::Close),"Record returned before command acceptance");
 v.acks.Note(commands.back().requestId,false);frame();Check((TakeForwardedMenuAction().kind!=MenuAction::Close),"Failed command closed training");
 // Playback: Select on a recorded slot plays it, and the controls close once the game took it.
 reach("rec.carousel");press(MenuInput::Right);
 Check(TrainingNavigation().Screen()=="recording"&&TrainingNavigation().Focus()=="rec.carousel","The carousel did not keep the focus");
 choose("rec.slot-0");Check(commands.back().action==training::Action::Play&&(TakeForwardedMenuAction().kind!=MenuAction::Close),"Play command dispatch");
 // Untracked commands applied after it in the same game frame do not hide its result.
 v.acks.Note(commands.back().requestId,true);v.acks.Note(0,false);frame();Check((TakeForwardedMenuAction().kind==MenuAction::Close),"Accepted playback did not return to practice");
 reopen();Check(TrainingNavigation().Screen()=="recording","The controls did not open again on Recording");
 {
  std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});frame();
  // Play's Left and Right choose once or looped, without playing.
  reach("rec.mode");commands.clear();press(MenuInput::Right);
  Check(commands.size()==1&&commands.back().action==training::Action::Loop&&commands.back().loop,"Play Right did not loop");
  v.acks.Note(commands.back().requestId,true);frame();
  commands.clear();press(MenuInput::Left);
  Check(commands.size()==1&&commands.back().action==training::Action::Loop&&!commands.back().loop,"Play Left did not play once");
  v.acks.Note(commands.back().requestId,true);frame();
  // Load must select the file before submitting it.
  choose("rec.load");commands.clear();press(MenuInput::Right);
  const auto load=std::find_if(rows.begin(),rows.end(),[](const MenuEntry& row){return row.id=="rec.load";});
  Check(load!=rows.end()&&load->value=="Second"&&commands.empty(),"Load recording Right did not select the second file");
  press(MenuInput::Select);Check(commands.size()==1&&commands.back().action==training::Action::Load&&commands.back().frames.size()==7,"Load recording submitted the wrong selected file");
  commands.clear();press(MenuInput::Left);press(MenuInput::Select);
  Check(commands.size()==1&&commands.back().action==training::Action::Load&&commands.back().frames.size()==3,"Load recording Left did not restore the first file");
  // The order row: Right picks in order, Left at random.
  commands.clear();reach("rec.order");press(MenuInput::Right);
  Check(commands.size()==1&&commands.back().action==training::Action::PlayOrder&&commands.back().order==training::Order::InOrder,"Order Right did not pick in order");
  v.acks.Note(commands.back().requestId,true);frame();
  commands.clear();press(MenuInput::Left);
  Check(commands.size()==1&&commands.back().action==training::Action::PlayOrder&&commands.back().order==training::Order::Random,"Order Left did not pick at random");
  v.acks.Note(commands.back().requestId,true);frame();
  // Back to Record: Mirror, and the slots. Left turns a recorded slot off;
  // Select on an empty one makes it the slot that records.
  reach("rec.carousel");press(MenuInput::Left);
  commands.clear();choose("rec.mirror");
  Check(commands.size()==1&&commands.back().action==training::Action::Mirror,"Mirror did not send its command");
  v.acks.Note(commands.back().requestId,true);frame();
  // X (F on the keyboard) turns a recorded slot that is on off.
  commands.clear();reach("rec.slot-0");key(ImGuiKey_F);
  Check(commands.size()==1&&commands.back().action==training::Action::SlotOn&&commands.back().slot==0&&!commands.back().on,"X did not turn the recorded slot off");
  v.acks.Note(commands.back().requestId,true);frame();
  commands.clear();reach("rec.slot-0");press(MenuInput::Left);
  Check(commands.size()==1&&commands.back().action==training::Action::SlotOn&&commands.back().slot==0&&!commands.back().on,"Left did not turn the recorded slot off");
  v.acks.Note(commands.back().requestId,true);frame();
  commands.clear();choose("rec.slot-1");
  Check(commands.size()==1&&commands.back().action==training::Action::Select&&commands.back().slot==1,"Select did not choose the empty slot to record");
  v.acks.Note(commands.back().requestId,true);frame();
  SetMenuEntriesProbe({});
 }
 // The Training controls width still sizes the Music window, which takes the same width:
 // Auto, with no tabs, is its usual 820.
 {
  const auto music=[&](ImVec2 screen,int width){io.DisplaySize=screen;io.DeltaTime=1.f/60;ImGui::NewFrame();DrawMusicSettings({},width);ImGui::Render();
   const auto* w=ImGui::FindWindowByName("###MusicSettings");return w?w->Size.x:0.f;};
  const float s=Scale();
  Check(music(ImVec2(1920,1080),netplay::TrainingWidthAuto)==820*s&&music(ImVec2(1920,1080),50)==960,"Music settings did not take the Training controls width");
  Check(TrainingFlyoutWidth(netplay::TrainingWidthAuto,1920,1,2000)==1536&&TrainingFlyoutWidth(netplay::TrainingWidthAuto,1920,1,700)==820,"Auto went past 80% or below 820");
  Check(TrainingFlyoutWidth(40,1000,1,0)==500&&TrainingFlyoutWidth(80,1280,2,0)==1024,"A share went below the text's 500 or past 80%");
 }
 io.DisplaySize=ImVec2(1280,960);reopen();
 TakeForwardedMenuAction();press(MenuInput::Back);Check((TakeForwardedMenuAction().kind==MenuAction::Close),"Back on a tab did not return to practice");
 // F7 whose focus period ended before its opening was accepted: nothing
 // opens and nothing is left asked for, so the next opening under a fresh
 // token shows the controls as they were, with no overwrite question.
 input::TrainingControls controls;
 const auto stale=controls.Sample();controls.LoseFocus();controls.GainFocus();
 Check(!OpenTrainingRecordings(controls,stale)&&!controls.Open(),"F7 under a focus period that ended opened the controls");
 Check(controls.Open(controls.Sample()),"The controls did not open under a fresh token");
 reopen();frame();
 Check(TrainingNavigation().Screen()=="recording"&&!TrainingNavigation().Confirming(),"A refused F7 left its recordings for the next opening");
 controls.Close();
 // F7 on a recorded slot asks about overwriting it: the slot that records is
 // focused with its question open on Cancel, and Right then Select sends exactly one Record.
 commands.clear();Check(OpenTrainingRecordings(controls,controls.Sample()),"F7 did not open the controls");reopen();frame();
 Check(TrainingNavigation().Screen()=="recording"&&TrainingNavigation().Focus()=="rec.slot-0"&&TrainingNavigation().Confirming()&&
  !TrainingNavigation().ConfirmSelected(),"F7 on a recorded slot did not ask before overwriting");
 press(MenuInput::Select);Check(commands.empty()&&!TrainingNavigation().Confirming(),"The overwrite question did not default to Cancel");
 OpenTrainingRecordings(controls,controls.Sample());reopen();frame();press(MenuInput::Right);press(MenuInput::Select);
 Check(commands.size()==1&&commands.back().action==training::Action::AdvanceRecording,"Confirming the overwrite did not send one Record");
 TakeForwardedMenuAction();
 // The published action is the logical setting while a reply plays. The
 // row steps from Crouch to Jump, rather than from the temporary Stand.
 tabTo("dummy");
 v.mode=training::Mode::Playback;v.dummy.action=1;
 reach("dummy.action");commands.clear();press(MenuInput::Right);
 Check(commands.size()==1&&commands.back().action==training::Action::DummyState&&commands.back().dummy.action==2,
  "Dummy action row did not edit the logical playback setting");
 // The file's "Whenever it recovers" is all three reversals on, over a slot
 // whose text does not read: a change to one is never sent as an empty plan.
 tabTo("reply");
 commands.clear();reach("rev.wake.timing");press(MenuInput::Right);
 Check(commands.empty(),"Editing reply settings submitted an invalid saved reply as an empty typed plan");
 const auto saved=[&]{std::ifstream file(folder/"training.json");nlohmann::json practice;file>>practice;return practice;};
 Check(saved()["reply"]["wake"]["on"]==true&&saved()["reply"]["block"]["on"]==true&&saved()["reply"]["hit"]["on"]==true,"Whenever it recovers did not become all three reversals");
 // The Takeover countdown is kept in training.json with the rest; a length not offered is refused, and one saved
 // that is not offered (or not a number) reads as the default.
 ui::SetTakeoverCountdown(5);
 Check(saved()["replay"]["takeover_countdown"]==5&&ui::TakeoverCountdown()==5,"The Takeover countdown was not saved");
 ui::SetTakeoverCountdown(2);
 Check(ui::TakeoverCountdown()==5&&saved()["replay"]["takeover_countdown"]==5,"A Takeover countdown not offered was taken");
 ui::SetTakeoverCountdown(0);
 Check(saved()["replay"]["takeover_countdown"]==0,"Takeover countdown Off was not saved");
 for(const int seconds:{0,1,3,5})
  Check(training::ReadTakeoverCountdown({{"replay",{{"takeover_countdown",seconds}}}})==seconds,"A saved Takeover countdown did not load");
 for(const nlohmann::json& bad:{nlohmann::json(2),nlohmann::json(-3),nlohmann::json("3"),nlohmann::json(1.5),nlohmann::json(18446744073709551615ull)})
  Check(training::ReadTakeoverCountdown({{"replay",{{"takeover_countdown",bad}}}})==1,"A Takeover countdown not offered did not load as 1 s");
 Check(training::ReadTakeoverCountdown(nlohmann::json::object())==1&&training::ReadTakeoverCountdown({{"replay",3}})==1,
  "A training.json without the countdown did not load it as 1 s");
 ui::SetTakeoverCountdown(1);
 // Combo check's choices are kept in training.json with the rest.
 tabTo("check");reach("check.speed");press(MenuInput::Right);
 Check(saved()["combo_check"]["fast"]==true&&!saved()["combo_check"]["fighters"].empty(),"Combo check's speed was not saved");
 press(MenuInput::Left);
 // Even unreadable loaded text must allow Off to reach the runtime: each
 // reversal turned off in turn, through the carousel, the last one sends Off.
 tabTo("reply");
 const auto reversalTo=[&](int mode){reach("rev.carousel");for(int i=0;i<3&&ui::training_rows::ReversalMode()!=mode;++i)press(MenuInput::Right);
  Check(ui::training_rows::ReversalMode()==mode,"The carousel did not reach its mode");};
 const char* const onIds[]={"rev.wake.on","rev.block.on","rev.hit.on"};
 for(int t=0;t<3;++t){reversalTo(t);reach(onIds[t]);press(MenuInput::Left);}
 Check(commands.size()==1&&runtimePlan.when==0&&
  !saved()["reply"]["wake"]["on"]&&!saved()["reply"]["block"]["on"]&&!saved()["reply"]["hit"]["on"]&&saved()["reply"]["slots"][0]["moves"]=="not a move","Invalid loaded text prevented Reply Off");
 const auto edit=[&](const char* text){reach("rev.slots");press(MenuInput::Select);choose("slots.0");choose("slot.moves");
  Check(TrainingNavigation().Editing(),"Reply editor did not open");TrainingNavigation().Draft(text);
  // InputText keeps a separate buffer while active. Reload the model draft
  // into that buffer before rendering, or it copies the previous text back.
  auto* editor=ImGui::FindWindowByName("###EditText");Check(editor!=nullptr,"Reply editor was not drawn");
  if(auto* input=ImGui::GetInputTextState(editor->GetID("##Draft"))) input->ReloadUserBufAndMoveToEnd();
  frame();Check(TrainingNavigation().Draft()==text,"Reply draft did not survive rendering");press(MenuInput::Select);
  Check(!TrainingNavigation().Editing(),"Reply editor did not accept its draft");press(MenuInput::Back);press(MenuInput::Back);
  Check(TrainingNavigation().Screen()=="reply","Back from a slot did not reach the Reversal tab");};
 // Start with a valid reply on hit, then accept a nonempty line with no
 // moves. Rejection must preserve the editor, file and runtime together.
 edit("623HP");reversalTo(2);reach("rev.hit.on");press(MenuInput::Right);
 Check(runtimePlan.when==1&&!runtimePlan.choices.empty(),"Valid reply did not become active");
 const auto active=saved();const auto activeFrames=runtimePlan.choices.size();commands.clear();
 edit("> ,");
 Check(commands.empty()&&saved()==active&&runtimePlan.when==1&&runtimePlan.choices.size()==activeFrames&&
  !TrainingNotice(failed).empty()&&failed,"Rejected reply partially changed saved settings or runtime");
 reach("rev.slots");press(MenuInput::Select);choose("slots.0");choose("slot.moves");
 Check(TrainingNavigation().Draft()=="623HP","Rejected reply replaced the editor's accepted text");press(MenuInput::Back);press(MenuInput::Back);press(MenuInput::Back);
 reach("rev.hit.on");press(MenuInput::Left);
 Check(commands.size()==1&&runtimePlan.when==0&&runtimePlan.choices.empty()&&
  !saved()["reply"]["wake"]["on"]&&!saved()["reply"]["block"]["on"]&&!saved()["reply"]["hit"]["on"]&&saved()["reply"]["slots"][0]["moves"]=="623HP",
  "Reply Off disagreed with the saved settings or runtime after a rejected edit");
 // The editor still validates notation while Off; it cannot persist text
 // that would fail the next time replies are enabled.
 const auto off=saved();commands.clear();edit("> ,");
 Check(commands.empty()&&saved()==off&&runtimePlan.when==0,"Reply Off allowed an invalid edit to be saved");
 // Block count is Dummy's row: greyed until On block is on, then it counts
 // the blocks, kept in training.json and sent in the plan.
 tabTo("dummy");
 {
  std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});frame();
  const auto count=std::find_if(rows.begin(),rows.end(),[](const MenuEntry& row){return row.id=="dummy.block-count";});
  Check(count!=rows.end()&&!count->enabled&&count->detail==loc::T("training.menu.why.needs_block"),"Block count was live with no On block reversal");
  SetMenuEntriesProbe({});
 }
 tabTo("reply");reversalTo(1);reach("rev.block.on");press(MenuInput::Right);
 Check(runtimePlan.when==2&&lastPlans.blocks==1,"On block did not reach the runtime");
 tabTo("dummy");reach("dummy.block-count");press(MenuInput::Right);
 Check(lastPlans.blocks==2&&saved()["reply"]["block"]["blocks"]==2,"The number of blocks was not sent or saved");
 tabTo("reply");reversalTo(1);reach("rev.block.on");press(MenuInput::Left);
 Check(runtimePlan.when==0,"Left on On block did not turn it off");
 // The slots: Select opens one's move list, a pick fills it and turns it
 // on, the order and weights are kept, Left and Right turn a slot off.
 {
  std::vector<MenuEntry> replyRows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& rows){replyRows=rows;});
  const auto value=[&](const char* id){frame();for(const auto& row:replyRows)if(row.id==id)return row.value;return std::string();};
  reversalTo(2);reach("rev.hit.on");press(MenuInput::Right);
  Check(runtimePlan.when==1&&runtimePlan.choices.size()==1,"The typed reply was not turned back on");
  reach("rev.slots");press(MenuInput::Select);Check(TrainingNavigation().Screen()=="reply-slots","Reply slots did not open");
  Check(value("slots.0")==std::string(loc::T("common.on"))+", 623HP","A typed reply did not show in the first slot");
  Check(value("slots.1")==loc::T("training.slot.empty"),"An empty slot did not say so");
  choose("slots.1");Check(TrainingNavigation().Screen()=="reply-slot","Select on a slot did not open its moves");
  commands.clear();choose("pick-0");
  Check(TrainingNavigation().Screen()=="reply-slots","A pick did not return to the slots");
  Check(saved()["reply"]["slots"][1]["moves"]=="44"&&saved()["reply"]["slots"][1]["on"]==true,"A picked move was not saved");
  Check(runtimePlan.choices.size()==2,"A picked move did not reach the plan");
  Check(!commands.empty()&&commands.back().action==training::Action::DummyPlans,"A picked move was not sent");
  press(MenuInput::Back);
  reach("rev.order");press(MenuInput::Right);
  Check(saved()["reply"]["order"]==1&&runtimePlan.choices.size()==2&&runtimePlan.order==training::Order::InOrder,"In order was not saved and sent");
  press(MenuInput::Left);Check(saved()["reply"]["order"]==0&&runtimePlan.order==training::Order::Random,"Random was not saved and sent");
  // Reply timing steps on past five frames, a delayed reply, saved and sent like the rest.
  {reach("rev.hit.timing");const int before=saved()["reply"]["hit"]["timing"];for(int i=0;i<6;++i)press(MenuInput::Right);
   Check(before+6>5&&saved()["reply"]["hit"]["timing"]==before+6&&runtimePlan.timing==before+6,"A delayed reply timing was not saved and sent");
   for(int i=0;i<6;++i)press(MenuInput::Left);}
  reach("rev.slots");press(MenuInput::Select);choose("slots.1");reach("slot.weight");press(MenuInput::Right);
  Check(saved()["reply"]["slots"][1]["weight"]==2,"A slot's weight was not saved");
  press(MenuInput::Back);reach("slots.1");press(MenuInput::Left);
  Check(saved()["reply"]["slots"][1]["on"]==false&&runtimePlan.choices.size()==1,"Left on a slot did not turn it off");
  // A move with several strengths is one row with them as chips: Right lights the next, Select takes the lit one.
  choose("slots.2");reach("pick-11");
  Check([&]{frame();for(const auto& row:replyRows)if(row.id=="pick-11")return row.segments.size()==6&&row.value=="LP";return false;}(),"A move's strengths were not chips on its row");
  press(MenuInput::Right);Check(value("pick-11")=="MP","Right did not light the next strength");
  press(MenuInput::Select);
  Check(TrainingNavigation().Screen()=="reply-slots"&&saved()["reply"]["slots"][2]["moves"]=="cl.MP","Select did not put the lit strength in the slot");
  // Empty all slots is the tab's last row. It asks first; once confirmed every slot is empty.
  press(MenuInput::Back);frame();
  Check(!replyRows.empty()&&replyRows.back().id=="rev.clear-all"&&replyRows.back().enabled,"Empty all slots was not the last reversal row, or was off with moves in two slots");
  commands.clear();reach("rev.clear-all");press(MenuInput::Select);
  Check(TrainingNavigation().Confirming()&&commands.empty(),"Empty all slots did not ask before acting");
  press(MenuInput::Right);press(MenuInput::Select);
  Check(TrainingNavigation().Screen()=="reply"&&!TrainingNavigation().Confirming(),"Confirmed Empty all slots left the Reversal tab");
  Check(saved()["reply"]["slots"][0].value("moves",std::string()).empty()&&saved()["reply"]["slots"][1].value("moves",std::string()).empty()&&
   saved()["reply"]["slots"][2].value("moves",std::string()).empty(),"Empty all slots left a move in a slot");
  frame();
  Check([&]{for(const auto& row:replyRows)if(row.id=="rev.clear-all")return !row.enabled;return false;}(),"Empty all slots stayed enabled with no moves in any slot");
  SetMenuEntriesProbe({});
 }
 // A position is told saved or reset only once the game has done it: a
 // refusal or a failed save after the queue took it never reads as success.
 tabTo("basic");choose("basic.shortcuts");
 // View on the pad turns nothing while the layout gives View an attack, and says where that is set.
 {
  std::vector<MenuEntry> toolRows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){toolRows=shown;});
  const auto padBack=[&]{for(const auto& row:toolRows)if(row.id=="sc.pad")return row;return MenuEntry{};};
  frame();Check(padBack().enabled&&padBack().detail==loc::T("training.key.pad_back.detail"),"View on the pad was not offered");
  input::TrainingButtons attacked;attacked.viewFights=true;SetTrainingPadButtons(attacked);frame();
  Check(!padBack().enabled&&padBack().detail.find(loc::Tf("button_layout.view_fight",TrainingPadNames().view))!=std::string::npos,
   "View on the pad stayed on while the layout gives View an attack");
  SetTrainingPadButtons({});SetMenuEntriesProbe({});
  press(MenuInput::Back);
 }
 const auto told=[&](const char* key,bool wantFailed){bool f=false;const auto text=TrainingNotice(f);return text==loc::T(key)&&f==wantFailed;};
 commands.clear();choose("basic.save-pos");
 Check(commands.size()==1&&commands.back().action==training::Action::Save&&commands.back().requestId!=0,"Save position was not sent as a tracked command");
 const auto save=commands.back().requestId;frame();
 Check(!told("training.position.saved",false),"Position read as saved before the game saved it");
 v.acks.Note(save,false);frame();
 Check(told("training.command_rejected",true),"A failed save did not say so");
 choose("basic.save-pos");v.acks.Note(commands.back().requestId,true);frame();
 Check(told("training.position.saved",false),"A save the game made was not told");
 // Ten minutes on, a device reset restarts ImGui's clock just after a notice: it still fades 3 seconds after it was told.
 io.DeltaTime=600;ImGui::NewFrame();DrawTrainingFlyout(v,submit,here);ImGui::Render();
 choose("basic.save-pos");v.acks.Note(commands.back().requestId,true);frame();
 ImGui::GetCurrentContext()->Time=0;frame();
 Check(told("training.position.saved",false),"The interface clock restarting ended a training notice early");
 io.DeltaTime=3.5f;ImGui::NewFrame();DrawTrainingFlyout(v,submit,here);ImGui::Render();
 Check(!told("training.position.saved",false),"A training notice outlived its 3 seconds across an interface clock restart");
 choose("basic.reset-pos");Check(commands.back().action==training::Action::Restore&&commands.back().requestId!=0,"Reset position was not sent as a tracked command");
 v.acks.Note(commands.back().requestId,false);frame();
 Check(told("training.command_rejected",true),"A refused reset read as done");
 // The keys' result is read with the controls closed, and a tracked command
 // after it in the same game frame does not hide it.
 choose("basic.reset-pos");const auto reset=commands.back().requestId;v.acks.Note(reset,true);v.acks.Note(reset+100,false);
 ImGui::NewFrame();TrainingHotkeys(v,submit);ImGui::Render();
 Check(told("training.position.reset_done",false),"A reset the game made was not told by the hotkeys");
 // The latest attempt owns the notice: a new request clears the last result,
 // and a refused one is not replaced by an older request's success.
 choose("basic.save-pos");const auto older=commands.back().requestId;frame();
 Check(!told("training.position.reset_done",false),"A queued save still showed the previous result");
 queueOpen=false;choose("basic.save-pos");queueOpen=true;
 Check(commands.back().requestId==older&&told("training.command_rejected",true),"A save the queue refused did not say so");
 v.acks.Note(older,true);frame();
 Check(told("training.command_rejected",true),"An older save's success replaced a newer refusal");
 // The pad's save then reset, taken in one batch with no position saved yet:
 // both go to the session in order, which decides the reset once the save
 // before it has run; nothing turns the reset down here first.
 {
  const bool hadCheckpoint=v.checkpoint;v.checkpoint=false;commands.clear();
  input::TrainingPadEvent save,reset;save.kind=input::TrainingPadEvent::Kind::Save;reset.kind=input::TrainingPadEvent::Kind::Reset;
  save.generation=reset.generation=v.generation;save.place[0]=120;save.place[1]=420;
  input::TrainingControls shut;
  ImGui::NewFrame();ApplyTrainingPadEvent(v,submit,shut,save,false);ApplyTrainingPadEvent(v,submit,shut,reset,false);ImGui::Render();
  Check(commands.size()==3&&commands[0].action==training::Action::Place&&commands[1].action==training::Action::Save&&
   commands[2].action==training::Action::Restore&&commands[2].requestId!=0,"A reset after a save in the same batch was turned down before the session saw it");
  // The session then refuses the reset only when the save before it failed.
  v.acks.Note(commands[2].requestId,false);frame();
  Check(told("training.command_rejected",true),"A refused reset read as done");
  v.checkpoint=hadCheckpoint;
 }
 // With View on the pad turned off, the game thread reads Back as the
 // fight's (TrainingPadBackOn, gamepads::BackFights), so View posts no
 // save or reset; the Reset and Save buttons the player bound still act.
 {
  choose("basic.shortcuts");reach("sc.pad");press(MenuInput::Right);Check(TrainingPadBackOn(),"View on the pad on did not reach the game thread");
  press(MenuInput::Left);commands.clear();
  Check(!TrainingPadBackOn(),"View on the pad off did not reach the game thread");
  input::TrainingPadEvent save,reset;save.kind=input::TrainingPadEvent::Kind::Save;reset.kind=input::TrainingPadEvent::Kind::Reset;
  save.generation=reset.generation=v.generation;input::TrainingControls shut;
  ImGui::NewFrame();ApplyTrainingPadEvent(v,submit,shut,save,false);ApplyTrainingPadEvent(v,submit,shut,reset,false);ImGui::Render();
  Check(commands.size()==3&&commands[1].action==training::Action::Save&&commands[2].action==training::Action::Restore,
   "A bound Save or Reset button did nothing with View on the pad off");
  reach("sc.pad");press(MenuInput::Right);
  Check(TrainingPadBackOn(),"View on the pad back on did not reach the game thread");
  press(MenuInput::Back);
 }
 // The pad's chord on standby is Record, for its own battle.
 {
  commands.clear();const auto mode=v.mode;v.mode=training::Mode::Standby;input::TrainingControls shut;
  input::TrainingPadEvent record;record.kind=input::TrainingPadEvent::Kind::Record;record.generation=v.generation;
  ImGui::NewFrame();ApplyTrainingPadEvent(v,submit,shut,record,false);ImGui::Render();v.mode=mode;
  Check(commands.size()==1&&commands[0].action==training::Action::Record&&commands[0].generation==v.generation,"The pad's chord on standby did not send Record");
 }
 // A Record or Play queued just before a room's call does nothing once it is
 // applied under the call, as F7 and F8 do nothing there; without the call the
 // same Record goes to the session, which decides about overwriting (training_session_test).
 {
  commands.clear();const auto length=v.lengths[v.selected];v.lengths[v.selected]=60;input::TrainingControls shut;
  input::TrainingPadEvent record;record.kind=input::TrainingPadEvent::Kind::Record;record.generation=v.generation;
  input::TrainingPadEvent play=record;play.kind=input::TrainingPadEvent::Kind::Play;
  ImGui::NewFrame();ApplyTrainingPadEvent(v,submit,shut,record,true);ApplyTrainingPadEvent(v,submit,shut,play,true);ImGui::Render();
  Check(commands.empty()&&!shut.Open(),"A Record or Play queued before the call acted under it");
  ImGui::NewFrame();ApplyTrainingPadEvent(v,submit,shut,record,false);ImGui::Render();
  Check(commands.size()==1&&commands[0].action==training::Action::Record&&!shut.Open(),"Record without the call did not go to the session, which decides about overwriting");
  // The session's ask opens the recordings under the owner the press went
  // down with: at once it does; once that focus period or pad owner has
  // gone, it opens nothing, and an ask is taken once.
  input::TrainingControls::Token asked;
  v.overwriteAsk=commands[0].requestId;
  Check(TakeOverwriteAsk(v,asked)&&!TakeOverwriteAsk(v,asked)&&OpenTrainingRecordings(shut,asked)&&shut.Open(),"The session's ask did not open the recordings once under its press's owner");
  shut.Close();commands.clear();
  ImGui::NewFrame();ApplyTrainingPadEvent(v,submit,shut,record,false);ImGui::Render();
  shut.LoseFocus();shut.GainFocus();v.overwriteAsk=commands[0].requestId;
  Check(TakeOverwriteAsk(v,asked)&&!OpenTrainingRecordings(shut,asked)&&!shut.Open(),"An ask for a press from an ended focus period opened the recordings");
  commands.clear();
  record.epoch=shut.Epoch();ImGui::NewFrame();ApplyTrainingPadEvent(v,submit,shut,record,false);ImGui::Render();
  shut.Invalidate();v.overwriteAsk=commands[0].requestId;
  Check(TakeOverwriteAsk(v,asked)&&!OpenTrainingRecordings(shut,asked)&&!shut.Open(),"An ask for a press under a pad owner that has gone opened the recordings");
  v.overwriteAsk=0;
  v.lengths[v.selected]=length;
 }
 for(const char* name:{"First","Second"})std::filesystem::remove(folder/"recordings"/(std::string(name)+".json"));
 std::filesystem::remove(folder/"recordings");std::filesystem::remove(folder/"training.json");std::filesystem::remove(folder);
}
