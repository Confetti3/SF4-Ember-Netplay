#pragma once
// The replay controls over a replay: the strip in each state with keyboard and
// pad glyphs, the frame meter above it, the input lanes, and that all of them
// hide like the other passive layers. Drawn through the production layer
// boundary in the overlay test mode (7), which takes the layers as set here.
#include "ui_render_support.hxx"
#include "../common/BattlePause.hxx"
#include "../common/ReplayInputs.hxx"
#include "../ui/CameraPanel.hxx"
#include "../ui/OverlayLayers.hxx"
#include "../ui/ReplaysView.hxx"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>
namespace {
template<class Draw>
void ShootReplayControls(sf4e::training::View& training,sf4e::ui::OverlayLayersView& layers,int& mode,int h,const Draw& draw) {
    using namespace sf4e;using namespace ui;using namespace replayinputs;
    const auto saved=training;
    mode=7;
    training.available=false;training.watching=false;training.leavingIn=0;
    layers={};layers.trainingHud=false;layers.showMatchHud=false;
    auto& replay=layers.replay;
    replay.shown=true;replay.armed=true;replay.round=1;replay.cursor=1477;replay.inputsKnown=true;replay.stripAlpha=1;
    replay.roundFrames[0]=2698;replay.roundFrames[1]=1778;replay.roundFrames[2]=2104;
    // The strip stays inside the screen.
    const auto checkStrip=[&](const char* what){
        Require(WindowDrawn("Replay strip"),what);
        const auto* strip=FindWindow("Replay strip");
        const auto* vp=ImGui::GetMainViewport();
        Require(strip->Pos.x>=vp->Pos.x&&strip->Pos.x+strip->Size.x<=vp->Pos.x+vp->Size.x&&strip->Pos.y+strip->Size.y<=vp->Pos.y+vp->Size.y,"Replay strip left the screen");
        Require(!ImGui::GetIO().WantCaptureKeyboard&&!ImGui::GetIO().WantCaptureMouse,"Replay strip captured gameplay input");
    };
    // The pad's glyphs the strip drew: its draw commands with a texture of their own (the prompt art), not the font's.
    const auto stripImages=[&]{
        const auto* strip=FindWindow("Replay strip");
        int images=0;
        if(strip)for(const auto& cmd:strip->DrawList->CmdBuffer)images+=cmd.ElemCount&&cmd.GetTexID()!=ImGui::GetIO().Fonts->TexID;
        return images;
    };
    const auto savedBrand=MenuPromptBrand();
    replay.pad=true;
    for(const auto brand:{gamepads::PromptBrand{gamepads::Brand::Xbox},gamepads::PromptBrand{gamepads::Brand::PlayStation,gamepads::PlayStationArt::PS5},
                          gamepads::PromptBrand{gamepads::Brand::Nintendo},gamepads::PromptBrand{gamepads::Brand::Stick}}) {
        SetMenuPromptBrand(brand);
        draw(brand.brand==gamepads::Brand::Xbox?"replay-prompts-xbox":brand.brand==gamepads::Brand::PlayStation?"replay-prompts-ps5":
            brand.brand==gamepads::Brand::Nintendo?"replay-prompts-nintendo":"replay-prompts-stick");
        checkStrip("Branded replay strip missing");
        // A glyph for each of the bar's seven buttons, RS (Hide), and Select and Y on the hint line. The art cache may
        // have let a prompt go since it was loaded; it comes back over a few frames.
        for(int frame=0;frame<200&&stripImages()!=10;++frame){std::this_thread::sleep_for(std::chrono::milliseconds(5));draw(nullptr);}
        const int images=stripImages();
        if(images!=10)std::fprintf(stderr,"replay strip prompt images: %d for brand %d\n",images,static_cast<int>(brand.brand));
        Require(images==10,"The pad's strip did not draw a glyph for each bar button, Hide, Select and Y");
    }
    SetMenuPromptBrand(savedBrand);
    replay.pad=false;draw("replay-strip-keyboard");checkStrip("Replay strip missing at 1x");
    if(stripImages()!=0)std::fprintf(stderr,"replay strip prompt images with the keys: %d\n",stripImages());
    Require(stripImages()==0,"The keyboard's strip drew pad glyphs");
    // The hint line names the player's own panel key.
    replay.panelKey=3;draw("replay-strip-panel-key");checkStrip("Replay strip missing with another panel key");replay.panelKey=netplay::DefaultPanelKey;
    replay.paused=true;draw("replay-strip-paused");checkStrip("Replay strip missing while paused");
    replay.paused=false;replay.divisor=2;replay.pad=true;draw("replay-strip-half-pad");checkStrip("Replay strip missing at 1/2");
    replay.divisor=4;draw("replay-strip-quarter-pad");checkStrip("Replay strip missing at 1/4");
    replay.pad=false;draw("replay-strip-quarter-keyboard");checkStrip("Replay strip missing at 1/4 with keys");
    replay.paused=true;replay.pad=true;draw("replay-strip-paused-pad");checkStrip("Replay strip missing while paused with a pad");
    // Out of the fight: the chosen speed dimmed, and a control pressed there says when they work.
    replay.paused=false;replay.armed=false;replay.unavailable=true;draw("replay-strip-unavailable");
    Require(WindowDrawn("Replay notice"),"Controls pressed outside the fight did not say so");
    // The replay's frame meter sits above the strip.
    replay.armed=true;replay.unavailable=false;replay.divisor=1;replay.pad=false;replay.meter=true;training.watching=true;
    draw("replay-strip-meter");checkStrip("Replay strip missing under the meter");
    Require(WindowDrawn("Training frame meter"),"A replay asked for with the meter did not draw it");
    Require(FindWindow("Training frame meter")->Pos.y+FindWindow("Training frame meter")->Size.y<=FindWindow("Replay strip")->Pos.y+1,"Replay strip overlaps the frame meter");
    // The "works during the fight" chip with the meter and the strip both shown: it meets neither and stays on screen.
    replay.unavailable=true;draw("replay-strip-unavailable-meter");
    {
        Require(WindowDrawn("Replay notice"),"Controls pressed outside the fight did not say so under the meter");
        const auto* chip=FindWindow("Replay notice");const auto* meter=FindWindow("Training frame meter");const auto* strip=FindWindow("Replay strip");
        const auto apart=[&](const ImGuiWindow* a,const ImGuiWindow* b){
            return a->Pos.x+a->Size.x<=b->Pos.x+.5f||b->Pos.x+b->Size.x<=a->Pos.x+.5f||a->Pos.y+a->Size.y<=b->Pos.y+.5f||b->Pos.y+b->Size.y<=a->Pos.y+.5f;
        };
        Require(apart(chip,meter),"The replay controls chip overlaps the frame meter");
        Require(apart(chip,strip),"The replay controls chip overlaps the strip");
        const auto* vp=ImGui::GetMainViewport();
        Require(chip->Pos.x>=vp->Pos.x&&chip->Pos.x+chip->Size.x<=vp->Pos.x+vp->Size.x&&chip->Pos.y>=vp->Pos.y&&chip->Pos.y+chip->Size.y<=vp->Pos.y+vp->Size.y,
            "The replay controls chip left the screen");
    }
    replay.unavailable=false;
    // Replay takeover: the strip above offers it; while the player has a fighter
    // it shows the takeover's own controls, with Retry lit once the round is over.
    replay.meter=false;training.watching=false;
    replay.takeover=takeover::Phase::Playing;replay.plan.side=0;replay.plan.other=takeover::Other::Block;
    draw("replay-strip-takeover");checkStrip("Replay strip missing during a takeover");
    // The takeover's prompts follow the device last used: with the pad one glyph for Retry and one for Back and no key
    // text; with the keyboard F6 and F7 and no glyph. Clicks and the panel are neither (Device::Pointer).
    {
        const auto windowImages=[&](const char* name){
            const auto* window=FindWindow(name);
            int images=0;
            if(window)for(const auto& cmd:window->DrawList->CmdBuffer)images+=cmd.ElemCount&&cmd.GetTexID()!=ImGui::GetIO().Fonts->TexID;
            return images;
        };
        const auto noKeys=[&](const ui::ReplayHudView& view,bool keys){
            int named=0,glyphs=0;
            for(const auto& control:ui::StripControls(view)){
                named+=control.keys.find("F6")!=std::string::npos||control.keys.find("F7")!=std::string::npos;
                glyphs+=control.glyph!=nullptr;
            }
            return keys?named==2&&glyphs==0:named==0&&glyphs==2;
        };
        replay.pad=true;
        Require(noKeys(replay,false),"A takeover with the pad named F6 or F7, or lacked a glyph for Retry and Back");
        for(const auto brand:{gamepads::PromptBrand{gamepads::Brand::Xbox},gamepads::PromptBrand{gamepads::Brand::PlayStation,gamepads::PlayStationArt::PS5},
                              gamepads::PromptBrand{gamepads::Brand::Nintendo},gamepads::PromptBrand{gamepads::Brand::Stick}}) {
            SetMenuPromptBrand(brand);draw(nullptr);
            for(int frame=0;frame<200&&windowImages("Replay strip")!=2;++frame){std::this_thread::sleep_for(std::chrono::milliseconds(5));draw(nullptr);}
            Require(windowImages("Replay strip")==2,"The takeover's strip with the pad did not draw one glyph each for Retry and Back");
        }
        SetMenuPromptBrand(savedBrand);
        replay.pad=false;draw(nullptr);
        Require(noKeys(replay,true),"A takeover with the keyboard did not name F6 and F7");
        Require(windowImages("Replay strip")==0,"A takeover with the keyboard drew pad glyphs");
    }
    // The count-in: a circle over the fight, above the strip and inside the screen, its ring filling as the seconds
    // run (3 left of 3, 2 left, the last); gone once play starts, and never outside a takeover.
    {
        const auto* vp=ImGui::GetMainViewport();
        replay.countInTotal=180;
        for(const int left:{180,100,20}){
            replay.countInLeft=left;draw(left==100?"replay-takeover-countin":nullptr);
            Require(WindowDrawn("Takeover count-in"),"The takeover's count-in circle was not drawn");
            const auto* circle=FindWindow("Takeover count-in");const auto* strip=FindWindow("Replay strip");
            Require(circle->Pos.x>=vp->Pos.x&&circle->Pos.x+circle->Size.x<=vp->Pos.x+vp->Size.x&&circle->Pos.y>=vp->Pos.y&&
                circle->Pos.y+circle->Size.y<=strip->Pos.y,"The count-in circle left the screen or met the strip");
            Require(std::fabs(circle->Pos.x+circle->Size.x*.5f-(vp->Pos.x+vp->Size.x*.5f))<1&&circle->Pos.y+circle->Size.y*.5f<vp->Pos.y+vp->Size.y*.5f,
                "The count-in circle was not centred above the fighters");
            Require(!ImGui::GetIO().WantCaptureKeyboard&&!ImGui::GetIO().WantCaptureMouse,"The count-in circle took input from the fighter");
        }
        Require(takeover::SecondsLeft(180)==3&&takeover::SecondsLeft(100)==2&&takeover::SecondsLeft(20)==1,"The count-in's seconds were not 3, 2, 1");
        replay.countInLeft=0;draw();
        Require(!WindowDrawn("Takeover count-in"),"The count-in circle stayed once play started");
        replay.countInLeft=60;replay.countInTotal=60;replay.takeover=takeover::Phase::Off;draw();
        Require(!WindowDrawn("Takeover count-in"),"The count-in circle was drawn outside a takeover");
        replay.countInLeft=replay.countInTotal=0;replay.takeover=takeover::Phase::Playing;
    }
    replay.takeover=takeover::Phase::RoundOver;replay.plan.side=1;replay.plan.other=takeover::Other::FollowReplay;replay.pad=true;
    draw("replay-strip-takeover-round-over-pad");checkStrip("Replay strip missing at a takeover's round end");
    replay.takeover=takeover::Phase::Off;replay.plan={};replay.pad=false;
    // Select's side picker: over the strip and on screen, Player 2 chosen, taking no input of its own.
    replay.picker=true;replay.pickerSide=1;replay.paused=true;
    for(const bool pad:{false,true}){
        replay.pad=pad;draw(pad?"replay-picker-pad":"replay-picker");checkStrip("Replay strip missing under the side picker");
        Require(WindowDrawn("Replay picker"),"Select's side picker was not drawn");
        {
            // LS and RS over the cards, A and B in the footer with the pad; F6 and F7 and no glyph with the keyboard.
            const auto pickerImages=[&]{
                const auto* window=FindWindow("Replay picker");
                int images=0;
                if(window)for(const auto& cmd:window->DrawList->CmdBuffer)images+=cmd.ElemCount&&cmd.GetTexID()!=ImGui::GetIO().Fonts->TexID;
                return images;
            };
            for(int frame=0;frame<200&&pad&&pickerImages()!=4;++frame){std::this_thread::sleep_for(std::chrono::milliseconds(5));draw(nullptr);}
            Require(pickerImages()==(pad?4:0),"The side picker's prompts did not follow the device");
        }
        const auto* picker=FindWindow("Replay picker");const auto* strip=FindWindow("Replay strip");const auto* vp=ImGui::GetMainViewport();
        Require(picker->Pos.y+picker->Size.y<=strip->Pos.y+.5f,"The side picker overlaps the strip");
        Require(picker->Pos.x>=vp->Pos.x&&picker->Pos.x+picker->Size.x<=vp->Pos.x+vp->Size.x&&picker->Pos.y>=vp->Pos.y,"The side picker left the screen");
    }
    // Faded out, the strip goes and the picker stays; a takeover has no picker.
    replay.stripAlpha=0;draw();
    Require(WindowDrawn("Replay picker")&&!WindowDrawn("Replay strip"),"The side picker went with the strip");
    replay.stripAlpha=1;replay.takeover=takeover::Phase::Playing;draw();
    Require(!WindowDrawn("Replay picker"),"A takeover drew the side picker");
    replay.takeover=takeover::Phase::Off;replay.picker=false;replay.pickerSide=0;replay.paused=false;replay.pad=false;
    // The takeover's Retry, Back and Other take the transport's place, Retry lit only once the round is over.
    {
        using replaytransport::Command;
        ReplayHudView view;view.armed=true;view.inputsKnown=true;
        // The bar as SF6 lays it out, a click sending what its button does; the keyboard has F1, F2 and Shift+F2.
        const auto bar=BarControls(view);
        const Command order[]={Command::ToStart,Command::PreviousRound,Command::StepBack,Command::TogglePause,Command::Step,Command::NextRound,Command::ToEnd};
        Require(bar.size()==7,"The replay bar did not have its seven buttons");
        for(std::size_t i=0;i<bar.size();++i)Require(bar[i].command==order[i]&&!bar[i].label.empty(),"The replay bar's buttons were out of order or unnamed");
        Require(bar[3].label==loc::T("replays.controls.pause")&&!std::strcmp(bar[3].glyph,"A")&&bar[3].key=="F1"&&bar[2].key=="Shift+F2"&&bar[4].key=="F2"&&
            bar[1].label==loc::T("replays.controls.previous_round")&&!std::strcmp(bar[0].glyph,"LT")&&!std::strcmp(bar[6].glyph,"RT"),
            "The replay bar did not name its buttons and keys");
        // Beside the bar only Hide, after a pad press (RS); the lanes, the meter and the other fighter are the Replay tab's.
        Require(StripControls(view).empty(),"The keyboard's strip offered buttons beside the bar");
        view.pad=true;
        Require(StripControls(view).size()==1&&StripControls(view)[0].command==Command::HideBar,"The pad's strip did not offer RS to hide the bar, and only that");
        view.pad=false;
        // The hint line: Take over (F6 F7, Select on the pad), the Replay options under the panel's key, and the speed.
        auto hints=StripHints(view);
        Require(hints.size()==3&&hints[0].label==loc::T("replays.hint.take")&&hints[0].keys=="F6 F7"&&hints[0].command==Command::Select&&!hints[0].lit&&
            hints[1].label==loc::T("replays.hint.options")&&hints[1].keys=="Home"&&!hints[1].command&&hints[2].command==Command::CycleSpeed&&!hints[2].lit,
            "The hint line did not offer Take over, the Replay options and the speed");
        view.panelKey=3;view.picker=true;view.divisor=2;
        hints=StripHints(view);
        Require(hints[1].keys=="F12"&&hints[0].lit&&hints[2].lit,"The hint line did not name the player's panel key, or light Take and a slower speed");
        view.panelKey=netplay::DefaultPanelKey;view.picker=false;view.divisor=1;
        view.pad=true;
        Require(StripHints(view)[0].glyph&&!std::strcmp(StripHints(view)[0].glyph,"View")&&StripHints(view)[2].glyph&&!std::strcmp(StripHints(view)[2].glyph,"Y")&&
            StripHints(view)[0].keys.empty(),"The pad's hint line did not show Select and Y as the pad's glyphs");
        Require(StripControls(view)[0].glyph&&!std::strcmp(StripControls(view)[0].glyph,"RS"),"The pad's Hide did not show RS as the pad's glyph");
        view.pad=false;
        view.takeover=takeover::Phase::Playing;view.plan.other=takeover::Other::Block;
        Require(BarControls(view).empty()&&StripHints(view).empty(),"A takeover drew the replay bar or its hint line");
        const auto taken=StripControls(view);
        Require(taken[0].command==replaytransport::Command::TakeoverPrimary&&taken[1].command==replaytransport::Command::TakeoverSecondary,
            "A takeover's Retry and Back did not carry their commands");
        Require(taken.size()==3&&taken[0].label==loc::T("replays.takeover.retry")&&!taken[0].lit&&taken[1].label==loc::T("replays.takeover.back")&&
            taken[2].label==loc::T("replays.takeover.other_block")&&taken[2].lit,"A takeover did not put Retry, Back and Other in the transport's place");
        view.takeover=takeover::Phase::RoundOver;
        Require(StripControls(view)[0].lit,"Retry was not lit at a takeover's round end");
    }
    // The feed: with nothing pressed the strip stays up only at a takeover's round end, which waits on Retry, and
    // the lanes, which show the file's inputs, hide while a takeover plays something else.
    {
        Require(!CameraEditorShown(),"The camera's video editor was still open before the replay feed's checks");
        ReplaysView replays;replays.lanes=std::make_shared<replaylane::Lanes>();
        auto& playback=replays.playback;playback.lanes=true;playback.cursor=60;
        ReplayHudFeed feed;ReplayHudView fed;
        const auto fill=[&](takeover::Phase phase){playback.takeover=phase;fed={};feed.Fill(fed,replays,true,10);};
        fill(takeover::Phase::Off);
        Require(fed.lanes&&fed.stripAlpha==0,"The replay's own inputs did not show their lanes, or the strip showed with nothing pressed");
        fill(takeover::Phase::Playing);
        Require(!fed.lanes&&fed.stripAlpha==0,"The lanes showed the file's inputs while a takeover played");
        fill(takeover::Phase::RoundOver);
        Require(!fed.lanes&&fed.stripAlpha==1,"The strip did not stay up at a takeover's round end");
        // RS hid the bar: paused it stays hidden; a takeover's controls show whatever it says.
        playback.barHidden=true;playback.paused=true;
        fill(takeover::Phase::Off);
        Require(fed.stripAlpha==0,"The bar showed after RS hid it");
        fill(takeover::Phase::RoundOver);
        Require(fed.stripAlpha==1,"A hidden bar hid a takeover's controls");
        playback.barHidden=false;playback.paused=false;
    }
    // The lanes: a few rows with presses and held buttons, both sides.
    replay.meter=false;training.watching=false;replay.lanes=true;
    const unsigned held[][3]={{Down|Right,LP|MP,LP},{Down|Right,LP,LP},{Down,0,0},{Left,HK,HK},{0,0,0},{Down|Left,MK|LK,MK},{Up|Right,0,0}};
    const std::uint32_t frames[]={1,3,12,2,40,7,999};
    replay.rowCount[0]=7;replay.rowCount[1]=5;
    for(int side=0;side<2;++side)for(int i=0;i<replay.rowCount[side];++i){
        const int at=(i+side*2)%7;
        replay.rows[side][i].held=static_cast<std::uint16_t>(held[at][0]|held[at][1]);
        replay.rows[side][i].pressed=static_cast<std::uint16_t>(held[at][2]);
        replay.rows[side][i].frames=frames[at];
    }
    replay.rowCount[0]=replaylane::kRows;
    for(int i=7;i<replaylane::kRows;++i)replay.rows[0][i]=replay.rows[0][i-7];
    draw("replay-lanes");
    Require(WindowDrawn("Replay inputs 1")&&WindowDrawn("Replay inputs 2"),"Input lanes not drawn");
    {
        const auto* left=FindWindow("Replay inputs 1");const auto* right=FindWindow("Replay inputs 2");
        Require(left->Pos.x+left->Size.x<right->Pos.x,"Input lanes meet");
        Require(left->Pos.y+left->Size.y<FindWindow("Replay strip")->Pos.y,"Input lanes reach the strip");
        // Under the game's life bars (bottom edge y 117 of its 720p HUD) and inside its HUD, on any screen shape.
        const auto* vp=ImGui::GetMainViewport();const auto game=sf4e::ui::GameHudFrameOf(vp->Pos,vp->Size);
        Require(left->Pos.y>=game.y0+117*game.sy-1&&right->Pos.y>=game.y0+117*game.sy-1,"Input lanes reach the game's life bars");
        Require(left->Pos.x>=game.x0+24*game.sx-1&&right->Pos.x+right->Size.x<=game.x0+1256*game.sx+1,"Input lanes left the game's HUD");
    }
    replay.paused=true;replay.pad=true;draw("replay-lanes-paused-pad");
    // At 1x, faded out: no strip, while the lanes stay.
    replay.paused=false;replay.stripAlpha=0;draw();
    Require(!WindowDrawn("Replay strip")&&WindowDrawn("Replay inputs 1"),"A faded strip still drew, or took the lanes with it");
    // Under Ember's menu, the training controls and the game's pause menu, everything hides.
    replay.stripAlpha=1;replay.meter=true;training.watching=true;
    for(int state=1;state<4;++state){
        SetNativePauseForTest(state==3);
        layers.shellVisible=state==1;layers.trainingControlsOpen=state==2;layers.nativePaused=battlePause.Paused();
        draw();
        Require(!WindowDrawn("Replay strip")&&!WindowDrawn("Replay inputs")&&!WindowDrawn("Training frame meter"),
            "Open window or native pause did not hide the replay controls");
    }
    battlePause.CloseBattle();layers.shellVisible=layers.trainingControlsOpen=layers.nativePaused=false;
    // An export: no strip and no lanes in the video; the meter it asked for stays.
    replay.shown=false;draw();
    Require(!WindowDrawn("Replay strip")&&!WindowDrawn("Replay inputs")&&WindowDrawn("Training frame meter"),"An export drew the replay controls or lost its meter");
    // A netplay match draws its meter as before and no replay layers.
    layers={};layers.matchActive=true;layers.replay.meter=false;draw();
    Require(!WindowDrawn("Replay strip"),"A match drew the replay strip");
    training=saved;layers={};mode=2;draw();
}
}
