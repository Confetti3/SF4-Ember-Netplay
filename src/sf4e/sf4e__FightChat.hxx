#pragma once
// The game's one fight chat message box (FightCompose.hxx), and the shell
// frame's part of fight chat (ember::ShellHost draws it).
#include "../common/FightCompose.hxx"
#include "../ui/ShellAction.hxx"
#include <functional>

namespace sf4e { namespace ui {
class ApplicationShell;
struct ShellView;
struct FightChatSeat;
} }

namespace sf4e { namespace overlay {
input::FightCompose& FightChat();
// Every overlay frame, after the shell's own (ShellHost's Draw or Background), with the
// view and submit that frame lent: the shell draws room chat over the fight
// (ApplicationShell::DrawFightChat) at `seat`; the message box follows what
// the shell says of it, and a draft being written, there or on the Chat
// screen, is told to the room.
void DrawFightChat(ui::ApplicationShell& shell, const ui::ShellView& view, const ui::FightChatSeat& seat, const std::function<bool(ui::ShellAction)>& submit);
} }
