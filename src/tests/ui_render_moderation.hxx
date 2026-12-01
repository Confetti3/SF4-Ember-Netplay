#pragma once
// The moderation door's shots of ui_render_test.cxx: the code of conduct, and a case of each kind (a warning, a
// mute, a timeout, a ban with no end, and a ban whose reason is as long as one gets). The door is the UI lab's
// (src/ui/lab/UiLabModeration.hxx), so the shots and the lab show the same pages. `draw` is the test's own,
// `visit` opens Public rooms on a settled list, and `door` is the one the test's submit tells of each request.
#include "ui_render_support.hxx"
#include "../ui/ApplicationShell.hxx"
#include "../ui/lab/UiLabModeration.hxx"
#include <optional>
#include <string>
namespace {
template<class Draw,class Visit>
void ShootModeration(sf4e::ui::ApplicationShell& shell,sf4e::ui::ShellView& view,const Draw& draw,const Visit& visit,std::optional<uilab::ModerationLab>& door){
    using namespace sf4e;using namespace sf4e::ui;
    for(const char* state:{"conduct","warning","mute","timeout","ban","long"}){
        const auto answers=uilab::Moderation(state);
        Require(answers.has_value(),"The lab has no such moderation state");
        door.emplace(*answers);
        visit();draw(nullptr,0,4);
        for(int i=0;i<12&&shell.Navigation().Focus().compare(0,8,"pr-room:")!=0;++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
        Require(shell.Navigation().Focus().compare(0,8,"pr-room:")==0,"Down did not reach a public room card");
        draw(nullptr,MenuInput::Select,1);
        // The refusal, then the standing read behind it: each is answered the frame after it was asked.
        for(int i=0;i<6;++i){door->Answer(view.publicRooms);draw(nullptr,0,1);}
        Require(ModerationGate::Owns(shell.Navigation().Screen()),"The door's refusal did not open its page");
        draw(nullptr,0,3);draw((std::string("moderation-")+state).c_str());
    }
    door.reset();
    view.publicRooms.failure.clear();view.publicRooms.moderation={};
    shell.Navigation().Home();draw(nullptr,0,4);
}
}
