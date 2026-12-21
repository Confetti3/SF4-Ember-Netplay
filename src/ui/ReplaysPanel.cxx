#include "ReplaysPanel.hxx"
#include "ApplicationShell.hxx"
#include "GameMenu.hxx"
#include "MenuRows.hxx"
#include "PaneButton.hxx"
#include "ReplaySummaryText.hxx"
#include "MenuDialogs.hxx"
#include "Theme.hxx"
#include "../platform/ReplaySets.hxx"
#include "V2.hxx"
#include "../platform/Utf8.hxx"
#include "../common/ReplayLink.hxx"
#include "../common/WatchCaption.hxx"
#include "ArchiveFind.hxx"
#include <algorithm>
#include <optional>

namespace sf4e { namespace ui {
// The playlist holds a snapshot after the listing has gone. Both sources
// name each known team; only an archive can have an unshared opponent.
std::string PlaylistLabel(const QueuedGame& game) {
 const auto side=[&](int at) {
  const auto& name=game.names[at];
  if(!name.empty()&&!ember::ValidFighter(game.partners[at]))return name;
  const auto team=ReplayTeamName(game.fighters[at],game.partners[at]);
  if(!name.empty())return loc::Tf("replays.player",name,team);
  return game.Archived()&&!game.names[1-at].empty()?loc::Tf("archive.opponent",team):team;
 };
 return game.date+"  "+loc::Tf("replays.fighters",side(0),side(1));
}
namespace {
// A listed replay's file, as its row names it and as a request sends it.
std::string PathOf(const platform::replays::ArchivedReplay& replay){return platform::WideToUtf8(replay.path.wstring());}
const platform::replays::ArchivedReplay* Find(const ShellView& v,const std::string& path){
 if(v.replays.archive)for(const auto& shown:*v.replays.archive)if(PathOf(shown)==path)return &shown;
 return nullptr;
}
// What Watch draws over the archived replay at `path`: its noted names and
// classes (replay::WatchCaption), or nothing for one the archive does not list.
replay::Caption WatchCaptionOf(const ShellView& v,const std::string& path){
 const auto* listed=Find(v,path);
 return listed?replay::WatchCaption(listed->names,listed->classes,v.preferences.classEmblems):replay::Caption();
}
using Replay=platform::replays::ArchivedReplay;
// A side's set wins on an export's caption: Left and Right step them, and
// Select types them, so a long set goes back to 0 in one go.
constexpr int MaxWins=99;
// A Replays card: two lines under the players.
constexpr int kCardHeight=88;
MenuEntry WinsRow(std::string id,std::string label,int wins,bool enabled){
 auto e=Value(std::move(id),std::move(label),std::to_string(wins),loc::T("export.set_detail"),enabled);
 e.text=true;e.textLimit=2;return e;
}
// Typed wins: one or two digits, spaces around them allowed; anything else is none.
std::optional<int> TypedWins(const std::string& text){
 const auto first=text.find_first_not_of(' '),last=text.find_last_not_of(' ');
 if(first==std::string::npos||last-first>1)return std::nullopt;
 int wins=0;
 for(auto i=first;i<=last;++i){if(text[i]<'0'||text[i]>'9')return std::nullopt;wins=wins*10+(text[i]-'0');}
 return wins;
}
using Set=platform::replays::ArchivedSet;
// A set's row is its match ID, or for a room set its last game's file.
std::string SetId(const Set& set){return set.Tagged()?set.matchId:PathOf(*set.games.back());}
const Set* FindSet(const std::vector<Set>& sets,const std::string& id){
 for(const auto& set:sets)if(SetId(set)==id)return &set;
 return nullptr;
}
// The wins among a set's first games for the player named and the other, from each game's winner.
std::pair<int,int> Wins(const std::vector<const Replay*>& games,std::size_t count,const std::string& player){
 std::pair<int,int> wins;
 for(std::size_t i=0;i<count;i++){
  const Replay* r=games[i];
  if(!r->summary||!r->summary->scored||r->summary->score[0]==r->summary->score[1])continue;
  ++(r->names[r->summary->score[0]>r->summary->score[1]?0:1]==player?wins.first:wins.second);
 }
 return wins;
}
// A set's wins for its last game's player 1 and 2.
std::pair<int,int> SetScore(const Set& set){return Wins(set.games,set.games.size(),set.games.back()->names[0]);}
// A set's row names it by its last game's players with the score between them.
std::string SetLabel(const Set& set){
 const auto& last=*set.games.back();const auto wins=SetScore(set);
 return ReplayPlayerName(last.names,0)+" "+std::to_string(wins.first)+"-"+std::to_string(wins.second)+" "+ReplayPlayerName(last.names,1);
}
// A fighter's name, or that it is not one Ember knows.
std::string FighterName(const Replay& r,int side){return ui::FighterName(r.fighters[side]);}
// Whether the replay names partners (SFxT teams). SF4 rows have none and keep their Ultra/look text.
bool HasPartners(const Replay& r){return ember::ValidFighter(r.partners[0])||ember::ValidFighter(r.partners[1]);}
std::string FightersText(const Replay& r){
 return loc::Tf("replays.fighters",ReplayTeamName(r.fighters[0],r.partners[0]),ReplayTeamName(r.fighters[1],r.partners[1]));
}
// The same with each one's Ultra: a card has room for them, the facts do not. A team game names its partner instead.
std::string FightersUltraText(const Replay& r,const replayinputs::Player (&players)[2]){
 if(HasPartners(r))return FightersText(r);
 const auto name=[&](int side){return players[side].ultra>=0?FighterName(r,side)+" ("+UltraLabel(players[side].ultra)+")":FighterName(r,side);};
 return loc::Tf("replays.fighters",name(0),name(1));
}
// The queue entry for a listed local replay, with its display snapshot.
QueuedGame QueuedFromReplay(const ShellView& v,const Replay& replay){
 QueuedGame queued;
 queued.path=PathOf(replay);
 queued.caption=WatchCaptionOf(v,queued.path);
 queued.date=replay.label;
 for(int side=0;side<2;side++){queued.names[side]=replay.names[side];queued.fighters[side]=replay.fighters[side];queued.partners[side]=replay.partners[side];queued.classes[side]=replay.classes[side];}
 queued.label=PlaylistLabel(queued);
 return queued;
}
// The replay a Replays row is of: "replay:<file>", or a set's last game, "set:<id>".
const Replay* RowReplay(const ShellView& v,const std::vector<Set>& sets,const std::string& id){
 if(id.compare(0,7,"replay:")==0)return Find(v,id.substr(7));
 constexpr std::string_view local="playlist:local:";
 if(id.compare(0,local.size(),local)==0)return Find(v,id.substr(local.size()));
 if(id.compare(0,4,"set:")!=0)return nullptr;
 const Set* set=FindSet(sets,id.substr(4));
 return set?set->games.back():nullptr;
}
}
ReplaysPanel::Wants ReplaysPanel::Wanted(const std::string& screen) const {
 Wants wants;
 // The Archive tab sits in Replays' strip, whose Sets and Export video tabs come from this listing: it is read on the tab
 // too, so the strip is whole whichever tab was opened first (from a profile's Find this player's sets, say).
 wants.listing=screen=="replays"||screen=="replay-filter"||screen=="replay-sets"||screen=="replay-set"||screen=="replay-playlist"||ArchiveTab::Owns(screen);
 // Each entry owns a revision. WantDetail coalesces frames of that entry;
 // the worker rereads the bounded file before considering its content cache.
 if(screen=="replay-inputs"){wants.detail=true;wants.detailFile=inputsFile_;wants.detailRevision=inputsRevision_;}
 return wants;
}
void ReplaysPanel::Update(const ShellView& v,const netplay::PlayerPreferences& saved,MenuNavigation& nav,const Submit& submit) {
 // Grouped again only for a new listing: a listing is never changed once made.
 if(v.replays.archive!=setsFrom_){setsFrom_=v.replays.archive;sets_=setsFrom_?platform::replays::Sets(*setsFrom_):std::vector<Set>{};}
 // In a room the menu is the room's: the link waits until it is left.
 const auto& link=v.replays.link;
 if(link!=linkSeen_&&(link.empty()||v.session.room==netplay::RoomState::Idle)){linkSeen_=link;if(!link.empty()&&nav.Screen()!="replays")Show(nav);}
 // Files from the picker, a drop or a link's Import are imported by the game, one queue for all
 // three, once Ember's menus are in front. A batch that begins here brings the Replays screen up
 // (not in a room, where the menu is the room's) and its answer to the status line.
 if(v.replays.importBatches!=importSeen_){
  importSeen_=v.replays.importBatches;
  importAsked_=true;setAsked_=false;folderAsked_=false;
  if(v.session.room==netplay::RoomState::Idle&&nav.Screen()!="replays")Show(nav);
 }
 // Export set videos: the saved video of the game sent (the front of the
 // queue) takes it out of the queue, and the next game's export follows with the
 // same caption parts, its set counted so far, once the game is back at its
 // menu. A game whose export was refused or whose video was not made stays at
 // the front for the Next video row to go on from.
 if(setStep_==SetStep::Sent&&(v.replays.exportEnded==sentExport_||v.replays.rejected==sentExport_)){
  const bool saved=v.replays.exportEnded==sentExport_&&v.replays.exportSaved;
  if(saved&&queue_.Exporting()){queue_.PopFront();setStep_=SetStep::Advance;}
  else setStep_=SetStep::Manual;
 }
 if(setStep_==SetStep::Advance&&queue_.Exporting()&&v.replays.ready&&v.session.room==netplay::RoomState::Idle){
  setStep_=SetStep::Manual;
  if(const auto* shown=Find(v,queue_.Front().path)){OpenExport(v,saved,*shown);Generate(v,submit);}
 }
 UpdatePlaylist(v,saved,submit);
}
// The Sort & filter and Search rows that head the Replays and Sets lists.
void ReplaysPanel::FilterRows(std::vector<MenuEntry>& rows) const {
 rows.push_back(Row("replay-filter",loc::T("replays.filter"),loc::T("replays.filter_detail")));rows.back().value=FilterText();
 rows.push_back(TextRow("replay-search",loc::T("replays.search"),search_,40));rows.back().detail=loc::T("replays.search_detail");NoteUserText(search_);
}
// What a list says when the filter and Search left nothing after its `before` header rows.
void ReplaysPanel::NoneShownRow(std::vector<MenuEntry>& rows,std::size_t before) const {
 if(rows.size()==before)rows.push_back(InfoRow("replay-none-shown",loc::T("replays.none_shown"),"",loc::T("replays.none_shown_detail")));
}
// The archive's replays the list shows, in Sort's order.
std::vector<const platform::replays::ArchivedReplay*> ReplaysPanel::Shown(const ShellView& v) const {
 std::vector<const platform::replays::ArchivedReplay*> shown;
 if(!v.replays.archive)return shown;
 const std::wstring search=LoweredText(search_);
 for(const auto& replay:*v.replays.archive)if(ReplayShown(replay,show_,search,fighters_,side_))shown.push_back(&replay);
 std::stable_sort(shown.begin(),shown.end(),[&](const auto* a,const auto* b){return ReplayBefore(*a,*b,sort_);});
 return shown;
}
// The sets the Sets tab shows: those with a game the filter and Search list, in Sort's order by their last game.
std::vector<const platform::replays::ArchivedSet*> ReplaysPanel::SetsShown() const {
 std::vector<const Set*> shown;
 const std::wstring search=LoweredText(search_);
 for(const auto& set:sets_)
  if(std::any_of(set.games.begin(),set.games.end(),[&](const Replay* g){return ReplayShown(*g,show_,search,fighters_,side_);}))shown.push_back(&set);
 std::stable_sort(shown.begin(),shown.end(),[&](const Set* a,const Set* b){return ReplayBefore(*a->games.back(),*b->games.back(),sort_);});
 return shown;
}
// What the filter row says it is set to, "Newest first" when nothing is.
std::string ReplaysPanel::FilterText() const {
 std::string text=loc::T(kReplaySortKeys[static_cast<int>(sort_)]);
 if(show_!=ReplayShow{})text+=std::string(" \xC2\xB7 ")+loc::T(kReplayShowKeys[static_cast<int>(show_)]);
 std::string names;
 for(const int id:ember::RosterOrder())if(fighters_>>id&1)names+=(names.empty()?"":", ")+std::string(ember::Catalog().fighterName(id));
 if(!names.empty())text+=" \xC2\xB7 "+(side_?std::string(loc::T(kReplaySideKeys[side_]))+": ":std::string())+names;
 return text;
}
std::optional<int> ReplaysPanel::FilterFighter(const std::string& id) {
 if(id.size()<4||id.compare(0,3,"rf-")!=0||id[3]<'0'||id[3]>'9')return std::nullopt;
 const int fighter=std::stoi(id.substr(3));
 return ember::ValidFighter(fighter) ?std::optional<int>(fighter):std::nullopt;
}
std::vector<MenuEntry> ReplaysPanel::Rows(const ShellView& v,const std::string& screen,const std::string& parent,bool idle,std::string& title) const {
 const auto& r=v.replays;std::vector<MenuEntry> rows;
 if(screen=="replay-inputs"){title=loc::T("replays.inputs");InputsRows(v,rows);
 }else if(screen=="replay-filter"){
  // The fighters as a grid of cards that Select ticks, then the choices under it, as a grid's footer.
  title=loc::T("replays.filter");
  for(const int id:ember::RosterOrder()){
   rows.push_back(Row("rf-"+std::to_string(id),ember::Catalog().fighterName(id),loc::T("replays.fighter_detail")));
   rows.back().key=static_cast<std::uint64_t>(id);
  }
  const auto wide=[&](MenuEntry e){e.wide=true;rows.push_back(std::move(e));};
  wide(Value("rf-sort",loc::T("replays.sort"),loc::T(kReplaySortKeys[static_cast<int>(sort_)]),loc::T("replays.sort_detail")));
  wide(Value("rf-show",loc::T("replays.show"),loc::T(kReplayShowKeys[static_cast<int>(show_)]),loc::T("replays.show_detail")));
  wide(Value("rf-side",loc::T("replays.side"),loc::T(kReplaySideKeys[side_]),loc::T("replays.side_detail")));
  // The count is of what the list it was opened from shows (the screen below it).
  wide(parent=="replay-sets"?InfoRow("rf-count",loc::T("replays.sets_shown"),std::to_string(SetsShown().size())+" / "+std::to_string(sets_.size()),""):
   InfoRow("rf-count",loc::T("replays.matches_shown"),std::to_string(Shown(v).size())+" / "+std::to_string(v.replays.archive?v.replays.archive->size():0),""));
  wide(Row("rf-reset",loc::T("replays.filter_reset"),loc::T("replays.filter_reset_detail")));
 }else if(screen=="replay-export"){
  // Each part of the caption on or off, with its text; Generate sends it with the
  // export. A tab of Replays, it keeps their title; the eyebrow names the tab.
  title=loc::T("replays.title");
  const int one=1,two=2;
  for(const auto* text:{&caption_.name[0],&caption_.name[1],&caption_.text})NoteUserText(*text);
  rows={Switch("cap-names",loc::T("export.names"),caption_.names,loc::T("export.detail")),
   TextRow("cap-name1",loc::Tf("export.name",one),caption_.name[0],31,caption_.names),
   TextRow("cap-name2",loc::Tf("export.name",two),caption_.name[1],31,caption_.names),
   Switch("cap-line",loc::T("export.line"),caption_.line,loc::T("export.detail")),
   TextRow("cap-text",loc::T("export.line_text"),caption_.text,60,caption_.line),
   Switch("cap-set",loc::T("export.set"),caption_.set,loc::T("export.set_detail")),
   WinsRow("cap-set1",loc::Tf("export.set_wins",one),caption_.wins[0],caption_.set),
   WinsRow("cap-set2",loc::Tf("export.set_wins",two),caption_.wins[1],caption_.set),
   Switch("cap-mark",loc::T("export.mark"),caption_.mark,loc::T("export.detail")),
   Switch("cap-meter",loc::T("export.meter"),meter_,loc::T("export.meter_detail")),
   Row("cap-generate",loc::T("export.generate"),loc::T("export.generate_detail"),idle&&r.ready)};
 }else if(screen=="replay-sets"){
  // Sets, a card each: its players and score, and Select to pick one of its
  // games (the set screen), watch them in order, make their videos, or save its pack. A tournament set's
  // card counts its games and rooms; a room set's and a pack's, its games.
  title=loc::T("replays.title");
  FilterRows(rows);
  const std::size_t before=rows.size();
  for(const auto* shown:SetsShown()){
   const Set& set=*shown;
   const auto& last=*set.games.back();
   rows.push_back(Row("set:"+SetId(set),SetLabel(set),set.Tagged()?loc::Tf("replays.set_value",set.games.size(),set.rooms):loc::Tf("replays.set_matches",set.games.size())));
   rows.back().userText=true;for(const auto& name:last.names)NoteUserText(name);
   const auto known=[&](int side){return ember::ValidFighter(last.fighters[side])?last.fighters[side]:-1;};
   rows.back().fighter1=known(0);rows.back().fighter2=known(1);
   rows.back().value=last.label;rows.back().height=kCardHeight;
   // Only a set its bridge holds has a pack to ask for, and only a game that makes videos makes the set's.
   rows.back().choices={{"set-pick",loc::T("replays.pick_game"),loc::T("replays.pick_game_detail")},NeedsMenu("set-watch",loc::T("replays.watch_set"),loc::T("replays.watch_set_detail"),idle,r.ready)};
   if(v.replayVideo)rows.back().choices.push_back(NeedsMenu("set-export",loc::T("replays.export_set"),loc::T("replays.export_set_detail"),idle,true));
   if(r.playlist)rows.back().choices.push_back({"set-playlist",loc::T("replays.playlist_add"),loc::T(!playlist_.Running()?"replays.playlist_add_set_detail":"replays.playlist_busy"),!playlist_.Running()});
   rows.back().choices.push_back({"set-pack",loc::T("replays.save_pack"),loc::T("replays.save_pack_detail"),!set.bridgeId.empty()});
   rows.back().chosen="set-pick";
  }
  NoneShownRow(rows,before);
 }else if(screen=="replay-set"){
  // One set's games, in the order they were played, under Watch set; each game watches the set from there on.
  title=loc::T("replays.title");
  if(const Set* set=FindSet(sets_,setShown_)){
   title=SetLabel(*set);
   rows.push_back(ChoiceRow(NeedsMenu("set-watch-all",loc::T("replays.watch_set"),loc::T("replays.watch_set_detail"),idle,r.ready)));
   for(const auto* game:set->games){
    // A game here watches the set from it on, ahead of watching it alone.
    MenuEntry row=ReplayRow(v,*game,idle);
    row.choices.insert(row.choices.begin(),NeedsMenu("set-from",loc::T("replays.watch_from"),loc::T("replays.watch_from_detail"),idle,r.ready));
    if(row.chosen=="watch")row.chosen="set-from";
    rows.push_back(std::move(row));
   }
   }
 }else if(screen=="replay-playlist"){
  title=loc::T("replays.playlist_title");
  PlaylistRows(v,rows,idle);
 }else{
  title=loc::T("replays.title");
  // A running export comes first: how far it has got, and Cancel while
  // cancelling can still keep its video from being made.
  if(r.exportStage!=replay::ExportStage::None){
   rows.push_back(InfoRow("export-progress",loc::T("export.running"),ExportStageText(r.exportStage,r.exportFrames,r.exportTotal),loc::T("export.running_detail")));
   if(replay::ExportCancellable(r.exportStage))rows.push_back(ConfirmRow("export-cancel",loc::T("export.cancel"),loc::T("export.cancel_detail")));
  }
  if(!r.link.empty()){
   // A link names a file and nothing is played on its word: Select asks. A set's pack is
   // imported, not played; any other replay may be either.
   rows.push_back(Row("replay-link",loc::T("replays.link"),loc::Tf("replays.link_detail",r.link)));
   rows.back().detailText=DetailText::Name;NoteUserText(r.link);
   const bool pack=replay_link::IsSetPack(r.link);
   if(!pack)rows.back().choices.push_back(NeedsMenu("link-play",loc::T("replays.link_play"),loc::T("replays.watch_detail"),idle,r.ready));
   rows.back().choices.push_back({"link-import",loc::T("replays.link_import"),loc::T("replays.link_import_detail")});
   rows.back().choices.push_back({"link-dismiss",loc::T("replays.link_dismiss"),loc::T("replays.link_dismiss_detail")});
   rows.back().chosen=pack?"link-import":idle&&r.ready?"link-play":"link-dismiss";
  }
  // Watch set plays a game at a time, and Export set videos sets one up at a
  // time: the next one is a press away when the last one ends.
  if(!queue_.Empty()&&!playlist_.Running())rows.push_back(Row("set-next",loc::Tf(queue_.Exporting()?"replays.next_video":"replays.next_game",queue_.Position(),queue_.Total()),
   loc::T(queue_.Exporting()?"replays.next_video_detail":"replays.watch_detail"),queue_.Exporting()?idle:idle&&queue_.Ready(v)));
  // Import replay is always here: a replay or set pack saved from a site or Discord goes in through the
  // file picker (or dropped on the game window), whatever is in the list. The picker is mouse and keyboard.
  rows.push_back(Row("replay-import",loc::T("replays.import"),loc::T(v.services.canPickFiles?"replays.import_detail":"replays.import_fullscreen"),v.services.canPickFiles&&!v.services.picking));
  // The game's own replay list, where it has one.
  if(v.replayGameList)rows.push_back(Row("replay-log",loc::T("replays.open_log"),loc::T(idle?"replays.open_log_detail":"replays.open_log_room"),idle&&r.ready));
  rows.push_back(Row("replay-folder",loc::T("replays.open_folder"),v.services.lastAction==platform::ServiceAction::OpenReplayFolder&&!v.services.message.empty()?v.services.message:loc::T("replays.open_folder_detail"),!v.services.pending));
  if(!r.archive||r.archive->empty()){
   if(r.playlist)rows.push_back(Row("replay-playlist",loc::Tf("replays.playlist_row",playlist_.Size()),loc::T("replays.playlist_row_detail")));
   rows.push_back(InfoRow("replay-none",loc::T("replays.empty"),"",loc::T("replays.empty_detail")));
  }else{
   // Show and Search narrow the list (ReplayShown); with nothing left it says so.
   FilterRows(rows);
   if(r.playlist)rows.push_back(Row("replay-playlist",loc::Tf("replays.playlist_row",playlist_.Size()),loc::T("replays.playlist_row_detail")));
   // A row is its file, not its place: the list is listed again while a row's choices are open.
   // A row is always open: reading its inputs needs nothing of the game. What does is each choice's own.
   const std::size_t before=rows.size();
   for(const auto* replay:Shown(v)){rows.push_back(ReplayRow(v,*replay,idle));rows.back().height=kCardHeight;}
   NoneShownRow(rows,before);
  }
 }
 return rows;
}
// A replay's row, on Replays and on its set's own screen.
MenuEntry ReplaysPanel::ReplayRow(const ShellView& v,const platform::replays::ArchivedReplay& replay,bool idle) const {
 const auto& r=v.replays;
 MenuEntry row=Row("replay:"+PathOf(replay),ReplayRowLabel(replay),loc::T(r.ready?"replays.row_detail":"replays.not_ready"));
 // The label carries the players' own names, the portraits their fighters. The value says what Ember knows about it.
 row.userText=true;for(const auto& name:replay.names)NoteUserText(name);
 const auto known=[&](int side){return ember::ValidFighter(replay.fighters[side])?replay.fighters[side]:-1;};
 row.fighter1=known(0);row.fighter2=known(1);
 row.value=ReplayTagsText(replay);
 // The score leads the value; the replay's own account of the match leads the detail.
 if(const auto& summary=replay.summary){
  const std::string score=ScoreText(*summary);
  if(!score.empty())row.value=row.value.empty()?score:score+" · "+row.value;
  std::string said=MatchText(*summary);
  for(int side=0;side<2;side++)said+="\n"+ReplayPlayerName(replay.names,side)+": "+
   (ember::ValidFighter(replay.partners[side])?ReplayTeamName(replay.fighters[side],replay.partners[side]):LookText(summary->players[side]));
  row.detail=said+"\n\n"+row.detail;row.detailText=DetailText::Name;
 }
 // Select offers playback, adding to the Battle Log, exporting video, reading inputs, or its file in Explorer:
 // each the game offers (ShellView's replay capabilities).
 row.choices={NeedsMenu("watch",loc::T("replays.watch"),loc::T("replays.watch_detail"),idle,r.ready)};
 if(v.replayMeter)row.choices.push_back(NeedsMenu("watch-meter",loc::T("replays.watch_meter"),loc::T("replays.watch_meter_detail"),idle,r.ready));
 if(v.replayGameList)row.choices.push_back(NeedsMenu("add",loc::T("replays.add"),loc::T("replays.add_detail"),true,r.ready));
 if(v.replayVideo)row.choices.push_back(NeedsMenu("export",loc::T("replays.export_gpu"),loc::T("replays.export_gpu_detail"),idle,r.ready));
 if(v.replays.playlist){
  const bool queued=playlist_.Contains("local:"+PathOf(replay));
  const bool free=!playlist_.Running();
  row.choices.push_back({queued?"playlist-remove":"playlist-add",loc::T(queued?"replays.playlist_remove":"replays.playlist_add"),
   loc::T(free?(queued?"replays.playlist_remove_detail":"replays.playlist_add_detail"):"replays.playlist_busy"),free});
 }
 if(v.replayInputs)row.choices.push_back({"inputs",loc::T("replays.inputs"),loc::T("replays.inputs_detail")});
 row.choices.push_back({"keep",loc::T(replay.kept?"replays.unkeep":"replays.keep"),loc::T(replay.kept?"replays.unkeep_detail":"replays.keep_detail")});
 // A replay that ended early is what a crash report wants beside it: its folder is where the player picks it up.
 row.choices.push_back({"show-folder",loc::T("replays.show_folder"),loc::T(replay.endedEarly?"replays.show_folder_ended_early_detail":"replays.show_folder_detail"),!v.services.pending});
 // A player's sets are found in the public archive, which only a game whose bridge keeps one has (ShellView::offersArchive).
 if(v.offersArchive)for(auto& find:FindChoices(replay.names))row.choices.push_back(std::move(find));
 for(auto& card:CardChoices(replay.names))row.choices.push_back(std::move(card));
 // Where nothing plays now, what can be done anyway: its inputs, or else its mark.
 row.chosen=!r.ready?(v.replayInputs?"inputs":"keep"):idle?"watch":v.replayGameList?"add":"keep";
 return row;
}
// The Inputs and stats screen: the replay's own label and length, for each
// player the look and what was pressed, and a row a round whose Select opens
// the round's inputs in the reader. Until the match for that file is handed
// over the screen says it is being read.
void ReplaysPanel::InputsRows(const ShellView& v,std::vector<MenuEntry>& rows) const {
 namespace in=replayinputs;
 const auto& completion=v.replays.detail;
 try {
 if(completion.revision!=inputsRevision_||completion.state==replayinputs::DetailState::Pending){rows.push_back(InfoRow("inputs-reading",loc::T("inputs.reading"),"",loc::T("replays.inputs_detail")));return;}
 if(completion.state!=replayinputs::DetailState::Ready||!completion.value||completion.value->file!=inputsFile_){rows.push_back(InfoRow("inputs-none",loc::T("inputs.unreadable"),"",loc::T("inputs.unreadable_detail")));return;}
 const auto& detail=*completion.value;
 const in::Match& match=detail.match;
 const in::Summary& summary=detail.summary;
 const std::string score=ScoreText(summary);
 rows.push_back(InfoRow("inputs-replay",ReplayLabel(detail.label,detail.names,detail.fighters,detail.partners),(score.empty()?"":score+"  ")+MatchText(summary),loc::T("replays.inputs_detail")));
 rows.back().userText=true;
 for(int side=0;side<2;side++){
  std::uint64_t presses=0;for(const auto count:summary.stats[side].presses)presses+=count;
  const auto team=ReplayTeamName(detail.fighters[side],detail.partners[side]);
  const auto look=ember::ValidFighter(detail.partners[side])?std::string():LookText(summary.players[side])+". ";
  rows.push_back(InfoRow("inputs-p"+std::to_string(side+1),loc::Tf("replays.player",ReplayPlayerName(detail.names,side),team),loc::Tf("inputs.presses_value",presses),look+PressesText(summary.stats[side])+". "+ActivityText(summary.stats[side])));
  rows.back().userText=!detail.names[side].empty();
 }
 for(std::size_t round=0;round<match.rounds.size();round++){
  const std::size_t number=round+1;
  auto row=Row("inputs-round-"+std::to_string(number),loc::Tf("inputs.round",number),std::string(loc::T("inputs.legend"))+"\n\n"+detail.logs[round]);
  row.value=in::Clock(match.rounds[round].frames);row.reading=true;
  rows.push_back(std::move(row));
 }
 }catch(...){
  // Preserve nightly's no-partial-detail boundary if constructing UI text
  // fails after the worker has successfully prepared the replay.
  rows.clear();rows.push_back(InfoRow("inputs-none",loc::T("inputs.unreadable"),"",loc::T("inputs.unreadable_detail")));
 }
}
// The caption an export starts from: the names Ember noted, the date on one
// line, Ember's mark, and the set so far, each part on or off as the player
// last left it (`saved`): the games of its set (ReplaySets.hxx) before it, by
// who won each. Names and set start off when Ember knows neither. The line
// has no score: it is shown from the first frame, and would tell the winner.
void ReplaysPanel::ExportCaption(const ShellView&,const netplay::PlayerPreferences& saved,const platform::replays::ArchivedReplay& replay,replay::Caption& caption,bool& meter) const {
 caption=replay::Caption{};
 caption.name[0]=replay.names[0];caption.name[1]=replay.names[1];
 const bool named=!replay.names[0].empty()&&!replay.names[1].empty();
 caption.names=saved.exportNames&&named;
 caption.text=replay.label.substr(0,10);
 caption.line=saved.exportLine;caption.mark=saved.exportMark;meter=saved.exportMeter;
 if(named)for(const auto& set:sets_){
  const auto at=std::find(set.games.begin(),set.games.end(),&replay);
  if(at==set.games.end())continue;
  const auto wins=Wins(set.games,static_cast<std::size_t>(at-set.games.begin()),replay.names[0]);
  caption.wins[0]=wins.first;caption.wins[1]=wins.second;break;
 }
 caption.set=saved.exportSet&&caption.wins[0]+caption.wins[1]>0;
 // The classes the replay noted go on the names' plates, as they do while it is watched.
 replay::SetCaptionClasses(caption,replay.classes,saved.classEmblems);
}
void ReplaysPanel::OpenExport(const ShellView& v,const netplay::PlayerPreferences& saved,const platform::replays::ArchivedReplay& replay) {
 exportPath_=PathOf(replay);
 ExportCaption(v,saved,replay,caption_,meter_);
}
// The caption an unattended playlist render gives a queued entry.
replay::Caption ReplaysPanel::QueuedCaption(const ShellView& v,const netplay::PlayerPreferences& saved,const QueuedGame& entry,bool& meter) const {
 if(!entry.Archived())if(const auto* shown=Find(v,entry.path)){replay::Caption caption;ExportCaption(v,saved,*shown,caption,meter);return caption;}
 replay::Caption caption;
 caption.name[0]=entry.names[0];caption.name[1]=entry.names[1];
 const bool named=!entry.names[0].empty()&&!entry.names[1].empty();
 caption.names=saved.exportNames&&named;
 caption.text=(entry.date.empty()?entry.label:entry.date).substr(0,10);
 caption.line=saved.exportLine;caption.mark=saved.exportMark;meter=saved.exportMeter;
 replay::SetCaptionClasses(caption,entry.classes,saved.classEmblems);
 caption.set=false;
 return caption;
}
// The set's next game's caption screen, its set score counted from the
// games before it (OpenExport); Generate there makes its video.
void ReplaysPanel::NextVideo(const ShellView& v,const netplay::PlayerPreferences& saved,MenuNavigation& nav) {
 if(const auto* shown=Find(v,queue_.Front().path)){OpenExport(v,saved,*shown);nav.Push("replay-export");}
}
// A set's games queued to watch or, with `exporting`, to make videos of.
void ReplaysPanel::QueueSet(const ShellView& v,const Set& set,bool exporting,std::size_t from) {
 std::vector<QueuedGame> games;
 for(const auto* game:set.games)games.push_back(QueuedFromReplay(v,*game));
 queue_.Fill(std::move(games),exporting,from);setStep_=SetStep::Manual;
}
// The front game of the queue starts, once the game takes a replay.
void ReplaysPanel::StartNext(const ShellView& v,const Submit& submit,std::string& error) {
 if(!queue_.StartNext(v,submit))error=loc::T("error.queue_failed");
}
void ReplaysPanel::WatchSet(const ShellView& v,const Set& set,std::size_t from,const Submit& submit,std::string& error) {
 if(!v.replays.ready)return;
 QueueSet(v,set,false,from);
 StartNext(v,submit,error);
}
void ReplaysPanel::Watch(const ShellView& v,const std::string& path,bool meter,const Submit& submit,std::string& error) {
 commands::Replay r;r.generation=v.session.generation;r.replay={replay::Mode::Watch,path,WatchCaptionOf(v,path)};r.replay.meter=meter;
 const auto id=queue_.PeekId();r.replay.id=id;
 if(!submit(std::move(r))){error=loc::T("error.queue_failed");return;}
 queue_.CommitId(id);
}
// Sends the export set up: the replay, its caption and the frame meter row.
bool ReplaysPanel::Generate(const ShellView& v,const Submit& submit) {
 const auto id=queue_.PeekId();
 commands::Replay r;r.generation=v.session.generation;r.replay={replay::Mode::Export,exportPath_,caption_};r.replay.meter=meter_;r.replay.id=id;
 if(!submit(std::move(r)))return false;
 queue_.CommitId(id);
 // The queue's set front, sent: the end of this export is what takes it out of the queue.
 if(queue_.Exporting()&&exportPath_==queue_.Front().path){setStep_=SetStep::Sent;sentExport_=id;}
 return true;
}
bool ReplaysPanel::PlaylistEntryAvailable(const ShellView& v,const QueuedGame& entry) const {
 if(entry.Archived())return !entry.bridge.empty()&&!entry.url.empty()&&!entry.digest.empty();
 return !v.replays.archive||Find(v,entry.path)!=nullptr;
}
// The Playlist page: progress, the last run's summary, the run/edit actions, and
// the ordered selection with move and remove on each entry.
void ReplaysPanel::PlaylistRows(const ShellView& v,std::vector<MenuEntry>& rows,bool idle) const {
 const bool busy=playlist_.Running();
 if(busy){
  std::string label,value,detail=playlist_.CurrentLabel();
  if(playlist_.Kind()==ReplayPlaylist::Run::Watch){
   label=loc::Tf("replays.playlist_playing",(std::min)(playlist_.Total(),playlist_.Played()+playlist_.Skipped()+1),playlist_.Total());
  }else if(playlist_.Kind()==ReplayPlaylist::Run::SeparateExport){
   label=loc::Tf("replays.playlist_rendering",(std::min)(playlist_.Total(),playlist_.Played()+playlist_.Skipped()+1),playlist_.Total());
   value=ExportStageText(v.replays.exportStage,v.replays.exportFrames,v.replays.exportTotal);
  }else{
   label=loc::Tf("replays.playlist_combining",(std::min)(playlist_.Total(),playlist_.Cursor()+1),playlist_.Total());
   value=ExportStageText(v.replays.exportStage,v.replays.exportFrames,v.replays.exportTotal);
  }
  if(!detail.empty()){NoteUserText(detail);rows.push_back(InfoRow("playlist-progress",label,value,detail));rows.back().detailText=DetailText::Name;}
  else rows.push_back(InfoRow("playlist-progress",label,value,loc::T("replays.playlist_running_detail")));
  rows.push_back(ConfirmRow("playlist-stop",loc::T("replays.playlist_stop"),
   loc::T(playlist_.Kind()==ReplayPlaylist::Run::Watch?"replays.playlist_stop_watch_detail":"replays.playlist_stop_render_detail")));
 }else if(playlist_.Result()!=ReplayPlaylist::End::None){
  const std::string summary=PlaylistSummaryText();
  rows.push_back(InfoRow("playlist-summary",loc::T("replays.playlist_summary_label"),summary,summary));
 }
 if(!busy){
  const char* blocked=!idle?"replays.open_log_room":!v.replays.ready?"replays.not_ready":playlist_.Empty()?"replays.playlist_empty":nullptr;
  const auto command=[&](const char* id,const char* label,const char* detail){
   rows.push_back(Row(id,loc::T(label),blocked?loc::T(blocked):loc::T(detail),blocked==nullptr));
  };
  command("playlist-play","replays.playlist_play","replays.playlist_play_detail");
  if(v.replayVideo){
   command("playlist-render-separate","replays.playlist_render_separate","replays.playlist_render_separate_detail");
   command("playlist-render-combined","replays.playlist_render_combined","replays.playlist_render_combined_detail");
  }
  rows.push_back(Row("playlist-clear",loc::T("replays.playlist_clear"),loc::T("replays.playlist_clear_detail"),!playlist_.Empty()));
 }
 const std::size_t count=playlist_.Size();
 if(!count)rows.push_back(InfoRow("playlist-empty",loc::T("replays.playlist_empty"),"",loc::T("replays.playlist_empty_detail")));
 for(std::size_t i=0;i<count;i++){
  const QueuedGame& game=playlist_.At(i);
  const bool available=PlaylistEntryAvailable(v,game);
  const std::string entryKey=game.Key();
  const std::string key="playlist:"+entryKey;
  const std::string label=game.label.empty()?entryKey:game.label;
  MenuEntry row=Row(key,label,loc::T(!available?"replays.playlist_unavailable_detail":busy?"replays.playlist_entry_busy_detail":"replays.playlist_entry_detail"));
  row.userText=true;for(const auto& name:game.names)NoteUserText(name);NoteUserText(label);
  row.detailText=DetailText::Name;
  const auto known=[&](int side){return ember::ValidFighter(game.fighters[side])?game.fighters[side]:-1;};
  row.fighter1=known(0);row.fighter2=known(1);
  row.value=available?loc::Tf("replays.playlist_position",i+1,count):std::string(loc::T("replays.playlist_unavailable"));
  if(!game.Archived()&&available)row.height=kCardHeight;
  if(busy)row.info=true;
  else{
   row.choices={{"playlist-move-up",loc::T("replays.playlist_move_up"),loc::T("replays.playlist_move_up_detail"),i>0},
    {"playlist-move-down",loc::T("replays.playlist_move_down"),loc::T("replays.playlist_move_down_detail"),i+1<count},
    {"playlist-remove",loc::T("replays.playlist_remove"),loc::T("replays.playlist_remove_detail"),true}};
   row.chosen=i>0?"playlist-move-up":i+1<count?"playlist-move-down":"playlist-remove";
  }
  rows.push_back(std::move(row));
 }
}
std::string ReplaysPanel::PlaylistSummaryText() const {
 const auto kind=playlist_.Kind();
 const auto result=playlist_.Result();
 if(result==ReplayPlaylist::End::Refused)return loc::T("error.queue_failed");
 if(result==ReplayPlaylist::End::Unavailable)return loc::T(kind==ReplayPlaylist::Run::CombinedExport?"replays.playlist_render_unavailable_combined":"replays.playlist_render_unavailable");
 const bool watch=kind==ReplayPlaylist::Run::Watch;
 if(result==ReplayPlaylist::End::Done)return watch?loc::Tf("replays.playlist_watch_done",playlist_.Played(),playlist_.Skipped()):
  loc::Tf("replays.playlist_render_done",playlist_.Played(),playlist_.Skipped());
 if(result==ReplayPlaylist::End::Stopped||result==ReplayPlaylist::End::Failed){
  if(watch){
   return loc::Tf("replays.playlist_watch_stopped",playlist_.Played(),playlist_.Skipped(),playlist_.Remaining());
  }
  if(kind==ReplayPlaylist::Run::CombinedExport)return loc::Tf("replays.playlist_render_combined_stopped",playlist_.Played(),playlist_.Total());
  return loc::Tf("replays.playlist_render_stopped",playlist_.Played(),playlist_.Remaining());
 }
 return {};
}
bool ReplaysPanel::CancelPlaylist(const ShellView& v,const Submit& submit,std::string* error) {
 const auto cancel=playlist_.PendingCancel();
 if(!cancel.Needed())return true;
 commands::Replay r;r.generation=v.session.generation;r.replay.mode=replay::Mode::CancelExport;
 if(cancel.id)r.replay.id=cancel.id;else r.replay.batch.id=cancel.batchId;
 if(!submit(std::move(r))){if(error)*error=loc::T("error.queue_failed");return false;}
 playlist_.CancelSent();
 return true;
}
void ReplaysPanel::StartPlaylist(ReplayPlaylist::Run run,const ShellView& v,const netplay::PlayerPreferences& saved,const Submit& submit,std::string& error) {
 if(playlist_.Running()||playlist_.Empty())return;
 if(v.session.room!=netplay::RoomState::Idle){error=loc::T("replays.open_log_room");return;}
 if(!v.replays.ready){error=loc::T("replays.not_ready");return;}
 playlist_.Start(run);
 UpdatePlaylist(v,saved,submit);
 if(playlist_.Result()==ReplayPlaylist::End::Refused)error=loc::T("error.queue_failed");
}
void ReplaysPanel::StopPlaylist(const ShellView& v,const Submit& submit,std::string& error) {
 if(!playlist_.Running())return;
 playlist_.Stop(!v.archiveFetch.fetching.empty());
 CancelPlaylist(v,submit,&error);
}
void ReplaysPanel::UpdatePlaylist(const ShellView& v,const netplay::PlayerPreferences& saved,const Submit& submit) {
 if(!playlist_.Running())return;
 if(playlist_.PendingCancel().Needed()){CancelPlaylist(v,submit);return;}
 playlist_.Consume(v);
 const auto* entry=playlist_.Next([&](const QueuedGame& game){return PlaylistEntryAvailable(v,game);});
 if(!entry){CancelPlaylist(v,submit);return;}
 if(v.session.room!=netplay::RoomState::Idle||!v.replays.ready||!v.archiveFetch.fetching.empty()||
    v.replays.exportStage!=replay::ExportStage::None)return;
 replay::Request request;
 request.id=queue_.PeekId();
 if(playlist_.Kind()==ReplayPlaylist::Run::Watch){
  request.mode=replay::Mode::Watch;
  request.caption=entry->caption;
 }else{
  request.mode=replay::Mode::Export;
  request.caption=QueuedCaption(v,saved,*entry,request.meter);
  if(playlist_.Kind()==ReplayPlaylist::Run::CombinedExport){
   request.batch.id=playlist_.BatchId()?playlist_.BatchId():request.id++;
   request.batch.index=static_cast<std::uint32_t>(playlist_.Cursor());
   request.batch.count=static_cast<std::uint32_t>(playlist_.Size());
  }
 }
 const auto id=request.id,batch=request.batch.id;
 if(submit(ReplayCommandFor(v,*entry,std::move(request)))){
  queue_.CommitId(id);
  playlist_.Accept(id,batch);
 }else{
  playlist_.Refuse();
  CancelPlaylist(v,submit);
 }
}
bool ReplaysPanel::Activate(const MenuAction& a,const ShellView& v,const netplay::PlayerPreferences& saved,MenuNavigation& nav,const Submit& submit,std::string& error) {
 // Any other request from these screens takes the status line back from Show in folder.
 if(a.id=="cap-generate"||a.id=="export-cancel"||a.id=="replay-log"||a.id.compare(0,9,"playlist-")==0)folderAsked_=setAsked_=importAsked_=false;
 if(a.id=="replay-playlist"){nav.Push("replay-playlist");return true;}
 if(a.id=="playlist-play"){StartPlaylist(ReplayPlaylist::Run::Watch,v,saved,submit,error);return true;}
 if(a.id=="playlist-render-separate"){StartPlaylist(ReplayPlaylist::Run::SeparateExport,v,saved,submit,error);return true;}
 if(a.id=="playlist-render-combined"){StartPlaylist(ReplayPlaylist::Run::CombinedExport,v,saved,submit,error);return true;}
 if(a.id=="playlist-stop"){StopPlaylist(v,submit,error);return true;}
 if(a.id=="playlist-clear"){
  if(!playlist_.Running())playlist_.Clear();
  return true;
 }
 if(a.id=="set-watch-all"){
  if(const Set* set=FindSet(sets_,setShown_))WatchSet(v,*set,0,submit,error);
  return true;
 }
 if(a.id=="set-next"){
  if(queue_.Exporting())NextVideo(v,saved,nav);
  else StartNext(v,submit,error);
  return true;
 }
 if(a.id=="cap-generate"){
  if(!Generate(v,submit))error=loc::T("error.queue_failed");else nav.Return();
  return true;
 }
 if(a.id=="export-cancel"){
  // Confirmed on the row. The game keeps no video of it; the notice says so once the encoder has gone.
  if(playlist_.Running()&&playlist_.Kind()!=ReplayPlaylist::Run::Watch){StopPlaylist(v,submit,error);return true;}
  commands::Replay r;r.generation=v.session.generation;r.replay.mode=replay::Mode::CancelExport;
  if(!submit(std::move(r)))error=loc::T("error.queue_failed");
  return true;
 }
 if(a.id=="replay-import"){
  // The picker opens in its own window; the files it returns go to the game's import queue.
  folderAsked_=setAsked_=importAsked_=false;
  commands::Service r;r.generation=v.session.generation;r.service=platform::ServiceAction::PickReplays;
  if(!submit(std::move(r)))error=loc::T("error.queue_failed");
  return true;
 }
 if(a.id=="replay-filter"){nav.Push("replay-filter");return true;}
 if(a.id=="rf-reset"){fighters_=0;side_=0;show_={};sort_={};return true;}
 if(const auto fighter=FilterFighter(a.id)){fighters_^=std::uint64_t(1)<<*fighter;return true;}
 if(a.id=="replay-log"){commands::Replay r;r.generation=v.session.generation;r.replay.mode=replay::Mode::OpenLog;if(!submit(std::move(r)))error=loc::T("error.queue_failed");return true;}
 return false;
}
bool netplay::PlayerPreferences::* ReplaysPanel::Accept(const MenuAction& a) {
 using P=netplay::PlayerPreferences;
 // Each on/off row and the saved choice it leaves for the next export.
 const struct{const char* id;bool* part;bool P::* saved;} toggles[]={
  {"cap-names",&caption_.names,&P::exportNames},{"cap-line",&caption_.line,&P::exportLine},{"cap-set",&caption_.set,&P::exportSet},
  {"cap-mark",&caption_.mark,&P::exportMark},{"cap-meter",&meter_,&P::exportMeter}};
 // A press that changes nothing on screen (Left on a row already Off) saves nothing.
 for(const auto& toggle:toggles)if(a.id==toggle.id){const bool on=a.delta>0;if(*toggle.part==on)return nullptr;*toggle.part=on;return toggle.saved;}
 if(a.id=="rf-show")show_=Stepped(show_,a.delta);
 else if(a.id=="rf-sort")sort_=Stepped(sort_,a.delta);
 else if(a.id=="rf-side")side_=StepWord(side_,a.delta,std::size(kReplaySideKeys));
 else if(a.id=="replay-search")search_=a.text;
 else if(a.id=="cap-name1")caption_.name[0]=a.text;else if(a.id=="cap-name2")caption_.name[1]=a.text;
 else if(a.id=="cap-text")caption_.text=a.text;
 else if(a.id=="cap-set1"||a.id=="cap-set2"){
  // Left and Right step the wins; Select types them (the editor opens empty), and anything but a number keeps them.
  int& wins=caption_.wins[a.id=="cap-set2"];
  if(a.kind!=MenuAction::TextAccepted)wins=(std::max)(0,(std::min)(MaxWins,wins+a.delta));
  else if(const auto typed=TypedWins(a.text))wins=*typed;
 }
 return nullptr;
}
void ReplaysPanel::Choose(const MenuAction& a,const ShellView& v,const netplay::PlayerPreferences& saved,MenuNavigation& nav,const Submit& submit,std::string& error) {
 if(a.id.compare(0,9,"playlist:")==0){
  const std::string key=a.id.substr(9);
  if(a.text=="playlist-remove")playlist_.Remove(key);
  else if(a.text=="playlist-move-up")playlist_.Move(key,-1);
  else if(a.text=="playlist-move-down")playlist_.Move(key,1);
  return;
 }
 if(a.id=="replay-link"){
  folderAsked_=setAsked_=importAsked_=false;
  commands::Replay r;r.generation=v.session.generation;
  bool commit=false;
  std::uint64_t id=0;
  if(a.text=="link-play"){r.replay={replay::Mode::Watch,v.replays.link,WatchCaptionOf(v,v.replays.link)};id=queue_.PeekId();r.replay.id=id;commit=true;}
  else if(a.text=="link-import")r.replay={replay::Mode::Import,v.replays.link};
  else r.replay.mode=replay::Mode::DismissLink;
  if(!submit(std::move(r))){error=loc::T("error.queue_failed");return;}
  if(commit)queue_.CommitId(id);
  return;
 }
 if(a.id.compare(0,4,"set:")==0){
  const std::string id=a.id.substr(4);
  if(const Set* found=FindSet(sets_,id)){
   const Set& set=*found;
   if(a.text=="set-pick"){setShown_=id;nav.Push("replay-set");}
   else if(a.text=="set-pack"){
    folderAsked_=importAsked_=false;setAsked_=true;setNoticeAsked_=v.replays.setNotices;
    commands::Tournament r;
    r.tournament.op=netplay::tournament::Command::Op::SavePack;r.tournament.bridgeId=set.bridgeId;r.tournament.matchId=set.matchId;
    if(!submit(std::move(r))){setAsked_=false;error=loc::T("error.queue_failed");}
   }else if(a.text=="set-export"){
    // The first game's caption now; each next one from the Next video row on Replays.
    QueueSet(v,set,true);
    NextVideo(v,saved,nav);
   }else if(a.text=="set-playlist"){
    std::vector<QueuedGame> games;
    for(const auto* game:set.games)games.push_back(QueuedFromReplay(v,*game));
    playlist_.Add(games);
   }else if(a.text=="set-watch"){
    // The first game now; each next one from the Next game row on Replays, where the log comes back to.
    WatchSet(v,set,0,submit,error);
   }
  }
  return;
 }
 if(a.id.compare(0,7,"replay:")!=0)return;
 const std::string path=a.id.substr(7);
 folderAsked_=a.text=="show-folder";setAsked_=importAsked_=false;
 if(a.text=="playlist-add"){
  if(const auto* shown=Find(v,path))playlist_.Add({QueuedFromReplay(v,*shown)});
  return;
 }
 if(a.text=="playlist-remove"){playlist_.Remove("local:"+path);return;}
 // Anything else asked of a replay ends the ad hoc set being watched; the
 // saved playlist lives apart and survives Keep, Inputs and Show in folder.
 if(a.text!="keep"&&a.text!="inputs"&&a.text!="show-folder"){
  queue_.Clear();setStep_=SetStep::Manual;
 }
 if(a.text=="show-folder"){
  // Explorer opens on the replay's own folder: the archive, or a usf4-replay-saver folder in it.
  commands::Service r;r.generation=v.session.generation;r.service=platform::ServiceAction::ShowReplayFile;r.servicePath=path;
  if(!submit(std::move(r))){folderAsked_=false;error=loc::T("error.queue_failed");}
 }else if(a.text=="keep"){
  // The mark goes on or comes off; the listing that follows shows it.
  if(const auto* shown=Find(v,path)){commands::Replay r;r.generation=v.session.generation;r.replay={replay::Mode::Keep,path};r.replay.keep=!shown->kept;if(!submit(std::move(r)))error=loc::T("error.queue_failed");}
 }else if(a.text=="inputs"){
  // Nothing is sent to the game: the screen names the file and is handed its match (InputsFile).
  if(Find(v,path)){inputsFile_=path;++inputsRevision_;nav.Push("replay-inputs");}
 }else if(a.text=="export"){
  // The caption is set up first; Generate on that screen sends the export.
  if(const auto* shown=Find(v,path)){OpenExport(v,saved,*shown);nav.Push("replay-export");}
 }else if(a.text=="set-from"){
  // The set screen's game: it now, then the set's later games from the Next game row.
  if(const Set* set=FindSet(sets_,setShown_)){
   const auto at=std::find_if(set->games.begin(),set->games.end(),[&](const Replay* game){return PathOf(*game)==path;});
   if(at!=set->games.end())WatchSet(v,*set,static_cast<std::size_t>(at-set->games.begin()),submit,error);
  }
 }else if(v.replays.ready&&(a.text=="watch"||a.text=="watch-meter")){Watch(v,path,a.text=="watch-meter",submit,error);
 }else if(v.replays.ready){
  commands::Replay r;r.generation=v.session.generation;r.replay={replay::Mode::Add,path};
  if(!submit(std::move(r)))error=loc::T("error.queue_failed");
 }
}
std::optional<std::string> ReplaysPanel::PlayerToFind(const ShellView& v,const MenuAction& a) const {
 if(!v.offersArchive)return std::nullopt;
 const auto* shown=a.id.compare(0,7,"replay:")==0?Find(v,a.id.substr(7)):nullptr;
 return shown?FoundName(a.text,shown->names):std::nullopt;
}
std::optional<player_opening::Opening> ReplaysPanel::PlayerToOpen(const ShellView& v,const MenuAction& a) const {
 const auto side=CardSide(a.text);
 const auto* shown=side&&a.id.compare(0,7,"replay:")==0?Find(v,a.id.substr(7)):nullptr;
 if(!shown||shown->names[*side].empty())return std::nullopt;
 // A match on this PC knows its players by name and class; its flags were never kept.
 return player_opening::OpeningOfSide(shown->names[*side],CountryCode(),shown->classes[*side],shown->fighters[*side]);
}
bool ReplaysPanel::Status(const ShellView& v,const std::string& screen,std::string& status,Tone& tone) const {
 if((screen!="replays"&&screen!="replay-sets")||!status.empty())return false;
 // The picker is open: its words, until it closes.
 if(v.services.picking){status=loc::T("services.picking_replays");tone=Tone::Pending;return true;}
 // Files that wait for Ember's menus (a room or a match is in front) say so.
 if(v.replays.importWaiting>0){status=loc::Tf("replays.import_waiting",v.replays.importWaiting);tone=Tone::Pending;return true;}
 // A batch of imported files answers until the next request from these screens: working until
 // the game has ended that batch or a later one, then its own result.
 if(importAsked_){
  if(v.replays.importFinished<importSeen_){status=loc::T("replays.set_pack_working");tone=Tone::Pending;}
  else{status=v.replays.importNotice;tone=v.replays.importNoticeError?Tone::Error:Tone::Success;}
  return true;
 }
 // A set pack answers until the next request from these screens.
 if(setAsked_){
  if(v.replays.setNotices==setNoticeAsked_){status=loc::T("replays.set_pack_working");tone=Tone::Pending;}
  else{status=v.replays.setNotice;tone=v.replays.setNoticeError?Tone::Error:Tone::Success;}
  return true;
 }
 if(screen!="replays")return false;
 // Show in folder answers until the next request from this screen.
 const auto& services=v.services;
 if(folderAsked_&&services.lastAction==platform::ServiceAction::ShowReplayFile&&!services.message.empty()){
  status=services.message;tone=services.pending?Tone::Pending:services.succeeded?Tone::Success:Tone::Error;return true;
 }
 if(v.replays.notice.empty())return false;
 status=v.replays.notice;tone=v.replays.noticeError?Tone::Error:Tone::Success;return true;
}
std::vector<std::pair<std::string,std::string>> ReplaysPanel::Tabs(const ShellView& v) const {
 std::vector<std::pair<std::string,std::string>> tabs{{"replays",loc::T("replays.tab.matches")}};
 if(!sets_.empty())tabs.push_back({"replay-sets",loc::T("replays.tab.sets")});
 // The public archive's sets, where the game's bridge keeps one (ShellView::offersArchive).
 if(v.offersArchive)tabs.push_back({"replay-archive",loc::T("replays.tab.archive")});
 if(v.replayVideo&&(!exportPath_.empty()||(v.replays.archive&&!v.replays.archive->empty())))tabs.push_back({"replay-export",loc::T("export.title")});
 return tabs;
}
void ReplaysPanel::ExportFrom(const ShellView& v,const netplay::PlayerPreferences& saved,const std::string& focus) {
 const Replay* r=RowReplay(v,sets_,focus);
 if(!r&&exportPath_.empty()&&v.replays.archive&&!v.replays.archive->empty())r=&v.replays.archive->front();
 if(r)OpenExport(v,saved,*r);
}
bool ReplaysPanel::DrawCard(const ShellView& v,const MenuEntry& e,ImVec2 min,ImVec2 max) const {
 const Replay* r=RowReplay(v,sets_,e.id);
 if(!r)return false;
 auto* d=ImGui::GetWindowDrawList();const float s=Scale();const auto& c=v2::Colors();
 const bool set=e.id[0]=='s';
 // Keep the right edge for the position or status. On narrow cards put the date
 // under the matchup instead of crowding out both names.
 const bool playlist=e.id.compare(0,9,"playlist:")==0;
 const std::string tags=set?std::string():playlist?e.value:ReplayTagsText(*r);
 const float dateWidth=playlist?0.f:ImGui::CalcTextSize(r->label.c_str()).x;
 const float tagWidth=tags.empty()?0.f:v2::ChipWidth(tags)+14*s;
 // The players and the score between them (a set's by match); the fighters and how it went go under them.
 std::string score=r->summary?ScoreText(*r->summary):std::string();
 const Set* one=set?FindSet(sets_,e.id.substr(4)):nullptr;
 if(one){const auto wins=SetScore(*one);score=std::to_string(wins.first)+"-"+std::to_string(wins.second);}
 if(score.empty())score="-";
 const float top=min.y+10*s,face=max.y-min.y-16*s;
 float x=min.x+16*s;
 ImGui::PushFont(HeadingFont());
 const std::string a=ReplayPlayerName(r->names,0),b=ReplayPlayerName(r->names,1);
 const float aw=ImGui::CalcTextSize(a.c_str()).x,bw=ImGui::CalcTextSize(b.c_str()).x;
 const float scoreWidth=ImGui::CalcTextSize(score.c_str()).x;
 ImGui::PopFont();
 float right=max.x-16*s;
 const bool dateBelow=playlist||(!set&&right-x<aw+bw+scoreWidth+38*s+dateWidth+tagWidth);
 if(!dateBelow){
  d->AddText(ImVec2(right-dateWidth,min.y+(max.y-min.y-ImGui::GetFontSize())*.5f),c.muted,r->label.c_str());
  right-=dateWidth+14*s;
 }
 if(!tags.empty()){
  right-=tagWidth;
  v2::Chip(d,ImVec2(right+14*s,min.y+(max.y-min.y-ImGui::GetFontSize()*.78f-8*s)*.5f),tags,c.muted);
 }
 ImGui::PushFont(HeadingFont());
 float room=right-x-scoreWidth-24*s;
 // Spend only the space left after both names on portraits, never on just one side.
 if(room>=aw+bw+2*face+16*s&&ember::ValidFighter(r->fighters[0])&&ember::ValidFighter(r->fighters[1])){
  for(int fighter:r->fighters){
   DrawCharacterPortrait(fighter,ImVec2(x,min.y+8*s),ImVec2(x+face,min.y+8*s+face),c.frame);x+=face+4*s;
  }
  x+=8*s;
  room-=2*face+16*s;
 }
 // Give a longer name any room its opponent does not need.
 const std::string fa=FitLabel(a,room-(std::min)(room*.5f,bw)),fb=FitLabel(b,room-(std::min)(room*.5f,aw));
 for(const auto& name:r->names)NoteUserText(name);
 float at=x;
 d->AddText(ImVec2(at,top),c.text,fa.c_str());at+=ImGui::CalcTextSize(fa.c_str()).x+12*s;
 d->AddText(ImVec2(at,top),c.accent,score.c_str());at+=scoreWidth+12*s;
 d->AddText(ImVec2(at,top),c.text,fb.c_str());
 const float below=top+ImGui::GetFontSize()+4*s;
 ImGui::PopFont();
 // Under the names: the fighters with their Ultras, then how it went. A match goes round by round
 // with its length; a set gives its game count, then game by game.
 std::string sub=r->summary?FightersUltraText(*r,r->summary->players):FightersText(*r),went;
 if(one)went=e.detail+" \xC2\xB7 "+SetScoresText(*one);
 else if(dateBelow){
  went=r->label;
  if(r->summary)went+=" \xC2\xB7 "+replayinputs::Clock(r->summary->frames);
 }else if(!set&&r->summary){went=ScoreChangesText(*r->summary);went+=(went.empty()?"":" \xC2\xB7 ")+replayinputs::Clock(r->summary->frames);}
 d->AddText(ImVec2(x,below),c.text,FitLabel(sub,right-x).c_str());
 if(!went.empty())d->AddText(ImVec2(x,below+ImGui::GetFontSize()+3*s),c.muted,FitLabel(went,right-x).c_str());
 return true;
}
void ReplaysPanel::DrawDetail(const ShellView& v,const std::string& screen,const std::string& id,MenuNavigation& nav,const std::vector<MenuEntry>& rows) const {
 auto* d=ImGui::GetWindowDrawList();const float s=Scale();const auto& c=v2::Colors();
 if(screen=="replay-export"){
  // What the video will show, over a small screen: the names, the line, the set's score, Ember's mark and the frame meter.
  const auto p=ImGui::GetCursorScreenPos();const float w=ImGui::GetContentRegionAvail().x,h=w*9/16;
  const ImVec2 q(p.x+w,p.y+h);
  d->AddRectFilledMultiColor(p,q,c.header,c.header,c.panel,c.panel);
  d->AddRect(p,q,c.border,4*s,0,Hairline());
  for(const float side:{.3f,.7f})d->AddRectFilled(ImVec2(p.x+w*side-15*s,q.y-h*.16f-90*s*h/400),ImVec2(p.x+w*side+15*s,q.y-h*.16f),side<.5f?c.hover:c.button,4*s);
  d->AddRectFilled(ImVec2(p.x+w*.04f,p.y+h*.06f),ImVec2(p.x+w*.44f,p.y+h*.06f+10*s),c.accentLight);
  d->AddRectFilled(ImVec2(p.x+w*.56f,p.y+h*.06f),ImVec2(p.x+w*.96f,p.y+h*.06f+10*s),c.accentLight);
  if(caption_.names){
   for(const auto& name:caption_.name)NoteUserText(name);
   d->AddText(ImVec2(p.x+w*.04f,p.y+h*.15f),c.text,caption_.name[0].c_str());
   d->AddText(ImVec2(q.x-w*.04f-ImGui::CalcTextSize(caption_.name[1].c_str()).x,p.y+h*.15f),c.text,caption_.name[1].c_str());
  }
  const auto centred=[&](const std::string& text,float y,ImU32 ground,ImU32 ink){
   const float tw=ImGui::CalcTextSize(text.c_str()).x,cx=p.x+(w-tw)*.5f;
   if(ground)d->AddRectFilled(ImVec2(cx-8*s,y-2*s),ImVec2(cx+tw+8*s,y+ImGui::GetFontSize()+2*s),ground,3*s);
   d->AddText(ImVec2(cx,y),ink,text.c_str());
  };
  if(caption_.line){NoteUserText(caption_.text);centred(caption_.text,p.y+h*.14f,v2::color::Alpha(c.ink,.85f),c.text);}
  if(caption_.set)centred(std::to_string(caption_.wins[0])+" - "+std::to_string(caption_.wins[1]),p.y+h*.24f,0,c.accent);
  if(caption_.mark)v2::BrandMark(d,ImVec2(q.x-36*s,q.y-36*s),24*s);
  if(meter_)d->AddRectFilled(ImVec2(p.x+w*.06f,q.y-h*.04f-12*s),ImVec2(q.x-w*.06f,q.y-h*.04f),c.accentLight);
  ImGui::Dummy(ImVec2(w,h));
  return;
 }
 const Replay* r=RowReplay(v,sets_,id);
 const auto row=std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& e){return e.id==id;});
 if(!r||row==rows.end())return;
 const bool set=id[0]=='s';
 ImGui::PushFont(HeadingFont());
 for(const auto& name:r->names)NoteUserText(name);
 ImGui::TextWrapped("%s",set?row->label.c_str():loc::Tf("replays.fighters",ReplayPlayerName(r->names,0),ReplayPlayerName(r->names,1)).c_str());
 ImGui::PopFont();
 ImGui::Dummy(ImVec2(0,6*s));
 if(set){if(const Set* one=FindSet(sets_,id.substr(4)))v2::Fact(loc::T("replays.tab.matches"),std::to_string(one->games.size()));}
 else v2::Fact(loc::T("replays.fact.fighters"),FightersText(*r));
 v2::Fact(loc::T("replays.fact.played"),r->label);
 if(!set&&r->summary)v2::Fact(loc::T("replays.fact.length"),MatchText(*r->summary));
 // The big button watches now: the row's first choice, with Select still opening them all.
 DrawPrimaryChoice(nav,*row,rows);
}
} }
