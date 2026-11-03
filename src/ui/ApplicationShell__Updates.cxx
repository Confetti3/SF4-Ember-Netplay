#include "ApplicationShell.hxx"
#include "../common/Localization.hxx"
#include "MenuDialogs.hxx"
#include "MenuProbes.hxx"
#include "MenuRows.hxx"
#include "RowId.hxx"
#include "Theme.hxx"
#include "V2.hxx"
#include "../platform/UiPreferencesStore.hxx"
#include <algorithm>
#include <sstream>
#include <utility>

namespace sf4e { namespace ui {
namespace {
// The release a News row is of ("news-<index>"), or null.
const launcher::ReleaseNews* NewsOf(const ShellView& v,const std::string& id) {
 const auto& news=v.services.update.news;
 const auto i=RowKey<std::size_t>(id,"news-");
 return i&&*i<news.size()?&news[*i]:nullptr;
}
const char* NewsKind(const launcher::ReleaseNews& n){return loc::T(n.stable?"news.kind.update":"news.tab.changelog");}
}
std::string ApplicationShell::InstalledVersion(const ShellView& v) { return v.services.installedVersion.empty() ? v.build : v.services.installedVersion; }
std::vector<MenuEntry> ApplicationShell::NewsRows(const ShellView& v,const std::string& screen,std::string& title) const {
 title=loc::T("home.news");
 std::vector<MenuEntry> rows;
 const auto& news=v.services.update.news;const auto& offer=v.services.launchOffer;
 for(std::size_t i=0;i<news.size();++i){
  const auto& n=news[i];
  if(screen!="news"&&n.stable!=(screen=="news-updates"))continue;
  // Each release reads in full; the notes are plain text already (PlainReleaseNotes).
  rows.push_back(Row("news-"+std::to_string(i),n.title,(n.date.empty()?n.tag:n.date+" \xC2\xB7 "+n.tag)+"\n\n"+n.notes));
  rows.back().reading=true;
  // The card says the kind and whether it is newer than this PC's version; Update now follows the offered release.
  rows.back().value=std::string(NewsKind(n))+(n.newer?std::string(" \xC2\xB7 ")+loc::T("news.new"):"");rows.back().height=84;
  if(offer&&offer->tag==n.tag)rows.push_back(ConfirmRow("news-update-now",loc::T("updates.launch_now"),loc::Tf("news.update_now_detail",n.title),v.canEditPreferences&&!v.services.pending));
 }
 if(rows.empty())rows.push_back(Row("news-none",loc::T("news.none"),loc::T("news.none_detail"),false));
 return rows;
}
// Notifications (with the count of what waits there for an answer), All, then a tab for each kind of release the list has.
void ApplicationShell::NewsTabs(const ShellView& v,const std::string& screen) {
 const auto& news=v.services.update.news;
 const auto any=[&](bool stable){return std::any_of(news.begin(),news.end(),[&](const launcher::ReleaseNews& n){return n.stable==stable;});};
 const int waiting=notices_.Waiting();
 menu_.tabs={{"notifications",waiting?loc::Tf("notifications.tab_count",waiting):std::string(loc::T("home.notifications"))},{"news",loc::T("news.tab.all")}};
 if(any(true))menu_.tabs.push_back({"news-updates",loc::T("news.tab.updates")});
 if(any(false))menu_.tabs.push_back({"news-changelog",loc::T("news.tab.changelog")});
 for(int i=0;i<static_cast<int>(menu_.tabs.size());++i)if(menu_.tabs[i].first==screen){menu_.tab=i;menu_.eyebrow=std::string(loc::T("home.news"))+" \xC2\xB7 "+menu_.tabs[i].second;}
}
// News: its cards and the focused release's pane, under its tabs.
class ApplicationShell::NewsScreens final : public ScreenPanel {
public:
    bool Owns(const std::string& screen) const override { return NewsScreen(screen); }
    std::vector<MenuEntry> Rows(const ScreenFrame& f, bool, std::string& title) const override { return f.shell.NewsRows(f.view, f.screen, title); }
    GameMenu::Card Card(const ScreenFrame& f, double) const override {
        const ApplicationShell* s = &f.shell; const ShellView* v = &f.view;
        return [s, v](const MenuEntry& e, ImVec2 min, ImVec2 max) { return s->DrawNewsCard(*v, e, min, max); };
    }
    GameMenu::Detail Detail(const ScreenFrame& f) const override {
        ApplicationShell* s = &f.shell; const ShellView* v = &f.view; const std::vector<MenuEntry>* rows = f.rows;
        return [s, v, rows](const std::string& id) { s->DrawNewsDetail(*v, id, *rows); };
    }
    void Dress(const ScreenFrame& f, GameMenu& menu) const override {
        f.shell.NewsTabs(f.view, f.screen);
        menu.statusLeads.clear();
        const std::string& focus = menu.navigation.Remembered();
        menu.customDetail = focus.compare(0, 5, "news-") == 0 && focus != "news-update-now" && focus != "news-none";
        menu.listWidth = 420;
    }
};
const ScreenPanel& ApplicationShell::NewsOwner() {
    static const NewsScreens news{};
    return news;
}
bool ApplicationShell::DrawNewsCard(const ShellView& v,const MenuEntry& e,ImVec2 min,ImVec2 max) const {
 const auto* n=NewsOf(v,e.id);
 if(!n)return false;
 auto* d=ImGui::GetWindowDrawList();const float s=Scale();const auto& c=v2::Colors();
 const float x=min.x+14*s,right=max.x-14*s,top=min.y+12*s,gap=10*s,size=ImGui::GetFontSize();
 const float chip=v2::Chip(d,ImVec2(x,top),NewsKind(*n),n->stable?c.accent:c.muted);
 ReportMenuCard("news-chip",ImVec2(x,top),ImVec2(x+chip,top+v2::ChipFont()+8*s));
 // The chip keeps its place. The New mark and the date share the rest of the line: New whole first, the date cut to what is left.
 const char* fresh=loc::T("news.new");
 const float room=right-x-chip-gap,freshWidth=n->newer?ImGui::CalcTextSize(fresh).x:0;
 const bool showFresh=freshWidth>0&&freshWidth<=room;
 const float dateRoom=room-(showFresh?freshWidth+gap:0);
 const std::string date=dateRoom>0?v2::Fit(n->date,dateRoom,size):std::string();
 float at=right;
 if(!date.empty()){
  at-=ImGui::CalcTextSize(date.c_str()).x;
  d->AddText(ImVec2(at,top+2*s),c.muted,date.c_str());
  ReportMenuCard("news-date",ImVec2(at,top+2*s),ImVec2(right,top+2*s+size));
  at-=gap;
 }
 if(showFresh){
  d->AddText(ImVec2(at-freshWidth,top+2*s),c.accent,fresh);
  ReportMenuCard("news-new",ImVec2(at-freshWidth,top+2*s),ImVec2(at,top+2*s+size));
 }
 // One line, cut to the card: the release's title is read whole in the pane and the Reader.
 ImGui::PushFont(HeadingFont());
 NoteUserText(n->title);
 const float line=ImGui::GetFontSize();
 const std::string title=FitLabel(n->title,right-x);
 const float titleTop=max.y-12*s-line;
 d->AddText(ImVec2(x,titleTop),c.text,title.c_str());
 ReportMenuCard("news-title",ImVec2(x,titleTop),ImVec2(x+ImGui::CalcTextSize(title.c_str()).x,titleTop+line));
 ImGui::PopFont();
 return true;
}
void ApplicationShell::DrawNewsDetail(const ShellView& v,const std::string& id,const std::vector<MenuEntry>& rows) {
 // The Reader prints the release's title and notes as text already; the pane
 // drawn over them would print them twice.
 if(menu_.navigation.Reading())return;
 const auto* n=NewsOf(v,id);
 if(!n)return;
 auto* d=ImGui::GetWindowDrawList();const float s=Scale();const auto& c=v2::Colors();
 // The hero band across the pane's top: the kind's chip and the title over the kind's ground.
 // It scrolls with the notes, so they never pass over it. The title wraps to the
 // pane, however long, and the band grows by the lines it takes.
 const ImVec2 a(ImGui::GetWindowPos().x,ImGui::GetWindowPos().y-ImGui::GetScrollY());
 const float width=ImGui::GetWindowWidth(),inset=24*s,room=width-2*inset,chipHeight=v2::ChipFont()+8*s;
 ImGui::PushFont(HeadingFont());
 const float titleSize=ImGui::GetFontSize()*1.4f;
 NoteUserText(n->title);
 ImGui::PopFont();
 const float titleHeight=v2::Paragraph(nullptr,a,room,n->title,titleSize,c.text,HeadingFont());
 const ImVec2 b(a.x+width,a.y+(std::max)(150*s,18*s+titleHeight+10*s+chipHeight+18*s));
 d->PushClipRect(a,b,true);
 const ImU32 far=n->stable?v2::color::Alpha(c.accent,.4f):c.header;
 d->AddRectFilledMultiColor(a,b,c.header,far,far,c.header);
 d->AddLine(ImVec2(a.x,b.y-s),ImVec2(b.x,b.y-s),c.border,s);
 d->PopClipRect();
 const ImVec2 titleAt(a.x+inset,b.y-18*s-titleHeight),chipAt(a.x+inset,titleAt.y-10*s-chipHeight);
 v2::Paragraph(d,titleAt,room,n->title,titleSize,c.text,HeadingFont());
 ReportMenuCard("news-hero-title",titleAt,ImVec2(titleAt.x+room,titleAt.y+titleHeight));
 const float chip=v2::Chip(d,chipAt,NewsKind(*n),n->stable?c.accent:c.muted);
 ReportMenuCard("news-hero-chip",chipAt,ImVec2(chipAt.x+chip,chipAt.y+chipHeight));
 ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x+8*s,b.y+16*s));
 // The date and tag wrap like the notes: a long tag never runs past the pane.
 v2::Paragraph(n->date.empty()?n->tag:n->date+" \xC2\xB7 "+n->tag,ImGui::GetFontSize(),c.muted,ImGui::GetFont());
 ReportMenuCard("news-hero-date",ImGui::GetItemRectMin(),ImGui::GetItemRectMax());
 ImGui::Dummy(ImVec2(0,4*s));
 // The notes a line each, with the accent's mark; their own list marks give way to it.
 std::istringstream notes(n->notes);
 for(std::string line;std::getline(notes,line);){
  line.erase(0,line.find_first_not_of(" \t-*"));
  if(line.empty())continue;
  NoteUserText(line);
  const auto p=ImGui::GetCursorScreenPos();
  d->AddRectFilled(ImVec2(p.x,p.y+ImGui::GetFontSize()*.35f),ImVec2(p.x+6*s,p.y+ImGui::GetFontSize()*.35f+6*s),c.accent);
  ImGui::Indent(18*s);v2::Wrapped(line);ImGui::Unindent(18*s);
  ReportMenuCard("news-note",ImGui::GetItemRectMin(),ImGui::GetItemRectMax());
 }
 // Update now on the offered release, at the pane's foot: the same as its row, which asks first.
 if(!v.services.launchOffer||v.services.launchOffer->tag!=n->tag)return;
 const float button=52*s,foot=ImGui::GetWindowPos().y+ImGui::GetWindowHeight()-16*s-button;
 if(ImGui::GetCursorScreenPos().y<foot)ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x,foot));
 ImGui::PushStyleColor(ImGuiCol_Button,ImGui::ColorConvertU32ToFloat4(c.accent));
 ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImGui::ColorConvertU32ToFloat4(c.accentLight));
 ImGui::PushStyleColor(ImGuiCol_Text,ImGui::ColorConvertU32ToFloat4(c.ink));
 ImGui::PushFont(HeadingFont());
 if(ImGui::Button(loc::T("updates.launch_now"),ImVec2(0,button))){menu_.navigation.Focus("news-update-now",rows);menu_.navigation.Choose(rows);}
 ImGui::PopFont();
 ImGui::PopStyleColor(3);
}
// Home's News row says what is newest across the family: what waits first.
std::string ApplicationShell::NewsDetail(const ShellView& v) const {
 if(const auto* waiting=notices_.FirstWaiting())return waiting->Head();
 if(!v.services.update.news.empty())return v.services.update.news.front().title;
 const auto* newest=notices_.Newest();
 return newest?newest->text:std::string(loc::T("notifications.none"));
}
// The first Home asks the service for the launch check; the service's policy
// decides whether one is due, and the question is put up only once its offer
// exists and the player is free to answer it. Ask again until the service has
// taken the request: it declines to start while another operation runs.
void ApplicationShell::UpdateLaunchCheck(const ShellView& v,double now,const Submit& submit) {
 using namespace netplay; auto& nav=menu_.navigation;
 if(!launchCheckSeeded_){launchCheck_=v.checkUpdatesAtLaunch;launchCheckSeeded_=true;}
 const bool home=nav.Screen()=="home";
 if(home&&v.services.launchCheck==platform::LaunchCheck::Waiting&&now-launchCheckAskedAt_>=1){
  launchCheckAskedAt_=now;
  commands::Service ask;ask.service=platform::ServiceAction::LaunchUpdateCheck;ask.generation=v.session.generation;
  submit(std::move(ask));
 }
 // Update now closes the game when the Launcher starts; when it does not, the player is still here and is told.
 const auto& services=v.services;
 if(services.lastAction==platform::ServiceAction::UpdateNow&&!services.pending&&!services.succeeded&&!services.message.empty()){
  if(!updateNowReported_){updateNowReported_=true;error_=services.message;}
 }else if(services.lastAction!=platform::ServiceAction::UpdateNow||services.pending)updateNowReported_=false;
 skipFailuresSeen_=v.services.skipFailures;
 // A skip that was refused or could not be saved is said on Home, and its offer is asked about again.
 if(home)if(const auto failure=updatePrompt_.Resolve(v.services))error_=*failure;
 UpdatePrompt::Place place;
 place.home=home;
 // canEditPreferences is the runtime's own test for a game that may be left (UpdateNow needs it).
 place.free=v.canEditPreferences&&v.session.room==RoomState::Idle&&v.session.match==MatchState::None&&!v.practiceFight&&!v.watchedGame.Active()&&
  v.inputCapture==input::Capture::Idle;
 place.uncovered=!nav.Editing()&&!nav.Reading()&&!nav.Confirming()&&!nav.Choosing()&&!menu_.NoticeOpen();
 place.settingsNoticeDone=gameSettingsChecked_||!v.showGameSettingsCard;
 if(const auto offer=updatePrompt_.Due(v.services,place)){
  updateGeneration_=v.session.generation;
  menu_.ShowNotice(UpdatePrompt::Dialog(*offer,v.services.installedVersion.empty()?v.build:v.services.installedVersion));
  updatePrompt_.Asked(*offer,menu_.NoticeSerial());
 }
 // A new offer is a toast too, News' Update now a press away.
 if(v.services.launchOffer&&v.services.launchOffer->tag!=updateToastTag_){
  updateToastTag_=v.services.launchOffer->tag;
  Say(loc::Tf("updates.ready_notice",updateToastTag_),Tone::Neutral,20,ToastKind::Update,{{loc::T("updates.launch_now"),"news","news-update-now"},{loc::T("updates.launch_later")}});
 }
}
// The question closed: each answer sends the offer the player was shown.
// Later leaves it for a later launch, and tells the service so its policy
// rests the question (UpdatePolicy); a Later that cannot be queued loses only
// that rest. A skip that could not be queued, or that the service reports
// unsaved, is not final: the offer is asked about again until it is saved.
// A question another notice took the place of was not answered: nothing is
// sent, and it is asked again when Home is free.
void ApplicationShell::FinishUpdatePrompt(NoticeResult result,const Submit& submit) {
 using platform::ServiceAction;
 const auto answer=updatePrompt_.AnswerOf(result,menu_.NoticeSerial());
 const auto offer=updatePrompt_.Close();
 if(!offer||answer==UpdatePrompt::Answer::Withdrawn)return;
 const bool skip=answer==UpdatePrompt::Answer::Skip,later=answer==UpdatePrompt::Answer::Later;
 commands::Service r;r.generation=updateGeneration_;r.updateOffer=*offer;
 r.service=later?ServiceAction::UpdateLater:skip?ServiceAction::SkipUpdate:ServiceAction::UpdateNow;
 const bool sent=submit(std::move(r));
 if(!sent&&!later)error_=loc::T("error.queue_failed");
 if(sent&&skip)updatePrompt_.Skipping(*offer,skipFailuresSeen_);else if(!skip)updatePrompt_.Settle(*offer);
}
void ApplicationShell::SetLaunchCheck(bool enabled) {
 if(enabled==launchCheck_&&launchCheckSaveError_.empty())return;
 std::string diagnostic;
 const bool saved=updateCheckSaver_?updateCheckSaver_(enabled,diagnostic):platform::SaveCheckUpdatesAtLaunch(enabled,diagnostic);
 if(saved){launchCheck_=enabled;launchCheckSaveError_.clear();}
 else launchCheckSaveError_=loc::T("common.save_failed");
}
} }
