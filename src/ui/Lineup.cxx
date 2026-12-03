#include "Lineup.hxx"
#include "GameMenu.hxx"
#include "../common/Localization.hxx"
#include "../session/RoomTypes.hxx"
#include <algorithm>
#include <cmath>

namespace sf4e { namespace ui {

SeatLook SharedLook(const room::Member& member) {
    if(member.fighter<0)return StandIn(-1);
    selection::Pick shared;
    shared.fighter=member.fighter;shared.costume=(std::max)(0,member.costume);shared.color=(std::max)(0,member.color);shared.ultra=member.ultra;
    return {member.fighter,member.costume,member.color,member.ultra,true,false,ember::LineupOf(shared)};
}

SeatLook HeldLook(const selection::Pick& pick) {
    if(pick.fighter<0)return StandIn(-1);
    return {pick.fighter,pick.costume,pick.color,pick.ultra,true,false,ember::LineupOf(pick)};
}

SeatLook StandIn(int fighter) {
    SeatLook look;
    look.fighter=fighter;look.lineup=ember::OneFighter(fighter,0,0);
    return look;
}

bool NamesUltra(const ember::Lineup& lineup) {
    return lineup.size<2&&ember::Catalog().ultraChoices>1;
}

v2::Box FaceSquare(const v2::Box& faces,int index,int count,Facing facing,float s) {
    if(count<2)return faces;
    const float side=faces.H(),step=index*(side+table_card::FaceBetween*s);
    const float x=facing==Facing::Right?faces.min.x+step:faces.max.x-side-step;
    return {ImVec2(x,faces.min.y),ImVec2(x+side,faces.max.y)};
}

void DrawLineupPortraits(const v2::Box& faces,const ember::Lineup& lineup,FighterArt art,ImU32 backing,float s) {
    for(int i=0;i<lineup.size;++i){
        const v2::Box square=FaceSquare(faces,i,lineup.size,Facing::Right,s);
        if(i>0&&lineup.fighters[i].fighter<0)ImGui::GetWindowDrawList()->AddRectFilled(square.min,square.max,backing);
        else DrawCharacterPortrait(PictureOf(lineup.fighters[i],art),square.min,square.max,backing);
    }
}

std::string LineupName(const ember::Lineup& lineup) {
    const std::string lead=ember::Catalog().fighterName(lineup.fighters[0].fighter);
    const int partner=lineup.size>1?lineup.fighters[1].fighter:-1;
    return ember::ValidFighter(partner)?loc::Tf("room.lineup_names",lead,ember::Catalog().fighterName(partner)):lead;
}

} }
