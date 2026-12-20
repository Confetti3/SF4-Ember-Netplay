// The run of tabs a strip shows and the Training controls width's steps (the
// strip as a stop above the rows is TabStripFocus in menu_dialog_test.cxx),
// and where the Training menu's look puts its parts.
// Linked into the ControllerNavigation test, whose main runs them in its order.
#include "../ui/MenuRows.hxx"
#include "../ui/MenuNavigation.hxx"
#include "../ui/V2.hxx"
#include "../ui/ControllerNavigation.hxx"
#include "../ui/TrainingMenuDraw.hxx"
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>
using namespace sf4e::ui;
namespace {
void Check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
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
// The Training menu's look (TrainingMenuDraw.cxx) at the boards' 1280 x 800:
// the panel where the mockups put it, five tab names with the current one
// centred, the value arrows inside the row; under 900 design units of width
// the current name alone. LT held is Peek, the menu's Live view.
void TrainingLookParts(){
 using namespace sf4e::ui::training_look;
 const auto near=[](float a,float b){return std::fabs(a-b)<.5f;};
 auto l=LayOut({ImVec2(0,0),ImVec2(1280,800)},1,false);
 Check(near(l.u,1)&&!l.narrow&&near(l.panel.min.x,40)&&near(l.panel.min.y,80)&&near(l.panel.max.x,1240)&&near(l.panel.max.y,700),"The Training panel is not where the mockups put it at 1280 x 800");
 Check(near(l.description.min.y,712)&&near(l.hints.min.y,744)&&l.title.W()==0,"The description and the hints are not under the panel");
 auto spots=TabSpots(l,6,2);
 Check(spots.size()==5&&spots[2].current&&spots[2].tab==2&&near((spots[2].box.min.x+spots[2].box.max.x)*.5f,640)&&spots[0].tab==0&&spots[4].tab==4,"The strip does not show the current tab centred between two neighbours each side");
 Check(TabSpots(l,6,0)[0].tab==4&&TabSpots(l,6,5)[4].tab==1,"The strip's neighbours do not wrap");
 const auto arrows=ArrowCentres(l.panel,l.u);
 Check(arrows.first>l.panel.min.x+600&&arrows.second<l.panel.max.x-100&&arrows.second-arrows.first>300,"The value arrows are not either side of the value column");
 l=LayOut({ImVec2(0,0),ImVec2(1280,800)},1,true);
 Check(l.panel.W()<=900.5f&&l.panel.min.y>=140&&l.title.W()>0,"A page under a tab is not on a narrower panel under its title");
 l=LayOut({ImVec2(0,0),ImVec2(640,720)},1,false);
 Check(l.narrow&&l.u>=.75f&&l.panel.min.x>=0&&l.panel.max.x<=640&&l.panel.max.y<=720&&TabSpots(l,6,3).size()==1,"640 wide did not drop the neighbours or left the screen");
 using namespace sf4e;
 Check(ControllerButtons(0,input::PadXInput,input::xinput::LT)==MenuInput::Peek&&ControllerButtons(0,input::PadXInput,input::xinput::RT)==MenuInput::Describe,"LT is not Peek");
 Check(ControllerButtons(0,input::PadDirectInput,input::xinput::LT)!=MenuInput::Peek,"A stick's numbered button on LT's bit was taken for Peek");
}
