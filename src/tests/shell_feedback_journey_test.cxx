#include "shell_journey_support.hxx"
#include "shell_additional_journeys.hxx"

// A notice raised while an editor or a confirmation is open must be seen, and
// must give the dialog back with its draft and its Cancel default.
void NoticeOverDialogs() {
 using namespace sf4e;Harness h;h.Frame();
 const auto shown=[&](const char* name){const auto* w=ImGui::FindWindowByName(name);return w&&w->Active&&!w->Hidden&&w->HiddenFramesCannotSkipItems==0;};
 h.Screen("player");h.Choose("name");
 Check(h.shell.Navigation().Editing(),"The name editor did not open");
 h.Frame(0,2);Check(shown("###EditText"),"The editor was not drawn");
 h.shell.Navigation().Draft("Half typed");
 h.view.readyFailure="Your Ready did not go through.";h.view.readyFailureSequence=1;h.Frame(0,3);
 Check(shown("###Notice"),"A notice raised over the editor was never drawn");
 Check(h.shell.Navigation().Editing()&&h.shell.Navigation().Draft()=="Half typed","A notice cost the editor its draft");
 h.Press(MenuInput::Select);h.Frame(0,3);
 Check(!shown("###Notice")&&shown("###EditText")&&h.shell.Navigation().Editing()&&h.shell.Navigation().Draft()=="Half typed",
  "Answering the notice did not give the editor back");
 h.Press(MenuInput::Back);Check(!h.shell.Navigation().Editing(),"Back did not cancel the returned editor");
 // The same over a confirmation, and Use keyboard is one: its answer starts on Cancel.
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
 h.Screen("player");h.Frame();SetMenuEntriesProbe({});
 const auto keyboard=std::find_if(rows.begin(),rows.end(),[](const MenuEntry& e){return e.id=="keyboard";});
 Check(keyboard!=rows.end()&&keyboard->confirm&&keyboard->detail==loc::T("player.use_keyboard_detail"),"Use keyboard is not a confirmation that says what it costs");
 h.Choose("keyboard");
 Check(h.shell.Navigation().Confirming()&&!h.shell.Navigation().ConfirmSelected(),"Use keyboard did not open a question defaulting to Cancel");
 h.Frame(0,2);Check(shown("###ConfirmAction"),"The confirmation was not drawn");
 h.view.readyFailure="Your Ready did not go through again.";h.view.readyFailureSequence=2;h.Frame(0,3);
 Check(shown("###Notice")&&h.shell.Navigation().Confirming(),"A notice raised over the confirmation was never drawn");
 h.Press(MenuInput::Select);h.Frame(0,3);
 Check(!shown("###Notice")&&shown("###ConfirmAction")&&h.shell.Navigation().Confirming()&&!h.shell.Navigation().ConfirmSelected(),
  "Answering the notice did not give the confirmation back on Cancel");
 auto sent=h.actions.size();h.Press(MenuInput::Select);
 Check(h.actions.size()==sent&&!h.shell.Navigation().Confirming(),"Cancel on Use keyboard still switched the device");
 h.Choose("keyboard");h.Press(MenuInput::Right);h.Press(MenuInput::Select);
 Check(h.actions.size()==sent+1&&Is<commands::Input>(h.actions.back(),[](const commands::Input& i){return i.inputAction==input::Action::UseKeyboard;}),"Confirming Use keyboard did not switch the device");
}
// The failed language save speaks on the Interface screen only, and everything
// more urgent outranks it.
void LanguageSaveFailure() {
 using namespace sf4e;Harness h;
 h.shell.SetLanguageSaver([](const std::string&,std::string& diagnostic){diagnostic="Read-only folder";return false;});
 std::string status;Tone tone=Tone::Neutral;
 SetMenuStatusProbe([&](const char* text,Tone t){status=text;tone=t;});
 h.Screen("tab-interface/screen");h.FocusOn("language");h.Press(MenuInput::Right);h.Frame(0,45);
 const std::string failure=loc::T("settings.language_save_failed");
 Check(status==failure&&tone==Tone::Error,"A failed language save was not reported where the language is set");
 h.Screen("join");h.Frame(0,2);Check(status!=failure,"The language save failure followed the player to another screen");
 h.view.session.error="Could not join the room.";h.Frame();
 Check(status==h.view.session.error,"A session error lost to a stale language save failure");
 h.view.session.error.clear();h.view.controllerUnavailable=true;h.Frame();
 Check(status==loc::T("controller.disconnected"),"A controller disconnect lost to a stale language save failure");
 h.view.controllerUnavailable=false;h.Screen("tab-interface/screen");h.Frame(0,2);
 Check(status==failure,"The failure did not return with the Screen and text panel");
 SetMenuStatusProbe({});loc::SetActive(loc::Locale::En);
}
// What the session reports is worded in the active language, and a replacement
// offer outranks the condition that led to it.
void SessionReports() {
 using namespace sf4e;Harness h;
 std::string status;Tone tone=Tone::Neutral;
 SetMenuStatusProbe([&](const char* text,Tone t){status=text;tone=t;});
 h.Screen("home");
 h.view.session.fault=netplay::Fault::ControlRecovering;h.Frame();
 Check(status==loc::T("room.control_recovering")&&tone==Tone::Error,"A lost room control was not worded from the catalog");
 h.view.session.fault=netplay::Fault::CatchingUp;h.Frame();
 Check(status==loc::T("room.catching_up"),"A room that is catching up was not worded from the catalog");
 loc::SetActive(loc::Locale::Fr);h.Frame();
 Check(status==loc::T("room.catching_up")&&status.find("catching up")==std::string::npos,"The catching-up report stayed English in French");
 loc::SetActive(loc::Locale::En);
 JoinedRoom(h,3);h.view.session.control=netplay::Health::Lost;h.view.session.recovery=netplay::Recovery::Recovering;
 h.view.session.fault=netplay::Fault::ControlRecovering;h.Screen("room");h.Frame();
 Check(status==loc::T("room.control_recovering"),"The room's recovery status is not the catalog's");
 h.view.session.recovery=netplay::Recovery::ReplacementOffered;h.Frame();
 Check(status==loc::T("room.control_unavailable"),"The offer to replace the room is hidden behind the recovery sentence");
 SetMenuStatusProbe({});
}
// The recovery window says all of a long launcher message, and shows the
// newer of the launcher's message and a service's.
void RecoveryWindow() {
 using namespace sf4e;HeadlessImGui imgui;auto& io=imgui.io;
 const std::string paths="C:\\Program Files (x86)\\Steam\\steamapps\\common\\Super Street Fighter IV - Arcade Edition\\GGPO.dll\n"
  "C:\\Program Files (x86)\\Steam\\steamapps\\common\\Super Street Fighter IV - Arcade Edition\\spdlog.dll";
 const auto message=loc::Tf("launcher.runtime_shadowed",paths);
 platform::ServiceSnapshot state;
 for(const float dpi:{1.f,1.5f,2.f}){
  // The window is 940x720 at 96 dpi and grows with the display, so the same room at every scale.
  ApplyTheme(dpi);io.DisplaySize=ImVec2(924*dpi,681*dpi);
  GameMenu menu;menu.navigation=RecoveryNavigation(false);
  for(int i=0;i<3;++i){ImGui::NewFrame();DrawRecoveryMenu(menu,state,message,false);ImGui::Render();}
  const auto* window=ImGui::FindWindowByName("###EmberRecovery");
  // The screen is laid out to the window's edges, its hint bar over the bottom padding, so
  // the content may reach into that padding but no further.
  Check(window&&window->ScrollMax.y<window->WindowPadding.y+1,"The recovery window overflowed with a long launcher message");
 }
 // Too narrow for the words' column, the status goes to the hint bar, where the probe reads it.
 ApplyTheme(1.f);io.DisplaySize=ImVec2(800,960);
 // Newest wins: a rejected folder is not buried by an earlier update check.
 std::string status;Tone tone=Tone::Neutral;SetMenuStatusProbe([&](const char* s,Tone t){status=s;tone=t;});
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
 GameMenu menu;menu.navigation=RecoveryNavigation(false);
 const auto draw=[&](const std::string& launcher,Tone launcherTone,bool updates,bool canStart,bool serviceNewer){
  for(int i=0;i<2;++i){ImGui::NewFrame();DrawRecoveryMenu(menu,state,launcher,updates,launcherTone,canStart,serviceNewer);ImGui::Render();}};
 state.message="You are up to date.";state.succeeded=true;
 draw("That folder does not contain SSFIV.exe.",Tone::Error,false,false,false);
 Check(status=="That folder does not contain SSFIV.exe."&&tone==Tone::Error,"An old update check hid the rejected folder");
 draw("That folder does not contain SSFIV.exe.",Tone::Error,false,false,true);
 Check(status=="You are up to date."&&tone==Tone::Success,"A newer update check was not shown");
 draw("",Tone::Error,false,false,false);
 Check(status=="You are up to date.","With no launcher message the service result was hidden");
 // The launch message that opened recovery keeps its own tone.
 state.message.clear();
 draw(loc::T("launcher.recovery_opened"),Tone::Neutral,false,false,false);
 Check(tone==Tone::Neutral&&status==loc::T("launcher.recovery_opened"),"The recovery notice was shown as an error");
 // The updater can start the game only when told it may, and says what its Close does.
 const auto row=[&](const char* id)->const MenuEntry*{const auto it=std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& e){return e.id==id;});return it==rows.end()?nullptr:&*it;};
 draw("",Tone::Error,true,false,true);
 Check(!row("retry")&&row("close")&&row("close")->detail==loc::T("updates.close_detail"),"The updater offered Start SF4 when it may not, or kept the recovery Close text");
 draw("",Tone::Error,true,true,true);
 Check(row("retry")&&row("retry")->label==loc::T("updates.start_game")&&row("retry")->enabled,"The updater did not offer Start SF4 when it may");
 draw("",Tone::Error,false,true,true);
 Check(row("retry")&&row("retry")->label==loc::T("recovery.retry"),"The launch window's Retry changed");
 // Selecting Start SF4 answers Retry.
 menu.navigation=RecoveryNavigation(true);
 RecoveryChoice choice=RecoveryChoice::None;
 const auto frame=[&](unsigned held=0){SetMenuInput({held,0});ImGui::NewFrame();choice=DrawRecoveryMenu(menu,state,"",true,Tone::Error,true,true);ImGui::Render();};
 frame();frame();
 for(int i=0;i<20&&menu.navigation.Focus()!="retry";++i){frame(MenuInput::Down);frame();}
 Check(menu.navigation.Focus()=="retry","Start SF4 is unreachable in the updater");
 frame(MenuInput::Select);
 Check(choice==RecoveryChoice::Retry,"Start SF4 did not answer Retry");
 SetMenuStatusProbe({});SetMenuEntriesProbe({});io.DisplaySize=ImVec2(1280,960);
}
// Problem reports start off, and Left and Right save the setting; Sent reports
// says when there are none. In the launch window a crash's report is offered
// beside Retry without taking the focus: Send this report opens its preview,
// and Always send goes only through a confirmation that starts on Cancel.
void ProblemReportJourneys() {
 using namespace sf4e;
 // The launch window's rows come from the report worker: nothing while an
 // automatic send is still being allowed, then on its way, then how it went.
 {
  platform::ServiceSnapshot worker;
  Check(!CrashReportView(worker).asking&&!CrashReportView(worker).sending,"A window with no report shows one");
  worker.reporting.automatic=true;worker.reporting.phase=reports::Phase::Preparing;worker.pending=true;
  auto view=CrashReportView(worker);
  Check(!view.asking&&!view.sending&&!view.outcome&&view.failure.empty(),"An automatic send showed before it was allowed");
  worker.reporting.authorized=true;worker.reporting.phase=reports::Phase::Submitting;
  Check(CrashReportView(worker).sending,"An allowed automatic send does not show it is on its way");
  worker.pending=false;worker.reporting.phase=reports::Phase::Sent;worker.reporting.record=reports::Record{};worker.reporting.record->status=reports::Status::Received;
  Check(CrashReportView(worker).outcome&&!CrashReportView(worker).sending,"A finished send does not say how it went");
  worker.reporting={};worker.reporting.automatic=true;worker.reporting.offer=true;worker.reporting.phase=reports::Phase::Idle;worker.reporting.preparation=1;
  Check(CrashReportView(worker).asking,"A report that was not allowed is not offered");
  worker.reporting.offer=false;worker.reporting.automatic=false;worker.reporting.phase=reports::Phase::Failed;worker.reporting.message="failed";
  Check(CrashReportView(worker).failure=="failed","A send from the preview that stopped early says nothing");
 }
 {
  Harness h;h.Frame();
  std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
  h.Screen("tab-account/privacy");
  Check(rows.back().id=="send-reports","Settings' Privacy panel does not end with problem reports");
  Check(rows.back().value==loc::T("common.off")&&!h.view.preferences.sendProblemReports,"Problem reports are not off at first");
  h.FocusOn("send-reports");h.Press(MenuInput::Right);h.Frame(0,45);
  Check(!h.actions.empty()&&Is<commands::SavePreferences>(h.actions.back(),[](const commands::SavePreferences& s){return s.preferences.sendProblemReports;}),
   "Turning problem reports on did not save");
  h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();
  Check(rows.back().value==loc::T("common.on"),"The setting does not show it is on");
  h.FocusOn("send-reports");h.Press(MenuInput::Left);h.Frame(0,45);
  Check(Is<commands::SavePreferences>(h.actions.back(),[](const commands::SavePreferences& s){return !s.preferences.sendProblemReports;}),"Turning problem reports off did not save");
  h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();
  h.Screen("tab-system/support");h.Choose("sent-reports");
  Check(h.shell.Navigation().Screen()=="sent-reports"&&rows.size()==1&&rows[0].id=="sent-none","Sent reports does not say there are none");
  SetMenuEntriesProbe({});
 }
 HeadlessImGui imgui;auto& io=imgui.io;
 platform::ServiceSnapshot state;RecoveryReport report;report.asking=true;
 // Also with a known cause (EMBER-102) above the automatic send's message, in the longest catalogs.
 for(const auto locale:{loc::Locale::En,loc::Locale::De,loc::Locale::Ru}){
  loc::SetActive(locale);
  for(const float dpi:{1.f,1.5f,2.f})for(const bool known:{false,true}){
   ApplyTheme(dpi);io.DisplaySize=ImVec2(924*dpi,681*dpi);
   GameMenu menu;menu.navigation=RecoveryNavigation(false);
   const std::string text=loc::T(known?"launcher.game_crashed_sending":"launcher.game_crashed");
   const char* cause=known?loc::T("launcher.costume_files_crashed"):nullptr;
   for(int i=0;i<3;++i){ImGui::NewFrame();DrawRecoveryMenu(menu,state,text,false,Tone::Error,false,false,nullptr,report,cause);ImGui::Render();}
   const auto* window=ImGui::FindWindowByName("###EmberRecovery");
   Check(window&&window->ScrollMax.y<window->WindowPadding.y+1,"The crash message and its report offer overflowed the launch window");
  }
 }
 loc::SetActive(loc::Locale::En);
 const std::string message=loc::T("launcher.game_crashed");
 SetMenuTextProbe({});ApplyTheme(1.f);io.DisplaySize=ImVec2(1280,960);
 GameMenu menu;menu.navigation=RecoveryNavigation(false);
 std::vector<RecoveryChoice> chosen;
 const auto frame=[&](unsigned held=0){SetMenuInput({held,0});ImGui::NewFrame();
  const auto choice=DrawRecoveryMenu(menu,state,message,false,Tone::Error,false,false,nullptr,report);if(choice!=RecoveryChoice::None)chosen.push_back(choice);ImGui::Render();};
 frame();frame();
 Check(menu.navigation.Focus()!="report"&&menu.navigation.Focus()!="report-always"&&chosen.empty(),"The report offer took the focus or answered by itself");
 const auto reach=[&](const char* id){for(int i=0;i<20&&menu.navigation.Focus()!=id;++i){frame(MenuInput::Down);frame();}return menu.navigation.Focus()==id;};
 // Send this report opens the preview at once: nothing is sent from here.
 Check(reach("report"),"Send this report is unreachable");
 frame(MenuInput::Select);frame();
 Check(!menu.navigation.Confirming()&&chosen.size()==1&&chosen[0]==RecoveryChoice::Report,"Send this report did not open the preview");
 chosen.clear();
 Check(reach("report-always"),"Always send is unreachable");
 frame(MenuInput::Select);frame();
 Check(menu.navigation.Confirming()&&!menu.navigation.ConfirmSelected()&&chosen.empty(),"Always send's confirmation does not start on Cancel");
 // Select on Cancel sends nothing.
 frame(MenuInput::Select);frame();
 Check(!menu.navigation.Confirming()&&chosen.empty(),"Cancel chose Always send");
 frame(MenuInput::Select);frame();frame(MenuInput::Right);frame();frame(MenuInput::Select);frame();
 Check(chosen.size()==1&&chosen[0]==RecoveryChoice::AlwaysSend,"Confirming did not answer Always send");
 // Once sent, the offer is gone and one row says how it went.
 report={};report.sending=true;state.pending=true;state.lastAction=platform::ServiceAction::SendReport;
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
 frame();frame();
 const auto has=[&](const char* id){return std::any_of(rows.begin(),rows.end(),[&](const MenuEntry& e){return e.id==id;});};
 Check(!has("report")&&!has("report-always")&&has("report-status"),"The offer stayed while the report was sending");
 SetMenuEntriesProbe({});
 // A known cause (EMBER-102) stays above the message after the automatic send replaces it.
 // Narrow, so the status reaches the hint bar and its probe.
 std::string shown;SetMenuStatusProbe([&](const char* s,Tone){shown=s;});
 io.DisplaySize=ImVec2(640,720);
 const char* cause=loc::T("launcher.costume_files_crashed");
 for(const char* key:{"launcher.game_crashed","launcher.game_crashed_sending"}){
  GameMenu narrow;narrow.navigation=RecoveryNavigation(false);platform::ServiceSnapshot idle;
  for(int i=0;i<2;++i){ImGui::NewFrame();DrawRecoveryMenu(narrow,idle,loc::T(key),false,Tone::Error,false,false,nullptr,{},cause);ImGui::Render();}
  Check(shown.rfind(cause,0)==0&&shown.find(loc::T(key))!=std::string::npos,"The crash's cause did not lead the recovery message");
 }
 SetMenuStatusProbe({});
}

