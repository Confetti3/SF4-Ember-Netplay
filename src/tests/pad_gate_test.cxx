// Ember's menu and the game's input (MenuInputCapture.hxx): what a capture
// keeps once it ends, what one pad update gives the game (GatePad), and the
// withheld runs a fight logs (WithheldRuns).
#include "../common/MenuInputCapture.hxx"
#include "../common/StartFight.hxx"
#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static void Check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

static void CaptureAndGate() {
 sf4e::input::MenuInputCapture capture;
 const auto withheld=[&](bool open,unsigned held){return sf4e::input::GatePad(capture.Update(sf4e::input::PadHolderOf(open,false),held),0,false,false).withheld;};
 Check(!withheld(false,16),"Native input suppressed while overlay hidden");
 Check(withheld(true,16)&&withheld(true,0),"Open overlay not suppressing native input");
 Check(withheld(false,16)&&withheld(false,16),"Closing leaked held input");
 Check(!withheld(false,0)&&!withheld(false,16),"New gameplay press blocked after release");
 {
  // A direction held as the menu closes stays the menu's until it is let go
  // (outside a fight: GatePad gives it to the fighter in one), but a button
  // pressed beside it reaches the game (and so the GGPO input read from the
  // game's caches) at once, not when every button is up.
  using sf4e::input::MenuInputCapture;
  constexpr unsigned direction=0x2,attack=0x10,other=0x40;
  MenuInputCapture gate;
  const auto open=gate.Update(sf4e::input::PadHolder::Menu,direction);
  Check(open.Capturing()&&sf4e::input::GatePad(open,0,false,false).withheld==~0u,"An open menu did not keep every button");
  const auto closed=gate.Update(sf4e::input::PadHolder::None,direction);
  Check(!closed.Capturing()&&closed.kept==direction,"The direction held as the menu closed reached the game");
  const unsigned kept=gate.Update(sf4e::input::PadHolder::None,direction|attack).kept;
  Check(kept==direction,"A press made after the menu closed was kept while a direction from the menu was held");
  unsigned char caches[0x100];std::memset(caches,0,sizeof(caches));
  const unsigned held=direction|attack;std::memcpy(caches+0x18,&held,4);
  sf4e::input::WithholdNativeInputs(caches,kept);
  Check(sf4e::input::NativeMenuHeld(caches)==attack,"The new press did not survive the menu's clear of the game's caches");
  Check(gate.Update(sf4e::input::PadHolder::None,direction|attack|other).kept==direction,"A second new press was kept");
  Check(gate.Update(sf4e::input::PadHolder::None,attack).kept==0&&gate.Update(sf4e::input::PadHolder::None,attack|direction).kept==0,"The direction pressed again after its release was still kept");
  // The press that closed the menu, first seen held on the update after the capture, stays the menu's.
  MenuInputCapture closing;closing.Update(sf4e::input::PadHolder::Menu,0);
  Check(closing.Update(sf4e::input::PadHolder::None,attack).kept==attack&&closing.Update(sf4e::input::PadHolder::None,attack).kept==attack&&closing.Update(sf4e::input::PadHolder::None,0).kept==0,"The closing press leaked into the game");
 }
 {
  // PadGateDecidesWhatTheGameGets: what one pad update gives the game, and so
  // a fight's GGPO input, and which netplay log count it adds to.
  using sf4e::input::GatePad;using sf4e::input::MenuGate;using sf4e::input::WithheldReason;
  using sf4e::input::PadHolder;
  const MenuGate idle{},capturing{PadHolder::Menu},kept{PadHolder::None,0x12,0x12};
  const auto none=GatePad(idle,0,false,true);
  Check(!none.withheld&&!none.blocked&&none.counted==WithheldReason::None,"A free pad update withheld input");
  // The menu's capture takes every button, the Training gesture's Start among them.
  const auto taken=GatePad(capturing,sf4e::input::NativeStart,false,true);
  Check(taken.withheld==~0u&&taken.blocked&&taken.counted==WithheldReason::Menu,"A capture did not take every button");
  // Kept buttons are withheld one by one; new presses are not blocked. In a fight a kept
  // direction (0x2, Down) is the fighter's at once, and the kept button (0x10) still waits.
  const auto rest=GatePad(kept,0,false,true);
  Check(rest.withheld==0x10&&!rest.blocked&&rest.counted==WithheldReason::Kept,"A kept direction was withheld in a fight, or the kept button reached it");
  Check(GatePad(kept,0,false,false).withheld==0x12,"A direction kept outside a fight reached the game");
  const MenuGate keptDirection{PadHolder::None,sf4e::StallPresses::DirectionBits,sf4e::StallPresses::DirectionBits};
  const auto heldBack=GatePad(keptDirection,0,false,true);
  Check(!heldBack.withheld&&heldBack.counted==WithheldReason::None,"Directions held from the menu into a fight were withheld or counted");
  // Ember's menu closed over a fight with Up (0x1) and a button (0x20) held: the fighter has Up at once.
  sf4e::input::MenuInputCapture overFight;overFight.Update(sf4e::input::PadHolder::Menu,0x21);
  const auto reopened=GatePad(overFight.Update(sf4e::input::PadHolder::None,0x21),0,false,true);
  Check(reopened.withheld==0x20&&reopened.counted==WithheldReason::Kept,"Up held as the menu closed over a fight waited for its release");
  // A moment behind another window in a Practice match, whose pads are polled
  // for Ember's menu (a notification taking the focus): down-back (0x6) and LP
  // (0x10) held through it reach the fighter on the next update, as in the game
  // itself. Outside a fight they wait, as for the menu.
  {
   sf4e::input::MenuInputCapture blip;blip.Update(PadHolder::WindowBehind,0x16);
   const auto back=blip.Update(PadHolder::None,0x16);
   Check(back.kept==0x16&&!back.keptForMenu,"The window's capture did not say it was the window's");
   const auto fight=GatePad(back,0,false,true);
   Check(!fight.withheld&&fight.counted==WithheldReason::None,"Inputs held through a moment behind another window waited in a fight");
   Check(GatePad(back,0,false,false).withheld==0x16,"Inputs held behind another window reached a menu outside a fight");
   // Ember's menu at any moment of the capture keeps its buttons, whichever came first.
   sf4e::input::MenuInputCapture menuThenBehind;menuThenBehind.Update(PadHolder::Menu,0);menuThenBehind.Update(PadHolder::WindowBehind,0);
   Check(GatePad(menuThenBehind.Update(PadHolder::None,0x16),0,false,true).withheld==0x10,"The menu's closing press was lost behind another window");
   sf4e::input::MenuInputCapture behindThenMenu;behindThenMenu.Update(PadHolder::WindowBehind,0);behindThenMenu.Update(PadHolder::Menu,0);
   Check(behindThenMenu.Update(PadHolder::None,0x10).keptForMenu,"A menu opened behind another window did not keep its closing press");
   // The next capture starts afresh: the window alone after the menu keeps nothing.
   menuThenBehind.Update(PadHolder::None,0);menuThenBehind.Update(PadHolder::WindowBehind,0);
   Check(!menuThenBehind.Update(PadHolder::None,0x10).keptForMenu,"A menu from an earlier capture made the window's keep");
   // A moment behind the window while the menu's closing press is still kept leaves it kept.
   sf4e::input::MenuInputCapture closeThenBlip;closeThenBlip.Update(PadHolder::Menu,0);closeThenBlip.Update(PadHolder::None,0x10);
   const auto during=GatePad(closeThenBlip.Update(PadHolder::WindowBehind,0x10),0,false,true);
   Check(during.withheld==~0u&&during.counted==WithheldReason::Focus,"A moment behind the window in a Practice match was not counted as focus");
   const auto after=closeThenBlip.Update(PadHolder::None,0x14);
   Check(after.keptForMenu==0x10&&GatePad(after,0,false,true).withheld==0x10,"The menu's closing press became an attack after a moment behind the window");
   // Its log: the moment behind and nothing kept after it.
   sf4e::input::WithheldRuns runs;sf4e::input::MenuInputCapture logged;
   const auto lines=[&](PadHolder holder,unsigned held){return runs.Update(GatePad(logged.Update(holder,held),0,false,true),true);};
   Check(lines(PadHolder::WindowBehind,0x6).size()==1&&lines(PadHolder::None,0x6).size()==1&&lines(PadHolder::None,0x6).empty(),
    "A moment behind the window logged other than its start and end");
  }
  // Training's gesture withholds only the Start it owns, and no fight count.
  const auto gesture=GatePad(idle,sf4e::input::NativeStart,false,false);
  Check(gesture.withheld==sf4e::input::NativeStart&&!gesture.blocked&&gesture.counted==WithheldReason::None,"The gesture's Start reached the game, or was counted");
  // An update emptied behind another window counts once, as focus, even while the menu captures.
  Check(GatePad(capturing,0,true,true).counted==WithheldReason::Focus&&GatePad(kept,0,true,true).counted==WithheldReason::Focus,
   "An update behind another window counted twice, or not as focus");
  // Only a fight this PC plays counts: a spectator's own menu sends nothing.
  const auto watching=GatePad(capturing,0,true,false);
  Check(watching.counted==WithheldReason::None&&watching.withheld==~0u&&watching.blocked,"A spectator's update was counted, or its capture let go");
 }
}

