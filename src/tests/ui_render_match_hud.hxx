#pragma once
// The match HUD of ui_render_test.cxx: the per-frame geometry checks and the shots the
// capture filter keeps (ui_render_match_hud.cxx), and the scenarios of the Ember strip
// and the split layout (name plates over the game's PLAYER labels). `draw` is the
// test's own and `reset` remakes the device objects. The main function keeps the
// renderer, the viewport and locale loops, and sets mode 3 before calling the group.
#include "ui_render_support.hxx"
#include "../common/Localization.hxx"
#include "../ui/Theme.hxx"
#include "../netplay/PlayerPreferences.hxx"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <string>
// Half the Small panel's usual scale on a screen h tall: the least a squeezed panel keeps.
float MatchHudMinimumPanelScale(float h);
bool MatchBoxesOverlap(const sf4e::ui::MatchStripBox& a,const sf4e::ui::MatchStripBox& b);
// Whether the panel or the state line of `bounds` overlaps `box`.
bool MatchHudTouchesBox(const sf4e::ui::MatchStripBounds& bounds,const sf4e::ui::MatchStripBox& box);
// The game's HUD on a window w by h, as the match HUD places itself on it.
inline sf4e::ui::GameHudFrame GameHudOn(float w,float h){return sf4e::ui::GameHudFrameOf(ImVec2(0,0),ImVec2(w,h));}
// Top center on screens of several shapes (geometry only): centred, under the top of the game image
// and over the K.O. sign, the state line below the timer, three sizes, the Ember strip and the split
// panel shrinking to the band or falling back to Bottom center, and the name offset.
void CheckMatchHudTopCenter();
// Each fighter's class mark (geometry only, with the "?" pill, which needs no game art): a
// plate grows by its mark and keeps to the PLAYER label and short of the streak text; no mark
// leaves a plate as it was; the strip's panel does not move.
void CheckMatchHudBadges();
// Each name plate covers the game's own PLAYER 1 label as measured in the game, at 16:9 and on
// 21:9, 16:10 and 4:3 screens, where the game stretches its HUD.
void CheckMatchHudOnGameLabels();
// The export caption's line centred over the timer and Ember's mark in the bottom right corner, on any screen shape.
void CheckExportCaptionMarks();
// One drawn frame of the HUD, in a window of w by h: it never takes input, the Ember
// strip stays inside the safe band and on its anchored half, and the split layout keeps
// its name labels inside the game's HUD (GameHudFrameOf) where the game's own HUD leaves room.
void CheckMatchHudFrame(const sf4e::ui::MatchStripView& matchStrip,int w,int h);
// Whether the capture filter (--match-shots-only) keeps this shot at this window size and scale.
bool MatchHudShotCaptured(const char* shot,int w,int h,float dpi);
// Small, Standard and Large must stay three different sizes at this window size.
void CheckMatchHudScales();
namespace {
// The HUD shots, from the Ember strip through the split layout above the life
// bars. Every drawn frame is checked by CheckMatchHudFrame, so the loops over anchors, sizes
// and spacings also exercise the geometry rules.
template<class Draw,class Reset>
void ShootMatchHud(sf4e::ui::MatchStripView& matchStrip,const Draw& draw,const Reset& reset){
    using namespace sf4e;using namespace sf4e::ui;
    {
        // The strip's link-state line: the most urgent condition wins,
        // a stall names itself, a warning carries the drop countdown.
        MatchStripView strip;strip.names[0]="P1";strip.names[1]="P2";
        Require(MatchStripStateLine(strip).empty(),"Match HUD shows a state line with nothing to say");
        strip.notice="Connection restored.";strip.noticeSeverity=0;
        Require(MatchStripStateLine(strip)=="Connection restored.","Info notice not shown on the match HUD");
        strip.connectionWarning=true;strip.disconnectCountdownMs=2100;
        Require(MatchStripStateLine(strip)==loc::Tf("match.connection_countdown",3),"Connection warning countdown missing or wrong rounding");
        strip.disconnectCountdownMs=-1;
        Require(MatchStripStateLine(strip)==loc::T("match.connection_unstable"),"Connection warning without a countdown");
        strip.predictionStalled=true;
        Require(MatchStripStateLine(strip)==loc::T("match.waiting_opponent"),"A prediction stall must be named on the match HUD");
        strip.notice="Opponent disconnected. The match is over.";strip.noticeSeverity=2;
        Require(MatchStripStateLine(strip)=="Opponent disconnected. The match is over.","An error notice must outrank the stall and warning lines");
        strip.pingMs=68;strip.rollbackFrames=7;strip.appliedDelay=2;
        matchStrip=strip;draw("match-hud-disconnected");
        matchStrip.notice.clear();matchStrip.noticeSeverity=0;matchStrip.predictionStalled=false;
        matchStrip.connectionWarning=true;matchStrip.disconnectCountdownMs=1400;draw("match-hud-warning");
        matchStrip.connectionWarning=false;matchStrip.disconnectCountdownMs=-1;matchStrip.predictionStalled=true;draw("match-hud-stalled");
        matchStrip.predictionStalled=false;
    }
    {
        // A fighter's cells are Ping, Rollback and Delay, and its state line says nothing of the room.
        // A spectator's are the match's Delay ("Own" where each fighter plays at their own), the frames
        // its stream is Behind and Spectating; with nothing more urgent, its line says where it stands.
        MatchStripView fighter;fighter.pingMs=68;fighter.rollbackFrames=2;fighter.appliedDelay=3;
        fighter.queuePosition=2;fighter.queueLength=3;
        const auto cells=MatchTelemetryCells(fighter);
        Require(cells[0].label==loc::T("match.ping")&&cells[0].value=="68 ms"&&cells[1].label==loc::T("match.rollback")&&cells[1].value=="2f"&&
            cells[2].label==loc::T("match.delay")&&cells[2].value=="3f"&&MatchStripStateLine(fighter).empty(),"A fighter's match HUD changed");
        const auto unavailable=MatchTelemetryCells(MatchStripView{})[0].value;
        auto watcher=fighter;watcher.spectator=true;watcher.behindFrames=12;
        auto shown=MatchTelemetryCells(watcher);
        Require(shown[0].label==loc::T("match.delay")&&shown[0].value=="3f"&&shown[1].label==loc::T("match.behind")&&shown[1].value=="12f"&&
            shown[2].label.empty()&&shown[2].value==loc::T("match.spectating"),"A spectator's match HUD does not show its delay and backlog");
        watcher.ownDelays=true;watcher.behindFrames=-1;shown=MatchTelemetryCells(watcher);
        Require(shown[0].value==loc::T("match.delay_own")&&shown[1].value==unavailable,"A spectator's Own delay or unknown backlog is shown wrongly");
        Require(MatchStripStateLine(watcher)==loc::Tf("training.room.queued",2,3),"A spectator's queue place is not on its state line");
        watcher.queuePosition=1;Require(MatchStripStateLine(watcher)==loc::T("match.up_next"),"A spectator next in the queue is not told so");
        watcher.queuePosition=0;Require(MatchStripStateLine(watcher).empty(),"A spectator with nothing to say shows a state line");
        watcher.notice="Connection restored.";Require(MatchStripStateLine(watcher)=="Connection restored.","A notice must outrank a spectator's room line");
    }
    // Each anchor stays inside the safe bounds and on its own edge (checked per frame).
    for(int anchor=1;anchor<=netplay::MaxMatchHudAnchor;++anchor){
        matchStrip.anchor=anchor;
        const auto shot="match-hud-anchor-"+std::to_string(anchor);draw(shot.c_str());
    }
    // A top anchor draws the state line below the panel so it stays on screen; raised moves in from the top.
    matchStrip.anchor=3;matchStrip.connectionWarning=true;matchStrip.disconnectCountdownMs=1400;draw("match-hud-anchor-top-warning");
    matchStrip.anchor=4;matchStrip.raised=true;matchStrip.connectionWarning=false;matchStrip.disconnectCountdownMs=-1;
    matchStrip.notice="Opponent disconnected. The match is over.";matchStrip.noticeSeverity=2;draw("match-hud-anchor-top-notice");
    matchStrip.anchor=2;draw("match-hud-anchor-bottom-notice");
    matchStrip.anchor=0;matchStrip.raised=false;matchStrip.notice.clear();matchStrip.noticeSeverity=0;
    for(int hudSize=0;hudSize<3;++hudSize){
        matchStrip.size=hudSize;
        const auto shot="match-hud-size-"+std::to_string(hudSize);draw(shot.c_str());
    }
    matchStrip.raised=true;draw("match-hud-raised");
    matchStrip.names[0]="Long player name with UTF-8 \xc3\xa9\xc3\xa9\xc3\xa9";matchStrip.names[1]="Another very long player name";
    matchStrip.pingMs=9999;matchStrip.rollbackFrames=999;matchStrip.appliedDelay=10;draw("match-hud-long");
    matchStrip.pingMs=-1;matchStrip.appliedDelay=-1;draw("match-hud-unavailable");
    // A spectator: the match delay, its backlog and its place in the room, at each size.
    matchStrip.spectator=true;matchStrip.appliedDelay=3;matchStrip.behindFrames=12;
    matchStrip.queuePosition=2;matchStrip.queueLength=3;
    for(int hudSize=0;hudSize<3;++hudSize){matchStrip.size=hudSize;draw(hudSize==1?"match-hud-spectator":nullptr,0,1);}
    matchStrip.score="12 - 10";draw("match-hud-score");
    reset();draw("match-hud-reset");
    // The split layout: names above the life bars, a small telemetry panel by anchor.
    MatchStripView split;split.names[0]="Player One";split.names[1]="Player Two";
    split.links[0]=NetworkLink::Wired;split.links[1]=NetworkLink::Wireless;
    split.pingMs=68;split.rollbackFrames=2;split.appliedDelay=3;split.layout=1;
    matchStrip=split;draw("match-hud-split");
    // A public room's match: each fighter's class on their plate, as a replay video shows it, for a
    // fighter and for a spectator (an A+ class needs the game's art; "?" is drawn without it).
    matchStrip.badges[0]=SkillBadge::Placing();matchStrip.badges[1]=SkillBadge::OfClass(8,true);matchStrip.score="1 - 0";
    draw("match-hud-split-classes");
    matchStrip.spectator=true;matchStrip.behindFrames=12;draw("match-hud-split-classes-spectator");
    matchStrip=split;
    for(int anchor=1;anchor<=netplay::MaxMatchHudAnchor;++anchor){
        matchStrip.anchor=anchor;
        const auto shot="match-hud-split-anchor-"+std::to_string(anchor);draw(shot.c_str());
    }
    matchStrip.anchor=3;matchStrip.connectionWarning=true;matchStrip.disconnectCountdownMs=1400;draw("match-hud-split-anchor-top-warning");
    matchStrip.anchor=4;matchStrip.raised=true;matchStrip.connectionWarning=false;matchStrip.disconnectCountdownMs=-1;
    matchStrip.notice="Opponent disconnected. The match is over.";matchStrip.noticeSeverity=2;draw("match-hud-split-anchor-top-notice");
    matchStrip.anchor=0;matchStrip.raised=false;draw("match-hud-split-notice");
    // A top anchor keeps the panel and its state line above the plates at every size and spacing,
    // with a warning and with a notice: drawn here (CheckMatchHudFrame rejects an overlap in each
    // frame), and laid out on short screens the harness does not render, where the panel shrinks
    // to fit above the plates and the three sizes stay distinct.
    const std::string hardNotice=matchStrip.notice;
    const ImVec2 shortScreens[]={ImVec2(960,540),ImVec2(854,480),ImVec2(640,360)};
    for(const bool warning:{true,false})for(const int anchor:{3,4,netplay::MaxMatchHudAnchor})for(const bool raised:{false,true}){
        matchStrip.connectionWarning=warning;matchStrip.disconnectCountdownMs=warning?1400:-1;
        matchStrip.notice=warning?"":hardNotice;matchStrip.noticeSeverity=warning?0:2;
        Require(MatchStripStateLine(matchStrip)==(warning?sf4e::loc::Tf("match.connection_countdown",2):hardNotice),"Top-anchor sweep shows the wrong state line");
        matchStrip.anchor=anchor;matchStrip.raised=raised;
        for(int hudSize=0;hudSize<3;++hudSize){matchStrip.size=hudSize;draw(nullptr,0,1);}
        for(const auto& screen:shortScreens){
            float width[3]={0,0,0};
            for(int hudSize=0;hudSize<3;++hudSize){
                matchStrip.size=hudSize;
                const auto bounds=MatchStripGeometry(matchStrip,ImVec2(0,0),screen);
                for(const auto& name:bounds.names)Require(!MatchHudTouchesBox(bounds,name),"Match HUD telemetry covers a name plate on a short screen");
                Require(bounds.panel.y0>=0,"Match HUD telemetry left the top of a short screen");
                width[hudSize]=bounds.panel.x1-bounds.panel.x0;
            }
            Require(width[0]<width[1]&&width[1]<width[2],"Match HUD sizes collapse on a short screen");
        }
    }
    matchStrip.connectionWarning=false;matchStrip.disconnectCountdownMs=-1;matchStrip.anchor=0;matchStrip.size=0;matchStrip.raised=false;
    matchStrip.notice.clear();matchStrip.noticeSeverity=0;
    float plateHeight[3]={0,0,0},panelWidth[3]={0,0,0};
    for(int hudSize=0;hudSize<3;++hudSize){
        matchStrip.size=hudSize;
        const auto shot="match-hud-split-size-"+std::to_string(hudSize);draw(shot.c_str());
        const auto bounds=MatchStripGeometry(matchStrip);
        plateHeight[hudSize]=bounds.names[0].y1-bounds.names[0].y0;panelWidth[hudSize]=bounds.panel.x1-bounds.panel.x0;
    }
    // The names keep the PLAYER label's size; the setting sizes the panel.
    Require(plateHeight[0]==plateHeight[1]&&plateHeight[1]==plateHeight[2]&&panelWidth[0]<panelWidth[1]&&panelWidth[1]<panelWidth[2],
        "Split match HUD size settings collapse, or they change the names");
    // Long names and a watching count: the plates truncate and never meet, the panel stays in its band.
    matchStrip.names[0]="Long player name with UTF-8 \xc3\xa9\xc3\xa9\xc3\xa9 and more";matchStrip.names[1]="Another very long player name that keeps going";
    matchStrip.score="12 - 10";matchStrip.spectators=3;matchStrip.size=1;
    matchStrip.pingMs=9999;matchStrip.rollbackFrames=999;matchStrip.appliedDelay=10;draw("match-hud-split-long");
    // A spectator of a game with no set score, at each size: a narrow screen fits the panel then.
    matchStrip.spectator=true;matchStrip.score.clear();matchStrip.appliedDelay=3;matchStrip.behindFrames=12;
    matchStrip.queuePosition=1;matchStrip.queueLength=3;
    for(int hudSize=0;hudSize<3;++hudSize){matchStrip.size=hudSize;draw(hudSize==1?"match-hud-split-spectator":nullptr,0,1);}
    // The name offset moves both plates by that many game units and nothing else; a top-anchored
    // panel stays above plates moved all the way up, on short screens too.
    matchStrip.spectator=false;matchStrip.score.clear();matchStrip.spectators=0;matchStrip.size=1;
    const auto unmoved=MatchStripGeometry(matchStrip);
    const float shiftScale=GameHudOn(ImGui::GetMainViewport()->Size.x,ImGui::GetMainViewport()->Size.y).sy;
    for(const int offset:{-60,-20,60}){
        matchStrip.nameOffset=offset;
        for(const int anchor:{0,3,4}){
            matchStrip.anchor=anchor;draw(anchor==0&&offset==-20?"match-hud-split-name-up":nullptr,0,1);
            const auto moved=MatchStripGeometry(matchStrip);
            // A top panel goes below when the band above the moved names gives less than half
            // its usual scale: the Large panel and state line over y 0..(70+offset) of the game image.
            const auto view=ImGui::GetMainViewport()->Size;
            const float band=GameHudOn(view.x,view.y).y0+(70+offset)*shiftScale;
            Require(moved.panelBelow==(anchor>=3&&band/((34+24+4)*1.25f)<.5f*(std::max)(.8f,view.y/1080.f)),
                "Match HUD placed a top panel on the wrong edge for the name offset");
            // On a 16:9 screen, all the way up leaves no readable room above the names; part way up still does.
            Require(MatchStripGeometry(matchStrip,ImVec2(0,0),ImVec2(1920,1080)).panelBelow==(anchor>=3&&offset==-60),
                "Match HUD placed a top panel on the wrong edge for the name offset on a 16:9 screen");
            for(int side=0;side<2;++side)
                Require(std::abs(moved.names[side].y0-unmoved.names[side].y0-offset*shiftScale)<=1&&
                    moved.names[side].x0==unmoved.names[side].x0&&moved.names[side].x1==unmoved.names[side].x1&&
                    std::abs((moved.names[side].y1-moved.names[side].y0)-(unmoved.names[side].y1-unmoved.names[side].y0))<=.01f,"Match HUD name offset does not move the plates by itself");
            for(const auto& screen:shortScreens){
                const auto bounds=MatchStripGeometry(matchStrip,ImVec2(0,0),screen);
                for(const auto& name:bounds.names)Require(!MatchHudTouchesBox(bounds,name),"Match HUD telemetry covers a moved name plate on a short screen");
                Require(bounds.panel.y0>=0&&bounds.panel.y1<=screen.y,"Match HUD telemetry left a short screen around moved name plates");
                Require(bounds.panelScale>=MatchHudMinimumPanelScale(screen.y)-.001f,"Match HUD telemetry unreadable above moved name plates on a short screen");
            }
        }
        // Top center follows the offset too: its band is y 0..38 of the game image moved by it, and the panel
        // goes to Bottom center when that leaves less than half the usual scale.
        matchStrip.anchor=netplay::MaxMatchHudAnchor;draw(nullptr,0,1);
        {
            const auto view=ImGui::GetMainViewport()->Size;
            const float fit=(38+offset-3)*shiftScale/(34*1.25f);
            Require(MatchStripGeometry(matchStrip).panelBelow==(fit<.5f*(std::max)(.8f,view.y/1080.f)),"Match HUD placed the Top center panel on the wrong edge for the name offset");
            for(const auto& screen:shortScreens){
                const auto bounds=MatchStripGeometry(matchStrip,ImVec2(0,0),screen);
                for(const auto& name:bounds.names)Require(!MatchHudTouchesBox(bounds,name),"Match HUD Top center covers a moved name plate on a short screen");
                Require(bounds.panel.y0>=0&&bounds.panel.y1<=screen.y&&(!bounds.state.valid||bounds.state.y1<=screen.y),"Match HUD Top center left a short screen around moved name plates");
                Require(bounds.panelScale>=MatchHudMinimumPanelScale(screen.y)-.001f,"Match HUD Top center unreadable on a short screen");
            }
        }
    }
    matchStrip.nameOffset=0;matchStrip.anchor=0;
    CheckMatchHudTopCenter();
    CheckMatchHudBadges();
    CheckMatchHudOnGameLabels();
    CheckExportCaptionMarks();
    matchStrip.layout=0;matchStrip.spectator=false;matchStrip.size=0;
}
}
