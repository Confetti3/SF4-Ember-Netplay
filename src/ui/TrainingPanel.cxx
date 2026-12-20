#include <atomic>
#include <optional>
#include "TrainingPanel.hxx"
#include "TrainingLab.hxx"
#include "TrainingRows.hxx"
#include "TrainingMenuDraw.hxx"
#include "SystemMediaRows.hxx"
#include "TrainingRemote.hxx"
#include "MusicPanel.hxx"
#include "V2.hxx"
#include "Theme.hxx"
#include "GameMenu.hxx"
#include "MenuRows.hxx"
#include "MenuGlyphs.hxx"
#include "MenuPresentation.hxx"
#include "../common/Localization.hxx"
#include "../training/PracticeSettings.hxx"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

// The F6 training controls: dummy recording, input history, and the position
// and dummy tools with their two hotkeys. The frame meter and the HUD are in
// TrainingMeter.cxx.
namespace sf4e { namespace ui {
namespace {
using namespace training;
std::string Buttons(unsigned bits) {
    std::string text;
    const unsigned masks[] = {1, 2, 4, 8, 0x10, 0x20, 0x400, 0x40, 0x80, 0x800};
    const char* labels[] = {"U", "D", "L", "R", "LP", "MP", "HP", "LK", "MK", "HK"};
    for (int i = 0; i < 10; ++i) if (bits & masks[i]) {
        if (!text.empty()) text += " + "; text += labels[i];
    }
    return text.empty() ? loc::T("training.neutral") : text;
}
// The lab (training.json, positions, the library) is TrainingLab.cxx.
using namespace training_lab;
auto& lab=training_lab::State();
using training_rows::IsTab;
// The tabs in the strip's order; the one last used is the lab's (kept in training.json).
std::vector<std::pair<std::string,std::string>> TrainingTabs() {
 return {{"basic",loc::T("training.menu.tab.basic")},{"dummy",loc::T("training.menu.tab.dummy")},{"recording",loc::T("training.menu.tab.recording")},
  {"reply",loc::T("training.menu.tab.reversal")},{"display",loc::T("training.menu.tab.display")},{"check",loc::T("training.combo_check")}};
}
// offerOverwrite: F7 on a recorded slot opened the recordings to ask about overwriting.
// showMusic: Music settings asked for the Music tab; openMusic: the overlay is still to open the controls for it.
// The tab last used, saved only when it changes.
void SetTab(const std::string& tab){if(lab.tab!=tab){lab.tab=tab;Save();}}
GameMenu trainingMenu; bool showRecordings=false, offerOverwrite=false, showMusic=false, openMusic=false;
// The lab window's padding at its sides, in interface units.
constexpr float FlyoutPadding=16;
// The row Restore default asks its question on.
constexpr const char* RestoreId="restore.defaults";
// Live view (LT or Tab held on Screen Display) and the frame it was last worked out on.
bool liveView=false;int liveFrame=-1;
// Whether the controls draw in the SF6-style look over the whole screen (TrainingMenuDraw.cxx)
// this frame: every page of the row table; Music, the phone remote and the readers keep the old window.
bool LookShown(){
 const auto& nav=trainingMenu.navigation;
 if(showMusic)return false;
 if(showRecordings||nav.Screen()==nav.Root())return true;
 return training_rows::HasPage(nav.Screen())&&!nav.Reading();
}
// The whole screen for the look: its own ground, no edge, no padding (pushes what EndLabWindow pops).
bool BeginLookWindow(const std::string& title){
 const auto* vp=ImGui::GetMainViewport();
 ImGui::SetNextWindowPos(vp->Pos,ImGuiCond_Always);
 ImGui::SetNextWindowSize(vp->Size,ImGuiCond_Always);
 // The look clips and scrolls its own rows: the window itself never scrolls.
 ImGui::SetNextWindowContentSize(vp->Size);
 ImGui::PushStyleColor(ImGuiCol_WindowBg,ImVec4(0,0,0,0));
 ImGui::PushStyleColor(ImGuiCol_Border,ImVec4(0,0,0,0));
 ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,0);
 ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
 ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(10*Scale(),6*Scale()));
 ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(0,0));
 ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
 if(!ImGui::Begin(title.c_str(),nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
     ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollWithMouse|ImGuiWindowFlags_NoNavInputs)) return false;
 ImGui::SetNextFrameWantCaptureKeyboard(true);
 ImGui::SetNextFrameWantCaptureMouse(true);
 return true;
}
// A page's title over the panel: the label of the row that opens it, else its screen's name.
std::string PageTitle(const std::string& screen){
 for(const auto& row:training_rows::Rows())if(screen==row.opens)return loc::T(row.label);
 return MenuScreenLabel(screen);
}
}
bool TrainingLiveView(){return liveView&&liveFrame==ImGui::GetFrameCount();}
MenuNavigation& TrainingNavigation() { return trainingMenu.navigation; }
void AskTrainingMusic() { showMusic=openMusic=true; }
bool TakeTrainingMusicOpen() { return std::exchange(openMusic,false); }
bool OpenTrainingRecordings(input::TrainingControls& controls, const input::TrainingControls::Token& token) {
 if(!controls.Open(token)) return false;
 showRecordings=true;
 return true;
}
bool BeginLabWindow(const std::string& title,int width,float tabs,bool fresh) {
    const auto* vp=ImGui::GetMainViewport();
    const ImVec2 size(TrainingFlyoutWidth(width,vp->Size.x,Scale(),tabs),(std::min)(600*Scale(),vp->Size.y*.8f));
    // Compact typography independently of global DPI when the viewport cannot
    // accommodate the preferred panel. Other Ember windows keep their scale.
    const float unit=(std::min)(Scale(),(std::min)(size.x/500.f,size.y/500.f));
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x+vp->Size.x*.5f,vp->Pos.y+vp->Size.y*.5f),ImGuiCond_Always,ImVec2(.5f,.5f));
    ImGui::SetNextWindowSize(size,ImGuiCond_Always);
    if(fresh)ImGui::SetNextWindowContentSize(ImVec2(size.x-2*FlyoutPadding*unit,size.y-24*unit));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,ImGui::ColorConvertU32ToFloat4(v2::color::Alpha(v2::Colors().panel,.97f)));
    ImGui::PushStyleColor(ImGuiCol_Border,ImGui::ColorConvertU32ToFloat4(v2::color::Alpha(v2::Colors().accent,.8f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,4*unit);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(FlyoutPadding*unit,12*unit));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(10*unit,6*unit));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(8*unit,6*unit));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,unit);
    if(!ImGui::Begin(title.c_str(),nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
        ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollWithMouse|ImGuiWindowFlags_NoNavInputs)) return false;
    ImGui::SetWindowFontScale(unit/Scale());
    // Capture remains global even though presentation is only a flyout.
    ImGui::SetNextFrameWantCaptureKeyboard(true);
    ImGui::SetNextFrameWantCaptureMouse(true);
    return true;
}
void EndLabWindow() {
    ImGui::SetWindowFontScale(1);
    ImGui::End();ImGui::PopStyleVar(5);ImGui::PopStyleColor(2);
}
void DrawTrainingFlyout(const training::View& view,const TrainingSubmit& submit,const TrainingRoomStatus& room,int width,const PanelMusic& music) {
    if(!view.available)return;
    // The strip, and each side the window's padding, the menu's flyout margin and the border.
    std::vector<std::string> labels;
    for(const auto& tab:TrainingTabs())labels.push_back(tab.second);
    const float tabs=v2::TabsWidth(labels)+2*(FlyoutPadding+v2::FlyoutSide+1)*Scale();
    const std::string title=std::string(loc::T("training.controls"))+"###TrainingControls";
    static bool lookLast=false;
    const bool look=LookShown(),fresh=lookLast&&!look;lookLast=look;
    if(look?BeginLookWindow(title):BeginLabWindow(title,width,tabs,fresh)) DrawTrainingPanel(view,submit,room,music);
    EndLabWindow();
}
void DrawTrainingPanel(const training::View& v,const TrainingSubmit& submit,const TrainingRoomStatus& room,const PanelMusic& music) {
 using namespace training;if(!v.available)return;
 Load();
 auto& nav=trainingMenu.navigation;
 static std::uint64_t generation=0,pending=0;
 static bool returnAfter=false,fresh=true,askRestore=false;
 static std::string error;
 static int lastFrame=-2;
 if(lastFrame!=ImGui::GetFrameCount()-1){pending=0;returnAfter=false;fresh=true;nav.Cancel();}
 lastFrame=ImGui::GetFrameCount();
 if(generation!=v.generation){generation=v.generation;nav.Home();nav.Cancel();pending=0;error.clear();fresh=true;}
 if(showRecordings){showRecordings=false;nav.Home();nav.Push("recording");SetTab("recording");training_rows::RecordingMode()=0;offerOverwrite=true;ListRecordings();fresh=false;}
 if(showMusic){showMusic=false;nav.Home();nav.Push("basic");nav.Push(MusicScreen);SetTab("basic");fresh=false;}
 // The root has no page of its own: the controls open on the tab last used, and Back from a tab leaves them.
 if(nav.Screen()==nav.Root()){
  if(!fresh){ForwardMenuAction({MenuAction::Close});return;}
  nav.Push(lab.tab);
 }
 fresh=false;
 TakePositionResult(v);
 bool accepted=false;
 if(pending&&v.acks.Find(pending,accepted)){
  pending=0;
  if(accepted){error.clear();if(returnAfter){ForwardMenuAction({MenuAction::Close});return;}}
  else error=loc::T("training.command_rejected");
 }
 // Its root is the training lab; Back from a tab closes the controls and returns to the game.
 trainingMenu.rootName=loc::T("training.lab");trainingMenu.exitName=loc::T("screen.game");
 const auto screen=nav.Screen();std::vector<MenuEntry> rows;
 if(IsTab(screen))SetTab(screen);
 trainingMenu.backHint=IsTab(screen)?loc::T("training.close_controls"):"";
 // The menu's own way to send what a row asks: the request to wait for, and whether the controls close once it is done.
 const training_rows::TrainingSend send=[&](training::Command command,bool closeAfter){
  command.requestId=NextRequest();
  if(!submit||!submit(command)){error=loc::T("training.command_rejected");return false;}
  pending=command.requestId;
  if(closeAfter)returnAfter=true;
  return true;
 };
 const training_rows::RowContext context{v,submit,&send,&room};
 if(screen=="remote"&&TrainingRemoteOffered()){
  rows=TrainingRemoteRows();
 }else if(IsMusicScreen(screen)){
  NoteMusicShown();
  rows=MusicRowsOf(music.view,screen);
 }else{
  if(screen=="recording")TakeExport(v);
  rows=training_rows::Entries(screen,context);
 }
 // Restore default asks first, on a row of its own that is there only while it asks
 // (restore 1: to open, 2: open); the focus then goes back to the row it was asked from.
 static int restore=0;
 static std::string restoreFrom,restorePage;
 if(askRestore){askRestore=false;if(training_rows::HasDefaults(screen)&&!nav.Confirming()){restore=1;restoreFrom=nav.Focus();restorePage=screen;}}
 if(restore&&restorePage!=screen)restore=0;
 if(restore==2&&!nav.Confirming()){restore=0;nav.Focus(restoreFrom,rows);}
 if(restore){
  rows.push_back(ConfirmRow(RestoreId,loc::T("training.menu.restore"),loc::T("training.menu.restore.detail")));
  if(restore==1){nav.Focus(RestoreId,rows);nav.Choose(rows);restore=2;}
 }
 // F7 on a recorded slot lands on the slot that records with its overwrite question open,
 // answered Cancel until the player chooses otherwise.
 if(offerOverwrite){
  offerOverwrite=false;
  if(screen=="recording"){nav.Focus("rec.slot-"+std::to_string(v.selected),rows);nav.Choose(rows);}
 }
  std::string modeStatus;
 switch(v.mode){
 case Mode::Idle: modeStatus=loc::T("training.practice_ready"); break;
 case Mode::Standby: modeStatus=loc::Tf("training.standby_status",TrainingKeyName(TrainingRecordKey),TrainingPadChord()); break;
 case Mode::Recording: modeStatus=loc::T("training.recording_suspended"); break;
 case Mode::Playback: modeStatus=loc::T("training.playback_suspended"); break;
 }
 std::string status=pending?loc::T("training.applying"):!error.empty()?error:!v.ready?loc::T("training.waiting_battle"):modeStatus;
 Tone statusTone=pending?Tone::Pending:!error.empty()?Tone::Error:!v.ready?Tone::Pending:Tone::Neutral;
 if(training_rows::HasPage(screen)&&!lab.notice.empty()){status=lab.notice;statusTone=lab.failed?Tone::Error:Tone::Success;}
 // Every lab page that is a tab sits on the strip that LB and RB step through.
 trainingMenu.tab=-1;
 trainingMenu.tabs=TrainingTabs();
 for(int i=0;i<static_cast<int>(trainingMenu.tabs.size());++i)if(trainingMenu.tabs[i].first==screen)trainingMenu.tab=i;
 if(trainingMenu.tab<0)trainingMenu.tabs.clear();
 trainingMenu.listCard=TrainingRemoteCard(screen=="remote");
 // Restore default is View on a pad and Delete on the keyboard.
 trainingMenu.shortcutHints.clear();
 if(training_rows::HasDefaults(screen))trainingMenu.shortcutHints=ShortcutHints({{KeyboardPrompts()?MenuInput::Leave:MenuInput::Chat,loc::T("training.menu.restore")}});
 // The look over the whole screen for the row table's pages; the old window for Music, the remote and the readers.
 trainingMenu.fullWindow=training_rows::HasPage(screen)&&!nav.Reading();
 training_look::Page page;
 page.tabs=TrainingTabs();page.subpage=!IsTab(screen);page.title=page.subpage?PageTitle(screen):std::string();
 for(int i=0;i<static_cast<int>(page.tabs.size());++i)if(page.tabs[i].first==(IsTab(screen)?screen:lab.tab))page.tab=i;
 page.status=status;page.tone=statusTone;
 page.keys=[&](const std::string& id){return training_rows::Keys(id,context);};
 page.liveOffered=screen=="display";
 if(page.liveOffered){page.meter=&lab.meter;page.liveKey=KeyboardPrompts()?"Tab":"LT";}
 liveView=trainingMenu.fullWindow&&page.liveOffered&&!nav.Asking()&&!nav.Editing()&&
  ((trainingMenu.Held()&MenuInput::Peek)!=0||ImGui::IsKeyDown(ImGuiKey_Tab)||ImGui::IsMouseDown(ImGuiMouseButton_Right));
 liveFrame=ImGui::GetFrameCount();
 page.liveView=liveView;
 const GameMenu::Body look=trainingMenu.fullWindow?training_look::Body(trainingMenu,page):GameMenu::Body{};
 const auto a=trainingMenu.Draw(loc::T("training.title"),rows,status.c_str(),[&](const std::string& id){
  if(id=="history.p1"||id=="history.p2"){
   for(const auto& run:v.history[id=="history.p1"?0:1])ImGui::TextWrapped("%u f  %s",run.frames,Buttons(run.buttons).c_str());
  }
  // The meter's rows show what its colours mean, in words and in the meter's own colours.
  if(screen=="display"&&id.compare(0,5,"disp.")==0&&lab.meter.bars&&(id=="disp.meter"||id=="disp.frames"||id=="disp.position"||id=="disp.history"||id=="disp.after-pause"||id=="disp.scroll"||id=="disp.recovery"))
   DrawTrainingColorKey(lab.meter.style!=MeterStyle::Flat);
 },1,[&](const MenuEntry& row,ImVec2 min,ImVec2 max){return IsMusicScreen(screen)&&DrawSystemMediaCard(music.view,row,min,max);},look,true,100,statusTone);
 if(a.kind==MenuAction::Close){ForwardMenuAction({MenuAction::Close});return;}
 // A tab names its page; the pages are the lab's, one level under it, so
 // one replaces another, whatever is open on it (a reader).
 if(a.kind==MenuAction::Shortcut&&!a.id.empty()){if(a.id=="recording")ListRecordings();nav.Replace(a.id);return;}
 // Q and E step the tabs as LB and RB do.
 const int qe=ImGui::IsKeyPressed(ImGuiKey_Q,false)?-1:ImGui::IsKeyPressed(ImGuiKey_E,false)?1:0;
 if(qe&&a.kind==MenuAction::None&&IsTab(screen)&&!nav.Confirming()&&!nav.Choosing()&&!nav.Editing()){
  const auto& tabs=training_rows::Tabs();const int count=static_cast<int>(tabs.size());
  int at=0;while(at<count&&screen!=tabs[at])++at;
  const std::string to=tabs[((at+qe)%count+count)%count];
  if(to=="recording")ListRecordings();
  nav.Replace(to);return;
 }
 if(a.kind==MenuAction::Activate&&a.id==RestoreId){training_rows::RestoreDefaults(screen,context);Notice(loc::T("training.menu.restored"));return;}
 if(a.kind==MenuAction::Shortcut&&training_rows::HasPage(screen)){
  // X flips the row's toggle or On/Off; View and Delete ask to restore the page's defaults.
  if(a.delta==MenuInput::Fighter)training_rows::Flip(nav.Focus(),context);
  else if((a.delta==MenuInput::Chat||a.delta==MenuInput::Leave)&&training_rows::HasDefaults(screen))askRestore=true;
  return;
 }
 if(screen=="remote"&&TrainingRemoteOffered()){HandleTrainingRemote(a,error);return;}
 if(IsMusicScreen(screen)){MusicAct(music.view,music.send,a,nav);return;}
 if(screen=="recording"&&HandleRecordingLibrary(a,v,submit))return;
 training_rows::Apply(a,context);
}
} }
