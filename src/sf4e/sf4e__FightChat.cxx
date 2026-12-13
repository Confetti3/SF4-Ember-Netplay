#include "sf4e__FightChat.hxx"
#include "sf4e__NetplayFacade.hxx"
#include "../ui/ApplicationShell.hxx"

namespace sf4e { namespace overlay {
input::FightCompose& FightChat() {
    static input::FightCompose box;
    return box;
}

void DrawFightChat(ui::ApplicationShell& shell, const ui::ShellView& view, const ui::FightChatSeat& seat, const std::function<bool(ui::ShellAction)>& submit) {
    const ui::FightChatTold told = shell.DrawFightChat(view, seat, submit);
    FightChat().Follow(told.opener, told.close);
    if (shell.ChatTyping()) NetplayFacade::NoteChatTyping(view.room.roomEpoch);
}
} }
