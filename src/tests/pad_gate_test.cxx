// Ember's menu and the game's input (MenuInputCapture.hxx): what a capture
// keeps once it ends, what one pad update gives the game (GatePad), and the
// withheld runs a fight logs (WithheldRuns).
#include "../common/MenuInputCapture.hxx"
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
 const auto withheld=[&](bool open,unsigned held){return capture.Update(open,held).Withheld();};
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
  const auto open=gate.Update(true,direction);
  Check(open.capturing&&open.Withheld()==~0u,"An open menu did not keep every button");
  const auto closed=gate.Update(false,direction);
  Check(!closed.capturing&&closed.kept==direction,"The direction held as the menu closed reached the game");
  const unsigned kept=gate.Update(false,direction|attack).Withheld();
  Check(kept==direction,"A press made after the menu closed was kept while a direction from the menu was held");
  unsigned char caches[0x100];std::memset(caches,0,sizeof(caches));
  const unsigned held=direction|attack;std::memcpy(caches+0x18,&held,4);
  sf4e::input::WithholdNativeInputs(caches,kept);
  Check(sf4e::input::NativeMenuHeld(caches)==attack,"The new press did not survive the menu's clear of the game's caches");
  Check(gate.Update(false,direction|attack|other).kept==direction,"A second new press was kept");
  Check(gate.Update(false,attack).kept==0&&gate.Update(false,attack|direction).kept==0,"The direction pressed again after its release was still kept");
  // The press that closed the menu, first seen held on the update after the capture, stays the menu's.
  MenuInputCapture closing;closing.Update(true,0);
  Check(closing.Update(false,attack).kept==attack&&closing.Update(false,attack).kept==attack&&closing.Update(false,0).kept==0,"The closing press leaked into the game");
 }
 {
  // PadGateDecidesWhatTheGameGets: what one pad update gives the game, and so
  // a fight's GGPO input, and which netplay log count it adds to.
  using sf4e::input::GatePad;using sf4e::input::MenuGate;using sf4e::input::WithheldReason;
  const MenuGate idle{},capturing{true,0},kept{false,0x12};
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
  const MenuGate keptDirection{false,sf4e::StallPresses::DirectionBits};
  const auto heldBack=GatePad(keptDirection,0,false,true);
  Check(!heldBack.withheld&&heldBack.counted==WithheldReason::None,"Directions held from the menu into a fight were withheld or counted");
  // Ember's menu closed over a fight with Up (0x1) and a button (0x20) held: the fighter has Up at once.
  sf4e::input::MenuInputCapture overFight;overFight.Update(true,0x21);
  const auto reopened=GatePad(overFight.Update(false,0x21),0,false,true);
  Check(reopened.withheld==0x20&&reopened.counted==WithheldReason::Kept,"Up held as the menu closed over a fight waited for its release");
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

int main() {
    CaptureAndGate();
    WithheldRunsLog();
    std::puts("pad_gate_test: ok");
    return 0;
}
