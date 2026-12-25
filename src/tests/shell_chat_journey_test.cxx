#include "shell_journey_support.hxx"
#include "shell_additional_journeys.hxx"
// The room chat through the shell: the transcript a client keeps, the unread
// count, and the Chat screen's message box.
#include "../ui/ChatTranscript.hxx"
#include "../ui/ChatFilter.hxx"
#include "../common/FightCompose.hxx"
#include "../ui/FightChatFeed.hxx"
#include <cmath>
#include <fstream>
#include <vector>

namespace {
// A room chat message saying `text`.
bool ChatSaid(const ShellAction& action,const std::string& text){
 return Is<sf4e::commands::RoomAction>(action,[&](const sf4e::commands::RoomAction& sent){return sent.roomAction.kind==sf4e::room::ActionKind::Chat&&sent.roomAction.text==text;});
}
// A joined room of three members (1 is this player) the chat journeys draw.
void JoinChatRoom(Harness& h,std::uint64_t epoch){
 using namespace sf4e;
 h.view.room=room::Snapshot{};
 JoinedRoom(h,epoch);h.view.session.generation.room=1;h.view.session.control=netplay::Health::Healthy;
 h.view.room.host=1;h.view.room.name="Chat room";h.view.room.revision=3;
 for(auto& table:h.view.room.tables)table.revision=7;
 for(room::MemberId id=1;id<=3;++id){room::Member m;m.id=id;m.name=id==1?"Local":id==2?"Peer":"Third";h.view.room.members.push_back(m);}
}
ImGuiWindow* ActiveWindow(const char* fragment){
 ImGuiWindow* found=nullptr;
 for(auto* window:GImGui->Windows)if(window->Active&&std::strstr(window->Name,fragment))found=window;
 return found;
}
// What the transcript keeps, without a screen: messages by sequence, and a line for each change of the room.
void TranscriptLogic(){
 using namespace sf4e;using ui::ChatLine;
 room::Snapshot s;s.roomEpoch=5;s.localMember=1;s.host=1;
 for(room::MemberId id=1;id<=2;++id){room::Member m;m.id=id;m.name=id==1?"Local":"Peer";s.members.push_back(m);}
 for(int i=0;i<4;++i)s.tables[i].id=i;
 s.chat.push_back({1,2,"Said before we arrived"});
 ui::ChatTranscript t;
 std::vector<ui::RoomNotice> n;
 Check(t.Update(s,n)&&t.Lines().size()==1&&t.Unread({})==0,"Joining a room did not take its history in as read, with no events");
 Check(!t.Update(s,n)&&t.Lines().size()==1,"The same snapshot again changed the transcript");
 // A snapshot that repeats old messages adds none; a new one is unread unless it is ours or muted.
 s.chat.push_back({2,2,"Hello"});s.chat.push_back({3,1,"Hi Peer"});
 t.Update(s,n);t.Update(s,n);
 Check(t.Lines().size()==3&&t.Lines()[1].text=="Hello"&&t.Lines()[1].name=="Peer"&&!t.Lines()[1].own&&t.Lines()[2].own,"Messages were not added once, by sequence");
 Check(t.Unread({})==1&&t.Unread({2})==0,"Unread counted our own message, or a muted member's");
 t.MarkRead();Check(t.Unread({})==0,"Reading did not clear the unread count");
 // Who comes and goes, and who hosts.
 room::Member third;third.id=3;third.name="Third";s.members.push_back(third);
 t.Update(s,n);
 Check(t.Lines().back().kind==ChatLine::Kind::Joined&&t.Lines().back().name=="Third","A new member was not announced");
 s.host=2;t.Update(s,n);
 Check(t.Lines().back().kind==ChatLine::Kind::NewHost&&t.Lines().back().name=="Peer","A new host was not announced");
 // A member's words stay after they go, under the name they had; the room itself drops them.
 s.chat.push_back({4,3,"Bye now"});t.Update(s,n);
 s.members.pop_back();s.chat.pop_back();
 t.Update(s,n);
 const auto& lines=t.Lines();
 Check(lines.back().kind==ChatLine::Kind::Left&&lines.back().name=="Third"&&lines[lines.size()-2].text=="Bye now"&&lines[lines.size()-2].name=="Third",
  "A member who left lost their messages or their name");
 // Results: a game won is one seat's score going up with the pair unchanged.
 s.tables[0].p1=1;s.tables[0].p2=2;t.Update(s,n);
 const auto count=t.Lines().size();
 s.tables[0].score[1]=1;t.Update(s,n);
 Check(t.Lines().size()==count+1&&t.Lines().back().kind==ChatLine::Kind::GameWon&&t.Lines().back().name=="Peer"&&t.Lines().back().table==0&&
  t.Lines().back().score[0]==1&&t.Lines().back().score[1]==0,"A game won was not announced with its winner first");
 s.tables[0].score[0]=s.tables[0].score[1]=0;t.Update(s,n);
 Check(t.Lines().size()==count+1,"A score reset was announced");
 // A finished set names its winner and its score, once, and not as a game as well.
 s.tables[0].lastSet.generation=7;s.tables[0].lastSet.p1=1;s.tables[0].lastSet.p2=2;s.tables[0].lastSet.winnerSeat=0;
 s.tables[0].lastSet.score[0]=3;s.tables[0].lastSet.score[1]=1;t.Update(s,n);t.Update(s,n);
 Check(t.Lines().size()==count+2&&t.Lines().back().kind==ChatLine::Kind::SetWon&&t.Lines().back().name=="Local"&&
  t.Lines().back().score[0]==3&&t.Lines().back().score[1]==1,"A set won was not announced once, with its winner and score");
 // In a Classic room the line names the set's table, not the opponent.
 Check(t.Lines().back().opponent.empty()&&ui::ChatEventText(t.Lines().back())==loc::Tf("chat.event.set_won","Local",1u,SetScoreText(t.Lines().back().score)),
  "A Classic set's line did not name its table");
 // In an Arcade room the cabinets move players between tables, so the line
 // names who the set was won against instead.
 s.type=room::RoomType::Arcade;
 s.tables[0].lastSet.generation=8;s.tables[0].lastSet.winnerSeat=1;s.tables[0].lastSet.score[0]=1;s.tables[0].lastSet.score[1]=3;t.Update(s,n);t.Update(s,n);
 Check(t.Lines().size()==count+3&&t.Lines().back().kind==ChatLine::Kind::SetWon&&t.Lines().back().name=="Peer"&&t.Lines().back().opponent=="Local"&&
  t.Lines().back().score[0]==3&&t.Lines().back().score[1]==1,"An Arcade set was not announced once, against its loser");
 // The next set went on in place, in the same battle: its end is announced too.
 s.tables[0].lastSet.game=1;t.Update(s,n);t.Update(s,n);
 Check(t.Lines().size()==count+4&&t.Lines().back().kind==ChatLine::Kind::SetWon,"A set ended in the same battle as the last one was not announced");
 const std::string against=ui::ChatEventText(t.Lines().back());
 Check(against==loc::Tf("chat.event.set_won_against","Peer","Local",SetScoreText(t.Lines().back().score))&&against.find("Local")!=std::string::npos,
  "An Arcade set's line did not name the opponent");
 s.type=room::RoomType::Classic;
 // A draw changes no score, so says nothing.
 const auto quiet=t.Lines().size();s.tables[0].phase=room::TablePhase::Playing;t.Update(s,n);s.tables[0].phase=room::TablePhase::Waiting;t.Update(s,n);
 Check(t.Lines().size()==quiet,"A game with no winner was announced");
 // A Ready timeout arrives as a room notice. It names the member and cause
 // once, even after the queue has filled the seat; an ordinary unseat says nothing.
 s.tables[0].p2=0;t.Update(s,n);
 Check(t.Lines().size()==quiet,"An ordinary unseat was announced as a timeout");
 const auto timeout=[](room::MemberId member,std::uint8_t table){return room::Event{room::Event::Kind::ReadyTimeout,table,0,member,room::MatchResult::Abort};};
 n.push_back({1,timeout(2,0)});
 t.Update(s,n);t.Update(s,n);
 Check(t.Lines().size()==quiet+1&&t.Lines().back().kind==ChatLine::Kind::ReadyTimeout&&
  t.Lines().back().name=="Peer"&&t.Lines().back().table==0,"A Ready timeout was not announced once under the fighter's name");
 // Two timeouts, of the same fighter, between two frames: neither is lost.
 n.push_back({2,timeout(2,0)});n.push_back({3,timeout(2,1)});t.Update(s,n);
 Check(t.Lines().size()==quiet+3&&t.Lines()[t.Lines().size()-2].table==0&&t.Lines().back().table==1,"A second timeout of the same fighter was lost");
 ui::ChatTranscript arrived;arrived.Update(s,n);
 Check(arrived.Lines().size()==s.chat.size(),"A new arrival announced an old Ready timeout");
 // Only the newest lines are kept.
 for(unsigned i=0;i<300;++i){
  s.chat.push_back({5+i,2,"Line "+std::to_string(i)});
  if(s.chat.size()>room::MaximumChatMessages)s.chat.erase(s.chat.begin());
  t.Update(s,n);
 }
 Check(t.Lines().size()==ui::ChatTranscript::MaximumLines&&t.Lines().back().text=="Line 299","The transcript is not capped at its newest lines");
 // A different room starts again from its own history.
 s.roomEpoch=6;s.chat.clear();s.chat.push_back({1,2,"New room"});
 Check(t.Update(s,n)&&t.Lines().size()==1&&t.Lines()[0].text=="New room"&&t.Unread({})==0,"A different room kept the old transcript or counted its history as unread");
 // The unread count is kept from one call to the next and follows every
 // change: a new message, the muted set and the read mark.
 room::Snapshot r;r.roomEpoch=9;r.localMember=1;r.host=1;
 for(const room::MemberId id:{1,7,4}){room::Member m;m.id=id;m.name="Member "+std::to_string(id);r.members.push_back(m);}
 for(int i=0;i<4;++i)r.tables[i].id=i;
 ui::ChatTranscript u;std::vector<ui::RoomNotice> none;
 u.Update(r,none);Check(u.Unread({})==0,"An empty room counted unread messages");
 r.chat.push_back({1,7,"One"});u.Update(r,none);
 Check(u.Unread({})==1&&u.Unread({7})==0&&u.Unread({})==1,"The kept unread count missed a message or a change of the muted set");
 r.chat.push_back({2,4,"Two"});u.Update(r,none);
 Check(u.Unread({7})==1&&u.Unread({})==2,"The kept unread count missed a new message");
 u.MarkRead();Check(u.Unread({})==0&&u.Unread({7})==0,"The kept unread count missed the read mark");
 // Two members leave and two join between snapshots: those who left are
 // announced by id, those who joined in the room's order, each once.
 r.members.erase(r.members.begin()+1,r.members.end());
 for(const room::MemberId id:{9,3}){room::Member m;m.id=id;m.name="Member "+std::to_string(id);r.members.push_back(m);}
 const auto before=u.Lines().size();u.Update(r,none);u.Update(r,none);
 const auto& moved=u.Lines();
 Check(moved.size()==before+4&&moved[before].kind==ChatLine::Kind::Left&&moved[before].sender==4&&
  moved[before+1].kind==ChatLine::Kind::Left&&moved[before+1].sender==7&&moved[before+1].name=="Member 7"&&
  moved[before+2].kind==ChatLine::Kind::Joined&&moved[before+2].sender==9&&moved[before+3].kind==ChatLine::Kind::Joined&&moved[before+3].sender==3,
  "Members who left or joined together were not announced once each, in order");
}
// The chat filter: listed words hidden one star per character, ordinary words
// that contain them or that the lists hold by mistake left alone. The cases
// are assets/chat-filter/cases.txt, which the bridge's room-name check reads too.
void FilterLogic(){
 using sf4e::ui::FilterChat;
 std::vector<std::pair<std::string,std::string>> cases;
 std::ifstream file(SF4E_CHAT_FILTER_CASES,std::ios::binary);
 for(std::string line;std::getline(file,line);){
  if(!line.empty()&&line.back()=='\r')line.pop_back();
  if(line.empty()||line[0]=='#')continue;
  const std::size_t tab=line.find('\t');
  Check(tab!=std::string::npos,("A chat filter case has no tab: "+line).c_str());
  if(tab!=std::string::npos)cases.emplace_back(line.substr(0,tab),line.substr(tab+1));
 }
 Check(cases.size()>=70,"The chat filter's shared cases were not read");
 // Messages only the game meets: an empty one, and bytes that are not UTF-8.
 cases.emplace_back("","");
 cases.emplace_back("\xFF fuck","\xFF fuck");
 for(const auto& c:cases)Check(FilterChat(c.first)==c.second,("The chat filter showed \""+c.first+"\" as \""+FilterChat(c.first)+"\"").c_str());
 // A message at the room's longest, 256 bytes, ends in a listed word.
 const std::string longest=std::string(252,'a')+" ass";
 Check(longest.size()==256&&FilterChat(longest)==std::string(252,'a')+" ***","The chat filter missed a listed word at the end of the longest message");
 // The transcript keeps both: what was written, and what the filter shows.
 sf4e::room::Snapshot s;s.roomEpoch=6;s.localMember=1;
 sf4e::room::Member m;m.id=2;m.name="Peer";s.members.push_back(m);
 s.chat.push_back({1,2,"oh shit"});
 sf4e::ui::ChatTranscript t;t.Update(s,{});
 Check(t.Lines().back().text=="oh shit"&&t.Lines().back().filtered=="oh ****","A chat line did not keep its text and its filtered text");
 // A quick line shows in the reader's language and skips the filter; a muted member's is not unread.
 s.chat.push_back({2,2,"Nice!",sf4e::QuickLine::Nice});
 t.Update(s,{});
 const auto& quick=t.Lines().back();
 Check(quick.quick==sf4e::QuickLine::Nice&&sf4e::ui::ChatLineText(quick,true)==sf4e::loc::T("chat.quick.nice")&&sf4e::ui::ChatLineText(quick,false)==sf4e::loc::T("chat.quick.nice"),"A quick line was not shown as its catalog line, or the filter changed it");
 Check(sf4e::ui::ChatLineText(t.Lines().front(),true)=="oh ****"&&sf4e::ui::ChatLineText(t.Lines().front(),false)=="oh shit","A typed line did not follow the chat filter setting");
 Check(t.Unread({})==1&&t.Unread({2})==0,"A muted member's quick line counted as unread");
}
// Results in chat, off, draws no line for a game or a set won and leaves the rest; the transcript keeps
// them, so On draws them again. More…'s switch turns it from the board, in the room's own request.
void ResultLines(){
 using namespace sf4e;
 Harness h;h.Frame();
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
 JoinChatRoom(h,40);h.view.room.tables[0].p1=1;h.view.room.tables[0].p2=2;
 h.view.room.chat.push_back({1,2,"Good games"});
 // The height of what the Chat screen's conversation draws.
 const auto drawn=[&]{
  h.Screen("room-chat");h.Frame(0,4);
  const auto* log=ActiveWindow("Chat transcript");
  Check(log,"The Chat screen drew no conversation");
  return log->ContentSize.y;
 };
 h.Screen("room");h.Frame(0,2);
 room::Member fourth;fourth.id=4;fourth.name="Fourth";h.view.room.members.push_back(fourth);h.Frame();
 const float quiet=drawn();
 h.view.room.tables[0].score[0]=1;h.Frame();
 h.view.room.tables[0].score[1]=1;h.Frame();
 auto& set=h.view.room.tables[0].lastSet;set.generation=1;set.winnerSeat=0;set.p1=1;set.p2=2;set.score[0]=2;set.score[1]=1;h.Frame();
 const float all=drawn();
 const auto kept=[&]{
  using ui::ChatLine;
  const auto& lines=h.shell.Transcript().Lines();
  return lines.size()==5&&lines[0].kind==ChatLine::Kind::Message&&lines[1].kind==ChatLine::Kind::Joined&&lines[2].kind==ChatLine::Kind::GameWon&&lines[3].kind==ChatLine::Kind::GameWon&&lines[4].kind==ChatLine::Kind::SetWon;
 };
 Check(kept()&&all>quiet+1,"The chat did not draw its result lines");
 // More…'s switch, by its place among the choices.
 const auto turn=[&]{
  h.Screen("room");h.Frame(0,2);
  const auto more=std::find_if(rows.begin(),rows.end(),[](const MenuEntry& r){return r.id=="room-more";});
  Check(more!=rows.end(),"The room has no More");
  const auto choice=std::find_if(more->choices.begin(),more->choices.end(),[](const MenuChoice& c){return c.id=="chat-results";});
  Check(choice!=more->choices.end()&&choice->enabled,"More does not offer Results in chat");
  const auto place=choice-more->choices.begin();
  h.Choose("room-more");
  for(auto i=place;i>0;--i)h.Press(MenuInput::Down);
  h.Press(MenuInput::Select);h.Wait(1);h.Frame();
  Check(h.shell.Navigation().Choosing(),"More closed on its Results in chat switch");
  const auto* saved=Last<commands::RoomSettings>(h.actions);
  Check(saved,"More's Results in chat saved nothing");
  h.view.preferences=saved->preferences;h.Frame();
 };
 turn();
 Check(!h.view.preferences.chatResults,"More's Results in chat did not turn it off");
 Check(std::fabs(drawn()-quiet)<.5f,"Results in chat, off, did not draw the conversation without its result lines alone");
 Check(kept(),"Hiding the result lines lost them from the transcript");
 turn();
 Check(h.view.preferences.chatResults&&std::fabs(drawn()-all)<.5f,"Results in chat, on again, did not bring the result lines back");
 SetMenuEntriesProbe({});
}
}
// Room chat over a fight (FightChatFeed.hxx): only what was said since the fight began, the newest
// three in arrival order with a repeated line folded, each for six seconds and then a second's fade;
// never a muted member's; and with My table, only the members with a place at this player's table.
// An expired line never comes back, and a repeat folds only into the same member's line.
void FightChatFeedLogic(){
 using namespace sf4e;
 using Scope=netplay::FightChatPreferences::Scope;
 room::Snapshot s;s.roomEpoch=9;s.localMember=1;
 for(room::MemberId id:{1,2,3,4}){room::Member m;m.id=id;m.name="Player "+std::to_string(id);s.members.push_back(m);}
 s.tables[0].p1=1;s.tables[0].p2=2;s.tables[0].spectators={3};
 std::uint64_t sequence=0;
 ui::ChatTranscript t;ui::FightChatFeed feed;
 const auto say=[&](room::MemberId who,const char* text,QuickLine quick=QuickLine::None){s.chat.push_back({++sequence,who,text,quick});t.Update(s,{});};
 const auto shown=[&](double now,const std::set<room::MemberId>& muted,Scope scope){
  feed.Update(t,true,now);return feed.View(t,muted,ui::AudienceOf(s,scope),true,now);
 };
 say(2,"before the fight");
 feed.Update(t,false,0);
 Check(feed.View(t,{},ui::AudienceOf(s,Scope::Everyone),true,0).entries.empty(),"The feed showed chat outside a fight");
 feed.Update(t,true,1);
 Check(shown(1,{},Scope::Everyone).entries.empty(),"The feed showed a line said before the fight began");
 say(2,"GG",QuickLine::GoodGame);say(2,"GG",QuickLine::GoodGame);say(4,"watch this");say(1,"thanks");
 auto view=shown(2,{},Scope::Everyone);
 Check(view.entries.size()==3&&view.entries[0].text==loc::T("chat.quick.gg")&&view.entries[0].repeats==2&&
  view.entries[2].text=="thanks"&&view.entries[2].own,"The feed did not fold a repeat, keep the order or mark this player's own line");
 // My table hears the table's fighters and watchers, not the room's others.
 view=shown(2,{},Scope::MyTable);
 Check(view.entries.size()==2&&view.entries[1].name=="Player 1","My table showed a member with no place at this player's table");
 Check(shown(2,{2},Scope::Everyone).entries.size()==2,"The feed showed a muted member's line");
 // Shown for six seconds, then gone over a second.
 view=shown(8.5,{},Scope::Everyone);
 Check(!view.entries.empty()&&view.entries[0].alpha>.4f&&view.entries[0].alpha<.6f,"A feed line did not fade after six seconds");
 Check(shown(9.5,{},Scope::Everyone).entries.empty(),"A feed line stayed past its fade");
 // Frame after frame past the fade, the expired lines stay gone: they are not stamped again as new.
 for(double now=10;now<40;now+=.5)Check(shown(now,{},Scope::Everyone).entries.empty(),"An expired feed line came back");
 // Only a line said now shows, and it alone; two members who share a name do not fold into one line.
 for(room::MemberId id:{5,6}){room::Member m;m.id=id;m.name="Twin";s.members.push_back(m);}
 say(4,"late");
 view=shown(40.5,{},Scope::Everyone);
 Check(view.entries.size()==1&&view.entries[0].text=="late","A line said after the fade did not show alone");
 say(5,"GG",QuickLine::GoodGame);say(6,"GG",QuickLine::GoodGame);say(6,"GG",QuickLine::GoodGame);
 view=shown(41,{},Scope::Everyone);
 Check(view.entries.size()==3&&view.entries[0].text=="late"&&view.entries[1].sender==5&&view.entries[1].repeats==1&&view.entries[2].sender==6&&view.entries[2].repeats==2,
  "A line folded into another member's of the same name, or one member's repeat was not folded");
 for(double now=41.5;now<60;now+=.5)shown(now,{},Scope::Everyone);
 Check(shown(60,{},Scope::Everyone).entries.empty(),"A feed line came back after its fade");
 // A new fight starts clean.
 feed.Update(t,false,70);feed.Update(t,true,71);
 Check(feed.View(t,{},ui::AudienceOf(s,Scope::Everyone),true,71).entries.empty(),"A new fight showed the last fight's chat");
 // The message box shows the conversation whenever it was said: the newest five, folded and heard as the feed's, none fading.
 auto recent=ui::RecentFightChat(t,{},ui::AudienceOf(s,Scope::Everyone),true);
 Check(recent.size()==ui::MaximumRecentFightChat&&recent.front().text=="watch this"&&recent.back().sender==6&&recent.back().repeats==2&&recent.back().alpha==1,
  "The message box did not show the newest five lines, oldest first, with a repeat folded");
 recent=ui::RecentFightChat(t,{6},ui::AudienceOf(s,Scope::MyTable),true);
 Check(recent.size()==3&&recent[0].text=="before the fight"&&recent[1].repeats==2&&recent[2].text=="thanks"&&recent[2].own,
  "The message box showed a muted member or one with no place at this player's table, or left out what was said before the fight");
 // Settings: the scope steps round.
 netplay::FightChatPreferences chat;
 Check(ui::AdjustFightChat("fight-chat",1,chat)&&chat.scope==Scope::Everyone&&ui::AdjustFightChat("fight-chat",1,chat)&&chat.scope==Scope::Off&&
  ui::AdjustFightChat("fight-chat",1,chat)&&chat.scope==Scope::MyTable&&ui::AdjustFightChat("fight-chat",-1,chat)&&chat.scope==Scope::Off,"Chat in matches did not step round");
 Check(!ui::AdjustFightChat("quick-lines",1,chat)&&!ui::AdjustFightChat("chat-filter",1,chat),"Another row was taken as fight chat's");
 // The rows: Chat in matches, then Message key, and nothing else.
 enum{KeyAt=1};
 Check(ui::FightChatRows(chat,true).size()==2,"Fight chat offered a row past the message key");
 // Chat in matches Off is all of fight chat off: the message key too, whatever its own row was left at.
 const auto offered=[&](int row){return ui::FightChatRows(chat,true)[row].enabled;};
 Check(chat.scope==Scope::Off&&!offered(KeyAt)&&ui::FightChatRows(chat,true)[KeyAt].value==loc::T("common.off"),
  "The message key stayed on with Chat in matches off");
 chat.scope=Scope::MyTable;
 Check(offered(KeyAt),"The message key did not come back with Chat in matches");
 // The message key steps round its table, each shown by its keycap and None as Off.
 using Key=netplay::FightChatPreferences::Key;
 Check(chat.key==Key::Enter&&ui::FightChatRows(chat,true)[KeyAt].value=="Enter"&&ui::AdjustFightChat("fight-chat-key",1,chat)&&chat.key==Key::T&&
  ui::FightChatRows(chat,true)[KeyAt].value=="T"&&ui::AdjustFightChat("fight-chat-key",-1,chat)&&ui::AdjustFightChat("fight-chat-key",-1,chat)&&chat.key==Key::None&&
  ui::FightChatRows(chat,true)[KeyAt].value==loc::T("common.off"),"The message key did not step round, or a row did not name its key");
 for(const auto& row:netplay::FightChatKeys)Check(choices::Stepped(netplay::FightChatKeys,choices::Stepped(netplay::FightChatKeys,row.value,1),-1)==row.value&&
  choices::RowOf(netplay::FightChatKeys,row.value).value==row.value&&(row.value==Key::None)==!row.virtualKey&&!ui::FightChatKeyName(row.value).empty(),
  "A message key did not step to its next and back, or its row is not its own or has no name");
 // With Chat in matches Off no key is in effect, whatever the row was left at.
 netplay::FightChatPreferences silent;silent.key=Key::T;silent.scope=Scope::Off;
 Check(silent.KeyInEffect()==Key::None&&netplay::FightChatPreferences().KeyInEffect()==Key::Enter,"A message key was in effect with Chat in matches off");
 netplay::FightChatPreferences keyless;keyless.key=static_cast<Key>(9);
 Check(!keyless.Valid(),"A message key outside the table was valid");
 // The scope table steps each way round, and a scope outside its table is not valid.
 for(const auto& row:netplay::FightChatScopes)Check(choices::Stepped(netplay::FightChatScopes,choices::Stepped(netplay::FightChatScopes,row.value,1),-1)==row.value&&
  choices::RowOf(netplay::FightChatScopes,row.value).value==row.value,"A fight chat scope did not step to its next and back");
 Check(choices::Stepped(netplay::FightChatScopes,Scope::MyTable,1)==Scope::Everyone&&choices::Stepped(netplay::FightChatScopes,Scope::MyTable,-1)==Scope::Off,"Fight chat scopes did not step in the table's order");
 netplay::FightChatPreferences odd;odd.scope=static_cast<Scope>(9);
 Check(!odd.Valid(),"A scope outside the table was valid");
 Check(!quickchat::FindRow(static_cast<QuickLine>(99))&&!quickchat::FindRow(QuickLine::None),"A quick line outside the table had a row");
}
// The message box over a fight (FightChatBox.hxx), on frames Ember is hidden: Enter's window message opens it where
// the fight shows chat with nothing over it; what is typed is the Chat screen's draft and counts as typing; Enter
// sends it and closes the box, Escape closes it and keeps the draft; and it closes when it is no longer offered.
void FightChatBoxJourney(){
 using namespace sf4e;
 Harness h;h.Frame();
 JoinChatRoom(h,21);
 auto& io=ImGui::GetIO();
 input::FightCompose box;
 FightChatSeat seat;seat.fighting=seat.clear=seat.focused=seat.fighter=true;
 const ApplicationShell::Submit submit=[&](ShellAction a){h.actions.push_back(a);return h.accept;};
 // A hidden frame as the overlay runs it (sf4e::overlay::DrawFightChat): the box is offered and closed as the shell says.
 const auto hidden=[&](int count=1){for(int i=0;i<count;++i){h.imgui.Use();io.DeltaTime=1.f/60;ImGui::NewFrame();
  h.shell.Background(h.view,h.view.room,submit);seat.open=box.Open();
  const FightChatTold told=h.shell.DrawFightChat(h.view,seat,submit);box.Follow(told.opener,told.close);ImGui::Render();}};
 const auto key=[&](ImGuiKey k){io.AddKeyEvent(k,true);hidden();io.AddKeyEvent(k,false);hidden();};
 constexpr unsigned KeyDown=input::WindowKeyDown;constexpr unsigned long long Enter=0x0D;constexpr long long WasDown=1LL<<30;
 Check(!box.TakeKey(KeyDown,Enter,0)&&!box.Open(),"Enter opened a message box no frame had offered");
 hidden();
 Check(box.TakeKey(KeyDown,Enter,0)&&box.Open(),"Enter did not open the message box over a fight");
 hidden(4);
 Check(io.WantTextInput&&!h.shell.ChatTyping(),"The open message box did not take the keyboard, or an empty one counted as typing");
 io.AddInputCharactersUTF8("gg wp");hidden(2);
 Check(h.shell.ChatTyping(),"Writing in the message box did not count as typing");
 auto sent=h.actions.size();
 key(ImGuiKey_Enter);
 Check(!box.Open()&&h.actions.size()==sent+1&&ChatSaid(h.actions.back(),"gg wp")&&!h.shell.ChatTyping(),
  "Enter did not send the message written over the fight from the hidden frame, or left the box open");
 // The Enter that sent it, still held, repeats: kept from the game, and the box stays closed.
 Check(box.TakeKey(KeyDown,Enter,WasDown)&&!box.Open(),"A held Enter opened the message box again");
 // The room has the message: the draft is gone, and the next box opens empty.
 h.view.room.chat.push_back({1,1,"gg wp"});hidden(2);
 box.TakeKey(KeyDown,Enter,0);hidden(4);
 io.AddInputCharactersUTF8("one more");hidden(2);
 sent=h.actions.size();
 key(ImGuiKey_Escape);
 Check(!box.Open()&&h.actions.size()==sent,"Escape did not close the message box, or sent what was written");
 // The draft Escape kept is there when the box opens again, and Enter sends it whole.
 box.TakeKey(KeyDown,Enter,0);hidden(4);
 io.AddInputCharactersUTF8("?");hidden(2);
 key(ImGuiKey_Enter);hidden();
 Check(h.actions.size()==sent+1&&ChatSaid(h.actions.back(),"one more?"),"The draft Escape kept was not the next box's, or the caret was not at its end");
 // Enter on an empty box only closes it.
 h.view.room.chat.push_back({2,1,"one more?"});hidden(2);
 sent=h.actions.size();
 box.TakeKey(KeyDown,Enter,0);hidden(4);key(ImGuiKey_Enter);hidden();
 Check(!box.Open()&&h.actions.size()==sent,"Enter on an empty message box sent something or left it open");
 // A message the room cannot take yet is held, the box closed all the same, and it goes from a hidden frame once the room can.
 h.view.session.coordinated=true;h.view.session.authorityWritable=false;hidden(2);
 box.TakeKey(KeyDown,Enter,0);hidden(4);
 io.AddInputCharactersUTF8("held");hidden(2);
 sent=h.actions.size();
 key(ImGuiKey_Enter);hidden(2);
 Check(!box.Open()&&h.actions.size()==sent,"A message written into a fenced room was sent, or kept the box open");
 h.view.session.authorityWritable=true;hidden(2);
 Check(h.actions.size()==sent+1&&ChatSaid(h.actions.back(),"held"),"A held message did not go from a hidden frame once the room could take it");
 h.view.room.chat.push_back({3,1,"held"});hidden(2);
 // Not offered: without the focus, under something of Ember's, outside a fight, and with no room to write to.
 // An open box closes the frame it stops being offered.
 const auto refused=[&](const char* why){hidden();Check(!box.TakeKey(KeyDown,Enter,0)&&!box.Open(),why);};
 box.TakeKey(KeyDown,Enter,0);hidden(2);
 seat.focused=false;hidden();Check(!box.Open(),"The message box stayed open without the focus");
 refused("Enter opened the message box behind another window");
 seat.focused=true;seat.clear=false;refused("Enter opened the message box under Ember's menu");
 seat.clear=true;seat.fighting=false;refused("Enter opened the message box outside a fight");
 // Chat in matches off, which a hidden frame reads from the preferences its view carries: Enter is the game's.
 using Scope=netplay::FightChatPreferences::Scope;
 seat.fighting=true;h.view.preferences.fightChat.scope=Scope::Off;refused("Enter opened the message box with Chat in matches off");
 h.view.preferences.fightChat.scope=Scope::MyTable;
 // Another message key: the box is offered on it and Enter is the game's; with none there is no box at all.
 using Key=netplay::FightChatPreferences::Key;
 constexpr unsigned long long T=0x54;
 h.view.preferences.fightChat.key=Key::T;refused("Enter opened the message box with T as the message key");
 Check(box.TakeKey(KeyDown,T,0)&&box.Open(),"T did not open the message box it was chosen for");
 key(ImGuiKey_Escape);
 h.view.preferences.fightChat.key=Key::None;refused("Enter opened the message box with no message key");
 Check(!box.TakeKey(KeyDown,T,0)&&!box.Open(),"A key opened the message box with no message key");
 h.view.preferences.fightChat.key=Key::Enter;
 hidden();Check(box.TakeKey(KeyDown,Enter,0)&&box.Open(),"The message box was not offered again in a fight");
 // Another room while Ember is hidden over the fight: the draft written for the last one is not the new room's.
 hidden(4);io.AddInputCharactersUTF8("for the old room");hidden(2);
 sent=h.actions.size();
 JoinChatRoom(h,22);hidden(2);
 key(ImGuiKey_Enter);hidden(2);
 Check(!box.Open()&&h.actions.size()==sent,"A draft written in one room was sent into the next");
 h.view.session.room=netplay::RoomState::Idle;refused("Enter opened a message box with no room to write to");
}
// Room chat without the Chat screen: the board's message row and the message box View opens over
// another screen are the menu's editor over the room's draft. Accept sends and the screen stays; Back
// keeps what was written; the editor counts as typing; and the box gives the focus back where it was.
void ChatEditorJourney(){
 using namespace sf4e;
 Harness h;h.Frame();
 auto& io=ImGui::GetIO();
 const auto key=[&](ImGuiKey k){h.Frame();io.AddKeyEvent(k,true);h.Frame();io.AddKeyEvent(k,false);h.Frame();};
 SetMenuGlyphs(input::PadKeyboard,0,0);
 JoinChatRoom(h,30);
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
 const auto row=[&](const char* id)->const MenuEntry*{
  const auto it=std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& e){return e.id==id;});
  return it==rows.end()?nullptr:&*it;
 };
 auto& nav=h.shell.Navigation();
 h.Screen("room");h.Frame(0,3);
 Check(row("room-say")&&row("room-say")->text&&row("room-say")->value.empty()&&row("room-chat"),"The board's Chat panel had no message row beside its heading");
 // Select opens the menu's keyboard over the board; what is typed is the draft and counts as typing.
 h.Choose("room-say");
 Check(nav.Editing()&&nav.EditingId()=="room-say"&&nav.Screen()=="room","Select on the board's message row did not open the keyboard over the board");
 io.AddInputCharactersUTF8("hi all");h.Frame(0,2);
 Check(row("room-say")->value=="hi all"&&h.shell.ChatTyping(),"Writing on the board's message row was not the draft, or did not count as typing");
 // Back closes the keyboard, sends nothing and keeps what was written, on the board and in Chat alike.
 auto sent=h.actions.size();
 h.Press(MenuInput::Back);h.Frame();
 Check(!nav.Editing()&&nav.Screen()=="room"&&h.actions.size()==sent&&row("room-say")->value=="hi all","Back on the board's message row sent it or lost the draft");
 h.Screen("room-chat");h.Frame(0,3);
 Check(row("compose")&&row("compose")->value=="hi all","The board's draft was not the Chat screen's");
 // Accept sends it once and the board stays; the row empties when the room has the message.
 // The editor opens on the kept draft; End puts the caret after it, whatever the editor selected.
 h.Screen("room");h.Frame(0,2);h.Choose("room-say");key(ImGuiKey_End);io.AddInputCharactersUTF8("!");h.Frame(0,2);
 key(ImGuiKey_Enter);
 Check(!nav.Editing()&&nav.Screen()=="room"&&h.actions.size()==sent+1&&ChatSaid(h.actions.back(),"hi all!"),"Accept on the board's message row did not send it from the board");
 // While it is on its way the row is shut, so the room's echo empties the draft and no editor writes it back to send again.
 h.Choose("room-say");
 Check(!nav.Editing()&&!row("room-say")->enabled,"The board's message row opened on a message still on its way");
 h.view.room.chat.push_back({1,1,"hi all!"});h.Frame(0,2);
 Check(row("room-say")->value.empty()&&row("room-say")->enabled,"The board's message row kept a message the room had");
 h.Choose("room-say");key(ImGuiKey_Enter);h.Frame(0,2);
 Check(h.actions.size()==sent+1&&row("room-say")->value.empty(),"The message the room had was sent a second time from the board");
 // View on the board still opens Chat, the whole conversation.
 h.Press(MenuInput::Chat);
 Check(nav.Screen()=="room-chat"&&!nav.Editing(),"View on the board did not open Chat");
 // Away from the board, View opens a message box over the screen, which stays, and Accept sends it.
 h.Screen("room-members");h.Frame(0,2);
 const std::string focus=nav.Focus();
 h.Press(MenuInput::Chat);h.Frame();
 Check(nav.Screen()=="room-members"&&nav.Editing()&&nav.EditingId()=="quick-chat","View on Members did not open the message box over it");
 io.AddInputCharactersUTF8("brb");h.Frame(0,2);
 Check(h.shell.ChatTyping(),"Writing in the message box over a screen did not count as typing");
 sent=h.actions.size();key(ImGuiKey_Enter);
 Check(!nav.Editing()&&nav.Screen()=="room-members"&&nav.Focus()==focus&&h.actions.size()==sent+1&&ChatSaid(h.actions.back(),"brb"),
  "Accept in the message box over a screen did not send it there, or lost the focus it was opened over");
 h.Frame();Check(!row("quick-chat"),"The message box's row stayed once it closed");
 // View again before the room has it opens no editor on it.
 h.Press(MenuInput::Chat);h.Frame(0,2);
 Check(!nav.Editing()&&nav.Focus()==focus&&!row("quick-chat"),"The message box opened on a message still on its way");
 h.view.room.chat.push_back({2,1,"brb"});h.Frame(0,2);
 Check(h.actions.size()==sent+1,"The message box sent a message twice");
 // Chat's own keyboard writes the draft as it types: it counts as typing, Back keeps it, and Select sends it.
 h.Screen("room-chat");h.Frame(0,3);h.Choose("compose");
 io.AddInputCharactersUTF8("soon");h.Frame(0,2);
 Check(nav.EditingId()=="compose"&&row("compose")->value=="soon"&&h.shell.ChatTyping(),"Chat's keyboard did not write the draft as it typed, or closed");
 h.Press(MenuInput::Back);h.Frame();
 Check(!nav.Editing()&&h.actions.size()==sent+1&&row("compose")->value=="soon","Back on Chat's keyboard sent the message or lost it");
 h.Choose("compose");
 Check(h.actions.size()==sent+2&&ChatSaid(h.actions.back(),"soon"),"Select on Chat's kept draft did not send it");
 h.view.room.chat.push_back({3,1,"soon"});h.Frame(0,2);
 // Over Home too; Back closes it with the draft kept, and the next box opens on it.
 h.Screen("home");h.Frame(0,2);
 const std::string home=nav.Focus();
 h.Press(MenuInput::Chat);h.Frame();
 io.AddInputCharactersUTF8("later");h.Frame(0,2);
 sent=h.actions.size();h.Press(MenuInput::Back);h.Frame();
 Check(!nav.Editing()&&nav.Screen()=="home"&&nav.Focus()==home&&h.actions.size()==sent,"Back in the message box over Home sent it, left the screen or lost the focus");
 h.Press(MenuInput::Chat);h.Frame();
 Check(nav.EditingId()=="quick-chat"&&nav.Draft()=="later","The message box did not open again on the draft Back kept");
 h.Press(MenuInput::Back);h.Frame();
 // Another screen while it is open closes it.
 h.Press(MenuInput::Chat);h.Frame();h.Screen("room-members");h.Frame(0,2);
 Check(!nav.Editing()&&!row("quick-chat"),"The message box followed the player to another screen");
 // Without a room View opens nothing.
 h.view.session.room=netplay::RoomState::Idle;h.Screen("home");h.Frame(0,2);
 h.Press(MenuInput::Chat);h.Frame();
 Check(!nav.Editing()&&nav.Screen()=="home","View opened a message box with no room");
 SetMenuEntriesProbe({});
}
void ChatJourneys(){
 using namespace sf4e;
 TranscriptLogic();
 FilterLogic();
 ResultLines();
 FightChatFeedLogic();
 FightChatBoxJourney();
 ChatEditorJourney();
 Harness h;h.Frame();
 auto& io=ImGui::GetIO();
 const auto key=[&](ImGuiKey k){h.Frame();io.AddKeyEvent(k,true);h.Frame();io.AddKeyEvent(k,false);h.Frame();};
 SetMenuGlyphs(input::PadKeyboard,0,0);
 JoinChatRoom(h,20);
 std::uint64_t sequence=0;
 // The room keeps its newest hundred messages, as the real one does.
 const auto say=[&](room::MemberId who,std::string text){
  h.view.room.chat.push_back({++sequence,who,std::move(text)});
  if(h.view.room.chat.size()>room::MaximumChatMessages)h.view.room.chat.erase(h.view.room.chat.begin());
 };
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
 const auto row=[&](const char* id)->const MenuEntry&{
  const auto it=std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& e){return e.id==id;});
  if(it==rows.end())throw std::runtime_error(std::string("No row ")+id);
  return *it;
 };
 say(2,"Earlier");say(3,"Earlier still");
 h.Screen("room");h.Frame(0,3);
 // What was said before the player arrived is not news.
 Check(row("room-chat").value.empty(),"Chat history from before joining counted as unread");
 // The unread count: others' messages, not our own or a muted member's, on the Chat row and the board.
 say(2,"Anyone here?");say(1,"Yes, me");say(3,"Hello");h.Frame();
 Check(row("room-chat").value=="2"&&row("room-chat").detail.find(loc::Tf("room.chat.unread",2))!=std::string::npos,"The Chat row does not count messages from others");
 h.Screen("room-members");h.Choose("member-3");h.Press(MenuInput::Down);h.Press(MenuInput::Select);h.Screen("room");h.Frame();
 Check(row("room-chat").value=="1","A muted member's message still counts as unread");
 h.Screen("room-members");h.Choose("member-3");h.Press(MenuInput::Down);h.Press(MenuInput::Select);h.Screen("room");h.Frame();
 Check(row("room-chat").value=="2","Unmuting did not bring the count back");
 // Opening Chat clears it; so does reading it where the keyboard opens it.
 h.Press(MenuInput::Chat);Check(h.shell.Navigation().Screen()=="room-chat","View did not open chat");
 h.Frame(0,2);h.Press(MenuInput::Chat);h.Frame();
 Check(h.shell.Navigation().Screen()=="room"&&row("room-chat").value.empty(),"Opening Chat did not clear the unread count");
 say(2,"Another");h.Frame();Check(row("room-chat").value=="1","A message after reading did not count");
 h.Screen("home");say(2,"While on Home");h.Frame();h.Screen("room");h.Frame();
 Check(row("room-chat").value=="2","Messages that arrived away from the room screens did not count");
 // The message box is live as soon as the screen opens: letters, F, T and C are text.
 h.Screen("room");h.Press(MenuInput::Chat);h.Frame(0,4);
 h.Frame();
 Check(row("compose").text&&row("compose").hint.empty()&&row("compose").value.empty(),"An empty draft offers Send instead of the keyboard");
 // A pad has no keys to type with: Select on the empty box opens the keyboard
 // (the on-screen one for a pad), and accepting it sends the message.
 h.Press(MenuInput::Select);Check(h.shell.Navigation().Editing(),"Select on the empty message box did not open the keyboard");
 io.AddInputCharactersUTF8("gg");h.Frame(0,2);
 {const auto before=h.actions.size();key(ImGuiKey_Enter);
  Check(!h.shell.Navigation().Editing()&&h.actions.size()==before+1&&ChatSaid(h.actions.back(),"gg"),"The message written on the keyboard was not sent");}
 say(1,"gg");h.Frame(0,2);
 Check(h.shell.Navigation().Screen()=="room-chat"&&row("compose").value.empty(),"The keyboard's message stayed in the draft after the room had it");
 io.AddInputCharactersUTF8("fct ");h.Frame(0,2);key(ImGuiKey_F);key(ImGuiKey_Space);
 Check(h.shell.Navigation().Screen()=="room-chat"&&row("compose").value=="fct ","Typing in chat pressed a menu key or was lost");
 io.AddInputCharactersUTF8("Hel");h.Frame(0,2);
 Check(row("compose").value=="fct Hel"&&row("compose").enabled,"Typed text did not reach the draft");
 // Escape leaves without taking the draft; coming back and typing adds to it.
 key(ImGuiKey_Escape);
 Check(h.shell.Navigation().Screen()=="room","Escape did not return to the board");
 key(ImGuiKey_C);h.Frame(0,4);
 Check(h.shell.Navigation().Screen()=="room-chat"&&row("compose").value=="fct Hel","Leaving the Chat screen lost the draft");
 io.AddInputCharactersUTF8("lo");h.Frame(0,2);
 Check(row("compose").value=="fct Hello","Typing after returning replaced the draft instead of adding to it");
 h.Press(MenuInput::Back);Check(h.shell.Navigation().Screen()=="room","Back did not return to the board");
 h.Press(MenuInput::Chat);h.Frame(0,4);Check(row("compose").value=="fct Hello","Back from Chat lost the draft");
 // Enter sends the draft, once; the draft stays until the room's chat has it.
 for(int i=0;i<3;++i)key(ImGuiKey_Backspace);
 Check(row("compose").value=="fct He","Backspace in the box did not edit the draft");
 io.AddInputCharactersUTF8("llo");h.Frame(0,2);
 auto sent=h.actions.size();
 key(ImGuiKey_Enter);
 Check(h.actions.size()==sent+1&&ChatSaid(h.actions.back(),"fct Hello"),
  "Enter did not send the draft");
 key(ImGuiKey_Enter);
 Check(h.actions.size()==sent+1,"Enter sent the same text twice while it was on its way");
 Check(row("compose").value=="fct Hello"&&h.shell.Navigation().Screen()=="room-chat","The draft left the box before the room had the message");
 // A different member saying the same words is not our message arriving.
 say(2,"fct Hello");h.Frame(0,2);
 Check(row("compose").value=="fct Hello","Another member's identical message cleared the draft");
 say(1,"fct Hello");h.Frame(0,2);
 Check(row("compose").value.empty()&&row("compose").text,"The draft stayed after the room's chat had the message");
 // A send the room refuses, or that never arrives, keeps the draft and can be sent again.
 io.AddInputCharactersUTF8("Try again");h.Frame(0,2);
 sent=h.actions.size();key(ImGuiKey_Enter);
 Check(h.actions.size()==sent+1,"The second message was not sent");
 h.Wait(9);h.Frame();
 Check(row("compose").value=="Try again"&&row("compose").enabled,"A message the room never took lost its draft");
 key(ImGuiKey_KeypadEnter);
 Check(h.actions.size()==sent+2&&ChatSaid(h.actions.back(),"Try again"),"A refused message could not be sent again, or the numpad's Enter does not send");
 // A connection that is lost leaves the box and the draft alone. Enter holds the message and it goes out once, when the room is back.
 h.Wait(9);h.Frame();
 h.view.session.control=netplay::Health::Lost;h.Frame(0,2);
 Check(row("compose").enabled&&row("compose").value=="Try again"&&io.WantTextInput,"A lost connection took the message box or the draft");
 sent=h.actions.size();key(ImGuiKey_Enter);
 Check(h.actions.size()==sent&&!row("compose").enabled,"A message was sent into a lost connection, or Enter did not hold it");
 h.view.session.control=netplay::Health::Healthy;h.Frame(0,5);
 Check(h.actions.size()==sent+1&&ChatSaid(h.actions.back(),"Try again"),"A held message did not go out when the connection came back");
 h.Frame(0,5);Check(h.actions.size()==sent+1&&row("compose").value=="Try again","A held message went out twice, or its draft left before the room had it");
 // The draft is the player's own for the room they are in: another room starts empty.
 JoinChatRoom(h,21);h.Frame(0,3);
 Check(row("compose").value.empty()&&h.shell.Navigation().Screen()=="room-chat","A different room kept the draft");
 // Long history scrolls with the pad or the keys, follows new messages only from the bottom, and starts at the newest.
 sequence=0;JoinChatRoom(h,22);
 for(unsigned i=0;i<60;++i)say(i%2?2:3,"Message number "+std::to_string(i)+" with enough words to be worth reading in full.");
 h.Screen("room");h.Frame(0,2);h.Screen("room-chat");h.Frame(0,4);
 auto* log=ActiveWindow("Chat transcript");
 Check(log&&log->ScrollMax.y>0&&std::fabs(log->Scroll.y-log->ScrollMax.y)<1.5f,"Chat did not open at its newest message");
 const float bottom=log->Scroll.y;
 h.Frame(MenuInput::Up,20);h.Frame(0,2);
 Check(log->Scroll.y<bottom-20,"Holding Up did not scroll the chat back");
 const float reading=log->Scroll.y;
 say(2,"Arrives while reading");h.Frame(0,3);
 Check(std::fabs(log->Scroll.y-reading)<1.5f,"A new message pulled the reader away from earlier ones");
 h.Frame(MenuInput::Down,200);h.Frame(0,2);
 Check(std::fabs(log->Scroll.y-log->ScrollMax.y)<1.5f,"Holding Down did not return to the newest message");
 say(3,"Arrives at the bottom");h.Frame(0,3);
 Check(std::fabs(log->Scroll.y-log->ScrollMax.y)<1.5f,"The chat stopped following new messages at the bottom");
 key(ImGuiKey_PageUp);
 Check(log->Scroll.y<log->ScrollMax.y-50,"Page Up did not scroll the chat back");
 // The room's own epoch change empties the transcript.
 JoinChatRoom(h,23);h.Frame(0,2);
 Check(h.shell.Transcript().Lines().empty(),"A different room kept the old chat");
 // With Ember hidden only Background runs, and it keeps the chat as a drawn frame does.
 const auto hidden=[&](int count,float seconds){
  for(int i=0;i<count;++i){
   io.DeltaTime=seconds;ImGui::NewFrame();
   h.shell.Background(h.view,h.view.room,[&](ShellAction a){h.actions.push_back(a);return h.accept;});ImGui::Render();
  }
 };
 // The room drops a member's messages when they go, as the real one does.
 const auto leave=[&](room::MemberId id){
  auto& r=h.view.room;
  r.members.erase(std::remove_if(r.members.begin(),r.members.end(),[&](const room::Member& m){return m.id==id;}),r.members.end());
  r.chat.erase(std::remove_if(r.chat.begin(),r.chat.end(),[&](const room::ChatMessage& m){return m.sender==id;}),r.chat.end());
 };
 // Hidden on the Chat screen: a member who speaks and goes, a visit, two games and a Ready timeout all land, and none of it is read.
 sequence=0;JoinChatRoom(h,24);h.view.room.tables[0].p1=1;h.view.room.tables[0].p2=2;
 h.Screen("room-chat");h.Frame(0,3);
 hidden(1,1.f/60);say(3,"Before I go");hidden(1,1.f/60);leave(3);hidden(1,1.f/60);
 room::Member fourth;fourth.id=4;fourth.name="Fourth";h.view.room.members.push_back(fourth);hidden(1,1.f/60);leave(4);hidden(1,1.f/60);
 h.view.room.tables[0].score[1]=1;hidden(1,1.f/60);h.view.room.tables[0].score[0]=1;hidden(1,1.f/60);
 h.view.roomNotices.push_back({1,room::Event{room::Event::Kind::ReadyTimeout,1,0,2,room::MatchResult::Abort}});hidden(1,1.f/60);
 {
  using ui::ChatLine;
  const auto& lines=h.shell.Transcript().Lines();
  Check(lines.size()==7&&lines[0].kind==ChatLine::Kind::Message&&lines[0].text=="Before I go"&&lines[0].name=="Third"&&
   lines[1].kind==ChatLine::Kind::Left&&lines[1].name=="Third","A message sent and taken back by leaving while Ember was hidden was lost");
  Check(lines[2].kind==ChatLine::Kind::Joined&&lines[2].name=="Fourth"&&lines[3].kind==ChatLine::Kind::Left&&lines[3].name=="Fourth",
   "A member who came and went while Ember was hidden was not announced");
  Check(lines[4].kind==ChatLine::Kind::GameWon&&lines[4].name=="Peer"&&lines[5].kind==ChatLine::Kind::GameWon&&lines[5].name=="Local"&&
   lines[5].score[0]==1&&lines[5].score[1]==1,"Games won while Ember was hidden were not announced");
  Check(lines[6].kind==ChatLine::Kind::ReadyTimeout&&lines[6].name=="Peer"&&lines[6].table==1,
   "A Ready timeout while Ember was hidden was not announced");
 }
 Check(h.shell.Transcript().Unread({})==1,"Hiding Ember on Chat read the messages that arrived while hidden");
 h.Screen("room");h.Frame();
 Check(row("room-chat").value=="1"&&h.shell.Transcript().Lines().size()==7,"Reopening Ember lost what arrived while hidden, or read it on the board");
 h.Screen("room-chat");h.Frame(0,2);
 Check(h.shell.Transcript().Unread({})==0,"Opening Chat after Ember was hidden did not read it");
 // A message sent just before Ember is hidden takes the draft when it arrives, even past its 8 seconds.
 io.AddInputCharactersUTF8("Sent then hidden");h.Frame(0,2);
 sent=h.actions.size();key(ImGuiKey_Enter);
 Check(h.actions.size()==sent+1,"The message before hiding was not sent");
 hidden(1,9);say(1,"Sent then hidden");hidden(1,1.f/60);h.Frame(0,2);
 Check(row("compose").value.empty()&&h.actions.size()==sent+1,"A message that arrived while Ember was hidden stayed in the draft");
 // Past its 8 seconds the same text may be sent again, and either arrival takes the draft.
 io.AddInputCharactersUTF8("Slow one");h.Frame(0,2);
 sent=h.actions.size();key(ImGuiKey_Enter);
 h.Wait(9);h.Frame();
 Check(row("compose").value=="Slow one"&&row("compose").enabled,"A message past its 8 seconds could not be sent again");
 key(ImGuiKey_Enter);key(ImGuiKey_Enter);
 Check(h.actions.size()==sent+2,"A message past its 8 seconds was not sent again once, or was sent twice");
 say(1,"Slow one");h.Frame(0,2);
 Check(row("compose").value.empty(),"A message that arrived after its 8 seconds stayed in the draft");
 // A late arrival leaves a draft the player has since changed.
 io.AddInputCharactersUTF8("Edited later");h.Frame(0,2);
 key(ImGuiKey_Enter);h.Wait(9);h.Frame();
 io.AddInputCharactersUTF8(" more");h.Frame(0,2);
 say(1,"Edited later");h.Frame(0,2);
 Check(row("compose").value=="Edited later more","A late arrival took a draft the player had changed");
 // A room fence that opens and closes every frame (a room updating over a slow link) leaves the box, the screen and the keys alone.
 sequence=0;JoinChatRoom(h,30);h.view.session.coordinated=true;h.view.session.authorityWritable=true;
 h.Screen("room");h.Frame();
 h.Frame(MenuInput::Chat);
 const auto flip=[&]{h.view.session.authorityWritable=!h.view.session.authorityWritable;};
 // Send follows the draft alone, whatever the fence does.
 const auto flicker=[&](const std::string& text){
  for(const char c:text){
   flip();
   const ImGuiKey letter=c=='f'?ImGuiKey_F:c=='c'?ImGuiKey_C:c=='t'?ImGuiKey_T:c==' '?ImGuiKey_Space:ImGuiKey_X;
   io.AddKeyEvent(letter,true);io.AddInputCharactersUTF8(std::string(1,c).c_str());h.Frame();io.AddKeyEvent(letter,false);
   Check(h.shell.Navigation().Screen()=="room-chat"&&io.WantTextInput,"The fence flipping took the message box or the screen");
   Check(row("compose").value.empty()||row("compose").enabled,"The fence flipping switched Send off while there was a draft");
  }
 };
 // The very first frame of the screen has a key down too: a letter pressed as Chat opens is text, not a shortcut.
 io.AddKeyEvent(ImGuiKey_C,true);io.AddInputCharactersUTF8("c");h.Frame();io.AddKeyEvent(ImGuiKey_C,false);
 Check(h.shell.Navigation().Screen()=="room-chat","A letter pressed as Chat opened acted as a menu key");
 flip();h.Frame(0,3);
 flicker("fct xtc f");
 h.Frame(0,2);
 const std::string drafted=row("compose").value;
 Check(drafted.size()>=9&&drafted.compare(drafted.size()-9,9,"fct xtc f")==0,"Characters were lost while the fence flipped under the message box");
 // With the box not yet active, the keys are still text on this screen.
 io.AddKeyEvent(ImGuiKey_C,true);h.Frame();io.WantTextInput=false;
 Check((KeyboardMenuBits()&MenuInput::Chat)&&!(KeyboardMenuBits(true)&MenuInput::Chat),"A chat screen's letters still count as menu keys");
 io.AddKeyEvent(ImGuiKey_C,false);h.Frame();
 // Enter while the room is catching up holds the message; it goes out once, when the room can take it.
 h.view.session.authorityWritable=false;h.Frame(0,2);
 sent=h.actions.size();key(ImGuiKey_Enter);key(ImGuiKey_Enter);
 Check(h.actions.size()==sent&&!row("compose").enabled&&row("compose").value==drafted,"A message was sent while the room was fenced, or was not held");
 flip();h.Frame(0,3);
 Check(h.actions.size()==sent+1&&ChatSaid(h.actions.back(),drafted),
  "A held message did not go out when the room could take it");
 for(int i=0;i<6;++i){flip();h.Frame();}
 Check(h.actions.size()==sent+1,"A held message went out again as the fence flipped");
 say(1,drafted);h.Frame(0,2);
 Check(row("compose").value.empty(),"The draft stayed after the room's chat had the held message");
 // A message held when the room closes is let go, and the draft stays for the player to decide.
 h.view.session.authorityWritable=false;h.Frame(0,2);
 io.AddInputCharactersUTF8("Too late");h.Frame(0,2);key(ImGuiKey_Enter);
 h.view.room.closed=true;h.Frame(0,2);
 Check(row("compose").value=="Too late","A closed room took the draft");
 sent=h.actions.size();h.view.room.closed=false;h.view.session.authorityWritable=true;h.Frame(0,4);
 Check(h.actions.size()==sent&&row("compose").enabled,"A message held when the room closed was sent later");
 // Only one message is held at a time: editing the draft and pressing Enter again changes nothing about what goes out.
 h.view.session.authorityWritable=false;h.Frame(0,2);
 sent=h.actions.size();key(ImGuiKey_Enter);h.Frame(0,2);
 io.AddInputCharactersUTF8("!");h.Frame(0,2);key(ImGuiKey_Enter);
 Check(h.actions.size()==sent,"A second Enter while a message was held was sent");
 Check(row("compose").value=="Too late!","The draft was not left to edit while a message was held");
 Check(!row("compose").enabled,"Send stayed offered while a message was held");
 h.view.session.authorityWritable=true;h.Frame(0,4);
 Check(h.actions.size()==sent+1&&ChatSaid(h.actions.back(),"Too late"),"The held message was replaced by the edited draft, or not sent");
 say(1,"Too late");h.Frame(0,2);
 Check(row("compose").value=="Too late!"&&row("compose").enabled,"The held message's arrival took the edited draft, or the edited draft could not be sent");
 key(ImGuiKey_Enter);
 Check(h.actions.size()==sent+2&&ChatSaid(h.actions.back(),"Too late!"),"The edited draft was not sent after the held message");
 say(1,"Too late!");h.Frame(0,2);
 // A retry held while the original is still on its way does not repeat it when the original turns up.
 io.AddInputCharactersUTF8("Retry me");h.Frame(0,2);
 key(ImGuiKey_Enter);h.Wait(9);h.Frame();
 sent=h.actions.size();
 h.view.session.authorityWritable=false;h.Frame(0,2);
 key(ImGuiKey_Enter);
 Check(h.actions.size()==sent&&row("compose").value=="Retry me","A retry was sent into a fenced room, or its draft was lost");
 say(1,"Retry me");h.Frame(0,2);
 Check(row("compose").value.empty(),"The original's arrival did not take the draft while a retry waited");
 h.view.session.authorityWritable=true;h.Frame(0,4);
 Check(h.actions.size()==sent,"A held retry was sent after the original had arrived");
 // Hiding Ember does not cancel a held message: it goes out once, unedited, when the room is back, from a hidden frame too
 // (a fight's message box sends from one).
 h.view.session.authorityWritable=false;h.Frame(0,2);
 io.AddInputCharactersUTF8("Away A");h.Frame(0,2);
 key(ImGuiKey_Enter);h.Frame(0,2);
 io.AddInputCharactersUTF8(" B");h.Frame(0,2);
 Check(row("compose").value=="Away A B"&&!row("compose").enabled,"The away fixture did not hold A with B in the draft");
 sent=h.actions.size();
 hidden(3,1.f/60);
 Check(h.actions.size()==sent,"A held message was sent into a fenced room while Ember was hidden");
 h.view.session.authorityWritable=true;hidden(3,1.f/60);
 Check(h.actions.size()==sent+1&&ChatSaid(h.actions.back(),"Away A"),"A message held while Ember was hidden did not go out when the room was back, or the edited draft went instead");
 h.Frame(0,3);
 h.Frame(0,5);Check(h.actions.size()==sent+1&&row("compose").value=="Away A B","A message held while Ember was hidden went out twice, or touched the draft");
 say(1,"Away A");h.Frame(0,2);
 // A submission the runtime refuses leaves the message held; it is tried again later and goes out once.
 h.view.session.authorityWritable=false;h.Frame(0,2);
 key(ImGuiKey_Enter);h.Frame(0,2);
 io.AddInputCharactersUTF8("!");h.Frame(0,2);
 Check(row("compose").value=="Away A B!"&&!row("compose").enabled,"The refusal fixture did not hold the message with an edited draft");
 sent=h.actions.size();h.accept=false;h.view.session.authorityWritable=true;h.Frame();
 Check(h.actions.size()==sent+1&&ChatSaid(h.actions.back(),"Away A B")&&!row("compose").enabled,"A refused submission dropped the held message");
 h.Frame(0,5);
 Check(h.actions.size()==sent+1,"A refused submission was tried again at once");
 // It stays held through more refusals than any limit would allow, each retry a little later than the last.
 for(int refusal=2;refusal<=7;++refusal){
  h.Wait(5.5f);h.Frame();
  Check(h.actions.size()==sent+refusal&&ChatSaid(h.actions.back(),"Away A B")&&!row("compose").enabled&&row("compose").value=="Away A B!",
   "A message was given up after repeated refusals, or the edited draft went instead");
 }
 h.accept=true;h.Wait(5.5f);h.Frame(0,2);
 Check(h.actions.size()==sent+8&&ChatSaid(h.actions.back(),"Away A B"),"A refused submission was not sent once the runtime took submissions again");
 h.Frame(0,5);Check(h.actions.size()==sent+8&&row("compose").value=="Away A B!","The retried message went out twice, or touched the draft");
 say(1,"Away A B");h.Frame(0,2);
 // After a long fence the hint holds through short writable gaps, as the status line does.
 std::vector<std::string> notes;
 SetMenuTextProbe([&](const char* id,float,float,float width,float available){
  if(std::strcmp(id,"chat-note"))return;
  const auto widthOf=[&](const char* text){return ImGui::CalcTextSize(text,nullptr,false,available).x;};
  notes.push_back(width==widthOf(loc::T("room.wait.updating"))?"updating":width==widthOf(loc::T("chat.sending"))?"sending":
   width==widthOf(loc::T("chat.detail"))?"detail":"other");
 });
 h.Wait(1);notes.clear();h.Frame(0,2);
 Check(!notes.empty()&&notes.back()=="detail","The chat hint was not its plain help in a writable room");
 h.view.session.authorityWritable=false;
 for(int i=0;i<4;++i)h.Wait(.1f);
 Check(notes.back()=="updating","A sustained fence did not show the room updating");
 notes.clear();
 for(int i=0;i<20;++i){flip();h.Frame();}
 Check(!notes.empty()&&std::all_of(notes.begin(),notes.end(),[](const std::string& n){return n=="updating";}),"The chat hint flickered through short writable gaps");
 h.view.session.authorityWritable=true;h.Wait(1);h.Frame(0,2);
 Check(notes.back()=="detail","The chat hint stayed on the update after the room settled");
 SetMenuTextProbe({});
 // The log says what changed, at most once a second, with how many changes each line stands for.
 std::vector<std::string> logged;h.shell.SetChatLog([&](const std::string& line){logged.push_back(line);});
 h.Wait(2);logged.clear();
 for(int i=0;i<120;++i){flip();h.Frame();}
 h.view.session.authorityWritable=true;h.Wait(1.5f);
 Check(!logged.empty()&&logged.size()<=4,"Chat availability changes were not logged at a limited rate");
 const auto counted=[&](const std::string& line){const auto at=line.find("last line: ");return at==std::string::npos?0:std::stoi(line.substr(at+11));};
 Check(std::any_of(logged.begin(),logged.end(),[&](const std::string& l){return counted(l)>=10;})&&logged.back().find("sending is writable")!=std::string::npos,
  "The log lines did not count the changes they stand for, or the last one was not the state the chat settled in");
 // A burst that ends where it began is still reported.
 // (Writable is the last line written, and the burst is within the second after it.)
 h.Wait(2);flip();h.Frame();flip();h.Wait(1.1f);logged.clear();
 flip();h.Frame();flip();h.Frame();h.Wait(1.5f);
 Check(logged.size()==1&&counted(logged.back())==2&&logged.back().find("sending is writable")!=std::string::npos,
  "A burst that settled back where it was logged was never reported");
 h.shell.SetChatLog({});
 h.view.session.coordinated=false;
 // A spectator chats during the game it watches, from Ember open over it: the
 // room takes Chat during a game.
 sequence=0;JoinChatRoom(h,31);
 auto& watched=h.view.room.tables[0];watched.p1=2;watched.p2=3;watched.phase=room::TablePhase::Playing;watched.spectators={1};
 watched.matchGeneration=4;h.view.room.members[0].table=0;h.view.session.match=netplay::MatchState::Playing;h.view.watchedGame={0,4};
 h.Screen("room-chat");h.Frame(0,3);
 io.AddInputCharactersUTF8("Nice read");h.Frame(0,2);
 sent=h.actions.size();key(ImGuiKey_Enter);
 Check(h.actions.size()==sent+1&&ChatSaid(h.actions.back(),"Nice read"),
  "A spectator's message during the game it watches was not sent");
 h.view.watchedGame={};h.view.session.match=netplay::MatchState::None;
 // Who else is typing: one line above the box, never the player or a muted member, and the box stays where it is.
 sequence=0;JoinChatRoom(h,32);
 h.view.room.members.push_back(fourth);
 ImVec2 box{};SetMenuCardProbe([&](const char* id,ImVec2 min,ImVec2){if(!std::strcmp(id,"chat-box"))box=min;});
 h.Screen("room-chat");h.Frame(0,3);
 const ImVec2 quiet=box;
 auto& members=h.view.room.members;
 const auto typing=[&]{return h.shell.ChatTypingText(h.view);};
 Check(typing().empty(),"Somebody was typing in a quiet room");
 members[0].typingMs=4000;Check(typing().empty(),"The player was listed as typing");
 members[1].typingMs=4000;h.Frame();
 Check(typing()==loc::Tf("chat.typing.one","Peer")&&box.x==quiet.x&&box.y==quiet.y,"One member typing was not named, or moved the box");
 members[2].typingMs=4000;Check(typing()==loc::Tf("chat.typing.two","Peer","Third"),"Two members typing were not both named");
 members[3].typingMs=4000;Check(typing()==loc::T("chat.typing.many"),"Three members typing were not several people");
 h.Screen("room-members");h.Choose("member-3");h.Press(MenuInput::Down);h.Press(MenuInput::Select);h.Screen("room-chat");h.Frame();
 Check(typing()==loc::Tf("chat.typing.two","Peer","Fourth"),"A muted member was listed as typing");
 for(auto& m:members)m.typingMs=0;
 Check(typing().empty(),"Typing stayed after it ran out");
 SetMenuCardProbe({});
 // The player's own draft counts as typing while it is edited, for 4 seconds after, and not once it is sent.
 h.Frame(0,2);
 Check(!h.shell.ChatTyping(),"An empty draft counted as typing");
 io.AddInputCharactersUTF8("brb");h.Frame(0,2);
 Check(h.shell.ChatTyping(),"Writing a draft did not count as typing");
 h.Wait(4.5f);h.Frame();
 Check(!h.shell.ChatTyping(),"A draft left alone still counted as typing");
 io.AddInputCharactersUTF8("!");h.Frame(0,2);
 Check(h.shell.ChatTyping(),"Editing the draft again did not count as typing");
 h.Screen("room");h.Frame();
 Check(!h.shell.ChatTyping(),"Typing outlived the Chat screen");
 h.Screen("room-chat");h.Frame(0,3);io.AddInputCharactersUTF8("?");h.Frame(0,2);
 Check(h.shell.ChatTyping(),"Typing on return did not count");
 key(ImGuiKey_Enter);
 Check(ChatSaid(h.actions.back(),"brb!?")&&!h.shell.ChatTyping(),
  "A sent draft still counted as typing");
 SetMenuEntriesProbe({});
}
