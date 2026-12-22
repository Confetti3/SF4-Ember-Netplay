// The run of tabs a strip shows and the Training controls width's steps (the
// strip as a stop above the rows is TabStripFocus in menu_dialog_test.cxx).
// Linked into the ControllerNavigation test, whose main runs them in its order.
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
