#pragma once
// The camera panel (Home by default): shut until its key, open over the Training HUD, the key closes it, and Training off shuts it.
// Over a replay its Video editor button brings the timeline, under the panel. All of it stays on screen at every
// size, and every button's label fits its button (the panel reports each to the harness's overflow list).
// The music section: inside the camera's panel over Training, alone at the menus, driven by the pointer. Its Music
// settings opens their own window at the menus (the pad drives it, Back closes it, the shell comes back when they
// were opened from it) and the F6 panel's Music tab over Training. With System media the section and the settings
// work the other app.
#include "ui_render_support.hxx"
#include "../netplay/PanelKeyPreference.hxx"
#include "../ui/CameraPanel.hxx"
#include "../training/CameraControl.hxx"
#include "../ui/SystemMediaRows.hxx"
#include "../ui/TrainingPanel.hxx"
#include "../common/InputOwners.hxx"
#include "../common/TrainingPad.hxx"
#include "../ui/OverlayLayers.hxx"
#include "../ui/OverlayPresentation.hxx"
#include <imgui.h>
#include <map>
#include <string>
#include <memory>
namespace {
// Stands for Ember's menu: a window over the whole screen that takes the front each frame, as a click on it does.
void DrawShellCover() {
    const auto* vp=ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);ImGui::SetNextWindowSize(vp->Size);
    ImGui::Begin("##shellcover",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoNav|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoBackground);
    ImGui::FocusWindow(ImGui::GetCurrentWindow());ImGui::End();
}
template<class Draw>
void ShootCameraPanel(bool& available,bool& cover,sf4e::ui::ReplayBar& bar,sf4e::ui::PanelMusic& music,sf4e::ui::OverlayPresentation& shell,sf4e::ui::OverlayLayersView& layers,int& mode,const Draw& draw) {
    using namespace sf4e;using namespace ui;
    auto& io=ImGui::GetIO();
    const auto press=[&]{io.AddKeyEvent(ImGuiKey_Home,true);draw(nullptr,0,1);io.AddKeyEvent(ImGuiKey_Home,false);draw(nullptr,0,1);};
    mode=2;available=true;
    draw(nullptr,0,2);
    Require(!CameraPanelOpen()&&!WindowDrawn("##camerapanel"),"The camera panel showed before Home");
    press();draw("camera-panel",0,2);
    Require(CameraPanelOpen()&&WindowDrawn("##camerapanel"),"Home did not open the camera panel");
    auto* panel=FindWindow("##camerapanel");const auto* vp=ImGui::GetMainViewport();
    Require(panel->Pos.x>=vp->Pos.x&&panel->Pos.y>=vp->Pos.y&&panel->Pos.x+panel->Size.x<=vp->Pos.x+vp->Size.x&&
            panel->Pos.y+panel->Size.y<=vp->Pos.y+vp->Size.y+1,"The camera panel left the screen");
    press();draw(nullptr,0,1);
    Require(!CameraPanelOpen()&&!WindowDrawn("##camerapanel"),"Home did not close the camera panel");
    // The key is the preference's: each choice opens and closes the panel and no other choice does. F12 stays one, for
    // a player used to it; Home is the default (the presses above).
    {
        const ImGuiKey keys[]={ImGuiKey_Home,ImGuiKey_End,ImGuiKey_Pause,ImGuiKey_F12};
        static_assert(sizeof(keys)/sizeof(*keys)==netplay::PanelKeyCount,"A panel key has no key here");
        for(int choice=0;choice<netplay::PanelKeyCount;++choice){
            SetPanelKey(choice);
            for(int other=0;other<netplay::PanelKeyCount;++other){
                if(other==choice)continue;
                io.AddKeyEvent(keys[other],true);draw(nullptr,0,1);io.AddKeyEvent(keys[other],false);draw(nullptr,0,1);
                Require(!CameraPanelOpen(),(std::string("The ")+netplay::PanelKeyName(other)+" key opened the panel set to "+netplay::PanelKeyName(choice)).c_str());
            }
            io.AddKeyEvent(keys[choice],true);draw(nullptr,0,1);io.AddKeyEvent(keys[choice],false);draw(nullptr,0,1);
            Require(CameraPanelOpen(),(std::string(netplay::PanelKeyName(choice))+" did not open the panel").c_str());
            io.AddKeyEvent(keys[choice],true);draw(nullptr,0,1);io.AddKeyEvent(keys[choice],false);draw(nullptr,0,1);
            Require(!CameraPanelOpen(),(std::string(netplay::PanelKeyName(choice))+" did not close the panel").c_str());
        }
        SetPanelKey(-1);  // A value outside the list is Home.
        press();Require(CameraPanelOpen(),"A panel key outside the list did not fall back to Home");press();
        Require(!CameraPanelOpen(),"Home did not close the panel after the fallback");
    }
    // Over a replay, with nothing else over the picture (the overlay test mode, whose shots may cover the picture's
    // corners as the timeline does): the Video editor button is found by hovering down the panel's left half, then clicked.
    press();bar.on=true;mode=7;layers={};layers.trainingHud=false;layers.showMatchHud=false;draw(nullptr,0,2);
    panel=FindWindow("##camerapanel");
    const ImGuiID editor=panel->GetID("Video editor");
    bool found=false;
    for(float y=panel->Pos.y;y<panel->Pos.y+panel->Size.y&&!found;y+=6){
        io.AddMousePosEvent(panel->Pos.x+panel->Size.x/4,y);draw(nullptr,0,1);
        found=ImGui::GetHoveredID()==editor;
    }
    Require(found,"The camera panel has no Video editor button over a replay");
    io.AddMouseButtonEvent(0,true);draw(nullptr,0,1);io.AddMouseButtonEvent(0,false);draw(nullptr,0,1);
    io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);draw("camera-panel-editor",0,2);
    Require(CameraEditorShown()&&WindowDrawn("##cameratimeline"),"The Video editor button did not bring the timeline");
    // The playback snapshots (the game shows its save icon at each) only while this is set: it is the editor drawn.
    Require(training::camera::Phone().Editing(),"The video editor is shown but the playback is not told");
    // The pad drives the editor (the replay controls' own pad stands down, PadModeOf): X plays or pauses, A adds a key at
    // the playhead, Y deletes the picked key and, with none picked, brings it back, RS hides the editor and shows it
    // again; Up gives the pad to the panel's rows, where Down moves the light, A presses the lit row and B goes back.
    {
        std::vector<replaytransport::Command> sent;
        bar.send=[&](replaytransport::Command c){sent.push_back(c);};
        auto& phone=training::camera::Phone();std::string error;
        phone.Order({{"keys",nlohmann::json::array()}},error);phone.SetFrame(120);
        const auto padPress=[&](std::uint32_t button){bar.padHeld=button;draw(nullptr,0,1);bar.padHeld=0;draw(nullptr,0,1);};
        padPress(input::xinput::X);
        Require(sent.size()==1&&sent[0]==replaytransport::Command::TogglePause,"X on the pad did not play or pause the replay");
        padPress(input::xinput::A);
        Require(phone.Get().keys.size()==1&&phone.Get().keys[0].frame==120&&phone.Get().selected==0,"A on the pad did not add a key at the playhead");
        padPress(input::xinput::Y);
        Require(phone.Get().keys.empty()&&phone.Get().undoable,"Y on the pad did not delete the picked key");
        padPress(input::xinput::Y);
        Require(phone.Get().keys.size()==1&&phone.Get().selected==0&&!phone.Get().undoable,"Y with no key picked did not bring the deleted key back");
        padPress(input::xinput::RS);
        Require(CameraEditorShown()&&phone.Editing()&&!WindowDrawn("##cameratimeline")&&!WindowDrawn("##camerapanel"),"RS did not hide the editor, or hiding it closed the editor");
        padPress(input::xinput::RS);
        Require(WindowDrawn("##cameratimeline")&&WindowDrawn("##camerapanel"),"RS did not bring the editor back");
        const float tall=FindWindow("##camerapanel")->Size.y;
        // The panel's second row is its shrink button: A shrinks the panel to its first row, and A again opens it.
        padPress(input::PhysicalUp);padPress(input::PhysicalDown);padPress(input::xinput::A);draw(nullptr,0,2);
        Require(FindWindow("##camerapanel")->Size.y<tall,"A on the panel's lit shrink button did not shrink the panel");
        padPress(input::xinput::A);draw(nullptr,0,2);
        Require(FindWindow("##camerapanel")->Size.y>=tall-1,"A on the lit shrink button again did not open the panel");
        // Back on the timeline, A adds a key again (on the panel it pressed the row).
        padPress(input::xinput::B);phone.SetFrame(240);padPress(input::xinput::A);
        Require(phone.Get().keys.size()==2,"B did not give the pad back to the timeline");
        Require(sent.size()==1,"A pad press in the editor also reached the replay controls");
        // Home is the panel's key by default, so in the editor it closes the panel and asks no jump to the start;
        // End, not the panel's, still goes to the end.
        {
            int seek=0;while(phone.TakeSeek(seek)){}
            const auto key=[&](ImGuiKey k){io.AddKeyEvent(k,true);draw(nullptr,0,1);io.AddKeyEvent(k,false);draw(nullptr,0,1);};
            key(ImGuiKey_Home);
            Require(!CameraPanelOpen()&&!phone.TakeSeek(seek),"Home in the video editor jumped to the start instead of leaving it to the panel");
            key(ImGuiKey_Home);draw(nullptr,0,2);
            Require(CameraEditorShown(),"Home did not bring the video editor back");
            key(ImGuiKey_End);
            Require(CameraPanelOpen()&&phone.TakeSeek(seek),"End in the video editor did not go to the end");
        }
        phone.Order({{"keys",nlohmann::json::array()}},error);phone.SetFrame(-1);
        bar.send=nullptr;
    }
    panel=FindWindow("##camerapanel");const auto* line=FindWindow("##cameratimeline");
    Require(panel->Pos.y+panel->Size.y<=line->Pos.y+1&&line->Pos.y+line->Size.y<=vp->Pos.y+vp->Size.y+1,
            "The camera panel and its timeline do not fit under each other");
    // The timeline's rows fit its window, which does not scroll: listed with the labels that do not fit their buttons.
    ReportMenuText("camera-timeline/rows",line->ContentSize.y,line->Size.y-2*line->WindowPadding.y,0,0);
    // The two sections with buttons that start shut are opened for a frame, so their labels are listed too.
    const auto sections=[&](bool open){for(const char* id:{"###views","###effects"})panel->StateStorage.SetInt(panel->GetID(id),open);};
    sections(true);draw("camera-panel-sections",0,2);sections(false);
    // Closing the panel (F12) over the same replay ends it, and so does Training.
    press();draw(nullptr,0,1);
    Require(!training::camera::Phone().Editing(),"The playback is still told the video editor is open after F12 closed the panel");
    bar={};mode=2;draw(nullptr,0,2);
    Require(!training::camera::Phone().Editing(),"The playback is told the video editor is open over Training");
    // Training off shuts an open panel, and it stays shut when Training returns.
    press();available=false;draw(nullptr,0,1);
    Require(!CameraPanelOpen()&&!WindowDrawn("##camerapanel"),"The camera panel stayed with Training off");
    available=true;draw(nullptr,0,1);
    Require(!CameraPanelOpen(),"The camera panel came back on its own");
    available=false;
    // A button of the panel's music section: hovered by sweeping `window` in columns, then clicked.
    const auto click=[&](const char* window,const std::string& label){
        auto* w=FindWindow(window);
        const ImGuiID id=ImHashStr(label.c_str(),0,w->GetID("music"));
        bool hit=false;
        for(int column=1;column<12&&!hit;++column)
            for(float y=w->Pos.y;y<w->Pos.y+w->Size.y&&!hit;y+=5){io.AddMousePosEvent(w->Pos.x+w->Size.x*column/12,y);draw(nullptr,0,1);hit=ImGui::GetHoveredID()==id;}
        if(hit){io.AddMouseButtonEvent(0,true);draw(nullptr,0,1);io.AddMouseButtonEvent(0,false);draw(nullptr,0,1);}
        io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);draw(nullptr,0,1);
        return hit;
    };
    const auto pad=[&](unsigned button){draw(nullptr,button,1);draw(nullptr,0,1);};
    // At the menus: Home opens the music section alone, in the panel's place.
    std::vector<sf4e::music::Request> asked;
    music.send=[&](const sf4e::music::Request& r){asked.push_back(r);return true;};
    auto& status=music.view.status;status.menuWorks=status.battleWorks=status.pauseWorks=true;status.place=sf4e::music::Place::Menu;
    for(std::size_t i=0;i<6;++i)status.installed.push_back(sf4e::music::Tracks()[i].id);
    status.playing=status.installed[2];music.view.choices.mix={status.installed[0]};status.volume=4;
    const auto row=[&](const std::vector<MenuEntry>& rows,const char* id){for(const auto& e:rows)if(e.id==id)return e;return MenuEntry{};};
    const auto controls=[&](const char* id){return row(MusicControlRows(music.view),id);};
    Require(controls("now").id=="now"&&controls("music-library").id.empty()&&controls("music-match").id.empty(),"The music controls held more than the controls");
    // Without the game's pause bound, Pause is greyed; the volume is the game's level as a share of full volume.
    status.pauseWorks=false;
    Require(!controls("pause").enabled&&controls("next").enabled,"Pause was offered without the game's pause");
    status.pauseWorks=true;
    status.paused=true;
    Require(MusicControlsOf(music.view).pause==sf4e::music::Button::Play&&controls("pause").label==loc::T("music.resume"),"Pause while paused did not ask to resume");
    status.paused=false;
    Require(controls("volume").enabled&&controls("volume").value=="50%"&&controls("volume").choices.size()==10,"The music volume row does not show the game's level");
    // In a battle Next and Previous say whether they change its track now or the next battle's.
    status.place=sf4e::music::Place::Battle;
    const std::string queued=controls("next").detail;
    status.live=true;
    Require(controls("next").detail!=queued&&controls("previous").detail==controls("next").detail,"Next in a battle no peer shares did not say it changes the track now");
    status.live=false;status.place=sf4e::music::Place::Menu;
    draw(nullptr,0,1);
    Require(!WindowDrawn("##musicpanel"),"The music section showed before Home");
    press();draw("music-panel",0,2);
    Require(CameraPanelOpen()&&WindowDrawn("##musicpanel")&&!WindowDrawn("##camerapanel"),"Home at the menus did not open the music section alone");
    const auto* player=FindWindow("##musicpanel");
    Require(player->Pos.x>=vp->Pos.x&&player->Pos.y>=vp->Pos.y&&player->Pos.x+player->Size.x<=vp->Pos.x+vp->Size.x+1&&
            player->Pos.y+player->Size.y<=vp->Pos.y+vp->Size.y+1,"The music section left the screen");
    // Its Pause button pauses, the pad is left alone, and Music settings opens their window.
    Require(click("##musicpanel",std::string(loc::T("music.pause"))+"##pause")&&asked.size()==1&&std::get_if<sf4e::music::Button>(&asked[0])&&*std::get_if<sf4e::music::Button>(&asked[0])==sf4e::music::Button::Pause,"The section's Pause did not pause the music");
    Require(click("##musicpanel",loc::T("music.settings"))&&WindowDrawn("MusicSettings")&&!WindowDrawn("##musicpanel"),"Music settings did not open their window");
    // Music settings: the controls, the Library and My mix, then the choices, one line each with the description at the bottom.
    std::map<std::string,float> heights;std::string bottom;
    SetMenuCardProbe([&](const char* id,ImVec2 min,ImVec2 max){heights[id]=max.y-min.y;});
    SetMenuCardTextProbe([&](const std::string& id,const std::string& text){if(id=="detail-line")bottom=text;});
    draw("music-settings",0,2);
    SetMenuCardProbe({});SetMenuCardTextProbe({});
    // The window holds the pads and the keys as Ember's menu does, over a battle too, away from the menu's places.
    {
        const auto shown=CameraPanelFrame(OfferedViews(false,false,false),false,true,shell,netplay::TrainingWidthAuto);
        MenuPads pads;
        for(unsigned i=0;i<=OverlayPresentation::AwayFrames;++i)pads.Place(sf4e::input::MenuContext::Unavailable,false);
        pads.Publish(MenuShown(shell.Visible(),shown),pads.Take(),shown.MusicSettings());
        sf4e::input::TrainingControls controls;
        Require(shown.MusicSettings()&&MenuShown(false,shown)&&sf4e::input::CapturesInput(pads.Holds(),controls,sf4e::input::FightCompose()),"Music settings over a battle left the pads to the game");
    }
    const auto page=MusicPageRows(music.view);
    Require(row(page,"pause").id=="pause"&&row(page,"music-library").opens&&row(page,"music-mix").opens&&row(page,"music-match").id=="music-match"&&row(page,"music-folder").id=="music-folder",
            "Music settings did not hold the controls, the Library, My mix and the choices");
    Require(heights.count("music-match")&&heights["music-match"]<60*Scale(),"A music settings row drew its description under its label");
    const auto focused=row(page,MusicNavigation().Focus().c_str());
    Require(!focused.detail.empty()&&bottom==focused.detail.substr(0,focused.detail.find('\n')),"The focused row's description was not on the bottom line");
    // The pad drives it: Down to the Library, Select opens it, a track's Play next asks for it.
    MusicNavigation().Focus("previous",page);
    for(int i=0;i<12&&MusicNavigation().Focus()!="music-library";++i)pad(sf4e::ui::MenuInput::Down);
    pad(sf4e::ui::MenuInput::Select);
    Require(MusicNavigation().Screen()==MusicLibraryScreen,"Select on the Library did not open it");
    Require(MusicTrackRows(music.view,false).size()==6&&MusicTrackRows(music.view,true).size()==1&&MusicTrackRows(music.view,true)[0].id=="music-track-0",
            "The Library or My mix listed the wrong tracks");
    draw("music-library",0,2);
    MenuAction next;next.kind=MenuAction::Chosen;next.id="music-track-2";next.text="next";
    Require(MusicAct(music.view,music.send,next,MusicNavigation())&&std::get_if<sf4e::music::PlayNext>(&asked.back())&&std::get_if<sf4e::music::PlayNext>(&asked.back())->track==status.installed[2],
            "Play next in the Library did not ask for the track");
    // Back goes to the first page, then closes, and the panel shows again.
    pad(sf4e::ui::MenuInput::Back);
    Require(WindowDrawn("MusicSettings")&&MusicNavigation().Screen()!=MusicLibraryScreen,"Back in the Library did not go back to Music settings");
    pad(sf4e::ui::MenuInput::Back);
    Require(!WindowDrawn("MusicSettings")&&WindowDrawn("##musicpanel"),"Back did not close Music settings");
    // System media: the section's line is the other app's track and its buttons work that app, each only while
    // that app takes it; Music settings starts with where the music comes from and shows only that app's rows.
    {
        // Before the service shows System media it is not offered; the game's music stays the source.
        Require(!row(MusicPageRows(music.view),"source").adjustable&&row(MusicPageRows(music.view),"source").choices.empty(),
                "System media was offered before its service was ready");
        auto media=std::make_shared<sf4e::media::Snapshot>();
        media->service=sf4e::media::Service::Ready;
        media->now.session=true;media->now.track={"Player","A title","An artist","An album"};
        media->now.playback=sf4e::media::Playback::Playing;media->now.controls.pause=media->now.controls.next=true;
        music.view.media=media;status.source=sf4e::music::Source::System;
        const auto rows=MusicControlRows(music.view);
        Require(rows.size()==4&&row(rows,"now").label=="A title"&&!row(rows,"previous").enabled&&row(rows,"pause").enabled&&
                row(rows,"pause").label==loc::T("music.pause")&&row(rows,"next").enabled&&row(rows,"volume").id.empty(),
                "The System media controls did not follow what the other app takes");
        const auto line=MusicControlsOf(music.view).line;
        Require(line.find("An artist")==0&&line.find("Player")!=std::string::npos&&MusicControlsOf(music.view).playing=="A title",
                "The section's line did not name the artist and the app");
        Require(MusicControlsOf(music.view).pause==sf4e::music::Button::Pause,"The other app's Pause did not send Pause");
        const auto page=MusicPageRows(music.view);
        Require(page.size()==5&&page[0].id=="source"&&page[0].value==loc::T("music.source.system")&&row(page,"music-library").id.empty()&&
                row(page,"music-match").id.empty(),"Music settings with System media showed the game's rows");
        draw("music-panel-system",0,2);
        Require(MusicShownLately(),"The music section did not count as shown");
        Require(click("##musicpanel",std::string(loc::T("music.next_short"))+"##next")&&std::get_if<sf4e::music::Button>(&asked.back())&&*std::get_if<sf4e::music::Button>(&asked.back())==sf4e::music::Button::Next,
                "The section's Next did not go to the other app");
        Require(click("##musicpanel",std::string(loc::T("music.pause"))+"##pause")&&std::get_if<sf4e::music::Button>(&asked.back())&&*std::get_if<sf4e::music::Button>(&asked.back())==sf4e::music::Button::Pause,
                "The section's Pause did not pause the other app");
        // Music settings: the card with the cover's room, and Left on the source goes back to the game's music.
        ShowMusicSettings("test");
        heights.clear();
        SetMenuCardProbe([&](const char* id,ImVec2 min,ImVec2 max){heights[id]=max.y-min.y;});
        draw("music-settings-system",0,2);
        SetMenuCardProbe({});
        Require(heights.count("now")&&heights["now"]>heights["source"],"The System media card had no room for its cover");
        MusicNavigation().Focus("source",page);
        pad(sf4e::ui::MenuInput::Left);
        Require(std::get_if<sf4e::music::ChooseSource>(&asked.back())&&std::get_if<sf4e::music::ChooseSource>(&asked.back())->source==sf4e::music::Source::Game,"Left on the source did not go back to the game's music");
        pad(sf4e::ui::MenuInput::Back);
        Require(!WindowDrawn("MusicSettings"),"Back did not close Music settings over System media");
        // Nothing playing reads so with every button off, and unavailable says why.
        media->now=sf4e::media::Reading{};
        const auto idle=MusicControlRows(music.view);
        Require(idle.size()==4&&idle[0].label==loc::T("music.system.nothing")&&!idle[1].enabled&&!idle[2].enabled&&!idle[3].enabled,
                "Nothing playing in another app did not read so");
        media->service=sf4e::media::Service::Unavailable;media->why=sf4e::media::Why::Wine;
        Require(MusicControlRows(music.view)[0].label==loc::T("music.system.unavailable")&&
                MusicPageRows(music.view)[0].detail==loc::T("music.system.unavailable.wine"),"Unavailable System media did not say why");
        status.source=sf4e::music::Source::Game;music.view.media={};
        draw(nullptr,0,1);
    }
    press();draw(nullptr,0,1);
    // With Ember's menu shown, which takes the front: Home opens the section over it every time, not only the first.
    shell.Update(sf4e::input::MenuContext::MainMenu,sf4e::netplay::MatchState::None,false,true);shell.Open("test");cover=true;
    for(int i=0;i<3;++i){
        press();draw(nullptr,0,1);
        auto* section=FindWindow("##musicpanel");
        io.AddMousePosEvent(section->Pos.x+section->Size.x/2,section->Pos.y+section->Size.y/2);draw(nullptr,0,1);
        const auto* hovered=ImGui::GetCurrentContext()->HoveredWindow;
        Require(CameraPanelOpen()&&hovered&&hovered->RootWindow==section,"Home over Ember's menu left the music section under it");
        io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);press();
        Require(!CameraPanelOpen()&&!WindowDrawn("##musicpanel"),"Home over Ember's menu did not close the music section");
    }
    cover=false;
    // Opened from the shell (Settings' Music settings), twice: the shell hides and comes back as they close.
    for(int i=0;i<2;++i){
        ShowMusicSettings("test");draw(nullptr,0,1);
        Require(!shell.Visible()&&WindowDrawn("MusicSettings"),"Music settings from the shell did not take its place");
        Require(MusicNavigation().Screen()==MusicNavigation().Root(),"Music settings opened again away from their first page");
        pad(sf4e::ui::MenuInput::Back);
        Require(shell.Visible()&&!WindowDrawn("MusicSettings"),"Closing Music settings did not give the shell back");
    }
    // Shut by the frame on the Library (Training starts), they open again on their first page.
    ShowMusicSettings("test");draw(nullptr,0,1);
    MusicNavigation().Focus("previous",page);
    for(int i=0;i<12&&MusicNavigation().Focus()!="music-library";++i)pad(sf4e::ui::MenuInput::Down);
    pad(sf4e::ui::MenuInput::Select);
    Require(MusicNavigation().Screen()==MusicLibraryScreen,"Select on the Library did not open it");
    available=true;draw(nullptr,0,1);
    Require(!WindowDrawn("MusicSettings"),"Training starting left Music settings open");
    available=false;draw(nullptr,0,1);
    ShowMusicSettings("test");draw(nullptr,0,1);
    Require(WindowDrawn("MusicSettings")&&MusicNavigation().Screen()==MusicNavigation().Root(),"Music settings shut by Training opened again on the Library");
    pad(sf4e::ui::MenuInput::Back);
    Require(!WindowDrawn("MusicSettings"),"Back did not close Music settings opened again");
    shell.Close("test");draw(nullptr,0,1);
    // Over Training the section is in the camera's window, and Music settings is the F6 panel's Music tab.
    available=true;press();draw("camera-panel-music",0,2);
    Require(WindowDrawn("##camerapanel")&&!WindowDrawn("##musicpanel"),"Over Training the music section was not in the camera's panel");
    Require(click("##camerapanel",loc::T("music.settings"))&&!WindowDrawn("MusicSettings")&&TakeTrainingMusicOpen(),"Music settings over Training did not ask for the F6 panel");
    mode=1;draw("training-music",0,2);
    Require(TrainingNavigation().Screen()==MusicScreen,"The F6 panel did not open on its Music tab");
    MenuAction rescan;rescan.kind=MenuAction::Activate;rescan.id="music-rescan";
    Require(MusicAct(music.view,music.send,rescan,TrainingNavigation())&&std::get_if<sf4e::music::Button>(&asked.back())&&*std::get_if<sf4e::music::Button>(&asked.back())==sf4e::music::Button::Rescan,"The F6 Music tab's rows did not reach the game side");
    TrainingNavigation().Home();mode=2;
    press();available=false;music={};draw(nullptr,0,1);
}
}