// The V2 audit's menu findings (docs/reviews/2026-10-30-v2-audit-menus.md),
// each as the player meets it.
void V2AuditJourneys() {
 using namespace sf4e;
 // An invitation arrives as a toast and leaves the player where they are. A
 // press that answers the toast is spent on it, however long it is held: B
 // for Later does not also go back (from Home, that would hide Ember), and A
 // for Join opens the invitation without also selecting its focused row
 // (Cancel invitation) once the toast lets go.
 const auto invited=[](Harness& h){
  h.Frame();h.view.discordPending=true;h.view.discordRevision=3;h.Frame();
  Check(h.shell.Navigation().Screen()=="home","The invitation took the player off Home");
 };
 // One that comes over an embedded screen (fighter select) is taken there at
 // once, not when another screen next draws, and takes no focus from the
 // selector: back on Home its row already says it, and B goes back.
 {
  Harness h;h.Frame();h.Screen("selection");
  Check(h.shell.Navigation().Screen()=="selection","Fighter select did not open");
  h.view.discordPending=true;h.view.discordRevision=3;h.Frame();
  std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
  h.shell.Navigation().Home();h.Frame();SetMenuEntriesProbe({});
  const auto row=std::find_if(rows.begin(),rows.end(),[](const MenuEntry& e){return e.id=="news";});
  Check(row!=rows.end()&&row->detail==loc::T("discord.invitation_notice"),"A toast said over fighter select waited for another screen");
  h.Press(MenuInput::Back);
  Check(!h.open,"A toast said over fighter select took the focus from it");
 }
 {
  Harness h;invited(h);
  h.Frame(MenuInput::Back,4);h.Frame(0,2);
  Check(h.shell.Navigation().Screen()=="home"&&h.open,"B held for the toast's Later also went back");
 }
 {
  Harness h;invited(h);
  h.Frame(MenuInput::Select,4);h.Frame(0,2);
  Check(h.shell.Navigation().Screen()=="discord-invitation"&&h.shell.Navigation().Focus()=="invite-cancel","Join did not open the invitation on Cancel invitation, so this case proves nothing");
  Check(std::none_of(h.actions.begin(),h.actions.end(),[](const ShellAction& a){return Is<commands::DiscordInvite>(a,[](const commands::DiscordInvite& d){return d.discordAction==discord::InviteAction::Cancel;});}),
   "A held for the toast's Join also cancelled the invitation");
 }
 // A friend's invite and the player's own Join on a friend's room were answered by pressing them, so neither is announced as
 // Discord's or as a toast: they open their question when they must ask before leaving a room or a game, and say nothing otherwise.
 {
  const auto news=[](Harness& h){
   std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
   h.shell.Navigation().Home();h.Frame(0,2);SetMenuEntriesProbe({});
   const auto row=std::find_if(rows.begin(),rows.end(),[](const MenuEntry& e){return e.id=="news";});
   return row==rows.end()?std::string():row->detail;
  };
  for(const auto origin:{discord::InviteOrigin::Friend,discord::InviteOrigin::OwnJoin}){
   Harness waiting;waiting.Frame();
   waiting.view.discordPending=true;waiting.view.discordRevision=3;waiting.view.inviteOrigin=origin;waiting.Frame();
   Check(waiting.shell.Navigation().Screen()=="home"&&news(waiting)!=loc::T("discord.invitation_notice"),"A room that only waits was announced");
   Harness asking;asking.Frame();
   asking.view.discordPending=asking.view.discordConfirm=true;asking.view.discordRevision=3;asking.view.inviteOrigin=origin;asking.Frame();
   Check(asking.shell.Navigation().Screen()=="discord-invitation"&&news(asking)!=loc::T("discord.invitation_notice")&&news(asking).find(" invites you")==std::string::npos,
    "A room that asks first did not open its question without a toast");
  }
  Harness discord;discord.Frame();
  discord.view.discordPending=discord.view.discordConfirm=true;discord.view.discordRevision=3;discord.Frame();
  Check(discord.shell.Navigation().Screen()=="home"&&news(discord)==loc::T("discord.invitation_notice"),"A Discord invitation lost its toast");
 }
 // A toast that comes while the menu is not free (a notice is open) never
 // takes focus, then or later: once the notice is gone, B goes back.
 {
  Harness h;h.Frame();h.view.readyFailure="Ready failed";h.view.readyFailureSequence=1;h.Frame();
  Check(h.shell.NoticeOpen(),"The notice did not open");
  h.view.discordPending=true;h.view.discordRevision=3;h.Frame();
  h.Press(MenuInput::Back);Check(!h.shell.NoticeOpen()&&h.shell.Navigation().Screen()=="home"&&h.open,"Back did not close the notice alone");
  h.Frame(MenuInput::Back,2);h.Frame();
  Check(!h.open,"A toast that came over a notice took the focus afterwards");
 }
 // While Ember is hidden the game is on screen: a toast said then draws no
 // card over it, and waits in Notifications for when Ember shows.
 {
  Harness h;h.Frame();
  const auto hidden=[&]{ImGui::GetIO().DeltaTime=1.f/60;ImGui::NewFrame();
   h.shell.Background(h.view,h.view.room,[&](ShellAction a){h.actions.push_back(a);return h.accept;});ImGui::Render();};
  hidden();h.view.discordPending=true;h.view.discordRevision=3;hidden();hidden();
  Check(ImGui::GetForegroundDrawList()->VtxBuffer.Size==0,"A toast said while Ember was hidden drew a card over the game");
  // Home lists it from the frame Ember shows again.
  std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
  h.Frame(0,2);SetMenuEntriesProbe({});
  const auto row=std::find_if(rows.begin(),rows.end(),[](const MenuEntry& e){return e.id=="news";});
  Check(row!=rows.end()&&row->detail==loc::T("discord.invitation_notice"),"A toast said while Ember was hidden is not in Notifications");
 }
 // A card with buttons stays 8 s over the menus, however briefly the status
 // line keeps its notice, and is gone after.
 {
  Harness h;h.Frame();
  h.shell.Say("Room ready",Tone::Success,2,ToastKind::Room,{{"Open","home",""}});h.Frame();
  const auto card=[]{const auto* w=ImGui::FindWindowByName("##toast");return w&&w->Active;};
  Check(card(),"A toast with buttons drew no card");
  h.Wait(7.5f);h.Frame();Check(card(),"A toast with buttons left before 8 s, with its notice");
  h.Wait(1);h.Frame();Check(!card(),"A toast with buttons stayed past 8 s");
 }
 // The accessibility button reads a toast; it does not take its focus.
 {
  Harness h;invited(h);
  h.Frame(MenuInput::Describe);h.Frame();h.Frame(MenuInput::Back,2);h.Frame();
  Check(h.shell.Navigation().Screen()=="home"&&h.open,"RT dropped the toast's focus, so its B went back");
 }
 // LB and RB wrap: RB on the last tab is the first, LB on the first the
 // last, and a DirectInput stick steps them with HP and LP, which is what
 // the hint bar and the strip's ends name for it.
 {
  Harness h;h.Frame();h.Screen("tab-account");
  std::vector<std::string> seen{h.shell.Navigation().Screen()};
  for(int i=0;i<7;++i){h.Press(MenuInput::NextTab);seen.push_back(h.shell.Navigation().Screen());}
  Check(seen.back()=="tab-account"&&std::set<std::string>(seen.begin(),seen.end()).size()==7,"RB does not reach every Settings tab and wrap to the first");
  h.Press(MenuInput::PrevTab);Check(h.shell.Navigation().Screen()==seen[6],"LB on the first tab did not wrap to the last");
  // The directions reach the strip in every Settings tab: Up from the top row, then Right steps a tab and stays on the strip, Down comes back to the rows.
  for(const auto& tab:seen){
   h.Screen(tab.c_str());for(int i=0;i<12&&!h.shell.Navigation().TabsFocused();++i)h.Press(MenuInput::Up);
   Check(h.shell.Navigation().TabsFocused(),("Up from the top row of "+tab+" did not reach the tabs").c_str());
   h.Press(MenuInput::Right);
   Check(h.shell.Navigation().Screen()!=tab&&h.shell.Navigation().TabsFocused(),"Right on the tab strip did not step to the next tab and stay on the strip");
   h.Press(MenuInput::Down);
   Check(!h.shell.Navigation().TabsFocused()&&!h.shell.Navigation().Focus().empty(),"Down from the tab strip did not come back to the rows");
  }
  h.Press(MenuInput::Back);Check(h.shell.Navigation().Screen()=="home","A tab stepped to stacked on the one it left");
  h.Screen("awards");h.Press(MenuInput::PrevTab);Check(h.shell.Navigation().Screen()=="friends","LB on Awards did not step to Friends");
  h.Press(ControllerButtons(0x400,input::PadDirectInput,input::MenuButtons{}.heavyPunch,{}));Check(h.shell.Navigation().Screen()=="awards","A stick's HP did not step the tab");
  SetMenuGlyphs(input::PadDirectInput,input::MenuButtons{1u<<18,1u<<17,"LK","MK"});h.Frame();
  Check(!std::strcmp(MenuShortcutGlyph(MenuInput::PrevTab),"LP")&&!std::strcmp(MenuShortcutGlyph(MenuInput::NextTab),"HP"),"A stick's tab buttons are not named LP and HP");
  Check(ShortcutHints({{MenuInput::Fighter,"Fighter"},{MenuInput::Options,"Table"},{MenuInput::Chat,"Chat"}}).empty(),"A stick is offered X, Y and View");
  SetMenuGlyphs(input::PadXInput,input::MenuButtons{});h.Frame();
  const auto hints=ShortcutHints({{MenuInput::Fighter,"Fighter"},{MenuInput::Chat,"Chat"}});
  Check(hints.size()==2&&!std::strcmp(hints[0].glyph,"X")&&hints[0].press==MenuInput::Fighter&&!std::strcmp(hints[1].glyph,"View"),"An Xbox pad's shortcut hints are wrong");
 }
 // A stick whose Select is the button that gives LP and whose Back gives HP:
 // on a screen with tabs and on one without, the LP button selects and the HP
 // button goes back, neither steps a tab, and the hint bar names no tab button.
 {
  Harness h;h.Frame();
  input::MenuButtons rebound{input::MenuButtons{}.lightPunch,input::MenuButtons{}.heavyPunch,"LK","MK"};
  const unsigned select=ControllerButtons(0x10,input::PadDirectInput,rebound.confirm,rebound),back=ControllerButtons(0x400,input::PadDirectInput,rebound.back,rebound);
  Check(select==MenuInput::Select&&back==MenuInput::Back,"A stick's LP or HP button bound to Select or Back also stepped a tab");
  SetMenuGlyphs(input::PadDirectInput,rebound);h.Frame();
  Check(!MenuShortcutGlyph(MenuInput::PrevTab)&&!MenuShortcutGlyph(MenuInput::NextTab),"The hint bar names a tab button that selects or goes back");
  // With tabs (Awards): HP goes back, not on to another tab; LP selects, not back to the previous one.
  h.Screen("awards");h.Press(back);
  Check(h.shell.Navigation().Screen()=="home","HP bound to Back did not go back from a screen with tabs");
  h.Screen("awards");h.Press(select);
  Check(h.shell.Navigation().Screen()=="awards","LP bound to Select stepped a tab");
  // Without tabs (Online play): LP opens the focused row, HP comes back.
  h.Screen("online");const std::string row=h.shell.Navigation().Focus();h.Press(select);
  Check(!row.empty()&&h.shell.Navigation().Screen()!="online","LP bound to Select did not select on a screen without tabs");
  h.Screen("online");h.Press(back);
  Check(h.shell.Navigation().Screen()=="home","HP bound to Back did not go back on a screen without tabs");
  SetMenuGlyphs(input::PadXInput,input::MenuButtons{});h.Frame();
 }
 // The welcome on a short, wide window: Skip and Next sit at the bottom right,
 // away from the answers, and Down from the last answer still reaches them
 // (MenuEdge::Flow); Left and Right go between them, and Next goes on.
 {
  Harness h;h.imgui.io.DisplaySize=ImVec2(1920,600);h.view.preferences.welcomed=false;h.Frame();h.Frame();
  Check(h.shell.Navigation().Screen()=="welcome"&&h.shell.Navigation().Focus()=="welcome-speech_on","A fresh install did not open on the welcome's first answer");
  h.Press(MenuInput::Down);h.Press(MenuInput::Down);
  const std::string reached=h.shell.Navigation().Focus();
  Check(reached=="welcome-next"||reached=="welcome-skip","Down from the welcome's last answer did not reach Skip or Next");
  h.FocusOn("welcome-next");h.Press(MenuInput::Left);Check(h.shell.Navigation().Focus()=="welcome-skip","Left from Next did not reach Skip");
  h.Press(MenuInput::Right);Check(h.shell.Navigation().Focus()=="welcome-next","Right from Skip did not reach Next");
  h.Press(MenuInput::Up);Check(h.shell.Navigation().Focus()!="welcome-next","Up from Next stayed on Next");
  h.FocusOn("welcome-next");h.Press(MenuInput::Select);
  Check(h.shell.Navigation().Screen()=="welcome"&&h.shell.Navigation().Focus()=="language","Next did not go on to the language step");
 }
 // Settings, Controls, Buttons: Button layout opens the gameplay pad's layout, and the
 // Settings tabs do not come with it.
 {
  Harness h;h.view.padLayer=gamepads::Layer::Active;h.view.inputDevice.type=input::PadXInput;
  gamepads::PadView pad;pad.id=5;pad.slot=0;pad.gameplay=true;pad.identity={"guid","serial","path","Pad"};pad.name="Pad";h.view.pads={pad};h.Frame();
  std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
  h.Screen("tab-controls/buttons");h.Frame();
  SetMenuEntriesProbe({});
  Check(std::any_of(rows.begin(),rows.end(),[](const MenuEntry& e){return e.id=="controls";}),"The Buttons panel does not hold Button layout");
  h.Choose("controls");Check(h.shell.Navigation().Screen()=="button-layout","Button layout on the Controls tab did nothing");
  h.Press(MenuInput::NextTab);Check(h.shell.Navigation().Screen()=="button-layout","RB on Button layout stepped a Settings tab");
 }
 // Select on a word value with no list of values does what the hint bar
 // says, nothing: Auto input delay stays Auto (it once stepped to 0 frames).
 {
  Harness h;h.view.preferences.autoInputDelay=true;h.Frame();h.Screen("tab-gameplay/defaults");h.FocusOn("delay");
  const auto before=h.actions.size();h.Press(MenuInput::Select);h.Frame(0,40);
  Check(std::none_of(h.actions.begin()+static_cast<std::ptrdiff_t>(before),h.actions.end(),[](const ShellAction& a){return Is<commands::SavePreferences>(a,[](const commands::SavePreferences& s){return !s.preferences.autoInputDelay;});}),
   "Select stepped Auto input delay");
 }
 // Home's cards are their labels alone (players asked for less text there);
 // other lists still draw a row's detail under its label.
 {
  Harness h;h.Frame();
  // A card probe turns the probe reports on; the card text probe hears the lines.
  std::set<std::string> lines;SetMenuCardProbe([](const char*,ImVec2,ImVec2){});SetMenuCardTextProbe([&](const std::string& id,const std::string&){lines.insert(id);});
  h.shell.Navigation().Home();h.Frame(0,2);
  Check(h.shell.Navigation().Screen()=="home"&&std::none_of(lines.begin(),lines.end(),[](const std::string& id){return id.size()>7&&id.compare(id.size()-7,7,"/detail")==0;}),
   "A Home card drew its detail under its label");
  lines.clear();h.Screen("online");h.Frame(0,2);
  Check(lines.count("create/detail")==1,"Online play's cards lost their detail line");
  SetMenuCardProbe({});SetMenuCardTextProbe({});
 }
}
