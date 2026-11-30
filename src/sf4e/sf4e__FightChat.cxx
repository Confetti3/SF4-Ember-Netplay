#include "sf4e__FightChat.hxx"
#include "sf4e__NetplayFacade.hxx"
#include "../ui/ApplicationShell.hxx"

namespace sf4e { namespace overlay {
input::FightChatInput& FightChat() {
    static input::FightChatInput input;
    return input;
}

void DrawFightChat(ui::ApplicationShell& shell, const ui::ShellView& view, const ui::FightChatSeat& seat, const std::function<bool(ui::ShellAction)>& submit) {
    const ui::FightChatTold told = shell.DrawFightChat(view, seat, submit);
    FightChat().Box().Follow(told.offered, told.close);
    if (shell.ChatTyping()) NetplayFacade::NoteChatTyping(view.room.roomEpoch);
}
} }
