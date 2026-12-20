#pragma once
// The Training menu's SF6-style look (TrainingMenuDraw.cxx) at 1280 x 800 and
// 640 wide: the tab strip, a focused row and a changed value, a greyed row,
// the Recording carousel over its slots and Shortcut Settings, each shot for
// the gallery; then the mouse: a step of the strip, a tab's name, a value's
// arrow and a click outside the panel, which closes the menu.
#include "ui_render_support.hxx"
#include "../common/Localization.hxx"
#include "../ui/TrainingMenuDraw.hxx"
#include "../ui/TrainingPreview.hxx"
#include "../ui/TrainingPanel.hxx"
#include "../ui/TrainingRows.hxx"
#include "../ui/TrainingLab.hxx"
#include "../ui/MenuProbes.hxx"
#include <imgui.h>
#include <cfloat>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>
namespace {
template<class Size,class Draw>
void ShootTrainingLook(sf4e::training::View& training,sf4e::training::Command& command,int& mode,const Size& size,const Draw& draw) {
    using namespace sf4e;using namespace ui;
    if(!((size.w==1280&&size.h==800)||size.w==640))return;
    mode=1;
    auto& io=ImGui::GetIO();
    auto& nav=TrainingNavigation();
    using Card=std::pair<ImVec2,ImVec2>;
    std::map<std::string,Card> cards;std::vector<MenuEntry> rows;
    SetMenuCardProbe([&](const char* id,ImVec2 a,ImVec2 b){cards[id]={a,b};});
    SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown){rows=shown;});
    const auto open=[&](const char* tab,const char* page=nullptr){nav.Home();nav.Push(tab);if(page)nav.Push(page);cards.clear();draw(nullptr);};
    const auto row=[&](const char* id)->const MenuEntry*{for(const auto& r:rows)if(r.id==id)return &r;return nullptr;};
    const auto within=[](const Card& inner,const Card& outer){return inner.first.x>=outer.first.x-1&&inner.first.y>=outer.first.y-1&&inner.second.x<=outer.second.x+1&&inner.second.y<=outer.second.y+1;};
    const Card screen{ImVec2(0,0),ImVec2(static_cast<float>(size.w),static_cast<float>(size.h))};
    const float u=training_look::Unit(static_cast<float>(size.w),static_cast<float>(size.h),InterfaceScale());
    const bool narrow=size.w/u<900;
    const auto click=[&](ImVec2 at){
        io.AddMousePosEvent(at.x,at.y);draw(nullptr,0,1);
        io.AddMouseButtonEvent(0,true);draw(nullptr,0,1);
        io.AddMouseButtonEvent(0,false);draw(nullptr,0,1);
        io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);draw(nullptr,0,1);
    };
    const auto centre=[](const Card& c){return ImVec2((c.first.x+c.second.x)*.5f,(c.first.y+c.second.y)*.5f);};
    // Dummy Settings with Block focused: the whole screen is the menu's, the
    // panel inside it, the current tab centred under the dots (alone on a
    // narrow screen), and a changed value marked against one left as it starts.
    training.dummy.action=1;training.dummy.guard=1;training.dummy.quickStand=0;
    open("dummy");nav.Focus("dummy.guard",rows);draw("training-look-focused");
    const auto* window=FindWindow("###TrainingControls");
    Require(window->Pos.x<=1&&window->Pos.y<=1&&window->Size.x>=size.w-1&&window->Size.y>=size.h-1,"The Training look does not cover the screen");
    Require(cards.count("training-panel")&&within(cards.at("training-panel"),screen),"The Training panel left the screen");
    Require(cards.count("tab-dummy")&&std::fabs(centre(cards.at("tab-dummy")).x-size.w*.5f)<2,"The current tab is not centred on the strip");
    int names=0;for(const auto& card:cards)if(card.first.rfind("tab-",0)==0)++names;
    Require(names==(narrow?1:5),"The strip shows the wrong number of tab names");
    Require(nav.Focus()=="dummy.guard"&&cards.count("dummy.guard")&&within(cards.at("dummy.guard"),cards.at("training-panel")),"The focused row is not in the panel");
    Require(row("dummy.action")&&row("dummy.action")->valueHighlighted&&row("dummy.quick")&&!row("dummy.quick")->valueHighlighted,
        "A changed value and one left as it starts are not told apart");
    // A greyed row stays focusable and its description says why: Block count, with no On block reversal.
    training_lab::State().plans={};
    nav.Focus("dummy.block-count",rows);draw("training-look-greyed");
    const auto* count=row("dummy.block-count");
    Require(count&&!count->enabled&&nav.Focus()=="dummy.block-count"&&count->detail==loc::T("training.menu.why.needs_block"),"The greyed Block count row lost its focus or its reason");
    // Recording: the carousel heads the panel, the slots under it.
    open("recording");draw("training-look-carousel");
    Require(cards.count("rec.carousel")&&cards.count("rec.slot-0")&&cards.at("rec.carousel").first.y<cards.at("rec.slot-0").first.y&&
        cards.at("rec.carousel").first.y-cards.at("training-panel").first.y<100*u,"The carousel does not head the Recording panel");
    // Shortcut Settings: a page under a tab, on a narrower panel under its title, every row inside it.
    open("basic","shortcuts");draw("training-look-shortcuts");
    const auto& panel=cards.at("training-panel");
    Require(panel.second.x-panel.first.x<=900*u+2&&panel.first.y>=120*u,"Shortcut Settings is not on its own narrower panel under its title");
    int shortcutRows=0;
    for(const auto& card:cards)if(card.first.rfind("sc.",0)==0){++shortcutRows;Require(card.second.first.x>=panel.first.x-1&&card.second.second.x<=panel.second.x+1,"A Shortcut Settings row left its panel");}
    Require(shortcutRows>=8,"Shortcut Settings lost its rows");
    // Screen Display: its rows in a column, the preview tile beside them (not on a narrow
    // screen), a sample for the focused row, and the Live view row last and focusable.
    open("display");
    for(const char* id:{"disp.meter","disp.position","disp.hitboxes","disp.inputs","disp.data","disp.size","disp.live"}){
        nav.Focus(id,rows);draw((std::string("training-look-preview-")+id).c_str());
        if(narrow){Require(!cards.count("preview-tile"),"A narrow screen drew the preview tile");continue;}
        const auto& shownPanel=cards.at("training-panel");
        Require(cards.count("preview-tile")&&within(cards.at("preview-tile"),shownPanel),"The preview tile is not inside the panel");
        Require(cards.count(id)&&cards.at(id).second.x<=cards.at("preview-tile").first.x,(std::string("A Screen Display row runs under the preview tile: ")+id).c_str());
    }
    Require(row("disp.live")&&row("disp.live")->enabled&&!row("disp.live")->value.empty()&&row("disp.live")->detail.find("{0}")==std::string::npos,"The Live view row has no value or a bare placeholder");
    Require(training_look::SampleFor("disp.meter")==training_look::Sample::Meter&&training_look::SampleFor("disp.hitboxes")==training_look::Sample::Boxes&&
        training_look::SampleFor("disp.inputs")==training_look::Sample::Inputs&&training_look::SampleFor("disp.data")==training_look::Sample::Data&&
        training_look::SampleFor("disp.size")==training_look::Sample::Hud&&training_look::SampleFor("disp.live")==training_look::Sample::None,"A row has the wrong preview sample");
    // The mouse: the strip's right end steps to the next tab, a tab's name opens it, a
    // value's right arrow steps it, and a click outside the panel closes the menu.
    open("dummy");
    click(ImVec2(cards.at("tabs").second.x-15,cards.at("tabs").first.y+34*u));
    Require(nav.Screen()=="recording","The strip's right end did not step to the next tab");
    if(!narrow){
        cards.clear();draw(nullptr);
        click(centre(cards.at("tab-display")));
        Require(nav.Screen()=="display","A tab's name clicked did not open it");
    }
    open("dummy");
    command={};
    const auto action=cards.at("dummy.action");
    const auto arrows=training_look::ArrowCentres({action.first,action.second},u);
    click(ImVec2(arrows.second,centre(action).y));
    Require(command.action==training::Action::DummyState&&command.dummy.action==2,"The value's right arrow did not step it");
    TakeForwardedMenuAction();
    const auto& shown=cards.at("training-panel");
    click(ImVec2(shown.first.x*.5f,centre(shown).y));
    Require(TakeForwardedMenuAction().kind==MenuAction::Close,"A click outside the panel did not close the menu");
    SetMenuCardProbe({});SetMenuEntriesProbe({});
    training.dummy.action=1;nav.Home();nav.Push("basic");draw(nullptr);
}
}
