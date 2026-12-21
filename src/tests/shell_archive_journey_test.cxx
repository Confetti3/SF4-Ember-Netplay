// Replays > Archive, the public replay archive in the game: the first page asked for once on a service the
// player trusts, the sets the listing holds as rows and what A offers on one, Watch now sending the download
// of the set's games in order, the filters page and the one page asked for after it, the next page at the end
// of the list, the states with their own words, and Find this player's sets from a row of Matches.
#include "public_rooms_journey_support.hxx"
#include "shell_replay_journey.hxx"
#include "../ui/ArchiveTab.hxx"
#include "../ui/ReplaySummaryText.hxx"
#include "../ui/CountryFlag.hxx"
#include "../ui/NameMarks.hxx"
#include "../ui/PublicRoomsPanel.hxx"
#include "../ui/ReplaysPanel.hxx"
#include <memory>
namespace {
namespace ar = sf4e::netplay::archive;
using Archived = sf4e::platform::replays::ArchivedReplay;

unsigned digests = 0;
std::string NewDigest() {
 char text[80];std::snprintf(text,sizeof(text),"%064x",++digests);return text;
}
ar::Game MakeGame(std::uint64_t at,const char* a,const char* b,int fighterA=0,int fighterB=1) {
 ar::Game game;game.digest=NewDigest();game.url="https://archive.example/games/"+game.digest+".emberreplay";
 game.savedAt=at;game.names[0]=a;game.names[1]=b;game.fighters={{fighterA,fighterB}};return game;
}
ar::Game InSet(std::uint64_t at,const char* set) {
 auto game=MakeGame(at,"Player 1","Player 2");game.set=set;game.event="Player 1's Cup";game.round="Top 8";game.phase="Winners";
 game.countries={{"GB","NL"}};game.classes={{7,0}};return game;
}
std::shared_ptr<const ar::Listing> ListedGames(std::vector<ar::Game> games,const std::string& next="") {
 auto listing=std::make_shared<ar::Listing>();listing->games=std::move(games);listing->next=next;
 listing->sets["emt_a"].score={{2,1}};listing->events={"Player 1's Cup"};listing->countries={"GB","NL"};
 listing->total=40;listing->matching=3;return listing;
}
ar::Filter NamedFilter(const char* text) {
 return ar::Filter::Named(text);
}

// The runtime's status as it is after a page is heard for `filter`.
void Hear(Journey& j,const ar::Filter& filter,std::shared_ptr<const ar::Listing> listing,bool loadingMore=false,bool moreFailed=false) {
 auto& status=j.h.view.archiveBrowse;
 status.bridge="brg_1";status.filter=filter;status.state=ar::Status::State::Listed;status.error.clear();
 status.listing=std::move(listing);status.loadingMore=loadingMore;status.moreFailed=moreFailed;++status.revision;j.h.Frame(0,2);
}
void HearFailure(Journey& j,const ar::Filter& filter,ar::Status::State state,const char* error) {
 auto& status=j.h.view.archiveBrowse;
 status.bridge="brg_1";status.filter=filter;status.state=state;status.error=error;status.listing.reset();++status.revision;j.h.Frame(0,2);
}
// The archive commands sent so far.
std::vector<const commands::ArchiveList*> Lists(const Journey& j) {
 std::vector<const commands::ArchiveList*> out;
 for(const auto& a:j.h.actions)if(const auto* list=As<commands::ArchiveList>(a))out.push_back(list);
 return out;
}
std::vector<const commands::ArchiveWatch*> Watches(const Journey& j) {
 std::vector<const commands::ArchiveWatch*> out;
 for(const auto& a:j.h.actions)if(const auto* watch=As<commands::ArchiveWatch>(a))out.push_back(watch);
 return out;
}
const MenuChoice* ChoiceOf(const MenuEntry& row,const char* id) {
 for(const auto& choice:row.choices)if(choice.id==id)return &choice;
 return nullptr;
}
std::vector<std::string> Choices(const MenuEntry& row) {
 std::vector<std::string> ids;for(const auto& choice:row.choices)ids.push_back(choice.id);return ids;
}
// Opens the Archive tab with a service the player trusts and lets the Ember ID answer.
void OpenArchive(Journey& j) {
 j.h.view.replays.ready=true;
 j.h.Screen("replay-archive");j.h.Frame(0,2);
 j.answerIdentityUntilIdle();j.h.Frame(0,2);
}
// Opens the row's choices, moves along them `steps` times and picks.
void PickChoice(Journey& j,const std::string& row,int steps) {
 j.h.Choose(row.c_str());
 for(int i=0;i<steps;++i)j.h.Press(MenuInput::Right);
 j.h.Press(MenuInput::Select);
}

// The first page is asked for once with nothing narrowed; the listing's sets are the rows, newest first, each
// with what A offers.
void ListingJourney() {
 Journey j;OpenArchive(j);
 Check(j.h.shell.Navigation().Screen()=="replay-archive","The Archive tab did not open");
 const auto first=Lists(j);
 Check(first.size()==1&&first[0]->bridge=="brg_1"&&!first[0]->retry&&!first[0]->profile&&!first[0]->filter.Active()&&first[0]->filter.order==ar::Order::Newest,
  "The first page was not asked for once on the service, with nothing narrowed");
 j.h.Frame(0,5);
 Check(Lists(j).size()==1,"The first page was asked for again before it was answered");
 Check(j.row("archive-filters")&&j.row("archive-loading")&&!j.row("archive-clear"),"A page loading did not show the Filters row and a loading row");
 Check(j.row("archive-filters")->value==loc::T("archive.filter_none"),"The Filters row did not say that nothing narrows the list");

 // A tournament set (its score the bridge's), an online pair's games, and one player's session.
 const auto game1=InSet(1800000300,"emt_a"),game0=InSet(1800000100,"emt_a");
 const auto pair2=MakeGame(1800000200,"Player 3","Player 4",2,3),pair1=MakeGame(1800000150,"Player 4","Player 3",3,2);
 const auto s3=MakeGame(1800000040,"Player 5","",9,10),s2=MakeGame(1800000020,"","Player 5",11,9);
 Hear(j,{},ListedGames({game1,pair2,pair1,game0,s3,s2}));
 Check(j.rows.size()>=4&&j.rows[0].id=="archive-filters"&&j.rows[1].id=="archive:emt_a"&&j.rows[2].id=="archive:"+pair2.digest&&j.rows[3].id=="archive:"+s3.digest,
  "The sets are not the rows, newest first");
 Check(!j.row("archive-loading")&&!j.row("archive-more")&&!j.row("archive-more-retry"),"A page that was heard still says it is loading");
 const auto& tournament=*j.row("archive:emt_a");
 Check(tournament.label=="Player 1 2-1 Player 2"&&tournament.userText&&tournament.Match()&&tournament.fighter1==0&&tournament.fighter2==1,"A tournament set's row does not name its players, score and fighters");
 Check(tournament.hint==loc::T("replays.pick_game")&&tournament.chosen=="archive-games","A set's row does not say that A opens its games");
 Check(Choices(tournament)==std::vector<std::string>({"archive-games","archive-watch","find-1","find-2","card-1","card-2"})&&ChoiceOf(tournament,"archive-watch")->enabled&&
  ChoiceOf(tournament,"archive-watch")->label==loc::T("replays.watch_set")&&ChoiceOf(tournament,"find-2")->label==loc::Tf("archive.find","Player 2"),"A set's row does not offer its games, to watch it, to find each player's sets and to open each player's card");
 Check(tournament.value.size()>0&&tournament.detail.find("Player 1's Cup")!=std::string::npos&&tournament.detail.find("Top 8")!=std::string::npos,"A tournament set's row does not say its event and round");
 const auto& pair=*j.row("archive:"+pair2.digest);
 Check(pair.label==loc::Tf("replays.fighters",std::string("Player 4"),std::string("Player 3"))&&pair.fighter1==3&&pair.fighter2==2,"Two players' online games are not a row of their names without a score");
 const auto& session=*j.row("archive:"+s3.digest);
 Check(session.label==loc::Tf("archive.session_label",std::string("Player 5"),2)&&Choices(session)==std::vector<std::string>({"archive-games","archive-watch","find-1","card-1"})&&session.fighter1==9&&session.fighter2==11,
  "One player's games are not a session row of that player alone");
 Check(ChoiceOf(session,"find-1")->label==loc::Tf("archive.find","Player 5"),"A session did not offer to find its player's sets");
 // The want goes again with each listing (the runtime decides what that asks for), and never by itself between.
 const auto sent=Lists(j).size();
 j.h.Frame(0,5);
 Check(Lists(j).size()==sent,"The same want was sent again with nothing changed");

 // Cards and the pane draw for the focused row (the harness draws them with no art).
 j.h.FocusOn(("archive:"+s3.digest).c_str());j.h.Frame(0,2);
 j.h.FocusOn("archive:emt_a");j.h.Frame(0,2);
}

// Watch now: the first game of the set is downloaded and then watched; Next game on Replays sends the next.
void WatchJourney() {
 Journey j;OpenArchive(j);
 j.h.view.preferences.classEmblems=true;
 const auto game1=InSet(1800000300,"emt_a"),game0=InSet(1800000100,"emt_a");
 Hear(j,{},ListedGames({game1,game0}));
 PickChoice(j,"archive:emt_a",1);
 auto watches=Watches(j);
 Check(watches.size()==1&&watches[0]->bridge=="brg_1"&&watches[0]->digest==game0.digest&&watches[0]->url==game0.url&&
  watches[0]->watch.mode==sf4e::replay::Mode::Watch&&watches[0]->watch.path.empty(),"Watch now did not ask for the set's first game to be downloaded and watched");
 // The names and classes the archive has are drawn over the game, as a replay's noted classes are.
 const auto& caption=watches[0]->watch.caption;
 Check(caption.names&&caption.name[0]=="Player 1"&&caption.band[0]==7&&caption.band[1]==0,"The watched game did not carry the names and classes the archive has");
 j.h.view.archiveFetch.fetching=game0.digest;j.h.Frame(0,2);
 Check(j.status==loc::T("archive.downloading"),"The status line did not say the game is downloading");
 // It is downloaded; the log has it, and Replays offers the next game, once.
 j.h.view.archiveFetch.fetching.clear();j.h.view.archiveFetch.fetched++;j.h.Frame(0,2);
 j.h.Screen("replays");
 const auto* next=j.row("set-next");
 Check(next&&next->label==loc::Tf("replays.next_game",2,2)&&next->enabled,"Replays did not offer the set's next game");
 j.h.Choose("set-next");
 watches=Watches(j);
 Check(watches.size()==2&&watches[1]->digest==game1.digest,"Next game did not ask for the set's second game");
 j.h.Frame(0,2);
 Check(!j.row("set-next"),"Next game stayed after the set's last game was started");

 // A download that failed says why; one in flight keeps A from starting another.
 Journey k;OpenArchive(k);
 Hear(k,{},ListedGames({game1,game0}));
 PickChoice(k,"archive:emt_a",1);
 k.h.view.archiveFetch.fetching=game0.digest;k.h.Frame(0,2);
 Check(k.status==loc::T("archive.downloading")&&!ChoiceOf(*k.row("archive:emt_a"),"archive-watch")->enabled,"A game being downloaded did not keep Watch now from starting another");
 k.h.view.archiveFetch.fetching.clear();k.h.view.archiveFetch.fetched++;k.h.view.archiveFetch.fetchError="http_404";k.h.Frame(0,2);
 Check(k.status==loc::Tf("archive.download_failed",sf4e::ui::PublicRoomsPanel::FailureText("http_404")),"A download that failed did not say so");

 // Without the main menu (a room is open, or the game is not ready) A does not start it.
 Journey m;OpenArchive(m);
 m.h.view.replays.ready=false;
 const auto lone=MakeGame(1800000400,"Player 7","Player 8");
 Hear(m,{},ListedGames({lone,game1,game0}));
 const auto* off=ChoiceOf(*m.row("archive:emt_a"),"archive-watch");
 Check(off&&!off->enabled&&off->detail==loc::T("replays.not_ready"),"Watch now was offered while the game is not ready");
 const auto& one=*m.row("archive:"+lone.digest);
 Check(!ChoiceOf(one,"archive-games")&&ChoiceOf(one,"find-1")->enabled&&one.chosen=="find-1","Find this player's sets was not what A picks on one game while Watch now cannot start");
}

// A set's games: Pick a game opens them under Watch set, each with its players and fighters, and a game watches the set
// from it on, Next game going on to its later games by their place in the set. Without the main menu they say why.
void SetViewJourney() {
 Journey j;OpenArchive(j);
 const auto game2=InSet(1800000500,"emt_a"),game1=InSet(1800000300,"emt_a");
 auto game0=InSet(1800000100,"emt_a");
 game0.partners={2,3};
 Hear(j,{},ListedGames({game2,game1,game0}));
 PickChoice(j,"archive:emt_a",0);j.h.Frame(0,2);
 Check(j.h.shell.Navigation().Screen()=="replay-archive-set","Pick a game did not open the set's games");
 std::string ids;for(const auto& row:j.rows)ids+=" "+row.id;
 Check(ids==" archive-set-watch archive-game:0 archive-game:1 archive-game:2",("The set's games are not Watch set and each game in the order played:"+ids).c_str());
 const auto& opening=*j.row("archive-game:0");
 Check(opening.label==loc::Tf("archive.game_n",1)&&opening.value==loc::Tf("replays.fighters",std::string("Player 1"),std::string("Player 2")),
  ("A set's game does not say its number and players: "+opening.label+" / "+opening.value).c_str());
 Check(opening.fighter1==0&&opening.fighter2==1&&opening.enabled,"A set's game does not show its fighters, or cannot be watched");
 const auto team=[](int point,int partner){return loc::Tf("room.lineup_names",ui::FighterName(point),ui::FighterName(partner));};
 Check(opening.detail.find(loc::Tf("replays.fighters",team(0,2),team(1,3)))==0,"An archived game lost its partners or paired them with the wrong players");
 j.h.Choose("archive-game:1");
 auto watches=Watches(j);
 Check(watches.size()==1&&watches[0]->digest==game1.digest,"The set's second game was not asked for");
 j.h.view.archiveFetch.fetched++;j.h.Frame(0,2);
 j.h.Screen("replays");
 const auto* next=j.row("set-next");
 Check(next&&next->label==loc::Tf("replays.next_game",3,3),"Next game did not name the set's third game by its place in the set");
 j.h.Choose("set-next");
 watches=Watches(j);
 Check(watches.size()==2&&watches[1]->digest==game2.digest,"Next game did not ask for the set's third game");
 j.h.Screen("replay-archive-set");j.h.Choose("archive-set-watch");
 watches=Watches(j);
 Check(watches.size()==3&&watches[2]->digest==game0.digest,"Watch set on the set's games did not ask for its first game");
 j.h.view.replays.ready=false;j.h.Frame(0,2);
 Check(!j.row("archive-game:0")->enabled&&j.row("archive-game:0")->detail.find(loc::T("replays.not_ready"))!=std::string::npos,"A set's game was offered while the game is not ready");
}

// The pane's button is A's first choice: on a set of several games it opens them, on one game it asks for it at once,
// with no chooser; with the game not at the main menu that is disabled, says why, and sends nothing.
void PaneWatchJourney() {
 Journey j;OpenArchive(j);
 const auto lone=MakeGame(1800000400,"Player 7","Player 8"),game1=InSet(1800000300,"emt_a"),game0=InSet(1800000100,"emt_a");
 Hear(j,{},ListedGames({lone,game1,game0}));
 j.h.FocusOn("archive:emt_a");
 auto click=j.h.ClickPaneButton();
 Check(click.drawn&&click.reason.empty()&&Watches(j).empty()&&j.h.shell.Navigation().Screen()=="replay-archive-set","The Archive pane's button on a set did not open its games");
 j.h.Press(MenuInput::Back);
 j.h.FocusOn(("archive:"+lone.digest).c_str());
 click=j.h.ClickPaneButton();
 const auto watches=Watches(j);
 Check(click.drawn&&click.reason.empty()&&watches.size()==1&&watches[0]->digest==lone.digest&&!j.h.shell.Navigation().Choosing(),"The Archive pane's Watch now did not ask for the game");
 j.h.view.replays.ready=false;j.h.Frame();
 click=j.h.ClickPaneButton();
 Check(click.drawn&&click.reason==loc::T("replays.not_ready")&&Watches(j).size()==1&&!j.h.shell.Navigation().Choosing(),"The Archive pane's disabled Watch now did not say why, or sent a request");
}

// Find this player's sets sets the filter to that name alone and asks for its first page.
void FindJourney() {
 Journey j;OpenArchive(j);
 const auto pair2=MakeGame(1800000200,"Player 3","Player 4",2,3),pair1=MakeGame(1800000150,"Player 4","Player 3",3,2);
 Hear(j,{},ListedGames({pair2,pair1}));
 PickChoice(j,"archive:"+pair2.digest,3);
 Check(j.h.shell.Navigation().Screen()=="replay-archive","Find this player's sets left the Archive tab");
 j.h.Frame(0,2);
 const auto asks=Lists(j);
 Check(!asks.back()->retry&&asks.back()->filter==NamedFilter("Player 3"),"Find this player's sets did not ask for the first page of that name alone");
 Check(j.row("archive-filters")->value=="Player 3"&&j.row("archive-clear")&&j.row("archive-loading"),"The Filters row does not say the name, or the old sets stay while the new page loads");
 // The same from anywhere else: the card stream calls it, and Back returns to where it was called.
 Journey k;k.h.view.replays.ready=true;k.h.Frame();
 k.h.shell.OpenArchiveFor("Player 9");k.h.Frame(0,2);
 k.answerIdentityUntilIdle();k.h.Frame(0,2);
 const auto from=Lists(k);
 Check(k.h.shell.Navigation().Screen()=="replay-archive"&&!from.empty()&&from.back()->filter==NamedFilter("Player 9")&&from.back()->filter.text.empty(),"OpenArchiveFor did not open the Archive tab on that name alone");
 k.h.Press(MenuInput::Back);
 Check(k.h.shell.Navigation().Screen()=="home","Back from the Archive tab did not return to where it was opened from");

 // A row of Matches offers each named player's sets, and picking one opens the Archive tab on that name.
 Journey m;m.h.view.replays.ready=true;
 Archived replay;replay.path=std::filesystem::u8path("C:\\r\\m.emberreplay");replay.label="2026-11-01 18:50";replay.names[0]="Player 1";replay.names[1]="Player 2";
 Archived lone=replay;lone.path=std::filesystem::u8path("C:\\r\\n.emberreplay");lone.names[1].clear();
 m.h.view.replays.archive=std::make_shared<const std::vector<Archived>>(std::vector<Archived>{replay,lone});
 m.h.Screen("replays");
 const auto& both=*m.row("replay:C:\\r\\m.emberreplay");
 Check(both.choices.size()==11&&both.choices[7].id=="find-1"&&both.choices[8].id=="find-2"&&both.choices[9].id=="card-1"&&both.choices[10].id=="card-2"&&both.choices[7].label==loc::Tf("archive.find","Player 1")&&both.choices[9].label==loc::Tf("profile.card_of","Player 1"),"A match's row does not offer each player's sets and card");
 Check(Choices(*m.row("replay:C:\\r\\n.emberreplay")).back()=="card-1"&&m.row("replay:C:\\r\\n.emberreplay")->choices.size()==9,"A match with one named player does not offer that player's sets and card alone");
 {
  // A game whose bridge keeps no archive (SFV): no Find sets on a match's row, the cards still.
  Journey none;none.h.view.replays.ready=true;none.h.view.offersArchive=false;
  none.h.view.replays.archive=m.h.view.replays.archive;
  none.h.Screen("replays");
  const auto& row=*none.row("replay:C:\\r\\m.emberreplay");
  Check(row.choices.size()==9&&!ChoiceOf(row,"find-1")&&!ChoiceOf(row,"find-2")&&ChoiceOf(row,"card-1")&&ChoiceOf(row,"card-2"),"A game without the archive offered to find a player's sets");
 }
 PickChoice(m,"replay:C:\\r\\m.emberreplay",8);
 Check(m.h.shell.Navigation().Screen()=="replay-archive","Find this player's sets on a match did not open the Archive tab");
 m.answerIdentityUntilIdle();m.h.Frame(0,2);
 const auto found=Lists(m);
 Check(!found.empty()&&found.back()->filter==NamedFilter("Player 2"),"Find this player's sets on a match did not ask for that player's name alone");
}

// Player card on a row of Matches or of the Archive's sets opens that player's profile by their exact name, shown with the
// class and fighter the row knew; Back returns to the list.
void PlayerCardJourney() {
 namespace pr=sf4e::netplay::profiles;
 {
  Journey m;m.h.view.replays.ready=true;
  m.h.Screen("home");m.h.Frame(0,2);m.answerIdentityUntilIdle();
  Archived replay;replay.path=std::filesystem::u8path("C:\\r\\m.emberreplay");replay.label="2026-11-01 18:50";replay.names[0]="Player 1";replay.names[1]="Player 2";
  replay.classes[1]=SkillBadge::OfClass(5,true);replay.fighters[0]=3;replay.fighters[1]=7;
  m.h.view.replays.archive=std::make_shared<const std::vector<Archived>>(std::vector<Archived>{replay});
  m.h.Screen("replays");
  PickChoice(m,"replay:C:\\r\\m.emberreplay",10);
  m.h.Frame(0,2);
  Check(m.h.shell.Navigation().Screen()=="player-card","Player card on a match did not open that player's profile");
  const auto* open=Last<commands::ProfileOpen>(m.h.actions);
  Check(open&&open->key==pr::Key::OfName("Player 2")&&open->known.name=="Player 2"&&open->known.badge==SkillBadge::OfClass(5,true)&&open->known.fighter==7,
   "A match's player was not asked for by their name, shown with their class and fighter");
  m.h.Press(MenuInput::Back);
  Check(m.h.shell.Navigation().Screen()=="replays","Back from a match's player did not return to Matches");
 }
 {
  Journey j;OpenArchive(j);
  const auto pair2=MakeGame(1800000200,"Player 3","Player 4",2,3),pair1=MakeGame(1800000150,"Player 4","Player 3",3,2);
  Hear(j,{},ListedGames({pair2,pair1}));
  PickChoice(j,"archive:"+pair2.digest,4);
  j.h.Frame(0,2);
  Check(j.h.shell.Navigation().Screen()=="player-card","Player card on an archived set did not open that player's profile");
  const auto* open=Last<commands::ProfileOpen>(j.h.actions);
  Check(open&&open->key==pr::Key::OfName("Player 4")&&open->known.fighter==3,"An archived set's player was not asked for by their name and fighter, as the set's first game named them");
  j.h.Press(MenuInput::Back);
  Check(j.h.shell.Navigation().Screen()=="replay-archive","Back from an archived set's player did not return to the Archive tab");
 }
}

// The Replays strip is whole whichever tab is opened first: the Archive tab asks for the local listing too, which the strip's Sets and
// Export video tabs come from.
void StripJourney() {
 sf4e::ui::ReplaysPanel panel;
 Check(panel.Wanted("replays").listing&&panel.Wanted("replay-sets").listing&&panel.Wanted("replay-archive").listing&&panel.Wanted("replay-archive-filter").listing&&
  panel.Wanted("replay-archive-fighter").listing,"A Replays tab, the Archive's included, does not ask for the local listing");
 Check(!panel.Wanted("home").listing&&!panel.Wanted("player-sets").listing&&!panel.Wanted("replay-inputs").listing,"A screen that is no Replays tab asks for the local listing");
 Journey j;
 j.h.Screen("replay-archive");j.h.Frame(0,2);
 Check(j.h.shell.ReplayWants().listing,"The shell does not ask for the listing on the Archive tab");
}

// The Filters row opens one page of rows; stepping them asks for nothing, and Back asks once for the first page of what is chosen.
void FiltersJourney() {
 Journey j;OpenArchive(j);
 const auto game=InSet(1800000300,"emt_a");
 Hear(j,{},ListedGames({game}));
 const auto wanted=Lists(j).size();
 j.h.Choose("archive-filters");
 Check(j.h.shell.Navigation().Screen()=="replay-archive-filter","The Filters row did not open the filters");
 for(const char* id:{"af-text","af-fighter","af-class","af-country","af-event","af-round","af-sort","af-count","af-clear"})Check(j.row(id)!=nullptr,(std::string("Missing filter row ")+id).c_str());
 Check(j.row("af-count")->value==loc::Tf("archive.games_of",3,40)&&!j.row("af-clear")->enabled,"The filters page does not say how many games it keeps, or Clear filters is open with nothing narrowed");
 Check(j.row("af-class")->value==loc::T("archive.any_class")&&j.row("af-country")->value==loc::T("archive.any_country")&&j.row("af-event")->value==loc::T("archive.any_event")&&
  j.row("af-round")->value==loc::T("archive.any_round")&&j.row("af-sort")->value==loc::T("archive.sort_newest")&&j.row("af-fighter")->value==loc::T("archive.any_fighter"),"The filters do not start on Any");
 // Class steps up the bands; the country and event steps are the archive's own choices.
 j.h.FocusOn("af-class");j.h.Press(MenuInput::Right);j.h.Press(MenuInput::Right);
 Check(j.row("af-class")->value==ClassName(2),"Right on Class did not step to the second band");
 j.h.FocusOn("af-country");j.h.Press(MenuInput::Right);
 Check(j.row("af-country")->value==CountryName(CountryCode::Parsed("GB")),"Right on Country did not step to the archive's first country");
 j.h.FocusOn("af-event");j.h.Press(MenuInput::Right);
 Check(j.row("af-event")->value==loc::T("archive.online"),"Right on Event did not step to Online games");
 j.h.Press(MenuInput::Right);
 Check(j.row("af-event")->value=="Player 1's Cup","Right on Event did not step to the archive's event");
 j.h.FocusOn("af-round");j.h.Press(MenuInput::Right);
 Check(j.row("af-round")->value==loc::T("archive.round.top8"),"Right on Round did not step to Top 8");
 j.h.FocusOn("af-sort");j.h.Press(MenuInput::Right);
 Check(j.row("af-sort")->value==loc::T("archive.sort_class"),"Right on Sort did not choose the highest class first");
 // The fighter is picked on a page of its own.
 j.h.Choose("af-fighter");
 Check(j.h.shell.Navigation().Screen()=="replay-archive-fighter"&&j.row("af-0")&&j.row("af-any"),"The Fighter row did not open the fighters");
 j.h.Choose("af-0");
 Check(j.h.shell.Navigation().Screen()=="replay-archive-filter"&&j.row("af-fighter")->value==std::string(sf4e::selection::FindFighter(0)->name),"Picking a fighter did not return to the filters with it chosen");
 Check(Lists(j).size()==wanted,"A page was asked for while the filters were being stepped");
 // Back to the list: one first page of everything chosen.
 j.h.Press(MenuInput::Back);
 Check(j.h.shell.Navigation().Screen()=="replay-archive","Back from the filters did not return to the list");
 const auto asks=Lists(j);
 Check(asks.size()>wanted&&!asks.back()->retry,"Back from the filters did not ask for the first page");
 const ar::Filter chosen=asks.back()->filter;
 Check(chosen.band==2&&chosen.country=="GB"&&chosen.event=="Player 1's Cup"&&chosen.round=="top8"&&chosen.order==ar::Order::Class&&chosen.fighter==0&&chosen.text.empty(),"The page asked for is not what the filters chose");
 const auto now=Lists(j).size();
 j.h.Frame(0,5);
 Check(Lists(j).size()==now,"The first page of the new filter was asked for twice");
 // The Filters row and the header say what is chosen, and Clear filters narrows nothing but keeps the order.
 const std::string summary=ui::ArchiveTab::FilterSummary(chosen);
 Check(j.row("archive-filters")->value==summary&&summary.find("Player 1's Cup")!=std::string::npos&&summary.find(std::string(sf4e::selection::FindFighter(0)->name))!=std::string::npos&&j.row("archive-clear"),"The Filters row does not say what is chosen");
 j.h.Choose("archive-clear");
 j.h.Frame(0,2);
 const auto cleared=Lists(j);
 Check(cleared.size()>now&&!cleared.back()->filter.Active()&&cleared.back()->filter.order==ar::Order::Class,"Clear filters did not ask again for everything in the order chosen");
 Check(ui::ArchiveTab::FilterSummary(cleared.back()->filter)==loc::T("archive.sort_class"),"The summary of a filter that only orders is not its order");

 // Typing a name: Select on the first row opens the editor; accepted text is the filter.
 j.h.Press(MenuInput::Fighter);
 Check(j.h.shell.Navigation().Screen()=="replay-archive-filter","The Filters shortcut did not open the filters");
 j.h.Choose("af-text");
 Check(j.h.shell.Navigation().Editing(),"Select on Player or event did not open the editor");
}

// The want says the end of the list is near, so the runtime asks the next page; Y and A say retry; a changed filter is another want.
void PagingJourney() {
 Journey j;OpenArchive(j);
 const auto g1=MakeGame(1800000300,"Player 1","Player 2"),g2=MakeGame(1800000200,"Player 3","Player 4");
 Hear(j,{},ListedGames({g1,g2},"9.ab"));
 Check(Lists(j).back()->nearEnd&&!Lists(j).back()->retry&&Lists(j).back()->bridge=="brg_1","The end of a short list was not said to be near");
 Hear(j,{},ListedGames({g1,g2},"9.ab"),true);
 Check(j.row("archive-more")&&j.row("archive-more")->label==loc::T("archive.loading_more"),"A page loading did not say Loading more");
 Hear(j,{},ListedGames({g1,g2,MakeGame(1800000100,"Player 5","Player 6")}));
 Check(!j.row("archive-more"),"A last page said it was loading more");
 // A next page that failed keeps the sets and says so; Y and A say retry.
 Hear(j,{},ListedGames({g1,g2},"5.ef"),false,true);
 Check(!Lists(j).back()->retry&&j.row("archive-more-retry")&&j.row("archive:"+g1.digest),"A next page that failed was retried by itself, or lost the sets");
 j.h.Press(MenuInput::Options);
 Check(Lists(j).back()->retry,"Y did not say retry for the page that failed");
 const auto sent=Lists(j).size();
 j.h.Choose("archive-more-retry");
 Check(Lists(j).size()>sent&&Lists(j).back()->retry,"Select on Could not load more did not say retry");
 // A filter changed while a page is on its way is another want.
 Hear(j,{},ListedGames({g1,g2},"3.aa"),true);
 j.h.Press(MenuInput::Fighter);
 j.h.FocusOn("af-class");j.h.Press(MenuInput::Right);j.h.Press(MenuInput::Back);
 Check(Lists(j).back()->filter.band==1&&!Lists(j).back()->retry,"A filter changed while a page loaded was not a new want");
}

// A page that failed, a service without an archive, nothing that matches, and no service at all, each in its own words.
void StatesJourney() {
 Journey j;OpenArchive(j);
 HearFailure(j,{},ar::Status::State::Failed,"bridge_unreachable");
 const auto* retry=j.row("archive-retry");
 Check(retry&&retry->label==loc::T("archive.failed")&&retry->detail==loc::Tf("archive.failed_detail",sf4e::ui::PublicRoomsPanel::FailureText("bridge_unreachable"))&&!j.row("archive-loading"),
  "A page that failed did not say so with its reason");
 Check(!Lists(j).back()->retry,"A failed page was retried by itself");
 j.h.Press(MenuInput::Options);
 Check(Lists(j).back()->retry,"Y did not say retry for a failed page");
 HearFailure(j,{},ar::Status::State::Failed,"bridge_unreachable");
 const auto sent=Lists(j).size();
 j.h.Choose("archive-retry");
 Check(Lists(j).size()>sent&&Lists(j).back()->retry,"Select on the failure did not say retry");
 HearFailure(j,{},ar::Status::State::Unsupported,ar::Unsupported);
 Check(j.row("archive-unsupported")&&j.row("archive-unsupported")->label==loc::T("archive.unsupported")&&!j.row("archive-retry"),"A service without an archive did not say so");
 // Nothing matches the filters: the Filters row, Clear filters and the words for it.
 j.h.shell.OpenArchiveFor("Player 7");
 Hear(j,NamedFilter("Player 7"),ListedGames({}));
 j.h.Frame(0,2);
 Check(j.rows.size()>=1&&j.row("archive-none")&&j.row("archive-none")->label==loc::T("archive.none")&&j.row("archive-clear"),"A filter that matches nothing did not say so with Clear filters");
 // An archive with no game and no filter is another thing.
 Journey e;OpenArchive(e);
 Hear(e,{},ListedGames({}));
 Check(e.row("archive-none")&&e.row("archive-none")->label==loc::T("archive.empty")&&!e.row("archive-clear"),"An empty archive did not say so");

 // No service set up on this PC: the tab says to set up the Ember ID, and asks for nothing.
 Journey n(false);
 n.h.view.replays.ready=true;n.h.Screen("replay-archive");n.h.Frame(0,5);
 Check(n.rows.size()==1&&n.row("archive-identity")&&Lists(n).empty(),"A tab with no service asked for a page or showed more than the way to set it up");
 n.h.Choose("archive-identity");
 Check(n.h.shell.Navigation().Screen()=="identity","Select on set up your Ember ID did not open it");
}

// Archive selections made into a playlist: a set row adds its games in order,
// a set game row adds that one, and watch/render download through ArchiveWatch
// with the awaited request id and combined batch.
void ArchivePlaylistJourney() {
 Journey j;
 j.h.view.replays.playlist=true;
 OpenArchive(j);
 const auto game1=InSet(1800000300,"emt_a"),lone=MakeGame(1800000600,"Player 7","Player 8",9,10);
 auto game0=InSet(1800000100,"emt_a");
 game0.partners={255,0};
 Hear(j,{},ListedGames({lone,game1,game0}));
 const auto* setRow=j.row("archive:emt_a");
 Check(setRow&&ChoiceOf(*setRow,"archive-playlist")&&ChoiceOf(*setRow,"archive-playlist")->label==loc::T("replays.playlist_add"),
  "An Archive set row did not offer Add to playlist when the feature is on");
 PickChoice(j,"archive:emt_a",2);
 Check(Watches(j).empty(),"Adding an archive set to the playlist started a download");
 j.h.Screen("replays");
 Check(j.row("replay-playlist")&&j.row("replay-playlist")->label==loc::Tf("replays.playlist_row",2),
  "An archive set added to the playlist did not show its game count");
 j.h.Choose("replay-playlist");
 Check(j.h.shell.Navigation().Screen()=="replay-playlist","The Replays Playlist row did not open the playlist for archive entries");
 const std::string first="playlist:archive:"+game0.digest,second="playlist:archive:"+game1.digest;
 std::vector<std::string> ids;for(const auto& row:j.rows)if(row.id.compare(0,9,"playlist:")==0)ids.push_back(row.id);
 Check(ids==std::vector<std::string>({first,second}),"The archive set's games were not added in the order they were played");
 const auto team=loc::Tf("room.lineup_names",ui::FighterName(1),ui::FighterName(0));
 const auto matchup=loc::Tf("replays.fighters",std::string("Player 1"),loc::Tf("replays.player",std::string("Player 2"),team));
 Check(j.row(first)&&j.row(first)->label.find(matchup)!=std::string::npos,"Playlist did not keep the known team and ignore an unknown partner");
 // Play all downloads and watches each game in order, one at a time.
 j.h.Choose("playlist-play");
 auto watches=Watches(j);
 Check(watches.size()==1&&watches[0]->bridge=="brg_1"&&watches[0]->digest==game0.digest&&watches[0]->url==game0.url&&
  watches[0]->watch.mode==sf4e::replay::Mode::Watch&&watches[0]->watch.path.empty()&&watches[0]->watch.id!=0,
  "Play all did not ask to download and watch the first archive game with an awaited id");
 const auto firstId=watches[0]->watch.id;
 j.h.view.archiveFetch.fetching=game0.digest;j.h.Frame(0,2);
 Check(Watches(j).size()==1,"A download in flight did not hold the next archive playlist game");
 j.h.Screen("replay-archive");
 PickChoice(j,"archive:"+lone.digest,0); // Watch is disabled during a download, so Add is first.
 j.h.Frame();
 Check(j.status==loc::T("replays.playlist_busy"),"Adding an archive game during a run did not explain why the playlist is locked");
 j.h.Screen("replay-playlist");
 j.h.view.replays.watchEnded=firstId;j.h.view.replays.watchOutcome=sf4e::replay::WatchOutcome::Finished;j.h.Frame();
 Check(Watches(j).size()==1,"A finished archive watch started the next while the download slot was busy");
 j.h.view.archiveFetch.fetching.clear();j.h.view.archiveFetch.fetched++;j.h.Frame();
 watches=Watches(j);
 Check(watches.size()==2&&watches[1]->digest==game1.digest&&watches[1]->watch.mode==sf4e::replay::Mode::Watch&&
  watches[1]->watch.id!=firstId,"Play all did not download and watch the second archive game");
 const auto secondId=watches[1]->watch.id;
 j.h.view.replays.watchEnded=secondId;j.h.view.replays.watchOutcome=sf4e::replay::WatchOutcome::Finished;j.h.Frame();
 std::vector<MenuEntry> rows=j.rows;
 Check(std::any_of(rows.begin(),rows.end(),[](const MenuEntry& r){return r.id=="playlist-summary"&&r.value==loc::Tf("replays.playlist_watch_done",2,0);}),
  "Finishing the archive playlist did not show its done summary");
 // A failed download (pre-launch rejection) skips once and ends with a summary.
 j.h.Screen("replay-archive");j.h.Frame(0,2);
 PickChoice(j,"archive:"+lone.digest,1);
 j.h.Screen("replays");j.h.Choose("replay-playlist");j.h.Choose("playlist-play");
 watches=Watches(j);
 Check(watches.size()==3&&watches[2]->digest==lone.digest,"The lone archive game did not start watching");
 j.h.view.replays.rejected=watches[2]->watch.id;j.h.Frame();
 Check(std::any_of(j.rows.begin(),j.rows.end(),[](const MenuEntry& r){return r.id=="playlist-summary"&&r.value==loc::Tf("replays.playlist_watch_done",0,1);}),
  "A failed archive download was not skipped once with a summary");

 // A set's game rows offer Watch from here and Add to playlist when the feature is on.
 Journey g;
 g.h.view.replays.playlist=true;
 OpenArchive(g);
 const auto g2=InSet(1800000900,"emt_b"),g1=InSet(1800000800,"emt_b");
 Hear(g,{},ListedGames({g2,g1}));
 PickChoice(g,"archive:emt_b",0);
 const auto* gameRow=g.row("archive-game:0");
 Check(gameRow&&ChoiceOf(*gameRow,"archive-watch")&&ChoiceOf(*gameRow,"archive-playlist")&&gameRow->chosen=="archive-watch",
  "An archive set's game row did not offer Watch from here and Add to playlist");
 PickChoice(g,"archive-game:0",1);
 g.h.Screen("replays");
 Check(g.row("replay-playlist")&&g.row("replay-playlist")->label==loc::Tf("replays.playlist_row",1),
  "Adding one archive set game to the playlist did not add one entry");
 g.h.Screen("replay-archive-set");PickChoice(g,"archive-game:1",0);
 const auto gameWatches=Watches(g);
 Check(gameWatches.size()==1&&gameWatches[0]->digest==g2.digest&&gameWatches[0]->watch.mode==sf4e::replay::Mode::Watch,
  "Choosing Watch from here on an archive set game did not download that game");

 // Combined archive export shares a batch across downloads and restarts on a failed download.
 Journey c;
 c.h.view.replays.playlist=true;
 OpenArchive(c);
 const auto p2=MakeGame(1800001100,"Player 3","Player 4",2,3),p1=MakeGame(1800001000,"Player 4","Player 3",3,2);
 Hear(c,{},ListedGames({p2,p1}));
 PickChoice(c,"archive:"+p2.digest,2);
 c.h.Screen("replays");c.h.Choose("replay-playlist");c.h.Choose("playlist-render-combined");
 auto exports=Watches(c);
 Check(exports.size()==1&&exports[0]->digest==p1.digest&&exports[0]->watch.mode==sf4e::replay::Mode::Export&&
  exports[0]->watch.path.empty()&&exports[0]->watch.id!=0&&exports[0]->watch.batch.id!=0&&
  exports[0]->watch.batch.index==0&&exports[0]->watch.batch.count==2&&exports[0]->watch.id!=exports[0]->watch.batch.id,
  "Combined archive render did not download and export the first game with a shared batch id");
 const auto firstBatch=exports[0]->watch.batch.id;const auto firstExport=exports[0]->watch.id;
 c.h.view.replays.exportEnded=firstExport;c.h.view.replays.exportSaved=true;c.h.Frame();
 exports=Watches(c);
 Check(exports.size()==2&&exports[1]->digest==p2.digest&&exports[1]->watch.mode==sf4e::replay::Mode::Export&&
  exports[1]->watch.batch.id==firstBatch&&exports[1]->watch.batch.index==1&&exports[1]->watch.batch.count==2,
  "Combined archive render did not share the batch id with the second game");
 c.h.view.replays.rejected=exports[1]->watch.id;c.h.Frame();
 Check(std::any_of(c.rows.begin(),c.rows.end(),[](const MenuEntry& r){return r.id=="playlist-summary"&&r.value==loc::Tf("replays.playlist_render_combined_stopped",1,2);})&&
  c.row("playlist:archive:"+p1.digest)&&c.row("playlist:archive:"+p2.digest),
  "A failed archive download in a combined render did not keep the whole selection");
 c.h.Choose("playlist-render-combined");
 exports=Watches(c);
 Check(exports.size()==3&&exports[2]->watch.batch.id!=firstBatch&&exports[2]->watch.batch.index==0&&
  exports[2]->watch.batch.count==2,"Retrying a combined archive render did not use a new batch id from the first game");
}
// The tabs over Replays: the Archive after Sets, before Export video.
void TabsJourney() {
 using namespace sf4e;
 ui::ReplaysPanel panel;
 ShellView plain;
 Check(panel.Tabs(plain).size()==2&&panel.Tabs(plain)[1].first==ui::ArchiveTab::Screen,"The Archive is not the tab after Matches when nothing else is");
 Archived a,b;a.path=std::filesystem::u8path("C:\\r\\a.emberreplay");b.path=std::filesystem::u8path("C:\\r\\b.emberreplay");
 a.names[0]=b.names[0]="Player 1";a.names[1]=b.names[1]="Player 2";a.time=5000;b.time=4800;
 ShellView view;view.replays.archive=std::make_shared<const std::vector<Archived>>(std::vector<Archived>{a,b});
 MenuNavigation navigation;netplay::PlayerPreferences saved;
 panel.Update(view,saved,navigation,[](ShellAction){return true;});
 const auto tabs=panel.Tabs(view);
 Check(tabs.size()==4&&tabs[0].first=="replays"&&tabs[1].first=="replay-sets"&&tabs[2].first==ui::ArchiveTab::Screen&&tabs[3].first=="replay-export","The tabs are not Matches, Sets, Archive and Export video");
 Check(ui::ArchiveTab::Owns("replay-archive")&&ui::ArchiveTab::Owns("replay-archive-filter")&&ui::ArchiveTab::Owns("replay-archive-fighter")&&!ui::ReplaysPanel::Owns("replay-archive"),
  "The archive's screens are not its own");
 // The hint bar names Filters and Retry or Refresh, where the device has the buttons.
 ui::ArchiveTab tab;
 tab.Update(view,"replay-archive","brg_1","",[](ShellAction){return true;});
 auto hints=tab.Hints(view,"replay-archive");
 Check(hints.size()<2||(hints.size()==2&&hints[0].label==loc::T("archive.filters")&&hints[1].label==loc::T("legend.refresh")),"The hint bar does not name Filters and Refresh");
 view.archiveBrowse.bridge="brg_1";view.archiveBrowse.state=ar::Status::State::Failed;
 hints=tab.Hints(view,"replay-archive");
 Check(hints.size()<2||hints[1].label==loc::T("archive.retry"),"The hint bar does not name Retry after a failure");
 Check(tab.Hints(view,"replays").empty(),"The hint bar of another tab names the archive's shortcuts");
}
}
void ArchiveJourneys() {
 TabsJourney();
 ArchivePlaylistJourney();
 StripJourney();
 PlayerCardJourney();
 ListingJourney();
 WatchJourney();
 SetViewJourney();
 PaneWatchJourney();
 FindJourney();
 FiltersJourney();
 PagingJourney();
 StatesJourney();
}
