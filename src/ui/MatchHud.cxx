// The in-match network HUD: the Ember strip (one panel) and the split layout (a name
// plate per fighter and a small telemetry panel). One text fitter, one set of
// telemetry cells, one state-line painter and one panel anchoring serve both; only how the names and the
// telemetry are arranged differs. The declarations live in Theme.hxx with the other
// presentation views.
#include "Theme.hxx"
#include "V2.hxx"
#include "MenuProbes.hxx"
#include "NameMarks.hxx"
#include "../common/Localization.hxx"
#include "../common/ProductIdentity.hxx"
#include "../netplay/PlayerPreferences.hxx"
#include <algorithm>
#include <cfloat>
#include <string>
#include <vector>

namespace sf4e { namespace ui {
namespace {
// What the HUD shows for a value it does not have.
const char* const Unavailable="\xe2\x80\x94";
std::string Frames(int frames){return frames<0?Unavailable:std::to_string(frames)+"f";}
}
std::string MatchStripStateLine(const MatchStripView& view) {
    // The most urgent condition wins: a hard notice, then a stall (the game
    // is visibly frozen and the player needs to know why), then a warning.
    if(view.noticeSeverity>=2&&!view.notice.empty())return view.notice;
    if(view.predictionStalled)return loc::T("match.waiting_opponent");
    if(view.connectionWarning){
        if(view.disconnectCountdownMs>=0)
            return loc::Tf("match.connection_countdown",(view.disconnectCountdownMs+999)/1000);
        return loc::T("match.connection_unstable");
    }
    if(!view.notice.empty()||!view.spectator)return view.notice;
    // A spectator's place in the room, in the words of the Training room line.
    const std::string place=view.queuePosition==1?loc::T("match.up_next"):
        view.queuePosition>1?loc::Tf("training.room.queued",view.queuePosition,view.queueLength):std::string();
    return place;
}
std::array<MatchTelemetryCell,3> MatchTelemetryCells(const MatchStripView& view) {
    if(view.spectator)return {{
        {loc::T("match.delay"),view.ownDelays?loc::T("match.delay_own"):Frames(view.appliedDelay),"99f"},
        {loc::T("match.behind"),Frames(view.behindFrames),"99f"},
        {"",loc::T("match.spectating"),""}}};
    return {{
        {loc::T("match.ping"),view.pingMs<0?Unavailable:std::to_string(view.pingMs)+" ms","999 ms"},
        {loc::T("match.rollback"),std::to_string(view.rollbackFrames)+"f","99f"},
        {loc::T("match.delay"),Frames(view.appliedDelay),"99f"}}};
}
// A ping's latency band's tone (under 80 ms, under 150 ms, above), as the player tag shows it.
static ImU32 PingColor(int pingMs) {
    return ImGui::ColorConvertFloat4ToU32(ToneColor(pingMs<80?Tone::Success:pingMs<150?Tone::Pending:Tone::Error));
}
// A telemetry value's colour: Ivory, but a fighter's ping takes its band's tone.
static ImU32 CellColor(const MatchStripView& view,int cell,ImU32 color) {
    if(view.spectator||cell!=0||view.pingMs<0)return color;
    return PingColor(view.pingMs);
}
void DrawMatchNotice(const std::string& message,int severity) {
    if(message.empty())return;
    const auto* vp=ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x+vp->Size.x*.5f,vp->Pos.y+vp->Size.y-24*Scale()),ImGuiCond_Always,ImVec2(.5f,1));
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x*.6f,0));
    ImGui::Begin("Match notice",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoInputs|
        ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoFocusOnAppearing);
    const ImVec4 colors[]={ImVec4(.71f,.66f,.61f,1),ImVec4(1,.77f,.38f,1),ImVec4(1,.46f,.38f,1)};
    ImGui::PushStyleColor(ImGuiCol_Text,colors[(std::max)(0,(std::min)(2,severity))]);
    ImGui::TextWrapped("%s",message.c_str());ImGui::PopStyleColor();ImGui::End();
}
namespace {
constexpr float MatchWidth=520.f;
constexpr float MatchHeight=62.f;
constexpr float MatchStateHeight=24.f;
constexpr float SplitHeight=34.f,SplitLabel=13.f,SplitValue=18.f,SplitName=19.f;
// A team's plates stack this far apart (720p game units) and may run this wide, to the portraits of a game whose label
// row has them beside it (SFxT's), where a side of one keeps the game's plate width; the panel's terms take a row this
// tall under its cells, in text between the labels' size and the values'.
constexpr float TeamPlateGap=2.f,TeamPlateWidth=288.f,TermsRow=24.f,TermsText=15.f;
// Top center, in the game's 720p frame: the panel fills the band above the K.O. sign (which starts
// at y 40) between the portraits, a small gap under the top of the image. Its state line goes
// below the timer and the round markers instead of under the panel. Both follow the name offset,
// since the game's own HUD position option moves the sign and the timer with the PLAYER labels.
constexpr int TopCenter=netplay::MaxMatchHudAnchor;
constexpr float TopCenterBandEnd=38.f,TopCenterGap=3.f,TopCenterStateTop=160.f;
// The HUD scale is a viewport term times the size setting's factor. The readability
// floor belongs to the viewport term alone. Flooring the product made Small and
// Standard identical at 720p and collapsed all three at 480p, so two of the three
// settings did nothing.
constexpr float SizeFactors[]={.85f,1.f,1.25f};
float ViewportScale(float height){return (std::max)(.8f,height/1080.f);}
float SizeFactor(const MatchStripView& view){return SizeFactors[(std::max)(0,(std::min)(2,view.size))];}
// The screen the HUD is laid out on: the main viewport when drawing, any size in the tests.
struct Screen{ImVec2 pos,size;};
Screen MainScreen(){const auto* vp=ImGui::GetMainViewport();return {vp->Pos,vp->Size};}
float MatchScale(const MatchStripView& view){return ViewportScale(MainScreen().size.y)*SizeFactor(view);}
float TextWidth(float size,const std::string& t){return DiagnosticFont()->CalcTextSizeA(size,FLT_MAX,0,t.c_str()).x;}
// `t` cut on a character boundary with an ellipsis to fit `maxWidth`; empty when not even that fits.
std::string FitText(std::string t,float maxWidth,float size){
    if(TextWidth(size,t)<=maxWidth)return t;
    const std::string ellipsis="...";
    while(!t.empty()&&TextWidth(size,t+ellipsis)>maxWidth){
        auto end=t.size()-1;while(end>0&&(static_cast<unsigned char>(t[end])&0xc0)==0x80)--end;t.resize(end);
    }
    return TextWidth(size,ellipsis)<=maxWidth?t+ellipsis:std::string();
}
// A neutral panel keeps the telemetry readable on bright stages, but a solid block
// pulled the eye mid-fight: let the stage show through a little. Quiet border.
void DrawPanelBox(ImDrawList* draw,ImVec2 p,float w,float h,float s){
    draw->AddRectFilled(p,ImVec2(p.x+w,p.y+h),palette::InkAt(200),4*s);
    draw->AddRect(p,ImVec2(p.x+w,p.y+h),v2::color::Alpha(v2::Colors().border,.8f),4*s);
}
// Link state / notice line beside a panel, `top` its upper edge. Same width as the
// panel, own background so it reads against any stage; colour follows severity.
void DrawStateLine(const MatchStripView& view,ImDrawList* draw,float x,float w,float top,float s){
    const auto state=MatchStripStateLine(view);
    if(state.empty())return;
    const int severity=view.noticeSeverity>0||view.connectionWarning||view.predictionStalled?
        (std::max)(view.noticeSeverity,view.connectionWarning||view.predictionStalled?1:0):0;
    const ImU32 colors[]={palette::Muted,IM_COL32(255,196,96,255),IM_COL32(255,118,96,255)};
    const float h=MatchStateHeight*s;
    draw->AddRectFilled(ImVec2(x,top),ImVec2(x+w,top+h),palette::InkAt(235),4*s);
    const auto line=FitText(state,w-16*s,16*s);
    draw->AddText(DiagnosticFont(),16*s,ImVec2(x+8*s,top+(h-16*s)*.5f),colors[(std::max)(0,(std::min)(2,severity))],line.c_str());
}
// The game keeps 16:9 inside the window: its image, as a corner and the scale of its 720p units.
struct GameFrame{float x0,y0,scale;};
GameFrame FrameOf(const Screen& screen){
    const float gs=(std::min)(screen.size.y/720.f,screen.size.x/1280.f);
    return {screen.pos.x+(screen.size.x-1280*gs)*.5f,screen.pos.y+(screen.size.y-720*gs)*.5f,gs};
}
// The battle HUD of a game that describes its own (ember::BattleHud), or null for USF4's.
const ember::BattleHud* GameHud(){return ember::Product().branding.battleHud;}
// That game's HUD frame on the screen: scaled evenly to fit and centred.
GameFrame FrameOf(const ember::BattleHud& hud,const Screen& screen){
    const float gs=(std::min)(screen.size.y/hud.frameHeight,screen.size.x/hud.frameWidth);
    return {screen.pos.x+(screen.size.x-hud.frameWidth*gs)*.5f,screen.pos.y+(screen.size.y-hud.frameHeight*gs)*.5f,gs};
}
// The viewport scale at which a Top center panel `height` tall (at the Large size) fills the band.
float TopCenterFit(const MatchStripView& view,const Screen& screen,float height){
    return (TopCenterBandEnd+view.nameOffset-TopCenterGap)*FrameOf(screen).scale/height;
}
// `stateApart`: the state line is not under or over the panel (Top center).
struct PanelSpot{ImVec2 pos;float stateTop=0;bool stateApart=false;};
// Where the telemetry panel (w by h) sits by the anchor and spacing preferences, and the
// top of its state line: above the panel at the bottom anchors, below it at the top ones, so
// it stays on screen. At a top anchor the panel and the room for its state line end by
// `topLimit`, clear of anything drawn below them. Top center ignores `topLimit` and the
// spacing: the caller has fitted the panel to its band (TopCenterFit).
// Around a game's own HUD (ember::BattleHud): a top anchor below the game's top HUD (Top
// center under its timer), its state line under the panel; a bottom corner above the game's
// gauges there, its state line over the panel; Bottom center at the screen's foot, which the
// game leaves clear in its middle. The side anchors keep 10% margins of the game's frame.
PanelSpot PlaceAroundGameHud(const ember::BattleHud& hud,const MatchStripView& view,const Screen& screen,float w,float h,float s){
    const ImVec2 pos=screen.pos,size=screen.size;
    const int anchor=(std::max)(0,(std::min)(netplay::MaxMatchHudAnchor,view.anchor));
    const auto frame=FrameOf(hud,screen);
    const float frameWidth=hud.frameWidth*frame.scale;
    const float gap=(view.raised?48.f:12.f)*ViewportScale(size.y);
    const bool top=anchor>=3,left=anchor==1||anchor==3,right=anchor==2||anchor==4;
    const float x=left?frame.x0+frameWidth*.1f:right?frame.x0+frameWidth*.9f-w:pos.x+(size.x-w)*.5f;
    const float stateRoom=(MatchStateHeight+4)*s;
    PanelSpot spot;
    if(top){
        const float wanted=frame.y0+hud.topEnd*frame.scale+gap;
        spot.pos=ImVec2(x,(std::min)(wanted,pos.y+size.y-h-stateRoom));
        spot.stateTop=spot.pos.y+h+4*s;
    }else{
        const float foot=anchor==0?pos.y+size.y:(std::min)(pos.y+size.y,frame.y0+hud.bottomStart*frame.scale);
        spot.pos=ImVec2(x,(std::max)(pos.y+stateRoom,foot-gap-h));
        spot.stateTop=spot.pos.y-MatchStateHeight*s-4*s;
    }
    return spot;
}
PanelSpot PlacePanel(const MatchStripView& view,const Screen& screen,float w,float h,float s,float topLimit){
    if(const auto* hud=GameHud())return PlaceAroundGameHud(*hud,view,screen,w,h,s);
    const ImVec2 pos=screen.pos,size=screen.size;
    const int anchor=(std::max)(0,(std::min)(netplay::MaxMatchHudAnchor,view.anchor));
    if(anchor==TopCenter){
        const auto frame=FrameOf(screen);
        PanelSpot spot;spot.stateApart=true;
        spot.pos=ImVec2(pos.x+(size.x-w)*.5f,frame.y0+TopCenterGap*frame.scale);
        spot.stateTop=(std::min)(frame.y0+(TopCenterStateTop+view.nameOffset)*frame.scale,pos.y+size.y-MatchStateHeight*s);
        return spot;
    }
    const float gap=(view.raised?48.f:12.f)*ViewportScale(size.y);
    // The side anchors keep the 10% margins the strip has always stayed within.
    const bool top=anchor>=3,left=anchor==1||anchor==3,right=anchor==2||anchor==4;
    const float x=left?pos.x+size.x*.1f:right?pos.x+size.x*.9f-w:pos.x+(size.x-w)*.5f;
    // The state line takes the room on the side facing the screen centre; keep it on screen.
    const float stateRoom=(MatchStateHeight+4)*s,low=pos.y+(top?0.f:stateRoom),high=top?(std::min)(pos.y+size.y,topLimit)-h-stateRoom:pos.y+size.y-h;
    const float wanted=top?pos.y+gap:pos.y+size.y-gap-h;
    PanelSpot spot;spot.pos=ImVec2(x,(std::max)(low,(std::min)(high,wanted)));
    spot.stateTop=top?spot.pos.y+h+4*s:spot.pos.y-MatchStateHeight*s-4*s;
    return spot;
}

// The Ember strip: one panel with "A vs B" over ping, rollback and delay.
void PaintMatchStrip(const MatchStripView& view, ImDrawList* draw, ImVec2 p, float w, float s) {
    NoteUserText(view.names[0]);NoteUserText(view.names[1]);
    const float glyph=16*s,glyphGap=6*s,glyphSpace=glyph+glyphGap;
    auto* font=DiagnosticFont();
    DrawPanelBox(draw,p,w,MatchHeight*s,s);
    const auto text=[&](float x,float y,const std::string& t,float size,ImU32 color){draw->AddText(font,size,ImVec2(x,y),color,t.c_str());};
    // One centred "A vs B" line. Anchoring each name to a fixed "vs" made the
    // pair lopsided whenever the names differed in length.
    // The names share whatever the middle label (a running score can be wide) leaves.
    const auto versus=view.score.empty()?std::string(loc::T("match.versus_short")):view.score;
    // Each side's link mark sits on the outer side of its name, and its class
    // mark between the two, the name's height.
    const float badgeSide=20*s,badgeGap=5*s;
    float badgeSpace[2];
    for(int side=0;side<2;++side){const float b=BadgeWidth(view.badges[side],badgeSide,font);badgeSpace[side]=b>0?b+badgeGap:0;}
    const auto gap=12*s,vsWidth=TextWidth(16*s,versus),nameWidth=(w-30*s-2*gap-vsWidth-2*glyphSpace-badgeSpace[0]-badgeSpace[1])*.5f;
    const auto left=FitText(view.names[0],nameWidth,20*s),right=FitText(view.names[1],nameWidth,20*s);
    const auto leftWidth=TextWidth(20*s,left),rightWidth=TextWidth(20*s,right);
    auto x=p.x+(w-(glyphSpace+badgeSpace[0]+leftWidth+gap+vsWidth+gap+rightWidth+badgeSpace[1]+glyphSpace))*.5f;
    DrawNetworkLinkGlyph(draw,ImVec2(x,p.y+7*s),glyph,view.links[0]);x+=glyphSpace;
    if(badgeSpace[0]>0){DrawBadge(draw,ImVec2(x,p.y+4.5f*s),badgeSide,font,view.badges[0]);x+=badgeSpace[0];}
    text(x,p.y+4*s,left,20*s,palette::Ivory);x+=leftWidth+gap;
    text(x,p.y+6*s,versus,16*s,palette::EmberAt(230));x+=vsWidth+gap;
    text(x,p.y+4*s,right,20*s,palette::Ivory);x+=rightWidth;
    if(badgeSpace[1]>0){DrawBadge(draw,ImVec2(x+badgeGap,p.y+4.5f*s),badgeSide,font,view.badges[1]);x+=badgeSpace[1];}
    DrawNetworkLinkGlyph(draw,ImVec2(x+glyphGap,p.y+7*s),glyph,view.links[1]);
    const auto cells=MatchTelemetryCells(view);
    const float column=(w-24*s)/3;
    for(int i=0;i<3;++i){
        const auto& cell=cells[i];
        const float cellX=p.x+12*s+column*i;
        // Fixed label/value anchors keep the layout stable as values change.
        text(cellX,p.y+33*s,cell.label,16*s,palette::Muted);
        const float valueX=cellX+(cell.label.empty()?0:TextWidth(16*s,cell.label)+8*s);
        // A translated label must leave room for its whole value, at its widest.
        if(MenuProbesActive()){
            const float valueWidth=(std::max)(TextWidth(22*s,cell.value),TextWidth(22*s,cell.reserve));
            ReportMenuText(("hud-telemetry/"+std::to_string(i)).c_str(),22*s,MatchHeight*s,valueX-cellX+valueWidth,column-4*s);
        }
        const auto value=FitText(cell.value,cellX+column-valueX-4*s,22*s);
        text(valueX,p.y+29*s,value,22*s,CellColor(view,i,palette::Ivory));
    }
}

// The split layout: a name plate above each life bar and a small telemetry panel.
// Same Ember language as the strip (Inter, the dark translucent panel, the link
// glyphs, an Ember rule), only arranged around the game's own HUD. A team's
// fighters each have a plate, stacked above the bar, its lead on top.
struct Plate {
    std::string name;NetworkLink link=NetworkLink::Unknown;SkillBadge badge;
    bool showLink=true;
    float x0=0,y0=0,x1=0,y1=0,k=1,font=SplitName;bool right=false;
    // The class mark's height and the room it takes before the name, its gap included; 0 for none.
    float badgeSide=0,badgeSpace=0;
    // A team fighter's own link beyond the glyph: their ping in its band's tone, or "interrupted" in the error tone while
    // their link is (their name fades too); nothing while their ping is not known yet, and no room on a side of one.
    std::string live;ImU32 liveColor=palette::Muted;float liveSpace=0;bool interrupted=false;
};
// A side's fighters: a team's, or the one names/links/badges hold.
std::vector<MatchStripFighter> FightersOf(const MatchStripView& view,int side){
    if(!view.team[side].empty())return view.team[side];
    return {{view.names[side],view.links[side],view.badges[side]}};
}
bool HasTeams(const MatchStripView& view){return !view.team[0].empty()||!view.team[1].empty();}
// `edge` is the plate's outer edge (its left side for P1, right for P2); the
// link glyph always sits on the inner side of the name, and a long name is cut
// to make room for it. The class mark leads the name from the Ember rule. The
// plate is at least minWidth wide and spans y..y+height, whatever the name.
Plate MakePlate(const MatchStripFighter& fighter,bool right,float edge,float y,float k,float maxWidth,float minWidth,float height){
    Plate p;p.right=right;p.k=k;p.font=SplitName*k;p.link=fighter.link;p.badge=fighter.badge;
    p.badgeSide=height*.78f;
    const float badge=BadgeWidth(p.badge,p.badgeSide,DiagnosticFont());
    p.badgeSpace=badge>0?badge+5*k:0;
    p.interrupted=fighter.interrupted;
    p.live=fighter.interrupted?loc::T("match.link_interrupted"):fighter.pingMs>=0?std::to_string(fighter.pingMs)+" ms":std::string();
    p.liveColor=fighter.interrupted?ImGui::ColorConvertFloat4ToU32(ToneColor(Tone::Error)):fighter.pingMs>=0?PingColor(fighter.pingMs):palette::Muted;
    p.liveSpace=p.live.empty()?0:(std::max)(TextWidth(SplitLabel*k,"999 ms"),TextWidth(SplitLabel*k,p.live))+6*k;
    const float frame=21*k+6*k+p.font*.9f+p.badgeSpace+p.liveSpace; // rule and padding, gap, glyph, class mark, own link
    p.name=FitText(fighter.name,(std::max)(0.f,maxWidth-frame),p.font);
    const float w=(std::max)(minWidth,frame+TextWidth(p.font,p.name));
    p.x0=p.right?edge-w:edge;p.x1=p.x0+w;p.y0=y;p.y1=y+height;
    return p;
}
// A side's plates, top to bottom: the last on the game's PLAYER label at `y`, a team's others stacked above it `gap`
// apart, all as wide as the widest so the side reads as one block.
std::vector<Plate> SidePlates(const MatchStripView& view,int side,float edge,float y,float k,float maxWidth,float minWidth,float height,float gap){
    auto fighters=FightersOf(view,side);
    // The native HUD calls the practice dummy PLAYER 3. Cover that label as
    // for a player, but don't suggest there's a third connection to check.
    const bool dummy=HasTeams(view)&&view.team[side].empty()&&view.names[side].empty();
    if(dummy)fighters.front().name=loc::T("training.dummy");
    std::vector<Plate> plates;
    float widest=0;
    for(std::size_t i=0;i<fighters.size();++i){
        const float top=y-static_cast<float>(fighters.size()-1-i)*(height+gap);
        plates.push_back(MakePlate(fighters[i],side==1,edge,top,k,maxWidth,minWidth,height));
        plates.back().showLink=!dummy;
        widest=(std::max)(widest,plates.back().x1-plates.back().x0);
    }
    for(auto& p:plates)if(p.x1-p.x0<widest){if(p.right)p.x0=p.x1-widest;else p.x1=p.x0+widest;}
    return plates;
}
void DrawPlate(ImDrawList* draw,const Plate& p,bool withLink=true){
    const float k=p.k,glyph=p.font*.9f,gap=6*k;
    // Opaque: the plate hides the game's own PLAYER label.
    draw->AddRectFilled(ImVec2(p.x0,p.y0),ImVec2(p.x1,p.y1),palette::InkAt(255),4*k);
    draw->AddRect(ImVec2(p.x0,p.y0),ImVec2(p.x1,p.y1),v2::color::Alpha(v2::Colors().border,.8f),4*k);
    // The Ember rule on the outer edge, in line with the life bar's end.
    const float rule=p.right?p.x1-7*k:p.x0+4*k;
    draw->AddRectFilled(ImVec2(rule,p.y0+4*k),ImVec2(rule+3*k,p.y1-4*k),palette::Ember,1.5f*k);
    // The name starts at the Ember rule and the glyph follows it, so a plate wider
    // than its name leaves the room on the inner side.
    const float nameWidth=TextWidth(p.font,p.name);
    const float nameX=p.right?p.x1-14*k-p.badgeSpace-nameWidth:p.x0+14*k+p.badgeSpace;
    const float glyphX=p.right?nameX-gap-glyph:nameX+nameWidth+gap;
    if(withLink&&p.showLink)DrawNetworkLinkGlyph(draw,ImVec2(glyphX,p.y0+(p.y1-p.y0-glyph)*.5f),glyph,p.link);
    if(!p.live.empty()){
        const float size=SplitLabel*k,liveWidth=TextWidth(size,p.live);
        const float liveX=p.right?glyphX-gap-liveWidth:glyphX+glyph+gap;
        draw->AddText(DiagnosticFont(),size,ImVec2(liveX,p.y0+(p.y1-p.y0-size)*.5f),p.liveColor,p.live.c_str());
    }
    if(p.badgeSpace>0){
        const float badgeX=p.right?p.x1-14*k-(p.badgeSpace-5*k):p.x0+14*k;
        DrawBadge(draw,ImVec2(badgeX,p.y0+(p.y1-p.y0-p.badgeSide)*.5f),p.badgeSide,DiagnosticFont(),p.badge);
    }
    if(p.name.empty())return;
    auto* font=DiagnosticFont();
    const float textY=p.y0+(p.y1-p.y0-p.font)*.5f;
    draw->AddText(font,p.font,ImVec2(nameX+k,textY+k),IM_COL32(0,0,0,190),p.name.c_str());
    // A fighter whose link is interrupted fades to the labels' tone until it resumes or drops.
    draw->AddText(font,p.font,ImVec2(nameX,textY),p.interrupted?palette::Muted:palette::Ivory,p.name.c_str());
}
struct Cell{std::string label,value;float width=0;ImU32 color=palette::Ivory;};
// The cells' row is SplitHeight tall; a team's panel adds its terms' row under it.
struct Telemetry{std::vector<Cell> cells;std::string terms;float w=0,h=SplitHeight,s=1;};
Telemetry MakeTelemetry(const MatchStripView& view,float s,float maxWidth){
    Telemetry t;t.s=s;t.h=SplitHeight*s;
    struct Spec{MatchTelemetryCell text;ImU32 color=palette::Ivory;};
    std::vector<Spec> specs;
    if(!view.score.empty())specs.push_back({{"",view.score,""},palette::EmberAt(230)});
    {int index=0;for(auto& cell:MatchTelemetryCells(view))specs.push_back({std::move(cell),CellColor(view,index++,palette::Ivory)});}
    if(view.spectators>0)specs.push_back({{loc::T("room.status.watching"),std::to_string(view.spectators),"99"}});
    float total=0;
    for(const auto& spec:specs){
        Cell c;c.label=spec.text.label;c.value=spec.text.value;c.color=spec.color;
        const float label=c.label.empty()?0:TextWidth(SplitLabel*s,c.label)+6*s;
        c.width=20*s+label+(std::max)(TextWidth(SplitValue*s,c.value),TextWidth(SplitValue*s,spec.text.reserve));
        total+=c.width;t.cells.push_back(std::move(c));
    }
    // Over a narrow viewport the cells share what there is; values then truncate.
    const float shrink=total>maxWidth?maxWidth/total:1.f;
    for(auto& c:t.cells)c.width*=shrink;
    t.w=total*shrink;
    if(view.terms.empty())return t;
    // The terms' row: the panel widens for them as far as it may, and the cells share the width.
    t.terms=FitText(view.terms,maxWidth-20*s,TermsText*s);
    const float wide=(std::min)(maxWidth,TextWidth(TermsText*s,t.terms)+20*s);
    if(wide>t.w){for(auto& c:t.cells)c.width*=wide/t.w;t.w=wide;}
    t.h+=TermsRow*s;
    return t;
}
void DrawTelemetry(ImDrawList* draw,const Telemetry& t,ImVec2 p){
    const float s=t.s,row=SplitHeight*s;auto* font=DiagnosticFont();
    DrawPanelBox(draw,p,t.w,t.h,s);
    // A short Ember tab on the top edge marks the panel as Ember's.
    draw->AddRectFilled(ImVec2(p.x+10*s,p.y),ImVec2(p.x+34*s,p.y+2*s),palette::Ember);
    const auto rule=palette::Rgb(ember::ProductTheme().rule,180);
    float x=p.x;int index=0;
    for(const auto& c:t.cells){
        if(index>0)draw->AddLine(ImVec2(x,p.y+9*s),ImVec2(x,p.y+row-9*s),rule,1.f);
        float tx=x+10*s;
        const float label=c.label.empty()?0:TextWidth(SplitLabel*s,c.label)+6*s;
        if(!c.label.empty())draw->AddText(font,SplitLabel*s,ImVec2(tx,p.y+(row-SplitLabel*s)*.5f+1.5f*s),palette::Muted,c.label.c_str());
        const float room=c.width-20*s-label;
        const auto value=FitText(c.value,room,SplitValue*s);
        if(MenuProbesActive())ReportMenuText(("hud-telemetry-split/"+std::to_string(index)).c_str(),SplitValue*s,row,label+TextWidth(SplitValue*s,c.value),c.width-20*s);
        draw->AddText(font,SplitValue*s,ImVec2(tx+label,p.y+(row-SplitValue*s)*.5f),c.color,value.c_str());
        x+=c.width;++index;
    }
    if(t.terms.empty())return;
    // The terms under the cells, past a hairline, in the labels' muted tone.
    draw->AddLine(ImVec2(p.x+10*s,p.y+row),ImVec2(p.x+t.w-10*s,p.y+row),rule,1.f);
    draw->AddText(font,TermsText*s,ImVec2(p.x+10*s,p.y+row+(TermsRow*s-TermsText*s)*.5f),palette::Muted,t.terms.c_str());
}
// The Ember strip: its width and scale, and where it and its state line sit.
struct StripPlaced{float w=0,s=1;PanelSpot spot;bool panelBelow=false;};
StripPlaced PlaceStrip(const MatchStripView& view,const Screen& screen){
    // At Top center the strip is shrunk to the band above the K.O. sign, as the split panel is,
    // and goes to Bottom center when that leaves less than half the usual scale.
    const float usual=ViewportScale(screen.size.y);
    float viewport=usual;
    auto placed=view;
    StripPlaced out;
    // A game with its own HUD has no such band: the panel goes below that HUD (PlaceAroundGameHud).
    if(view.anchor==TopCenter&&!GameHud()){
        const float fit=TopCenterFit(view,screen,MatchHeight*SizeFactors[2]);
        if(fit<usual*.5f){placed.anchor=0;out.panelBelow=true;}
        else viewport=(std::min)(viewport,fit);
    }
    out.s=viewport*SizeFactor(view);
    out.w=(std::min)(MatchWidth*out.s,screen.size.x*.8f);
    out.spot=PlacePanel(placed,screen,out.w,MatchHeight*out.s,out.s,FLT_MAX);
    return out;
}
// Each name's link and class marks, for a game that writes the names on its own plates
// (ember::BattleHud::namesOnPlates): a small chip against the inner end of the side's marks
// box, the link glyph on its outer side and the class mark inside it, cut to the box.
struct Marks {
    NetworkLink link=NetworkLink::Unknown;SkillBadge badge;
    float x0=0,y0=0,x1=0,y1=0,glyph=0,badgeSide=0,badgeWidth=0,pad=0,gap=0;bool right=false;
};
Marks MakeMarks(const MatchStripView& view,int side,const ember::BattleHud::Box& box,const GameFrame& frame){
    Marks m;m.right=side==1;m.link=view.links[side];m.badge=view.badges[side];
    const float gs=frame.scale,h=(box.y1-box.y0)*gs;
    m.glyph=h*.62f;m.badgeSide=h*.7f;m.pad=h*.2f;m.gap=h*.2f;
    m.badgeWidth=BadgeWidth(m.badge,m.badgeSide,DiagnosticFont());
    const float w=(std::min)((box.x1-box.x0)*gs,m.pad+m.glyph+(m.badgeWidth>0?m.gap+m.badgeWidth:0.f)+m.pad);
    m.y0=frame.y0+box.y0*gs;m.y1=m.y0+h;
    m.x0=m.right?frame.x0+box.x0*gs:frame.x0+box.x1*gs-w;m.x1=m.x0+w;
    return m;
}
void DrawMarks(ImDrawList* draw,const Marks& m){
    const float h=m.y1-m.y0,k=h/21.f;
    draw->AddRectFilled(ImVec2(m.x0,m.y0),ImVec2(m.x1,m.y1),palette::InkAt(235),3*k);
    draw->AddRect(ImVec2(m.x0,m.y0),ImVec2(m.x1,m.y1),v2::color::Alpha(v2::Colors().border,.8f),3*k);
    draw->PushClipRect(ImVec2(m.x0,m.y0),ImVec2(m.x1,m.y1),true);
    const float glyphX=m.right?m.x1-m.pad-m.glyph:m.x0+m.pad;
    DrawNetworkLinkGlyph(draw,ImVec2(glyphX,m.y0+(h-m.glyph)*.5f),m.glyph,m.link);
    if(m.badgeWidth>0){
        const float badgeX=m.right?glyphX-m.gap-m.badgeWidth:glyphX+m.glyph+m.gap;
        DrawBadge(draw,ImVec2(badgeX,m.y0+(h-m.badgeSide)*.5f),m.badgeSide,DiagnosticFont(),m.badge);
    }
    draw->PopClipRect();
}
struct SplitPlaced {
    // Each side's plates, top to bottom (SidePlates).
    std::vector<Plate> plates[2];Telemetry tel;PanelSpot spot;bool hasState=false,panelBelow=false;
    // The game's own plates carry the names: only these are drawn beside them.
    bool marksOnly=false;Marks marks[2];
};
// The split layout around a game's own HUD (ember::BattleHud): Ember's plates over the game's,
// or only the marks where the game writes the names itself (a side of one: the game names no
// partner), and the panel PlaceAroundGameHud puts clear of that HUD.
SplitPlaced PlaceSplitAround(const ember::BattleHud& hud,const MatchStripView& view,const Screen& screen){
    const auto frame=FrameOf(hud,screen);
    const float gs=frame.scale;
    SplitPlaced out;
    for(int side=0;side<2;++side){
        const auto& b=hud.plate[side];
        const float height=(b.y1-b.y0)*gs,k=height/21.f*20.f/SplitName,width=(b.x1-b.x0)*gs;
        const float maxWidth=HasTeams(view)?TeamPlateWidth*gs:(std::max)(width,274*k);
        out.plates[side]=SidePlates(view,side,frame.x0+(side?b.x1:b.x0)*gs,frame.y0+b.y0*gs,k,maxWidth,width,height,TeamPlateGap*gs);
        if(hud.namesOnPlates)out.marks[side]=MakeMarks(view,side,hud.marks[side],frame);
    }
    out.marksOnly=hud.namesOnPlates&&!HasTeams(view);
    const float s=ViewportScale(screen.size.y)*SizeFactor(view);
    out.tel=MakeTelemetry(view,s,screen.size.x*.8f);
    out.spot=PlaceAroundGameHud(hud,view,screen,out.tel.w,out.tel.h,s);
    out.hasState=!MatchStripStateLine(view).empty();
    return out;
}
SplitPlaced PlaceSplit(const MatchStripView& view,const Screen& screen){
    for(int side=0;side<2;++side)for(const auto& fighter:FightersOf(view,side))NoteUserText(fighter.name);
    if(const auto* hud=GameHud())return PlaceSplitAround(*hud,view,screen);
    // The game keeps 16:9 inside the window: measure from its image so the names
    // stay beside the life bars on an ultrawide screen.
    const auto frame=FrameOf(screen);
    const float gs=frame.scale,gx0=frame.x0,gy0=frame.y0;
    SplitPlaced out;
    // Each plate covers the game's own PLAYER label (measured on a 720p versus frame: "PLAYER 1"
    // at x 151..248, "PLAYER 2" at 1030..1130, both y 76..93) and runs toward the timer, short of
    // the "N WINS" streak text (from x 428, mirrored to x 852), above the life bar (top y 98).
    // The plate always fills y 74..95 and at least the label's width, and the name is the
    // label's size (20 units) whatever the HUD size setting, which scales only the panel.
    // USF4's own HUD position option moves the label row; the player's name offset follows it.
    const float k=gs*20.f/SplitName;
    const float y=gy0+(74+view.nameOffset)*gs,height=21*gs,maxName=274*gs,minName=108*gs;
    out.plates[0]=SidePlates(view,0,gx0+146*gs,y,k,maxName,minName,height,TeamPlateGap*gs);
    out.plates[1]=SidePlates(view,1,gx0+1134*gs,y,k,maxName,minName,height,TeamPlateGap*gs);
    // A top-anchored panel and its state line end above the plates. On a short screen
    // the band above them is too low for that at the usual scale, so the viewport term
    // shrinks until the Large footprint fits; the three sizes stay distinct. When names
    // moved up leave less than half the usual scale, the panel goes to the bottom corner
    // on its side instead, where it stays readable. Top center fits the band above the K.O.
    // sign the same way, and goes to Bottom center.
    const float topLimit=(std::min)(out.plates[0].front().y0,out.plates[1].front().y0)-4*gs,usual=ViewportScale(screen.size.y);
    float viewport=usual;
    auto placed=view;
    if(view.anchor==TopCenter){
        const float fit=TopCenterFit(view,screen,SplitHeight*SizeFactors[2]);
        if(fit<usual*.5f){placed.anchor=0;out.panelBelow=true;}
        else viewport=(std::min)(viewport,fit);
    }else if(view.anchor>=3){
        const float fit=(topLimit-screen.pos.y)/((SplitHeight+MatchStateHeight+4)*SizeFactors[2]);
        if(fit<usual*.5f){placed.anchor=view.anchor==3?1:2;out.panelBelow=true;}
        else viewport=(std::min)(viewport,fit);
    }
    const float s=viewport*SizeFactor(view);
    out.tel=MakeTelemetry(view,s,screen.size.x*.8f);
    out.spot=PlacePanel(placed,screen,out.tel.w,out.tel.h,s,topLimit);
    out.hasState=!MatchStripStateLine(view).empty();
    return out;
}
// The split arrangement: the split layout, and a match with teams in either layout (the strip's one line names one
// fighter a side).
bool SplitArrangement(const MatchStripView& view){return view.layout==1||HasTeams(view);}
}
float MatchStripScale(const MatchStripView& view) { return MatchScale(view); }
MatchStripBounds MatchStripGeometry(const MatchStripView& view){
    const auto screen=MainScreen();
    return MatchStripGeometry(view,screen.pos,screen.size);
}
namespace {
// The panel box, and the state line's box when there is a line. The panel box takes in the line
// when it sits against the panel; at Top center the two are apart.
void SetPanelBounds(MatchStripBounds& bounds,const PanelSpot& spot,float w,float h,float s,bool hasState,bool below){
    bounds.panel={spot.pos.x,spot.pos.y,spot.pos.x+w,spot.pos.y+h,true};
    bounds.panelScale=s;bounds.panelBelow=below;
    if(!hasState)return;
    bounds.state={spot.pos.x,spot.stateTop,spot.pos.x+w,spot.stateTop+MatchStateHeight*s,true};
    bounds.stateApart=spot.stateApart;
    if(spot.stateApart)return;
    bounds.panel.y0=(std::min)(bounds.panel.y0,bounds.state.y0);
    bounds.panel.y1=(std::max)(bounds.panel.y1,bounds.state.y1);
}
}
MatchStripBounds MatchStripGeometry(const MatchStripView& view,ImVec2 screenPos,ImVec2 screenSize){
    MatchStripBounds bounds;
    const bool hasState=!MatchStripStateLine(view).empty();
    if(!SplitArrangement(view)){
        const auto placed=PlaceStrip(view,{screenPos,screenSize});
        SetPanelBounds(bounds,placed.spot,placed.w,MatchHeight*placed.s,placed.s,hasState,placed.panelBelow);
        return bounds;
    }
    const auto placed=PlaceSplit(view,{screenPos,screenSize});
    for(int side=0;side<2;++side){
        // Where the game writes the names itself, what is drawn for each is its marks.
        if(placed.marksOnly){const auto& m=placed.marks[side];bounds.names[side]={m.x0,m.y0,m.x1,m.y1,true};continue;}
        const auto& top=placed.plates[side].front();const auto& bottom=placed.plates[side].back();
        bounds.names[side]={top.x0,top.y0,top.x1,bottom.y1,true};
    }
    SetPanelBounds(bounds,placed.spot,placed.tel.w,placed.tel.h,placed.tel.s,placed.hasState,placed.panelBelow);
    return bounds;
}
void DrawMatchStrip(const MatchStripView& view) {
    auto* draw=ImGui::GetForegroundDrawList();
    if(SplitArrangement(view)){
        const auto placed=PlaceSplit(view,MainScreen());
        if(placed.marksOnly)for(const auto& marks:placed.marks)DrawMarks(draw,marks);
        else for(const auto& side:placed.plates)for(const auto& plate:side)DrawPlate(draw,plate);
        DrawTelemetry(draw,placed.tel,placed.spot.pos);
        DrawStateLine(view,draw,placed.spot.pos.x,placed.tel.w,placed.spot.stateTop,placed.tel.s);
        return;
    }
    const auto placed=PlaceStrip(view,MainScreen());
    PaintMatchStrip(view,draw,placed.spot.pos,placed.w,placed.s);
    DrawStateLine(view,draw,placed.spot.pos.x,placed.w,placed.spot.stateTop,placed.s);
}
void DrawMatchLayer(const MatchStripView& match,bool passive,bool showStrip) {
    if(passive&&showStrip){DrawMatchStrip(match);return;}
    const bool ending=(match.noticeSeverity>=2&&!match.notice.empty())||match.predictionStalled||
        (match.connectionWarning&&match.disconnectCountdownMs>=0);
    if(!passive&&!ending)return;
    const int severity=match.noticeSeverity>=2?2:(match.connectionWarning||match.predictionStalled)?1:match.noticeSeverity;
    DrawMatchNotice(MatchStripStateLine(match),severity);
}
ExportCaptionView ExportCaptionViewOf(const replay::Caption& caption, int nameOffset) {
    ExportCaptionView shown;
    for (int side = 0; side < 2 && caption.names; ++side) {
        const std::string wins = caption.set ? std::to_string(caption.wins[side]) : std::string();
        shown.names[side] = wins.empty() ? caption.name[side] : side ? wins + "   " + caption.name[side] : caption.name[side] + "   " + wins;
        const std::uint8_t band = caption.band[side];
        if (band >= 1 && band <= SkillBadge::Classes) shown.badges[side] = SkillBadge::OfClass(band, true);
    }
    if (caption.line) shown.line = caption.text;
    if (caption.set && !caption.names) shown.line += (shown.line.empty() ? "" : "   ") + std::to_string(caption.wins[0]) + " - " + std::to_string(caption.wins[1]);
    shown.mark = caption.mark; shown.nameOffset = nameOffset;
    return shown;
}
namespace {
// The caption's plates are the split match HUD's, so a video shows each class where a live match does.
SplitPlaced PlaceCaptionPlates(const ExportCaptionView& view,const Screen& screen){
    MatchStripView plates;plates.layout=1;plates.nameOffset=view.nameOffset;
    plates.names[0]=view.names[0];plates.names[1]=view.names[1];
    plates.badges[0]=view.badges[0];plates.badges[1]=view.badges[1];
    return PlaceSplit(plates,screen);
}
}
std::array<MatchStripBox,2> ExportCaptionPlates(const ExportCaptionView& view,ImVec2 screenPos,ImVec2 screenSize){
    const auto placed=PlaceCaptionPlates(view,{screenPos,screenSize});
    std::array<MatchStripBox,2> boxes;
    for(int side=0;side<2;++side){const auto& p=placed.plates[side].back();if(!p.name.empty())boxes[side]={p.x0,p.y0,p.x1,p.y1,true};}
    return boxes;
}
void DrawExportCaption(const ExportCaptionView& view) {
    const auto screen=MainScreen();
    // The whole screen, transparent: only the plates, the line and the mark show.
    ImGui::SetNextWindowPos(screen.pos);ImGui::SetNextWindowSize(screen.size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0.f);
    const bool begun=ImGui::Begin(ExportCaptionWindow,nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoBackground|
        ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoBringToFrontOnFocus|ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar(2);
    if(!begun){ImGui::End();return;}
    auto* draw=ImGui::GetWindowDrawList();
    // The game's 16:9 image inside the window, in its 720p units, as PlaceSplit measures it.
    const float gs=(std::min)(screen.size.y/720.f,screen.size.x/1280.f);
    const float gx0=screen.pos.x+(screen.size.x-1280*gs)*.5f,gy0=screen.pos.y+(screen.size.y-720*gs)*.5f;
    const auto placed=PlaceCaptionPlates(view,screen);
    for(const auto& side:placed.plates)if(!side.back().name.empty())DrawPlate(draw,side.back(),false);
    auto* font=DiagnosticFont();
    const auto boxed=[&](const std::string& text,float size,float x,float y,float padX,float height,ImU32 color){
        draw->AddRectFilled(ImVec2(x,y),ImVec2(x+TextWidth(size,text)+2*padX,y+height),palette::InkAt(235),4*gs);
        draw->AddText(font,size,ImVec2(x+padX+gs,y+(height-size)*.5f+gs),IM_COL32(0,0,0,190),text.c_str());
        draw->AddText(font,size,ImVec2(x+padX,y+(height-size)*.5f),color,text.c_str());
    };
    if(!view.line.empty()){
        // Over the timer, in the band above the K.O. sign (which starts 43 units down).
        NoteUserText(view.line);
        const float size=16*gs,pad=10*gs;
        const auto text=FitText(view.line,520*gs,size);
        boxed(text,size,gx0+640*gs-TextWidth(size,text)*.5f-pad,gy0+10*gs,pad,24*gs,palette::Ivory);
    }
    if(view.mark){
        // Bottom right, below the gauges (which end at y 672): Ember's mark
        // beside its name in plain text, on the same dark ground as the line.
        const float size=14*gs,pad=7*gs,height=26*gs,logo=20*gs,gap=6*gs;const std::string name="Ember Netplay";
        const float width=pad+logo+gap+TextWidth(size,name)+pad;
        const float x=gx0+1280*gs-width-8*gs,y=gy0+720*gs-height-6*gs;
        draw->AddRectFilled(ImVec2(x,y),ImVec2(x+width,y+height),palette::InkAt(235),4*gs);
        v2::BrandMark(draw,ImVec2(x+pad,y+(height-logo)*.5f),logo);
        const ImVec2 at(x+pad+logo+gap,y+(height-size)*.5f);
        draw->AddText(font,size,ImVec2(at.x+gs,at.y+gs),IM_COL32(0,0,0,190),name.c_str());
        draw->AddText(font,size,at,palette::Ivory,name.c_str());
    }
    ImGui::End();
}
void DrawMatchStripPreview(const MatchStripView& view) {
    const auto available=ImGui::GetContentRegionAvail();
    const float s=(std::min)(MatchScale(view),(std::max)(1.f,available.x)/MatchWidth);
    const auto p=ImGui::GetCursorScreenPos();
    if(view.layout==1){
        // The names on one row, left and right, with the telemetry panel under them.
        NoteUserText(view.names[0]);NoteUserText(view.names[1]);
        auto* draw=ImGui::GetWindowDrawList();const float width=MatchWidth*s,k=.75f*s;
        const float plateHeight=(SplitName+8)*k;
        const Plate plates[2]={MakePlate(FightersOf(view,0).front(),false,p.x,p.y,k,width*.48f,0,plateHeight),
            MakePlate(FightersOf(view,1).front(),true,p.x+width,p.y,k,width*.48f,0,plateHeight)};
        for(const auto& plate:plates)DrawPlate(draw,plate);
        const auto tel=MakeTelemetry(view,s,width);
        const float top=plates[0].y1-p.y+8*s;
        DrawTelemetry(draw,tel,ImVec2(p.x+(width-tel.w)*.5f,p.y+top));
        ImGui::Dummy(ImVec2(width,top+tel.h));
    }else{
        PaintMatchStrip(view,ImGui::GetWindowDrawList(),p,MatchWidth*s,s);
        ImGui::Dummy(ImVec2(MatchWidth*s,MatchHeight*s));
    }
    ImGui::TextDisabled("%s",loc::Tf("match.preview_spacing",view.raised?loc::T("spacing.raised"):loc::T("spacing.normal")).c_str());
    ImGui::TextDisabled("%s",loc::Tf("match.preview_position",MatchStripAnchorName(view.anchor)).c_str());
}
const char* MatchStripLayoutName(int layout) {
    return loc::T(layout==1?"hud_layout.split":"hud_layout.strip");
}
std::string MatchHudNameOffsetText(int offset) {
    if(offset==0)return loc::T("name_offset.default");
    return loc::Tf(offset<0?"name_offset.up":"name_offset.down",offset<0?-offset:offset);
}
const char* MatchStripAnchorName(int anchor) {
    const char* names[]={loc::T("hud_position.bottom_center"),loc::T("hud_position.bottom_left"),loc::T("hud_position.bottom_right"),loc::T("hud_position.top_left"),loc::T("hud_position.top_right"),loc::T("hud_position.top_center")};
    return names[(std::max)(0,(std::min)(netplay::MaxMatchHudAnchor,anchor))];
}
} }
