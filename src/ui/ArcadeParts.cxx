// The arcade cabinet's parts (ArcadeParts.hxx): the screen, its glass and scanlines, a fighter on it, the Ultra in its
// corner, and the seat screen a table card shows (DrawSeatScreen).
#include "ArcadeParts.hxx"
#include "RoomPanelBoard.hxx"
#include "GameMenu.hxx"
#include "SelectionLabels.hxx"
#include "../common/GameCatalog.hxx"
#include "../common/ProductIdentity.hxx"
#include <algorithm>
#include <cmath>

namespace sf4e { namespace ui {
namespace {
// Glass taller than this shows scanlines; on a smaller screen they would not read as such.
constexpr float ScanlinedGlass=40;
// A screen's scanlines across `lines`, 3 px apart from its top, in the ink at `alpha`; none on a product whose
// pictures are already illustrations (ScreenTreatment::Clean), the one place a screen asks.
void GlassScanlines(ImDrawList* d,const v2::Box& lines,float alpha,float s) {
    if(ember::ProductPictures().screen==ember::ScreenTreatment::Clean)return;
    const ImU32 ink=v2::color::Alpha(v2::Colors().ink,alpha);
    for(float y=lines.min.y;y<lines.max.y;y+=3*s)d->AddLine(ImVec2(lines.min.x,y),ImVec2(lines.max.x,y),ink,(std::max)(1.f,.75f*s));
}
// SF4's widest badge (UltraBadge's I, II and W), whose room the glass rule
// was made for: measuring against it leaves SF4's three badges with no extra
// width, so they keep that rule bit for bit.
constexpr const char* kWidestSf4Badge="W";
// The seated player's Ultra (below the catalog's ultraChoices, else none):
// the game's mark (SF4's I, II or W; SFV's loadout, as "II/I") in the
// top-right corner of the cabinet's `screen`, as on the Ultra cards, about a
// quarter of the glass tall. A glass too small to hold it beside the screen's
// words shows none: 2.5 marks' heights wide, the room SF4's widest badge
// (kWidestSf4Badge) was given, and a wider badge (SFV's "II/II") asks for its
// extra width on top, so SF4's three keep exactly that rule. Drawn before the
// screen's scanlines, so they run on over it, as over the fighter, and it
// reads as shown on the screen.
void DrawScreenUltra(ImDrawList* d,const v2::Box& screen,int ultra,float s) {
    // A game whose fighters have one Ultra (the catalog's) marks none.
    if(ultra<0||ultra>=ember::Catalog().ultraChoices||ember::Catalog().ultraChoices<=1)return;
    const float tall=std::floor((std::min)(56*s,(std::max)(14*s,screen.H()*.24f)));
    const float wider=(std::max)(0.f,UltraBadgeWidth(tall,UltraBadge(ultra))-UltraBadgeWidth(tall,kWidestSf4Badge));
    if(screen.H()<tall*2.2f||screen.W()<tall*2.5f+wider)return;
    DrawUltraMark(d,ImVec2(std::floor(screen.max.x-3*s),std::floor(screen.min.y+3*s)),tall,ultra);
}
// One fighter's screen filling `b` (DrawSeatScreen): the bezel, and the
// picture on the glass, or the bare glass. Returns the glass.
v2::Box PictureScreen(ImDrawList* d,const v2::Box& b,const FighterPicture& picture,ImU32 tone,int ultra,float s,Facing facing) {
    // The bezel a cabinet's screen has round its glass (LayOutCabinet).
    const float edge=(std::max)(2*s,b.W()*.035f);
    const v2::Box glass=v2::Inset(b,edge,edge);
    const SelectionImage image=GlassPicture(glass,picture,s);
    const bool pictured=image.texture?true:false;
    DrawGlass(d,b,glass,tone,1.f,pictured?-1:ultra,s);
    if(pictured)DrawCabinetFighter(d,glass,image,tone,ultra,s,facing,false);
    return glass;
}
// A team member's name on their `glass` where the art has no picture of them
// (not one still loading): quiet, cut to the glass. The seat's line names the
// team too.
void NameOnGlass(ImDrawList* d,const v2::Box& glass,const FighterPicture& picture,float s) {
    if(!ember::ValidFighter(picture.fighter)||!FighterImage(picture,glass.H()).missing)return;
    const float size=(std::min)(13*s,glass.H()*.3f);
    v2::Text(d,ImVec2(glass.min.x+2*s,(glass.min.y+glass.max.y-size)*.5f),glass.W()-4*s,ember::Catalog().fighterName(picture.fighter),size,v2::Colors().muted,ImGui::GetFont(),true);
}
}

ImU32 Mix(ImU32 a,ImU32 b,float t) {
    const ImVec4 x=ImGui::ColorConvertU32ToFloat4(a),y=ImGui::ColorConvertU32ToFloat4(b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(x.x+(y.x-x.x)*t,x.y+(y.y-x.y)*t,x.z+(y.z-x.z)*t,x.w+(y.w-x.w)*t));
}
void DrawGlassMarks(ImDrawList* d,const v2::Box& glass,const std::vector<SelectionImage>& marks,float lift,float s) {
    // A quarter of the glass tall, up to 22, kept to a third of the glass over the band and to the glass's width: a
    // small glass draws them smaller, and one with room for less than 8 none.
    float across=0;int drawn=0;
    for(const SelectionImage& mark:marks)if(mark.texture&&mark.height>0){across+=static_cast<float>(mark.width)/mark.height;++drawn;}
    if(drawn==0)return;
    const float gap=2*s,fits=(glass.W()-6*s-gap*static_cast<float>(drawn))/across;
    const float tall=std::floor((std::min)({22*s,glass.H()/4,(glass.H()-lift)/3,fits}));
    if(tall<8*s)return;
    const float width=tall*across+gap*static_cast<float>(drawn);
    float x=glass.min.x+3*s;
    const float y=glass.max.y-lift-3*s-tall;
    d->AddRectFilled(ImVec2(x-2*s,y-2*s),ImVec2(x+width,y+tall+2*s),v2::color::Alpha(v2::Colors().ink,.7f),2*s);
    for(const SelectionImage& mark:marks){
        if(!mark.texture||mark.height<=0)continue;
        const float w=tall*mark.width/mark.height;
        d->AddImage(mark.texture,ImVec2(x,y),ImVec2(x+w,y+tall),mark.uvMin,mark.uvMax);
        x+=w+gap;
    }
}
SelectionImage GlassPicture(const v2::Box& glass,const FighterPicture& picture,float s) {
    if(glass.H()<24*s)return {};
    ReportFighterPicture(picture,glass.min,glass.max);
    const auto image=FighterImage(picture,glass.H());
    return image.texture&&image.width>0&&image.height>0?image:SelectionImage{};
}
void DrawCabinetFighter(ImDrawList* d,const v2::Box& glass,const SelectionImage& image,ImU32 tone,int ultra,float s,Facing facing,bool words) {
    const v2::Box g=v2::Inset(glass,1.5f*s,1.5f*s);
    d->AddRectFilledMultiColor(g.min,g.max,v2::color::Alpha(tone,.55f),v2::color::Alpha(tone,.55f),v2::color::Alpha(tone,.2f),v2::color::Alpha(tone,.2f));
    const float factor=(std::min)(g.W()/image.width,g.H()/image.height),w=image.width*factor,h=image.height*factor;
    const float x=(g.min.x+g.max.x-w)*.5f;
    const bool left=facing==Facing::Left;
    const ImVec2 uv0=left?ImVec2(image.uvMax.x,image.uvMin.y):image.uvMin,uv1=left?ImVec2(image.uvMin.x,image.uvMax.y):image.uvMax;
    d->AddImage(image.texture,ImVec2(x,g.max.y-h),ImVec2(x+w,g.max.y),uv0,uv1);
    DrawScreenUltra(d,glass,ultra,s);
    // On the lines of the bare glass under it (DrawCabinet), a little fainter.
    if(g.H()>ScanlinedGlass*s)GlassScanlines(d,v2::Box{ImVec2(g.min.x,g.min.y+.5f*s),g.max},.22f,s);
    const auto& c=v2::Colors();
    const float shade=g.min.y+g.H()*.45f;
    if(words)d->AddRectFilledMultiColor(ImVec2(g.min.x,shade),g.max,v2::color::Alpha(c.ink,0),v2::color::Alpha(c.ink,0),v2::color::Alpha(c.ink,.85f),v2::color::Alpha(c.ink,.85f));
}
void DrawGlass(ImDrawList* d,const v2::Box& bezel,const v2::Box& g,ImU32 glow,float glowStrength,int ultra,float s) {
    const auto& c=v2::Colors();
    d->AddRectFilled(bezel.min,bezel.max,c.ink,3*s);
    d->AddRectFilled(g.min,g.max,Mix(c.ink,glow,.05f*glowStrength),4*s);
    const v2::Box shine=v2::Inset(g,1.5f*s,1.5f*s);
    d->AddRectFilledMultiColor(shine.min,shine.max,v2::color::Alpha(glow,.2f*glowStrength),v2::color::Alpha(glow,.2f*glowStrength),
                               v2::color::Alpha(glow,.04f*glowStrength),v2::color::Alpha(glow,.04f*glowStrength));
    DrawScreenUltra(d,g,ultra,s);
    if(g.H()>ScanlinedGlass*s)GlassScanlines(d,v2::Inset(g,2*s,2*s),.35f,s);
    d->AddRect(g.min,g.max,v2::color::Alpha(glow,.18f*glowStrength+.08f),4*s,0,s);
    d->AddLine(ImVec2(g.min.x+4*s,g.min.y+2*s),ImVec2(g.min.x+g.W()*.4f,g.min.y+2*s),v2::color::Alpha(c.text,.12f),s);
}

SeatGlasses DrawSeatScreen(ImDrawList* d,const v2::Box& b,const ember::Lineup& lineup,FighterArt art,ImU32 tone,int ultra,float s,Facing facing) {
    SeatGlasses glasses;
    if(lineup.size<2){
        glasses.glass[0]=PictureScreen(d,b,PictureOf(lineup.fighters[0],art),tone,ultra,s,facing);
        glasses.size=1;
        return glasses;
    }
    // A team: each fighter on a screen of their own, side by side (FaceSquare). The lead's glass carries what the seat
    // marks on it (its points).
    for(int i=0;i<lineup.size;++i){
        const FighterPicture picture=PictureOf(lineup.fighters[i],art);
        glasses.glass[static_cast<std::size_t>(i)]=PictureScreen(d,FaceSquare(b,i,lineup.size,facing,s),picture,tone,i?-1:ultra,s,facing);
        NameOnGlass(d,glasses.glass[static_cast<std::size_t>(i)],picture,s);
    }
    glasses.size=lineup.size;
    return glasses;
}

} }
