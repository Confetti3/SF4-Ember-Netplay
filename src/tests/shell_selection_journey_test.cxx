#include "shell_journey_support.hxx"
#include "shell_additional_journeys.hxx"
#include "../platform/Speech.hxx"
#include <algorithm>
#include <iterator>
// V2: the right mouse button is Back, and closes an open value panel first.
void RightClickBack(){
 using namespace sf4e;
 Harness h;h.Frame();
 auto& io=ImGui::GetIO();
 const auto rightClick=[&]{io.AddMouseButtonEvent(1,true);h.Frame();io.AddMouseButtonEvent(1,false);h.Frame();h.Frame();};
 h.Screen("replays");rightClick();
 Check(h.shell.Navigation().Screen()=="home","A right click in V2 did not go back");
}
// V2: Right on Home's list reaches the player card beside it, Left goes back.
void HomeCardRight(){
 using namespace sf4e;
 Harness h;h.Frame();
 h.Screen("home");h.FocusOn("settings");h.Press(MenuInput::Right);
 Check(h.shell.Navigation().Focus()=="card","Right on Home did not reach the player card");
 h.Press(MenuInput::Left);
 Check(h.shell.Navigation().Focus()=="online","Left on the player card did not go back to the top of the list");
}
// V2: a member's actions open at their row; Kick still asks first, on the member's page.
void MemberPopout(){
 using namespace sf4e;
 Harness h;h.Frame();
 JoinedRoom(h,10);h.view.session.generation.room=1;h.view.session.control=netplay::Health::Healthy;h.view.room.host=1;h.view.room.capacity=8;
 for(room::MemberId id:{1,2}){room::Member m;m.id=id;m.name=id==1?"Local":"Other";h.view.room.members.push_back(m);}
 h.Screen("room");h.FocusOn("table-0");
 // Right on an open table lights its seats first, then goes on to the first member; Down steps to the second.
 for(int i=0;i<5&&h.shell.Navigation().Focus()=="table-0";++i)h.Press(MenuInput::Right);
 Check(h.shell.Navigation().Focus()=="member-1","Right off the tables did not reach the first member");h.Press(MenuInput::Down);
 Check(h.shell.Navigation().Focus()=="member-2","The pad did not reach the second member from the tables");h.Press(MenuInput::Select);
 Check(h.shell.Navigation().Choosing()&&h.shell.Navigation().Screen()=="room","A member's Select did not open their actions in place");
 for(int i=0;i<3;++i)h.Press(MenuInput::Down);
 h.Press(MenuInput::Select);h.Frame(0,2);
 Check(h.shell.Navigation().Screen()=="room-member"&&h.shell.Navigation().Confirming(),"Kick from the popout did not ask first");
}
// The Members panel's Hide folds it to its heading and saves it, in the room's
// own request (CopyRoomSettings); Show on that heading unfolds it again, and More… can too.
void RoomPartsHide(){
 using namespace sf4e;
 Harness h;h.Frame();
 JoinedRoom(h,10);h.view.session.generation.room=1;h.view.session.control=netplay::Health::Healthy;h.view.room.host=1;h.view.room.capacity=8;
 for(room::MemberId id:{1,2}){room::Member m;m.id=id;m.name=id==1?"Local":"Other";h.view.room.members.push_back(m);}
 h.Screen("room");h.Choose("room-hide-members");h.Wait(1);h.Frame();
 const auto* saved=Last<commands::RoomSettings>(h.actions);
 Check(saved&&!saved->preferences.roomShowMembers&&saved->preferences.roomShowChat,"Hide on the Members panel did not save it hidden");
 h.view.preferences=saved->preferences;h.Frame();
 bool gone=false;try{h.FocusOn("member-2");}catch(const std::runtime_error&){gone=true;}
 Check(gone,"A hidden Members panel's rows are still on the board");
 h.Choose("room-show-members");h.Wait(1);h.Frame();
 const auto* shown=Last<commands::RoomSettings>(h.actions);
 Check(shown&&shown->preferences.roomShowMembers,"Show on the folded Members panel did not unfold it");
 h.view.preferences=shown->preferences;
 h.Frame();
 h.Choose("room-hide-members");h.Wait(1);h.Frame();
 h.Choose("room-more");
 Check(h.shell.Navigation().Choosing(),"More… did not open");
}
// A keyboard player reaches everything a pad does: F, T and C are X, Y and
// View, Escape always goes back, and Delete leaves the seat that B leaves.
void KeyboardJourneys(){
 using namespace sf4e;
 Harness h;h.Frame();
 auto& io=ImGui::GetIO();
 const auto key=[&](ImGuiKey k){h.Frame();io.AddKeyEvent(k,true);h.Frame();io.AddKeyEvent(k,false);h.Frame();};
 SetMenuGlyphs(input::PadKeyboard,0,0);
 JoinedRoom(h,10);h.view.session.generation.room=1;h.view.session.control=netplay::Health::Healthy;
 h.view.room.host=1;h.view.room.name="Keys";h.view.room.revision=3;
 for(auto& table:h.view.room.tables)table.revision=7;
 room::Member local;local.id=1;local.name="Local";local.table=0;local.seat=0;h.view.room.members.push_back(local);
 h.view.room.tables[0].p1=1;
 h.Screen("room");h.FocusOn("table-0");
 h.Frame();
 Check(KeyboardPrompts(),"A keyboard player does not see keyboard prompts");
 // Escape on your own card goes back to Home and keeps the seat.
 auto before=h.actions.size();key(ImGuiKey_Escape);
 Check(h.shell.Navigation().Screen()=="home"&&h.actions.size()==before,"Escape on your own card left the seat");
 h.Screen("room");h.FocusOn("table-0");
 // Delete there leaves it, like a pad's B.
 key(ImGuiKey_Delete);
 Check(h.actions.size()==before+1&&RoomActionIs(h.actions.back(),room::ActionKind::Unqueue),"Delete on your own card did not leave the seat");
 // Delete anywhere else does nothing.
 before=h.actions.size();h.FocusOn("invite");key(ImGuiKey_Delete);
 Check(h.actions.size()==before&&h.shell.Navigation().Screen()=="room","Delete away from your card did something");
 // T and C open table options and chat, and again return to the board.
 key(ImGuiKey_T);Check(h.shell.Navigation().Screen()=="room-table","T did not open the table options");
 key(ImGuiKey_T);Check(h.shell.Navigation().Screen()=="room","T again did not return to the board");
 key(ImGuiKey_C);Check(h.shell.Navigation().Screen()=="room-chat","C did not open chat");
 // The message box has the keyboard from the start, so F, T, C and Backspace
 // are text and neither open anything nor cancel the draft; Escape goes back.
 h.Frame(0,4);io.AddInputCharactersUTF8("fct");h.Frame();key(ImGuiKey_F);key(ImGuiKey_T);key(ImGuiKey_Backspace);key(ImGuiKey_Space);
 Check(h.shell.Navigation().Screen()=="room-chat","Typing in chat pressed a menu key");
 key(ImGuiKey_Escape);Check(h.shell.Navigation().Screen()=="room","Escape did not return to the board");
 // F opens fighter select's board at the current fighter; Right and Enter
 // pick the next one there, the change it was opened for, so the room comes
 // back; Back from the board returns to the room too.
 FighterSelector selector;selection::Pick pick;pick.fighter=4;pick.edition=14;
 h.selection=[&]{selector.Draw(pick,false,nullptr,{},nullptr,true);};h.view.canEditSelection=true;
 key(ImGuiKey_F);
 Check(h.shell.Navigation().Screen()=="selection"&&selector.Navigation().Screen()=="home"&&selector.Navigation().Focus()=="fighter-4",
  "F did not open the board at the current fighter");
 key(ImGuiKey_RightArrow);key(ImGuiKey_Enter);
 Check(pick.fighter==DisplayedAfter(4)&&h.shell.Navigation().Screen()=="room","Picking a fighter from the room did not return to it");
 key(ImGuiKey_F);Check(h.shell.Navigation().Screen()=="selection","F did not open the board again");
 key(ImGuiKey_Backspace);
 // An Arcade room that keeps its winner on their fighter: the grid picks nothing.
 h.selection=[&]{selector.Draw(pick,false,nullptr,{},nullptr,true,{},nullptr,nullptr,true);};
 const int kept=pick.fighter;key(ImGuiKey_F);key(ImGuiKey_RightArrow);key(ImGuiKey_Enter);
 Check(pick.fighter==kept&&h.shell.Navigation().Screen()=="selection","A winner who keeps their fighter could pick another");
 key(ImGuiKey_Backspace);
 h.selection=[&]{selector.Draw(pick,false,nullptr,{},nullptr,true);};
 Check(h.shell.Navigation().Screen()=="room","Back from the board did not return to the room");
 // Select on the table page's Ultra or Appearance opens its cards at once, on
 // the one in use; Back returns to the table page unchanged, and a pick saves
 // and returns.
 selection::Availability available;available.ready=true;available.costumes=3;available.colors[0]=available.colors[1]=5;available.personalActions=1;
 h.selection=[&]{selector.Draw(pick,false,nullptr,[&](int){return available;},nullptr,true);};
 pick.ultra=0;h.view.ultraSteps=true;h.view.ultraName="Ultra I";key(ImGuiKey_T);h.FocusOn("ultra");key(ImGuiKey_Enter);
 Check(h.shell.Navigation().Screen()=="selection"&&selector.Navigation().Screen()=="ultras"&&selector.Navigation().Focus()=="ultra-0",
  "Select on the table's Ultra did not open the Ultra cards on the Ultra in use");
 key(ImGuiKey_RightArrow);key(ImGuiKey_Backspace);
 Check(h.shell.Navigation().Screen()=="room-table"&&pick.ultra==0,"Back from the Ultra cards did not return to the table page unchanged");
 h.FocusOn("ultra");key(ImGuiKey_Enter);key(ImGuiKey_RightArrow);
 Check(selector.Navigation().Focus()=="ultra-1","Right on the Ultra cards did not move to Ultra II");
 key(ImGuiKey_Enter);
 Check(pick.ultra==1&&h.shell.Navigation().Screen()=="room-table","Picking an Ultra card did not save it and return to the table page");
 // A card's input is in words that face neither way, each beside its symbols;
 // Ultra Double's is both Ultras', each its own, and an Ultra the edition lacks has none.
 const auto words=[](int fighter,int ultra,int edition){
  std::vector<std::string> out;for(const auto& command:UltraInputs(fighter,ultra,edition))out.push_back(command.words);return out;};
 const auto doubled=UltraInputs(0,2,14);
 Check(words(0,0,14)==std::vector<std::string>{"QCF x2 + PPP"}&&
  words(0,2,14)==std::vector<std::string>{"QCF x2 + PPP","QCF x2 + KKK"}&&doubled[0].ultra==0&&doubled[1].ultra==1&&
  std::string(doubled[1].symbols)=="236 236 + KKK"&&
  words(43,1,14)==std::vector<std::string>{"Charge B, F, B, F + KKK (Ground)","Charge DB, DF, DB, UF + KKK (Anti-air)"}&&
  UltraInputs(0,2,2).empty()&&UltraInputs(0,1,13).empty(),"An Ultra's inputs are wrong");
 h.view.appearanceName="Original / Color 1";h.FocusOn("appearance");key(ImGuiKey_Enter);
 Check(h.shell.Navigation().Screen()=="selection"&&selector.Navigation().Screen()=="costumes"&&selector.Navigation().Focus()=="costume-0",
  "Select on the table's Appearance did not open the costume grid on the worn costume");
 key(ImGuiKey_Backspace);
 Check(h.shell.Navigation().Screen()=="room-table"&&pick.costume==0&&pick.color==0,"Back from the costume grid did not return to the table page unchanged");
 // The grids move by where their cards are: Right is the next costume, and
 // its colours open on the colour worn where it has it. A colour saves both
 // and returns to the table page.
 h.FocusOn("appearance");key(ImGuiKey_Enter);key(ImGuiKey_RightArrow);
 Check(selector.Navigation().Focus()=="costume-1","Right on the costume grid did not move to the next costume");
 key(ImGuiKey_Enter);
 Check(selector.Navigation().Screen()=="colors"&&selector.Navigation().Focus()=="color-0"&&pick.costume==0,
  "A costume did not open its colours on the worn colour, or was saved before its colour");
 key(ImGuiKey_RightArrow);key(ImGuiKey_Enter);
 Check(pick.costume==1&&pick.color==2&&h.shell.Navigation().Screen()=="room-table","Picking a colour did not save the costume and colour and return");
 // The rest of the pick is on the table page too: Additional options opens its
 // page (personal action, win quote and the others), and Back returns.
 h.FocusOn("fighter-options");key(ImGuiKey_Enter);
 Check(h.shell.Navigation().Screen()=="selection"&&selector.Navigation().Screen()=="options",
  "Select on the table's Additional options did not open the options page");
 key(ImGuiKey_Backspace);Check(h.shell.Navigation().Screen()=="room-table","Back from the options page did not return to the table page");
 // P1 opens the stage cards at the saved stage, and a pick returns to the table page.
 int stage=0;h.view.localSlot=0;h.view.stageName="Random";
 h.selection=[&]{selector.Draw(pick,false,nullptr,[&](int){return available;},&stage,true);};
 // Stage shows its value but steps nothing in place: Left and Right stay here.
 h.FocusOn("stage");key(ImGuiKey_RightArrow);key(ImGuiKey_LeftArrow);
 Check(h.shell.Navigation().Screen()=="room-table"&&stage==0,"Left or Right on the table's Stage left the table page");
 key(ImGuiKey_Enter);
 Check(h.shell.Navigation().Screen()=="selection"&&selector.Navigation().Screen()=="stage",
  "Select on the table's Stage did not open the stage cards");
 key(ImGuiKey_RightArrow);key(ImGuiKey_Enter);
 Check(stage!=0&&h.shell.Navigation().Screen()=="room-table","Picking a stage did not return to the table page");
 key(ImGuiKey_Escape);
 // A pad press puts the pad's prompts back; a key brings the keys again.
 SetMenuGlyphs(input::PadXInput,input::xinput::A,input::xinput::B);
 h.Press(MenuInput::Down);Check(!KeyboardPrompts(),"A pad press left keyboard prompts up");
 key(ImGuiKey_UpArrow);Check(KeyboardPrompts(),"A key press kept the pad's prompts");
 // Typing in a text field counts too, though its keys press no menu bit.
 h.Press(MenuInput::Down);Check(!KeyboardPrompts(),"A pad press left keyboard prompts up");
 h.Screen("room-chat");h.Frame(0,4);
 io.AddInputCharactersUTF8("x");h.Frame();h.Frame();
 Check(KeyboardPrompts(),"Typing with a pad assigned kept the pad's prompts");
 key(ImGuiKey_Escape);
 h.selection=[]{};
}
void PresentationJourneys(){
 Check(MenuScreenLabel("room-members")=="Members"&&MenuScreenLabel("player")=="Player & controller","Internal screen keys leaked into Back labels");
 auto text=TextRow("name","Name","Player",31);auto value=Value("delay","Delay","2","Frames");
 auto confirm=ConfirmRow("leave","Leave room","Disconnect");
 Check(std::strcmp(MenuPrimaryHint(&text),"Edit")==0&&MenuPrimaryHint(&value)==nullptr&&std::strcmp(MenuPrimaryHint(&confirm),"Review")==0,"Contextual legend does not match action");
 text.enabled=false;Check(MenuPrimaryHint(&text)==nullptr,"Disabled field advertises submission");
 Harness h;std::string status;SetMenuStatusProbe([&](const char* text,Tone){status=text;});
 h.view.preferences.backgroundPlay=true;h.Frame(); // Off by default; the click below must change a saved value.
 h.Screen("player");h.FocusOn("background-play");ImVec2 leftArrow,otherRow;
 SetMenuCardProbe([&](const char* id,ImVec2 min,ImVec2 max){
  if(std::strcmp(id,"background-play")==0)leftArrow=ImVec2(min.x+(max.x-min.x)*.75f,(min.y+max.y)*.5f);
  if(std::strcmp(id,"button-prompts")==0)otherRow=ImVec2((min.x+max.x)*.5f,(min.y+max.y)*.5f);
 });h.Frame();SetMenuCardProbe({});
 auto& io=ImGui::GetIO();io.AddMousePosEvent(otherRow.x,otherRow.y);h.Frame();
 Check(h.shell.Navigation().Focus()=="background-play","Mouse hover stole controller focus");
 io.AddMousePosEvent(leftArrow.x,leftArrow.y);h.Frame();io.AddMouseButtonEvent(0,true);h.Frame();
 io.AddMouseButtonEvent(0,false);h.Frame(0,40);
 Check(!h.actions.empty()&&Is<commands::SavePreferences>(h.actions.back(),[](const commands::SavePreferences& s){return !s.preferences.backgroundPlay;}),"Visible value arrows did not adjust on click");
 Check(status=="Saving...","Queued settings falsely reported Saved before acknowledgement");
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();Check(status=="Saved","Acknowledged settings did not report Saved");h.Press(MenuInput::Up);
 Check(h.shell.Navigation().Focus()=="faster-display","Controller did not move to the row before the mouse-selected row");
 // Gameplay defaults stop at one frame: Left from a chosen 1 goes to Auto, keeping 1.
 h.view.preferences.inputDelay=1;h.view.preferences.autoInputDelay=false;h.Screen("tab-gameplay/defaults");h.FocusOn("delay");const auto delaySaves=h.actions.size();
 h.Press(MenuInput::Left);h.Frame(0,40);
 Check(h.actions.size()>delaySaves&&Is<commands::SavePreferences>(h.actions.back(),[](const commands::SavePreferences& s){return s.preferences.autoInputDelay&&s.preferences.inputDelay==1;}),
  "Left from one frame did not choose Auto");
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();
 // The opponent's delay row: Right from Safe saves the floor, and Select goes back to Safe.
 h.FocusOn("opponent-delay");h.Press(MenuInput::Right);h.Frame(0,40);
 Check(Is<commands::SavePreferences>(h.actions.back(),[](const commands::SavePreferences& s){return s.preferences.opponentDelay==sf4e::MinimumInputDelay;}),"Right from Safe did not save the floor for the opponent");
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();h.Press(MenuInput::Select);h.Frame(0,40);
 Check(Is<commands::SavePreferences>(h.actions.back(),[](const commands::SavePreferences& s){return s.preferences.opponentDelay==sf4e::SafeOpponentDelayChoice;}),"Select did not save Safe for the opponent");
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();
 // Turning Lower input lag on raises a held delay of one frame to two, for the
 // own row and a chosen opponent's row.
 h.view.preferences.inputDelay=1;h.view.preferences.opponentDelay=1;h.view.preferences.lowerInputLag=false;h.Screen("tab-controls/advanced");h.FocusOn("lower-input-lag");
 h.Press(MenuInput::Right);h.Frame(0,40);
 Check(Is<commands::SavePreferences>(h.actions.back(),[](const commands::SavePreferences& s){return s.preferences.lowerInputLag&&s.preferences.inputDelay==2&&s.preferences.opponentDelay==2;}),
  "Lower input lag on did not raise a delay of one frame to two");
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.view.preferences.lowerInputLag=false;h.Frame();
 h.Screen("profile");h.Choose("main-character");h.Press(MenuInput::Right);h.Press(MenuInput::Select);h.Frame(0,40);
 h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame(0,3);Check(status.find("Profile portrait saved:")==0,"Profile success notice missing");
 h.Frame(0,200);Check(status=="Saved","Success notice did not expire");SetMenuStatusProbe({});
 GameMenu recovery;recovery.navigation=RecoveryNavigation(true);sf4e::platform::ServiceSnapshot state;
 state.update.ok=state.update.updateAvailable=true;state.update.expectedSha256=std::string(64,'a');state.update.latestVersion="v9.9.9";
 std::vector<MenuEntry> updateRows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){updateRows=r;});
 const auto frame=[&](unsigned held=0){SetMenuInput({held,0});ImGui::NewFrame();const auto choice=DrawRecoveryMenu(recovery,state,"",true);ImGui::Render();return choice;};
 frame();frame();
 // A found update is the first row, named by its version, so Select installs it.
 Check(!updateRows.empty()&&updateRows[0].id=="install"&&updateRows[0].value=="v9.9.9"&&recovery.navigation.Focus()=="install",
  "The updater did not offer the found update first");
 frame(MenuInput::Select);frame();
 Check(recovery.navigation.Confirming()&&!recovery.navigation.ConfirmSelected(),"Recovery install not defaulting to Cancel");
 Check(frame(MenuInput::Select)==RecoveryChoice::None,"Recovery default confirmation installed an update");frame();
 state.pending=true;state.stageDone=100;state.stageTotal=200;frame();
 for(int i=0;i<10&&recovery.navigation.Focus()!="cancel";++i){frame(MenuInput::Down);frame();}
 Check(frame(MenuInput::Select)==RecoveryChoice::Cancel,"Recovery cancellation not reachable");
 // An update found while the window is open takes the highlight once; after
 // that the player's own movement stands, until a newer version is found.
 GameMenu found;found.navigation=RecoveryNavigation(true);sf4e::platform::ServiceSnapshot checking;checking.pending=true;std::string offered;
 const auto show=[&](unsigned held=0){OfferFoundUpdate(found,checking,offered);SetMenuInput({held,0});ImGui::NewFrame();DrawRecoveryMenu(found,checking,"",true);ImGui::Render();};
 show();show();Check(found.navigation.Focus()=="check","The updater did not start on its check");
 checking.pending=false;checking.update.ok=checking.update.updateAvailable=true;checking.update.expectedSha256=std::string(64,'a');checking.update.latestVersion="v9.9.9";
 show();show();Check(found.navigation.Focus()=="install","A newly found update did not take the highlight");
 show(MenuInput::Down);show();Check(found.navigation.Focus()=="check","Moving off the found update did not work");
 show();show();Check(found.navigation.Focus()=="check","The found update took the highlight back after the player moved");
 checking.update.latestVersion="v9.9.10";show();show();Check(found.navigation.Focus()=="install","A newer update did not take the highlight");
 // The channel row: Left and Right pick without saving; Select asks first,
 // with Cancel highlighted, and only a confirmed pick is answered as Channel.
 GameMenu channels;channels.navigation=RecoveryNavigation(true);channels.navigation.Prefer("channel");
 sf4e::platform::ServiceSnapshot saved;saved.channel=sf4e::launcher::UpdateChannel::Beta;ChannelPick pick;
 const auto pickFrame=[&](unsigned held=0){SetMenuInput({held,0});ImGui::NewFrame();const auto choice=DrawRecoveryMenu(channels,saved,"",true,Tone::Error,false,true,&pick);ImGui::Render();return choice;};
 const auto press=[&](unsigned held){const auto choice=pickFrame(held);pickFrame();return choice;};
 const auto channelRow=[&]()->const MenuEntry*{for(const auto& e:updateRows)if(e.id=="channel")return &e;return nullptr;};
 pickFrame();pickFrame();Check(channels.navigation.Focus()=="channel","The channel row did not take the highlight");
 Check(channelRow()&&channelRow()->adjustable&&MenuSelectOpens(*channelRow())==SelectOpens::Nothing,"The saved channel's row offered Select");
 press(MenuInput::Left);
 Check(pick.Shown(saved.channel)==sf4e::launcher::UpdateChannel::Stable&&saved.channel==sf4e::launcher::UpdateChannel::Beta,
  "Left from Beta did not pick Stable, or passed through Nightly");
 Check(channelRow()&&channelRow()->value==sf4e::loc::T("updates.channel.stable")&&
  channelRow()->detail.find(sf4e::loc::Tf("updates.channel.going_back",sf4e::loc::T("updates.channel.prerelease"),sf4e::loc::T("updates.channel.stable")))!=std::string::npos,
  "Picking Stable from Beta did not say what going back means");
 press(MenuInput::Select);
 Check(channels.navigation.Confirming()&&!channels.navigation.ConfirmSelected(),"The channel switch did not ask first, on Cancel");
 Check(press(MenuInput::Select)==RecoveryChoice::None&&!channels.navigation.Confirming(),"Cancel switched the channel");
 Check(pick.Shown(saved.channel)==sf4e::launcher::UpdateChannel::Stable,"Cancel dropped the pick");
 press(MenuInput::Right);press(MenuInput::Right);
 Check(pick.Shown(saved.channel)==sf4e::launcher::UpdateChannel::Nightly,"Right did not reach Nightly");
 Check(channelRow()->detail.find(sf4e::loc::T("updates.channel.nightly_detail"))!=std::string::npos,"The Nightly pick did not show its warning");
 press(MenuInput::Right);Check(pick.Shown(saved.channel)==sf4e::launcher::UpdateChannel::Nightly,"Right went past Nightly");
 press(MenuInput::Select);press(MenuInput::Right);
 Check(channels.navigation.Confirming()&&channels.navigation.ConfirmSelected(),"Right did not move to the confirm button");
 Check(press(MenuInput::Select)==RecoveryChoice::Channel&&pick.picked&&*pick.picked==sf4e::launcher::UpdateChannel::Nightly,
  "The confirmed pick was not answered as Channel");
 SetMenuEntriesProbe({});
}
// The board's Costume, Color and Ultra rows: Left and Right step and save,
// Select opens a row's values in a panel, and a locked pick steps nothing.
void AppearanceGalleries(){
 using namespace sf4e;Harness h;FighterSelector selector;selection::Pick pick;
 // Three costumes, each with colors 1 and 3 only.
 selection::Availability available;available.ready=true;available.costumes=7;available.colors[0]=available.colors[1]=available.colors[2]=5;available.personalActions=1;
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
 auto frame=[&](unsigned buttons=0,bool editable=true,bool editions=false){SetMenuInput({buttons,0});ImGui::NewFrame();
  ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);ImGui::Begin("Board test");const bool changed=selector.Draw(pick,editions,nullptr,[&](int){return available;},nullptr,editable);ImGui::End();ImGui::Render();return changed;};
 auto press=[&](unsigned buttons,bool editable=true,bool editions=false){frame(0,editable,editions);const bool changed=frame(buttons,editable,editions);frame(0,editable,editions);return changed;};
 auto row=[&](const char* id){const auto it=std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& e){return e.id==id;});
  if(it==rows.end())throw std::runtime_error(std::string("The board has no row ")+id);return *it;};
 auto focus=[&](const char* id,bool editable=true,bool editions=false){frame(0,editable,editions);selector.Navigation().Focus(id,rows);frame(0,editable,editions);};
 frame();frame();
 Check(selector.Navigation().Screen()=="home","Fighter select did not open on its board");
 // The board is the grid alone, so speech has one place to read: Down keeps
 // the column, and Right from the right edge stays on the grid.
 const auto cell=[](int i){return "fighter-"+std::to_string(selection::RosterDisplayOrder[i]);};
 focus(cell(1).c_str());press(MenuInput::Down);
 Check(selector.Navigation().Focus()==cell(9),"Down on the grid left its column");
 Check(std::none_of(rows.begin(),rows.end(),[](const MenuEntry& e){return e.id=="costume"||e.id=="ready";}),"The board still has rows beside the grid");
 for(int i=7;i<selection::FighterCount;i+=8){
  focus(cell(i).c_str());press(MenuInput::Right);
  Check(selector.Navigation().Focus()==cell(i),"Right from the grid's right edge left the grid");
 }
 // Select on a fighter opens their own page, one list; Back returns to the grid.
 focus("fighter-0");press(MenuInput::Select);
 Check(selector.Navigation().Screen()=="look"&&row("costume").id=="costume"&&row("ready").id=="ready","Select on a fighter did not open their page");
 press(MenuInput::Back);Check(selector.Navigation().Screen()=="home","Back from a fighter's page did not return to the grid");
 press(MenuInput::Select);Check(selector.Navigation().Screen()=="look","Select on the saved fighter did not open their page");
 pick=selection::Pick{};frame();frame();
 // Costume: Right saves the next one; Select opens every costume, and a pick there saves it.
 focus("costume");Check(pick.costume==0,"Focusing the costume row changed the costume");
 Check(press(MenuInput::Right)&&pick.costume==1&&selector.Navigation().Screen()=="look","Right on the costume row did not save the next costume");
 // Select opens the costume grid on the worn costume; moving there saves
 // nothing, and a costume's colour grid saves the two together.
 press(MenuInput::Select);
 Check(selector.Navigation().Screen()=="costumes"&&selector.Navigation().Focus()=="costume-1","Select on the costume row did not open the grid on the worn costume");
 press(MenuInput::Right);Check(pick.costume==1&&selector.Navigation().Focus()=="costume-2","Moving in the costume grid saved a costume");
 press(MenuInput::Select);Check(selector.Navigation().Screen()=="colors"&&pick.costume==1,"A costume did not open its colours, or was saved before its colour");
 press(MenuInput::Select);
 Check(pick.costume==2&&selector.Navigation().Screen()=="look","A costume and colour picked in the grids did not save");
 focus("costume");press(MenuInput::Left);Check(pick.costume==1,"Left on the costume row did not step back");
 // Color: the steps skip the colors the game says this costume lacks (bits 0 and 2 only).
 focus("color");Check(press(MenuInput::Right)&&pick.color==2,"The color row ignored native availability gaps");
 press(MenuInput::Left,false);press(MenuInput::Right,false);Check(pick.color==2,"A locked color row saved a step");
 // Missing palette data must not dereference an empty preview list.
 available.colors[1]=0;frame(0,false);frame(0,false);available.colors[1]=5;
 // Ultra: the row steps through the fighter's Ultras; Double is the last.
 pick.ultra=0;focus("ultra");
 Check(press(MenuInput::Right)&&pick.ultra==1&&row("ultra").value==UltraName(pick.fighter,1),"Right on the Ultra row did not save Ultra II");
 Dimps::GameEvents::VsMode::ConfirmedCharaConditions native{};
 selection::ToNative(pick,native);pick=selection::FromNative(native);frame();
 Check(pick.ultra==1&&row("ultra").value==UltraName(pick.fighter,1),"Native selection round trip lost Ultra II");
 press(MenuInput::Right,false);Check(pick.ultra==1,"A locked Ultra row saved a step");
 press(MenuInput::Right);Check(pick.ultra==2&&row("ultra").value==UltraName(pick.fighter,2),"Ultra Double did not save");
 Check(press(MenuInput::Left)&&pick.ultra==1&&selector.Navigation().Screen()=="look","Left on Ultra Combo did not step back to Ultra II");
 Check(!press(MenuInput::Left,false)&&pick.ultra==1,"Locked Ultra Combo row still steps");
 press(MenuInput::Select);Check(selector.Navigation().Screen()=="ultras"&&selector.Navigation().Focus()=="ultra-1","Select on Ultra Combo did not open the Ultra cards on the current Ultra");
 press(MenuInput::Back);press(MenuInput::Back);
 // Picking a fighter opens their page, Ultra row and all: no separate Ultra step.
 focus("fighter-5");press(MenuInput::Select);
 Check(pick.fighter==5&&selector.Navigation().Screen()=="look"&&!selector.Navigation().Choosing(),"Picking a fighter did not open their page");
 // The Ultra row follows the pick as the caller restores it for the new
 // fighter: on a single-Ultra edition it has nothing to step.
 Check(selection::AllowedUltras(0,13).size()==1&&selection::AllowedUltras(5,13).size()==1,"Ryu's and Zangief's SFIV editions should have one Ultra");
 pick.fighter=0;pick.edition=13;pick.ultra=0;frame(0,true,true);frame(0,true,true);
 Check(!row("ultra").enabled,"A single-Ultra fighter's Ultra row still steps");
 press(MenuInput::Back,true,true);focus("fighter-5",true,true);press(MenuInput::Select,true,true);pick.edition=14;frame(0,true,true);
 Check(pick.fighter==5&&row("ultra").enabled,"A fighter saved on the Ultra edition lost its Ultra row");
 press(MenuInput::Back,true,true);focus("fighter-0",true,true);press(MenuInput::Select,true,true);pick.edition=13;frame(0,true,true);
 Check(pick.fighter==0&&!row("ultra").enabled,"A fighter saved on a single-Ultra edition still offers its Ultras");
 SetMenuEntriesProbe({});
}
// What speech says on fighter select: the fighter's name on the grid, then
// on their page the name, each row with its value, and Ready with them.
void SelectorSpeech(){
 using namespace sf4e;Harness h;FighterSelector selector;selection::Pick pick;
 selection::Availability available;available.ready=true;available.costumes=3;available.colors[0]=available.colors[1]=5;available.personalActions=1;
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
 std::string said;SetMenuSpeechProbe([&](const std::vector<std::string>& parts){said+=speech::Line(parts)+" | ";});
 auto frame=[&](unsigned buttons=0){SetMenuInput({buttons,0});ImGui::NewFrame();
  ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);ImGui::Begin("Speech test");selector.Draw(pick,false,nullptr,[&](int){return available;},nullptr,true);ImGui::End();ImGui::Render();};
 auto press=[&](unsigned buttons){said.clear();frame();frame(buttons);frame();frame();};
 const auto heard=[&](const std::string& words){return said.find(words)!=std::string::npos;};
 // The grid opens on the saved fighter; Right is the next in the roster's order.
 const int at=static_cast<int>(std::find(std::begin(selection::RosterDisplayOrder),std::end(selection::RosterDisplayOrder),pick.fighter)-std::begin(selection::RosterDisplayOrder));
 const std::string first=selection::FindFighter(pick.fighter)->name,second=selection::FindFighter(selection::RosterDisplayOrder[at+1])->name;
 frame();frame();
 Check(heard(first),(std::string("Fighter select did not say the fighter it opened on: ")+said).c_str());
 press(MenuInput::Right);
 Check(heard(second)&&!heard(first),(std::string("Moving on the grid did not say the next fighter's name: ")+said).c_str());
 press(MenuInput::Select);
 Check(selector.Navigation().Screen()=="look"&&heard(second)&&heard(loc::T("selection.costume")),(std::string("A fighter's page did not say their name and its first row: ")+said).c_str());
 const auto costume=std::find_if(rows.begin(),rows.end(),[](const MenuEntry& e){return e.id=="costume";});
 Check(costume!=rows.end()&&heard(costume->value),(std::string("The costume row did not say its value: ")+said).c_str());
 press(MenuInput::Down);
 Check(heard(loc::T("selection.color_row"))&&!heard(second+","),(std::string("Down did not say the colour row alone: ")+said).c_str());
 for(int i=0;i<10&&selector.Navigation().Focus()!="ready";++i)press(MenuInput::Down);
 Check(heard(loc::Tf("selection.ready_with",second)),(std::string("Ready did not say who it is ready with: ")+said).c_str());
 press(MenuInput::Back);
 Check(selector.Navigation().Screen()=="home"&&heard(second),(std::string("Back to the grid did not say the fighter: ")+said).c_str());
 SetMenuSpeechProbe({});SetMenuEntriesProbe({});
}
