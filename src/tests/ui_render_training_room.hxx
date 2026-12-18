#pragma once
// Waiting in Training from a room: the room line over the battle and the
// call's banner with go now, through the production OverlayLayers entry point.
#include "ui_render_support.hxx"
#include "../common/Localization.hxx"
#include "../ui/GameMenu.hxx"
#include "../ui/OverlayLayers.hxx"
#include "../ui/ApplicationShell.hxx"
#include <vector>
#include <imgui.h>
#include <algorithm>
#include <cfloat>
#include <string>
#include <utility>
namespace {
template<class Size,class Draw>
void ShootTrainingRoom(sf4e::training::View& training,sf4e::ui::OverlayLayersView& layers,int& mode,const Size& size,const Draw& draw) {
    using namespace sf4e;using namespace ui;
    const auto saved=training;
    room::Snapshot s;s.roomEpoch=7;s.name="Friday Night Fights";s.localMember=1;
    for(std::size_t i=0;i<s.tables.size();++i)s.tables[i].id=static_cast<std::uint8_t>(i);
    room::Member me,alex,sam;me.id=1;me.name="Ember Player";alex.id=2;alex.name="Alex";alex.fighter=0;sam.id=3;sam.name="Sam";
    s.members={me,alex,sam};
    mode=7;layers={};layers.trainingHud=true;
    training.available=true;training.watching=false;training.leavingIn=0;
    // Second in table 2's queue, with chat waiting.
    s.tables[1].queue={3,1};
    layers.trainingRoom=DescribeTrainingRoom(s,3);draw("training-room-status");
    Require(!ImGui::GetIO().WantCaptureKeyboard&&!ImGui::GetIO().WantCaptureMouse,"The room line captured input");
    const auto clear=[&]{
        const auto* status=FindWindow("Training room status");const auto* meter=FindWindow("Training frame meter");
        const auto* chips=FindWindow("Training shortcuts");
        Require(WindowDrawn("Training room status")&&WindowDrawn("Training frame meter")&&WindowDrawn("Training shortcuts"),"The room line or the training HUD was not drawn");
        // Under the game's timer and name logos, above the training chips
        // and meter, inside the screen.
        Require(status->Pos.y>=size.h*TrainingRoomStatusTop-1&&status->Pos.y+status->Size.y<=chips->Pos.y&&chips->Pos.y<meter->Pos.y,
            "The room line is not between the game's top gauges and the training chips");
        Require(status->Pos.x>=0&&status->Pos.x+status->Size.x<=size.w,"The room line left the screen");
    };
    clear();
    // The keyboard's strip says F10 goes back to the room, right after the
    // controls, and outside a room's Training it says nothing of it. The
    // line stays inside the meter in a small window too.
    {
        const auto backTo=[&]{
            const auto& pieces=LastTrainingStrip().pieces;
            const auto at=std::find(pieces.begin(),pieces.end(),std::string("F10"));
            return at!=pieces.end()&&at+1!=pieces.end()&&*(at+1)==loc::T("training.back_to_room")&&at==pieces.begin()+2;
        };
        auto& io=ImGui::GetIO();const auto roomHere=layers.trainingRoom;
        if(MenuPromptDevice()==input::PadKeyboard){
            Require(backTo(),"The strip did not name F10 as the way back to the room");
            layers.trainingRoom={};draw();
            Require(std::find(LastTrainingStrip().pieces.begin(),LastTrainingStrip().pieces.end(),std::string("F10"))==LastTrainingStrip().pieces.end(),"The strip named F10 outside a room's Training");
            layers.trainingRoom=roomHere;
            // The narrowest meter, a 640x480 window at the smallest HUD size.
            // A recorded choice: F10 and the controls chip come first and are
            // kept whole, so what a narrow meter loses is the hints after
            // them, Record and Play first of those and the position keys and
            // Hide HUD after, each only ever from the end of the line.
            draw();const auto full=LastTrainingStrip().pieces;
            const auto wide=io.DisplaySize;const auto options=TrainingMeterOptions();
            training::MeterOptions smallest;smallest.size=0;SetTrainingMeterOptions(smallest);
            io.DisplaySize=ImVec2(640,480);draw();
            const auto& narrow=LastTrainingStrip();
            Require(narrow.width<=narrow.room+.5f,"The strip with the way back to the room is wider than the meter");
            Require(backTo(),"A narrow strip dropped the way back to the room");
            const auto same=[](const std::string& piece,const std::string& meant){
                return piece==meant||(piece.size()>3&&piece.compare(piece.size()-3,3,"...")==0&&meant.compare(0,piece.size()-3,piece,0,piece.size()-3)==0);};
            Require(narrow.pieces.size()<=full.size()&&std::equal(narrow.pieces.begin(),narrow.pieces.end(),full.begin(),same),"A narrow strip dropped hints from before its end");
            SetTrainingMeterOptions(options);io.DisplaySize=wide;
        }
        layers.trainingRoom=roomHere;draw();
    }
    // Seated, nobody opposite yet.
    s.tables[1].queue.clear();s.tables[1].p1=1;s.members[0].table=1;s.members[0].seat=0;
    layers.trainingRoom=DescribeTrainingRoom(s,0);draw("training-room-status-waiting");clear();
    // A long room name gives way to Ember's own words.
    s.name=std::string(64,'W');layers.trainingRoom=DescribeTrainingRoom(s,12);draw("training-room-status-long");clear();
    // Both players' names at their longest (a room name of 64, a display name
    // of 31): they give way so the line stays within two fifths of the screen,
    // clear of the gauges at the sides. Where Ember's own words already fill
    // that (a narrow screen, a long translation), the long names take no more
    // room than one-letter names would with their "...". Each keeps some of
    // itself, and the line stays on screen.
    {
        const auto savedMembers=s.members;const auto savedTable=s.tables[1];const auto savedName=s.name;
        s.tables[1].queue.clear();s.tables[1].p1=1;s.tables[1].p2=2;s.members[0].table=s.members[1].table=1;s.members[0].seat=0;s.members[1].seat=1;
        s.name="W";s.members[1].name="W";
        layers.trainingRoom=DescribeTrainingRoom(s,12);draw();
        const float shortest=FindWindow("Training room status")->Size.x;
        s.name=std::string(64,'W');s.members[1].name=std::string(31,'W');
        layers.trainingRoom=DescribeTrainingRoom(s,12);
        Require(layers.trainingRoom.opponent==s.members[1].name,"The longest opponent name was not kept apart");
        draw("training-room-status-longest");clear();
        const auto* status=FindWindow("Training room status");
        const float ellipses=2*ImGui::CalcTextSize("...").x*status->FontWindowScale;
        Require(status->Size.x<=(std::max)(size.w*.4f+2*status->WindowPadding.x,shortest+ellipses)+1,"Two long names pushed the room line past two fifths of the screen");
        s.members=savedMembers;s.tables[1]=savedTable;s.name=savedName;
    }
    s.name="Friday Night Fights";
    // Alex sits down: the call's banner names them and their fighter, and
    // offers go now with the keyboard's key, then the pad's.
    s.tables[1].p2=2;s.members[1].table=1;s.members[1].seat=1;
    input::CallIdentity call;call.roomEpoch=s.roomEpoch;call.table=1;call.opponent=2;call.generation=training.generation;
    layers.trainingRoom=DescribeTrainingRoom(s,0);layers.challenger=DescribeChallenger(s,call);
    Require(layers.challenger.called&&layers.challenger.opponent=="Alex","The banner fixture has no opponent");
    training.leavingIn=72;
    layers.challenger.goNowGlyph="Enter";draw("training-call-go-now-keyboard");
    Require(ImGui::GetForegroundDrawList()->VtxBuffer.Size>0,"The challenger banner was not drawn");
    layers.challenger.goNowGlyph="View";draw("training-call-go-now-pad");
    const auto savedBrand=MenuPromptBrand();
    for(const auto brand:{gamepads::PromptBrand{gamepads::Brand::PlayStation,gamepads::PlayStationArt::PS5},
                          gamepads::PromptBrand{gamepads::Brand::Nintendo},gamepads::PromptBrand{gamepads::Brand::Stick}}) {
        SetMenuPromptBrand(brand);
        draw(brand.brand==gamepads::Brand::PlayStation?"challenger-prompts-ps5":brand.brand==gamepads::Brand::Nintendo?"challenger-prompts-nintendo":"challenger-prompts-stick");
    }
    SetMenuPromptBrand(savedBrand);
    Require(!ImGui::GetIO().WantCaptureKeyboard&&!ImGui::GetIO().WantCaptureMouse,"The challenger banner captured input");
    // Go now is not offered under an open window: the banner alone.
    layers.challenger.goNowGlyph=nullptr;layers.shellVisible=true;draw();
    Require(!WindowDrawn("Training room status"),"The room line showed under an open window");
    // The whole training HUD of a member called back from a room, at every
    // meter style, frames shown and Recovery setting, with keyboard and pad
    // prompts: the room line, the meter and the call's banner never meet,
    // and each stays on screen, the meter above the super gauges. The chips
    // that open the controls and name the pad's training buttons are not
    // drawn under the call, when neither applies.
    {
        layers.shellVisible=false;
        const auto apart=[](ImVec2 aMin,ImVec2 aMax,ImVec2 bMin,ImVec2 bMax){
            return aMax.x<=bMin.x+.5f||bMax.x<=aMin.x+.5f||aMax.y<=bMin.y+.5f||bMax.y<=aMin.y+.5f;};
        const auto box=[](const ImGuiWindow* w){return std::make_pair(w->Pos,ImVec2(w->Pos.x+w->Size.x,w->Pos.y+w->Size.y));};
        const auto onScreen=[&](ImVec2 min,ImVec2 max){return min.x>=-.5f&&min.y>=-.5f&&max.x<=size.w+.5f&&max.y<=size.h+.5f;};
        const auto savedOptions=TrainingMeterOptions();
        const bool keyboardBefore=MenuPromptDevice()==input::PadKeyboard;
        for(const bool pad:{false,true}){
            // The prompts as the overlay picks them: the keyboard, then an
            // Xbox pad pressed last, whose go now says View.
            if(pad){SetMenuGlyphs(input::PadXInput,input::xinput::A,input::xinput::B);NoteMenuDevice(MenuInput::Down);NoteMenuDevice(0);}
            else SetMenuGlyphs(input::PadKeyboard,0,0);
            Require(MenuPromptDevice()==(pad?input::PadXInput:input::PadKeyboard),"The HUD's prompts did not follow the device");
            layers.challenger.goNowGlyph=GoNowGlyph(MenuPromptDevice(),false);
            for(const int shown:training::MeterShownChoices)for(const bool flat:{false,true})for(const bool recovery:{false,true}){
                training::MeterOptions options;options.style=flat?training::MeterStyle::Flat:training::MeterStyle::Angled;options.recovery=recovery;options.shown=shown;SetTrainingMeterOptions(options);
                const bool shot=shown==60&&!recovery;
                draw(shot?(pad?(flat?"training-call-hud-flat-pad":"training-call-hud-angled-pad"):(flat?"training-call-hud-flat":"training-call-hud-angled")):nullptr);
                Require(WindowDrawn("Training room status")&&WindowDrawn("Training frame meter"),"The called member's training HUD was not drawn whole");
                Require(!WindowDrawn("Training shortcuts"),"The training chips showed under the call");
                const auto status=box(FindWindow("Training room status")),meter=box(FindWindow("Training frame meter"));
                // The banner is the foreground layer's only drawing here.
                const auto& vertices=ImGui::GetForegroundDrawList()->VtxBuffer;
                Require(vertices.Size>0,"The call's banner was not drawn over the training HUD");
                ImVec2 bannerMin(FLT_MAX,FLT_MAX),bannerMax(-FLT_MAX,-FLT_MAX);
                for(const auto& vertex:vertices){
                    bannerMin.x=(std::min)(bannerMin.x,vertex.pos.x);bannerMin.y=(std::min)(bannerMin.y,vertex.pos.y);
                    bannerMax.x=(std::max)(bannerMax.x,vertex.pos.x);bannerMax.y=(std::max)(bannerMax.y,vertex.pos.y);
                }
                Require(status.first.y>=size.h*TrainingRoomStatusTop-1,"The room line rose into the game's timer and name logos");
                Require(apart(status.first,status.second,meter.first,meter.second),"The room line and the meter overlap");
                Require(apart(bannerMin,bannerMax,status.first,status.second)&&apart(bannerMin,bannerMax,meter.first,meter.second),
                    "The call's banner covers the room line or the meter");
                Require(onScreen(status.first,status.second)&&onScreen(meter.first,meter.second)&&onScreen(bannerMin,bannerMax),
                    "Part of the called member's training HUD left the screen");
                Require(meter.second.y<=size.h*TrainingHudBottom+1,"The meter covers the game's super meters");
            }
        }
        // A meter the player moved sits where they put it.
        {
            training::MeterOptions moved;moved.position=40;SetTrainingMeterOptions(moved);
            std::map<std::string,std::pair<ImVec2,ImVec2>> cards;
            SetMenuCardProbe([&](const char* id,ImVec2 from,ImVec2 to){cards[id]={from,to};});
            draw();
            SetMenuCardProbe({});
            const auto bar=cards.find("training-bar-2");
            Require(bar!=cards.end()&&bar->second.second.y<=size.h*.40f+1&&bar->second.second.y>=size.h*.25f,"A moved meter did not sit where it was put");
        }
        SetTrainingMeterOptions(savedOptions);SetMenuGlyphs(3,0x40000,0x20000);
        // Back to the keyboard prompts the fixture came with: a function key
        // pressed last, as the training fixture leaves them.
        if(keyboardBefore){
            auto& io=ImGui::GetIO();
            io.AddKeyEvent(ImGuiKey_F5,true);draw(nullptr,0,1);NoteMenuDevice(0);io.AddKeyEvent(ImGuiKey_F5,false);draw(nullptr,0,1);
            Require(MenuPromptDevice()==input::PadKeyboard,"The fixture's keyboard prompts were not restored");
        }
    }
    training=saved;layers={};mode=2;draw();
}
// A Practice room's table page: the host edits its rules there, but every
// game takes the longest round time, so there is no round time row.
template<class Draw,class Page>
void CheckPracticeRoomRules(sf4e::ui::ShellView& view,const Draw& draw,const Page& page) {
    using namespace sf4e;using namespace ui;
    std::vector<MenuEntry> ruleRows;
    SetMenuEntriesProbe([&](const std::vector<MenuEntry>& rows){ruleRows=rows;});
    const auto has=[&](const char* id){
        return std::any_of(ruleRows.begin(),ruleRows.end(),[&](const MenuEntry& row){return row.id==id;});};
    view.room.practice=true;draw("table-practice-room");
    Require(has("rounds")&&!has("time"),"A Practice room's table offered a round time");
    view.room.practice=false;draw();
    Require(has("rounds")&&has("time"),"A plain room's table lost its round time");
    // A room whose fighters each play at their own delay: the board's table cards and
    // the table page say so, and so does Create's row.
    view.room.delayPolicy=room::DelayPolicy::Own;
    page("room");draw("room-own-delay");page("room-table");draw("table-own-delay");
    view.preferences.roomDelayPolicy=room::DelayPolicy::Own;page("create");draw("create-own-delay");
    view.preferences.roomDelayPolicy=room::DelayPolicy::Shared;view.room.delayPolicy=room::DelayPolicy::Shared;
    page("room-table");draw();
    // An Arcade room: two players waiting at cabinets apart, a pair across the
    // aisle, and this PC's member at no cabinet.
    const auto plain=view.room;
    for(auto& table:view.room.tables){table.p1=table.p2=0;table.phase=room::TablePhase::Idle;table.queue.clear();}
    for(auto& member:view.room.members){member.table=-1;member.seat=-1;member.status=room::MemberStatus::Idle;}
    const auto seat=[&](int cabinet,room::MemberId id,int table,int side){
        view.room.cabinets[cabinet]=id;auto& t=view.room.tables[table];(side?t.p2:t.p1)=id;
        auto& member=view.room.members[id-1];member.table=static_cast<std::int8_t>(table);member.seat=static_cast<std::int8_t>(side);member.status=room::MemberStatus::Seated;
        t.phase=t.p1&&t.p2?room::TablePhase::Waiting:room::TablePhase::Idle;
    };
    view.room.type=room::RoomType::Arcade;
    seat(0,8,0,0);seat(13,5,0,1);seat(4,3,1,0);
    page("room");SettleRoomPictures(draw);draw("room-arcade");
    // Each seated player's figure is on their cabinet's glass; Pictures:
    // Portraits puts the game's portrait there instead.
    view.preferences.roomCharacterPictures=false;SettleRoomPictures(draw);draw("room-arcade-portraits");view.preferences.roomCharacterPictures=true;draw();
    // Its table's options show the room's rules, which no one changes there.
    page("room-table");draw("room-arcade-table-rules");page("room");
    // A full King of the hill room: sixteen members in eight matches, each pair
    // in its own colour, streaks and the top slot.
    view.room.type=room::RoomType::King;
    for(int i=0;i<static_cast<int>(room::TableCount);++i){
        seat(i,static_cast<room::MemberId>(i*2+1),i,0);seat(15-i,static_cast<room::MemberId>(i*2+2),i,1);
        auto& table=view.room.tables[i];table.id=static_cast<std::uint8_t>(i);table.phase=i%3?room::TablePhase::Playing:room::TablePhase::Waiting;table.score[0]=static_cast<std::uint32_t>(i%3);
        view.room.streaks[i]=static_cast<std::uint16_t>(i%4);
        for(int side=0;side<2;++side)view.room.members[i*2+side].fighter=static_cast<int>((i*5+side*11)%25);
    }
    view.room.topSlot=3;
    page("room");SettleRoomPictures(draw);draw("room-king-full");
    view.preferences.roomCharacterPictures=false;SettleRoomPictures(draw);draw("room-king-full-portraits");view.preferences.roomCharacterPictures=true;draw();
    view.room=plain;page("room-table");draw();
    SetMenuEntriesProbe({});
}
}
