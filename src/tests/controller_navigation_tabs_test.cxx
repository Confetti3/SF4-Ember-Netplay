// The tab strip's tests: the strip as a stop above the rows, the run of tabs
// it shows, and the Training controls width's steps. Linked into the
// ControllerNavigation test, whose main runs them in its order.
#include "../ui/MenuRows.hxx"
#include "../ui/MenuNavigation.hxx"
#include "../ui/V2.hxx"
#include <stdexcept>
#include <string>
#include <vector>
using namespace sf4e::ui;
namespace {
void Check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
}
// The tab strip as a stop above the rows (MenuNavigation::OfferTabs).
void TabStripFocus(){
 std::vector<MenuEntry> rows={Row("a","A",""),Row("b","B",""),Value("c","Volume","3","")};
 MenuNavigation nav("tab-one");double time=0;bool tabs=true;
 const auto frame=[&](unsigned held){time+=.016;nav.OfferTabs(tabs);return nav.Update({held,time},rows);};
 const auto press=[&](unsigned held){const auto a=frame(held);frame(0);return a;};
 frame(0);frame(0);nav.Focus("c",rows);
 for(int i=0;i<60;++i)frame(MenuInput::Up);frame(0);
 Check(nav.Focus()=="a"&&!nav.TabsFocused(),"A held Up walked off the top of the list onto the tabs");
 press(MenuInput::Up);
 Check(nav.TabsFocused()&&nav.Focus().empty()&&nav.Remembered()=="a","Up at the top did not reach the tabs, or a row still reads as focused under them");
 Check(TabDelta(press(MenuInput::Right))==1&&TabDelta(press(MenuInput::Left))==-1,"Left and Right on the tabs are not tab steps");
 nav.Replace("tab-two");frame(0);
 Check(nav.TabsFocused(),"A tab replacing the screen left the strip");
 nav.Replace("tab-one");frame(0);
 Check(press(MenuInput::Select).kind==MenuAction::None&&!nav.TabsFocused()&&nav.Focus()=="a","Select on the tabs did not come back to the row");
 press(MenuInput::Up);press(MenuInput::Down);
 Check(!nav.TabsFocused()&&nav.Focus()=="a","Down from the tabs did not come back to the row");
 press(MenuInput::Up);nav.Focus("b",rows);
 Check(!nav.TabsFocused()&&nav.Focus()=="b","A row focused by a click left the tabs focused");
 press(MenuInput::Up);press(MenuInput::Up);nav.Push("page");frame(0);
 Check(!nav.TabsFocused(),"A pushed screen kept the tabs focused");
 nav.Return();frame(0);
 // A screen left from its strip opens on its rows again.
 press(MenuInput::Up);nav.Push("page");frame(0);press(MenuInput::Up);
 Check(nav.TabsFocused(),"Up on the pushed screen did not reach its tabs");
 nav.Return();frame(0);nav.Push("page");frame(0);
 Check(!nav.TabsFocused()&&!nav.Focus().empty(),"A screen left from its tab strip opened on the strip again");
 nav.Return();frame(0);
 // On a screen without tabs Up from the top row goes round to the last, as in any list.
 tabs=false;nav.Focus("a",rows);press(MenuInput::Up);
 Check(!nav.TabsFocused()&&nav.Focus()=="c","Up reached tabs a screen does not have");
 // A board, its rows drawn in another order than the list's: Up goes by
 // where they are drawn, and from the top one to the tabs.
 tabs=true;
 const auto board=[&](unsigned held){nav.Place("b",{0,100,100,140},{});nav.Place("a",{0,150,100,190},{});frame(held);nav.Place("b",{0,100,100,140},{});nav.Place("a",{0,150,100,190},{});frame(0);};
 board(0);nav.Focus("a",rows);board(MenuInput::Up);
 Check(nav.Focus()=="b"&&!nav.TabsFocused(),"Up on a board did not go to the row drawn above");
 board(MenuInput::Up);
 Check(nav.TabsFocused(),"Up from a board's top row did not reach the tabs");
}

// Which tabs a strip shows (v2::RunOfTabs): all when they fit; else the run
// that keeps the current one in view, never a cut tab, and the overflow that
// shows the dots is the same whichever tab is current.
void TabRuns(){
 const std::vector<float> widths={100,80,120,60,90};
 auto run=v2::RunOfTabs(widths,2,450,16,1);
 Check(run.first==0&&run.end==5&&!run.overflows&&run.x==0,"Tabs that fit were not all shown");
 run=v2::RunOfTabs(widths,0,300,16,1);
 Check(run.first==0&&run.end==3&&run.overflows,"The first tab current did not show the run from the start");
 run=v2::RunOfTabs(widths,4,300,16,1);
 Check(run.first==2&&run.end==5&&run.overflows&&run.x==-150,"The last tab current did not slide the strip to its end");
 run=v2::RunOfTabs(widths,3,300,16,1);
 Check(run.first<=3&&run.end>3&&run.overflows,"The current tab was left out of view");
 Check(v2::RunOfTabs({},0,300,16,1).end==0&&!v2::RunOfTabs({},0,300,16,1).overflows,"No tabs read as some");
}
// Training controls width steps Auto, 40% ... 80% and stops at the ends; only those are valid.
void TrainingWidthSteps(){
 using namespace sf4e::netplay;
 Check(TrainingWidthStepped(TrainingWidthAuto,1)==40&&TrainingWidthStepped(40,-1)==TrainingWidthAuto&&TrainingWidthStepped(TrainingWidthAuto,-1)==TrainingWidthAuto,"Auto does not step to and from 40%");
 Check(TrainingWidthStepped(75,1)==80&&TrainingWidthStepped(80,1)==80&&TrainingWidthStepped(60,-2)==50,"Shares do not step by 5 to 80%");
 Check(TrainingWidthValid(0)&&TrainingWidthValid(40)&&TrainingWidthValid(80)&&!TrainingWidthValid(35)&&!TrainingWidthValid(42)&&!TrainingWidthValid(85),"Training controls width accepts the wrong values");
 Check(TrainingWidthTexts().size()==10,"Training controls width does not offer Auto and nine shares");
}