static void WithheldRunsLog() {
    using sf4e::input::PadGate;using sf4e::input::WithheldReason;using sf4e::input::WithheldRuns;
    const PadGate free{},behind{0,false,WithheldReason::Focus},kept{0x10,false,WithheldReason::Kept},
        menu{~0u,true,WithheldReason::Menu};
    const auto says=[](const std::vector<std::string>& lines,std::size_t i,const char* text){
        return i<lines.size()&&lines[i].find(text)!=std::string::npos;
    };
    WithheldRuns runs;
    // Nothing withheld is no run.
    Check(runs.Update(free,true).empty(),"A free update logged a run");
    // The window behind: a line as it starts, and one with its length as it ends.
    auto lines=runs.Update(behind,true);
    Check(lines.size()==1&&says(lines,0,"went behind another"),"Focus did not log its start");
    for(int i=0;i<4;++i)Check(runs.Update(behind,true).empty(),"A focus run logged again while it lasted");
    lines=runs.Update(kept,true);
    Check(lines.size()==1&&says(lines,0,"behind another for 5 frames")&&says(lines,0,"came to the front"),"The focus run did not end with its length");
    // A kept run logs once, as it ends: its buttons, its length and why.
    lines=runs.Update(free,true);
    Check(lines.size()==1&&says(lines,0,"0x10")&&says(lines,0,"for 1 frame,")&&says(lines,0,"let go"),"A let-go kept run did not say so");
    runs.Update(kept,true);
    lines=runs.Update(menu,true);
    Check(lines.size()==1&&says(lines,0,"menu took the pads again"),"A kept run ended by the menu said it was let go");
    Check(runs.Update(free,true).empty(),"Ember's menu over the fight was logged here: the overlay logs it");
    runs.Update(kept,true);
    lines=runs.Update(behind,true);
    Check(lines.size()==2&&says(lines,0,"went behind another")&&says(lines,1,"so the pad is unread"),"A kept run ended by focus, then focus's start, were not logged in order");
    // The fight's end ends either run, and the next fight starts clean.
    lines=runs.Update(free,false);
    Check(lines.size()==1&&says(lines,0,"the fight ended"),"A focus run did not end with the fight");
    runs.Update(kept,true);
    lines=runs.Update(free,false);
    Check(lines.size()==1&&says(lines,0,"the fight ended"),"A kept run did not end with the fight");
    Check(runs.Update(free,true).empty(),"A run carried into the next fight");
}

