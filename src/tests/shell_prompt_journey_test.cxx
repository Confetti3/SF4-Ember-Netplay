#include "../ui/PromptDevice.hxx"
#include "shell_journey_support.hxx"
namespace {
// A deciding Arcade pair's prompt on a DirectInput stick, which has no
// Fighter or Options shortcut (MenuShortcuts): every answer is a row, so
// Character select is reached with the D-pad and chosen with Select.
void DecidingPromptOnStick() {
 using namespace sf4e;
 Harness a;a.view.inputDevice.type=input::PadDirectInput;
 input::MenuButtons stick;stick.confirm=1u<<18;stick.back=1u<<17;stick.confirmGlyph="LK";stick.backGlyph="MK";
 SetMenuGlyphs(input::PadDirectInput,stick);
 NoteMenuDevice(0);NoteMenuDevice(MenuInput::Down);NoteMenuDevice(0);
 Check(!MenuShortcutGlyph(MenuInput::Fighter)&&!MenuShortcutGlyph(MenuInput::Options),"The stick was given a Fighter or Options shortcut");
 JoinedRoom(a,16);a.view.session.generation.room=1;a.view.session.control=netplay::Health::Healthy;
 a.view.room.host=1;a.view.room.revision=3;a.view.room.type=room::RoomType::Arcade;
 room::Member local;local.id=1;local.name="Local";local.table=0;local.seat=0;a.view.room.members.push_back(local);
 room::Member peer;peer.id=2;peer.name="Peer";peer.table=0;peer.seat=1;a.view.room.members.push_back(peer);
 auto& t=a.view.room.tables[0];t.p1=1;t.p2=2;t.revision=7;t.matchGeneration=5;t.phase=room::TablePhase::Playing;
 a.view.room.cabinets[0]=1;a.view.room.cabinets[8]=2;
 a.Screen("room");
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
 std::map<std::string,std::string> words;SetMenuCardTextProbe([&](const std::string& id,const std::string& text){words[id]=text;});
 // The set is over and the pair decides.
 t.lastSet.generation=5;t.lastSet.p1=1;t.lastSet.p2=2;t.lastSet.winnerSeat=0;t.deciding=true;t.rematch[0]=t.rematch[1]=false;
 a.view.matchResult=false;a.Frame();
 a.view.session.match=netplay::MatchState::Playing;a.view.atMainMenu=false;a.view.foughtGame={0,{t.matchGeneration,a.view.gamesInPlace},room::MatchResult::Abort};a.view.matchResult=true;a.Frame();
 std::vector<std::string> ids;for(const auto& e:rows)ids.push_back(e.id);
 Check(a.shell.Navigation().Screen()=="post-match"&&ids==std::vector<std::string>{"rematch","new-opponent","fighter","back"},
  "A deciding Arcade prompt's buttons were not Rematch, New opponent, Character select and Back to room");
 const auto sent=a.actions.size();
 a.FocusOn("fighter");a.Press(MenuInput::Select);
 Check(words["pm-you"]==loc::T("postmatch.character_select")&&a.actions.size()==sent,"Character select chosen by D-pad and Select on a stick was not taken");
 // Once the game is over the room opens on fighter select.
 a.view.matchResult=false;a.view.session.match=netplay::MatchState::PostMatch;a.view.atMainMenu=true;t.phase=room::TablePhase::Waiting;a.open=true;a.Frame(0,5);
 Check(a.shell.Navigation().Screen()=="selection","Character select from a deciding prompt did not open fighter select");
 SetMenuEntriesProbe({});SetMenuCardTextProbe({});
 SetMenuGlyphs(input::PadKeyboard,0,0);
}
}
static void ButtonPromptsRow() {
 using namespace sf4e;
 using namespace sf4e::gamepads;
 Harness h; h.view.inputDevice.type=input::PadXInput;
 h.view.gameplayBrand={Brand::PlayStation,PlayStationArt::PS5};
 SetMenuGlyphs(input::PadXInput,input::xinput::A,input::xinput::B,"LP","LK",h.view.gameplayBrand);
 NoteMenuDevice(0); NoteMenuDevice(MenuInput::Down); NoteMenuDevice(0);
 std::vector<MenuEntry> rows;
 SetMenuEntriesProbe([&](const std::vector<MenuEntry>& entries){rows=entries;});
 h.Screen("player");
 const auto row=[&]() -> const MenuEntry& {
  auto found=std::find_if(rows.begin(),rows.end(),[](const MenuEntry& e){return e.id=="button-prompts";});
  Check(found!=rows.end(),"Button prompts row missing"); return *found;
 };
 const auto prompts=std::find_if(rows.begin(),rows.end(),[](const MenuEntry& e){return e.id=="button-prompts";});
 Check(prompts!=rows.begin()&&(prompts-1)->id=="keyboard"&&(prompts+1)->id=="controls","Button prompts row is not between Keyboard and Fighting buttons");
 Check(row().adjustable&&row().enabled&&!row().choices.empty()&&row().label=="Button prompts","Button prompts is not a standard enabled Value with its values offered");
 Check(row().value=="Automatic"&&row().detail.find("Showing PlayStation buttons.")!=std::string::npos&&MenuPromptBrand()==h.view.gameplayBrand,"Automatic did not detect the gameplay pad");
 // Select opens the values in a panel and changes nothing; Back closes it.
 const auto beforeSelect=h.actions.size(); h.Choose("button-prompts");
 Check(h.actions.size()==beforeSelect&&h.shell.Navigation().Choosing(),"Select did not open Button prompts' values, or activated it");
 h.Press(MenuInput::Back);Check(!h.shell.Navigation().Choosing()&&h.shell.Navigation().Screen()=="player","Back did not close Button prompts' values");
 const ButtonPrompts choices[]={ButtonPrompts::Xbox,ButtonPrompts::PlayStation,ButtonPrompts::Nintendo};
 const PromptBrand brands[]={{Brand::Xbox},{Brand::PlayStation,PlayStationArt::PS4},{Brand::Nintendo}};
 for(unsigned i=0;i<3;++i) {
  const auto before=h.actions.size(); h.Press(MenuInput::Right);
  Check(MenuPromptBrand()==brands[i],"Button prompts did not apply before autosave");
  Check(h.actions.size()==before,"Button prompts bypassed normal autosave");
  h.Frame(0,45);
  Check(Is<commands::SavePreferences>(h.actions.back(),[&](const commands::SavePreferences& s){return s.preferences.buttonPrompts==choices[i];}),"Button prompts did not autosave the next style");
  h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();
 }
 h.Press(MenuInput::Right);Check(MenuPromptBrand()==PromptBrand{Brand::Nintendo},"Button prompts exceeded its last value");
 for(int i=2;i>=0;--i) {
  h.Press(MenuInput::Left);h.Frame(0,45);
  const auto want=static_cast<ButtonPrompts>(i);
  Check(Is<commands::SavePreferences>(h.actions.back(),[&](const commands::SavePreferences& s){return s.preferences.buttonPrompts==want;}),"Button prompts did not autosave the previous style");
  h.view.preferences=std::get<commands::SavePreferences>(h.actions.back()).preferences;h.Frame();
 }
 Check(MenuPromptBrand()==h.view.gameplayBrand,"Automatic did not restore the PS5 variant");
 h.Press(MenuInput::Left);Check(MenuPromptBrand()==h.view.gameplayBrand,"Button prompts exceeded Automatic");
 h.view.canEditPreferences=false;h.Frame();
 Check(!row().enabled&&row().detail==loc::T("settings.leave_room_to_edit"),"Locked Button prompts has the wrong rule or detail");
 const auto count=h.actions.size();h.Press(MenuInput::Right);h.Frame(0,45);Check(h.actions.size()==count,"Locked Button prompts changed preferences");
 h.view.canEditPreferences=true;h.view.gameplayBrand={Brand::Stick};h.Frame();
 Check(row().value=="Automatic"&&row().detail.find("Showing Fight buttons buttons.")!=std::string::npos,"Automatic Stick has the wrong value");
 h.FocusOn("controls");
 SetMenuEntriesProbe({});
 h.Press(MenuInput::Back);Check(h.shell.Navigation().Screen()=="home","Button prompts Back did not leave Player");
 // Detection is about the assigned gameplay pad, independent of the keyboard
 // being used last to navigate, which continues to show keyboard prompts.
 ImGui::GetIO().AddKeyEvent(ImGuiKey_UpArrow,true);h.Frame();NoteMenuDevice(0);
 Check(KeyboardPrompts(),"Keyboard use did not keep keyboard prompts");
 ImGui::GetIO().AddKeyEvent(ImGuiKey_UpArrow,false);h.Frame();
 NoteMenuDevice(0);NoteMenuDevice(MenuInput::Down);NoteMenuDevice(0);
 SetMenuGlyphs(input::PadKeyboard,0,0);
}
// The post-match prompt's Ultra, under the player's answer: Left and Right step
// the pick the next game's Ready carries, through the same step the room's rows
// send, until the player answers; the countdown runs on.
static void PostMatchUltra() {
 using namespace sf4e;
 using Field=ui::SelectionStep::Field;
 Harness a;JoinedRoom(a,18);a.view.session.generation.room=1;a.view.session.control=netplay::Health::Healthy;
 a.view.room.host=1;a.view.room.revision=3;
 room::Member local;local.id=1;local.name="Local";local.table=0;local.seat=0;a.view.room.members.push_back(local);
 room::Member peer;peer.id=2;peer.name="Peer";peer.table=0;peer.seat=1;a.view.room.members.push_back(peer);
 auto& t=a.view.room.tables[0];t.p1=1;t.p2=2;t.revision=7;t.matchGeneration=5;t.phase=room::TablePhase::Playing;
 a.view.ultraSteps=true;a.view.ultraName=ui::UltraName(0,0);a.view.canChangeUltra=true;
 a.Screen("room");
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
 const auto row=[&](const char* id){return std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& e){return e.id==id;});};
 a.view.session.match=netplay::MatchState::Playing;a.view.atMainMenu=false;a.view.foughtGame={0,{t.matchGeneration,a.view.gamesInPlace},room::MatchResult::P1Win};a.view.matchResult=true;a.Frame();
 Check(a.shell.Navigation().Screen()=="post-match"&&a.shell.Navigation().Focus()=="again"&&row("ultra")!=rows.end()&&row("ultra")->enabled&&
  row("ultra")->adjustable&&row("ultra")->value==ui::UltraName(0,0)&&rows.back().id=="ultra","The post-match prompt offers no Ultra under the answer, or Rematch lost the focus");
 a.FocusOn("ultra");const auto sent=a.actions.size();a.Press(MenuInput::Right);
 Check(a.actions.size()==sent+1&&Is<ui::SelectionStep>(a.actions.back(),[](const ui::SelectionStep& s){return s.field==Field::Ultra&&s.delta==1;})&&
  a.shell.Navigation().Screen()=="post-match","Right on the post-match Ultra did not step it");
 // Once the runtime holds the answer, the Ultra is set for the next game.
 a.view.canChangeUltra=false;a.view.readyPress=netplay::ReadyPress::Held;a.Frame();
 Check(row("ultra")!=rows.end()&&!row("ultra")->enabled,"The post-match Ultra still steps after the answer");
 const auto after=a.actions.size();a.Press(MenuInput::Right);
 Check(a.actions.size()==after,"A post-match Ultra stepped after the answer");
 SetMenuEntriesProbe({});
}
// A deciding Arcade pair's prompt after this PC asked for a new opponent and
// the room held the request (Table::wantsNew): asking is an answer Rematch
// can still take back, so Rematch stays open and so does the Ultra for the
// next game; only New opponent is closed, and both views say it was chosen.
static void PostMatchRematchAfterNewOpponent() {
 using namespace sf4e;
 using Field=ui::SelectionStep::Field;
 Harness a;JoinedRoom(a,19);a.view.session.generation.room=1;a.view.session.control=netplay::Health::Healthy;
 a.view.room.host=1;a.view.room.revision=3;a.view.room.type=room::RoomType::Arcade;
 for(int i=0;i<4;++i){room::Member m;m.id=static_cast<room::MemberId>(i+1);m.name="Player "+std::to_string(i+1);m.table=static_cast<std::int8_t>(i/2);m.seat=static_cast<std::int8_t>(i%2);a.view.room.members.push_back(m);}
 auto& t=a.view.room.tables[0];t.p1=1;t.p2=2;t.revision=7;t.matchGeneration=5;t.phase=room::TablePhase::Playing;
 a.view.room.tables[1].p1=3;a.view.room.tables[1].p2=4;a.view.room.tables[1].phase=room::TablePhase::Playing;
 a.view.room.cabinets[0]=1;a.view.room.cabinets[8]=2;a.view.room.cabinets[1]=3;a.view.room.cabinets[9]=4;
 a.view.ultraSteps=true;a.view.ultraName=ui::UltraName(0,0);a.view.canChangeUltra=true;
 a.Screen("room");
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
 std::map<std::string,std::string> words;SetMenuCardTextProbe([&](const std::string& id,const std::string& text){words[id]=text;});
 const auto row=[&](const char* id){return std::find_if(rows.begin(),rows.end(),[&](const MenuEntry& e){return e.id==id;});};
 t.lastSet.generation=5;t.lastSet.p1=1;t.lastSet.p2=2;t.lastSet.winnerSeat=0;t.deciding=true;
 a.view.session.match=netplay::MatchState::Playing;a.view.atMainMenu=false;a.view.foughtGame={0,{t.matchGeneration,a.view.gamesInPlace},room::MatchResult::Abort};a.view.matchResult=true;a.Frame();
 Check(a.shell.Navigation().Screen()=="post-match"&&row("rematch")!=rows.end()&&row("rematch")->enabled&&row("new-opponent")!=rows.end()&&row("new-opponent")->enabled,
  "A deciding prompt did not open with Rematch and New opponent");
 const auto sent=a.actions.size();a.shell.Navigation().Focus("new-opponent",rows);a.Press(MenuInput::Select);
 Check(a.actions.size()==sent+1&&RoomActionIs(a.actions.back(),room::ActionKind::NewOpponent),"The prompt's New opponent did not ask the room");
 // The room holds the request until a set ends or a seat comes free.
 t.wantsNew[0]=true;++t.revision;++a.view.room.revision;a.Frame(0,2);
 Check(a.shell.Navigation().Screen()=="post-match","The prompt closed once New opponent was asked for");
 Check(row("new-opponent")!=rows.end()&&!row("new-opponent")->enabled,"New opponent stayed open after it was asked for");
 Check(row("rematch")!=rows.end()&&row("rematch")->enabled,"Rematch closed after this PC asked for a new opponent");
 Check(row("ultra")!=rows.end()&&row("ultra")->enabled&&row("ultra")->adjustable,"The Ultra closed after this PC asked for a new opponent");
 Check(words["pm-you"]==loc::T("room.new_opponent_chosen"),"This PC's row did not say New opponent was chosen");
 // The Ultra still steps, and Rematch still answers, taking the request back.
 a.shell.Navigation().Focus("ultra",rows);const auto stepped=a.actions.size();a.Press(MenuInput::Right);
 Check(a.actions.size()==stepped+1&&Is<ui::SelectionStep>(a.actions.back(),[](const ui::SelectionStep& s){return s.field==Field::Ultra;}),"The Ultra did not step after New opponent was asked for");
 const auto answered=a.actions.size();a.shell.Navigation().Focus("rematch",rows);a.Press(MenuInput::Select);
 Check(a.actions.size()==answered+1&&RoomActionIs(a.actions.back(),room::ActionKind::Rematch),"Rematch after New opponent did not answer the room");
 SetMenuEntriesProbe({});SetMenuCardTextProbe({});
}
// The device the prompts name changes on a press and on nothing else: pad frames then idle ones keep the pad, a key press
// switches to the keyboard, a pad button back, and a held button or key is no new press.
static void PromptDeviceDecision() {
 using sf4e::ui::PromptDevice;
 PromptDevice device;
 const unsigned key=MenuInput::Select,pad=MenuInput::Down;
 for(int frame=0;frame<3;++frame)device.Note(0,false,frame?pad:0);
 Check(!device.Keyboard(),"Pad frames showed the keyboard");
 for(int frame=0;frame<30;++frame)device.Note(0,false,0);
 Check(!device.Keyboard(),"Idle frames changed the prompts");
 device.Note(key,false,0);
 Check(device.Keyboard(),"A key press did not show the keyboard");
 for(int frame=0;frame<30;++frame)device.Note(key,false,0);
 Check(device.Keyboard(),"A key held changed the prompts");
 device.Note(key,false,pad);
 Check(!device.Keyboard(),"A pad button did not show the pad");
 for(int frame=0;frame<30;++frame)device.Note(key,false,pad);
 Check(!device.Keyboard(),"A key and a button held changed the prompts");
 device.Note(key,true,pad);
 Check(device.Keyboard(),"Typing did not show the keyboard");
}
// A key held while a text screen opens and closes (the keys the menu reads change with it) is no new press: the pad's prompts stay.
static void PromptsKeepThePad() {
 using namespace sf4e;
 Harness h;
 SetMenuGlyphs(input::PadXInput,input::xinput::A,input::xinput::B);
 NoteMenuDevice(0);NoteMenuDevice(MenuInput::Down);NoteMenuDevice(0);
 Check(!KeyboardPrompts(),"A pad press did not show the pad's prompts");
 ImGui::GetIO().AddKeyEvent(ImGuiKey_Space,true);h.Frame();
 ReadMenuInput(false,false,0);
 Check(KeyboardPrompts(),"A key press did not show the keyboard's prompts");
 ReadMenuInput(false,false,MenuInput::Down);
 Check(!KeyboardPrompts(),"A pad button after a key did not show the pad's prompts");
 for(int frame=0;frame<6;++frame){
  ReadMenuInput(false,frame%2==0,MenuInput::Down);
  Check(!KeyboardPrompts(),"A text screen opening over a held key changed the prompts");
 }
 ImGui::GetIO().AddKeyEvent(ImGuiKey_Space,false);h.Frame();
 SetMenuGlyphs(input::PadKeyboard,0,0);
}
// A Classic set's last game with nobody waiting: Rematch starts the next set
// in the same battle and says so; that set's first WIN is a game inside it,
// not the end the room recorded for the last one (SetRecord::game).
static void SetGoesOnInPlacePrompt() {
 using namespace sf4e;
 Harness h;
 JoinedRoom(h,16);h.view.session.generation.room=1;h.view.session.control=netplay::Health::Healthy;
 h.view.room.host=1;h.view.room.revision=3;
 room::Member local;local.id=1;local.name="Local";local.table=0;local.seat=0;h.view.room.members.push_back(local);
 room::Member peer;peer.id=2;peer.name="Peer";peer.table=0;peer.seat=1;h.view.room.members.push_back(peer);
 auto& t=h.view.room.tables[0];t.p1=1;t.p2=2;t.revision=7;t.matchGeneration=20;t.phase=room::TablePhase::Playing;
 t.rules.format=room::SetFormat::Ft2;t.rules.instantRematch=true;t.score[0]=1;
 h.Screen("room");
 std::vector<MenuEntry> rows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r){rows=r;});
 const auto again=[&]{for(const auto& e:rows)if(e.id=="again")return e;return MenuEntry{};};
 const auto win=[&](room::MatchResult result){
  h.view.matchResult=false;h.Frame();
  h.view.session.match=netplay::MatchState::Playing;h.view.atMainMenu=false;h.view.foughtGame={0,{20,h.view.gamesInPlace},result};h.view.matchResult=true;h.Frame();};
 win(room::MatchResult::P1Win);
 Check(h.shell.Navigation().Screen()=="post-match"&&again().label==loc::Tf("postmatch.new_set",2)&&again().enabled&&
  again().detail==loc::T("postmatch.again.in_place"),"A set point with nobody waiting did not offer the next set in place");
 // Both chose it: the room records the set as the battle's first game and the next set plays on in it.
 h.Choose("again");h.view.rematchChoices=3;h.Frame();
 t.lastSet.generation=20;t.lastSet.game=0;t.lastSet.p1=1;t.lastSet.p2=2;t.lastSet.winnerSeat=0;t.lastSet.score[0]=2;t.score[0]=0;
 h.view.rematchChoices=0;h.view.matchResult=false;h.view.gamesInPlace=1;h.Frame();
 Check(h.shell.Navigation().Screen()!="post-match","The next set going on in place did not end the prompt");
 win(room::MatchResult::P1Win);
 Check(h.shell.Navigation().Screen()=="post-match"&&again().label==loc::Tf("postmatch.next_game",2,2),
  "The next set's first game in the same battle read as the last set's end");
 // A room whose cabinets move the pair on: the button says Next match, not a new set.
 h.Choose("back");h.view.matchResult=false;h.view.session.match=netplay::MatchState::PostMatch;h.view.atMainMenu=true;h.Frame();
 h.view.room.type=room::RoomType::Arcade;t.matchGeneration=21;t.lastSet={};t.score[0]=1;t.p1=1;t.p2=2;
 h.view.foughtGame={0,{21,h.view.gamesInPlace},room::MatchResult::P1Win};
 h.view.session.match=netplay::MatchState::Playing;h.view.atMainMenu=false;h.view.matchResult=true;h.Frame();
 Check(h.shell.Navigation().Screen()=="post-match"&&again().label==loc::T("postmatch.next_match"),"A set the cabinets move on did not say Next match");
 SetMenuEntriesProbe({});
}
// Each journey has its own harness, one ImGui context at a time.
void ButtonPromptJourneys() {
 SetGoesOnInPlacePrompt();
 ButtonPromptsRow();
 DecidingPromptOnStick();
 PostMatchUltra();
 PostMatchRematchAfterNewOpponent();
 PromptDeviceDecision();
 PromptsKeepThePad();
}