// Training's Start (TrainingPad.hxx) in the game's caches: a Start the
// gesture owns is kept from every cache by the bit the caches hold it as
// (0x1000, whose rising edge opens the native pause), not by the pad's
// physical bit; kept from the game.
static void TrainingStartInCaches() {
 using namespace sf4e::input;
 unsigned char caches[0x100];std::memset(caches,0,sizeof(caches));
 const unsigned start=NativeCacheStart|0x10;
 for(unsigned side=0;side<2;++side)for(unsigned cache=0;cache<5;++cache)std::memcpy(caches+0x18+side*0x50+cache*4,&start,4);
 MenuInputCapture capture;
 const auto gate=GatePad(capture.Update(PadHolder::None,start),GestureWithheld(PhysicalStart),false,false);
 WithholdNativeInputs(caches,gate.withheld);
 for(unsigned side=0;side<2;++side)for(unsigned cache=0;cache<5;++cache) {
  unsigned value;std::memcpy(&value,caches+0x18+side*0x50+cache*4,4);
  Check(value==0x10,"The game kept a Start the Training gesture owned, or lost another button with it");
 }
 Check(!GestureWithheld(0)&&!GestureWithheld(PhysicalBack),"A gesture that owns no Start kept one from the game");
}

// Training's Start held to the game's pause is StartFightPlan's pauseSide, one
// update only, and never while the gate blocks every button or outside Training.
static void TrainingStartHold() {
 using namespace sf4e::input;
 const bool none[2]={false,false},assigned[2]={true,true};
 const PadGate given{};
 constexpr auto training=MenuContext::OfflineTraining;
 Check(StartFightPlan(none,assigned,none,given,training,true,1).pauseSide==1,"Start held in Training did not pause the pad's side");
 Check(StartFightPlan(none,assigned,none,given,training,true,0).pauseSide==0,"Start held in Training did not pause Player 1");
 Check(StartFightPlan(none,assigned,none,given,training,false,1).pauseSide==1,"Start held in Training needed the fight to be driven");
 Check(StartFightPlan(none,assigned,none,given,training,true).pauseSide==-1,"A Training update with no hold pressed Start");
 Check(StartFightPlan(none,assigned,none,given,training,true,2).pauseSide==-1,"A hold on no side pressed Start");
 PadGate blocked;blocked.blocked=true;blocked.withheld=~0u;
 Check(StartFightPlan(none,assigned,none,blocked,training,true,1).pauseSide==-1,"Start held reached the game under Ember's menu");
 Check(StartFightPlan(none,assigned,none,given,MenuContext::Unavailable,true,1).pauseSide==-1,"Start held outside Training pressed Start");
 // One rising edge: the plan names the rising cache of that side only, once.
 unsigned char caches[0x100];std::memset(caches,0,sizeof(caches));
 const auto plan=StartFightPlan(none,assigned,none,given,training,true,1);
 StartFightCaches(caches,plan);
 unsigned rising[2],held;std::memcpy(&rising[0],caches+0x1c,4);std::memcpy(&rising[1],caches+0x1c+0x50,4);std::memcpy(&held,caches+0x18+0x50,4);
 Check(rising[1]==NativeCacheStart&&!rising[0]&&!held,"Start held to the game's pause did not reach its side as a fresh press, and only that");
 std::memset(caches,0,sizeof(caches));
 StartFightCaches(caches,StartFightPlan(none,assigned,none,given,training,true));
 std::memcpy(&rising[0],caches+0x1c,4);std::memcpy(&rising[1],caches+0x1c+0x50,4);
 Check(!rising[0]&&!rising[1],"An update with no hold pressed Start again");
}

int main() {
    TrainingStartInCaches();
    TrainingStartHold();
    CaptureAndGate();
    WithheldRunsLog();
    std::puts("pad_gate_test: ok");
    return 0;
}
