// Room chat without the Chat screen: the menu's text editor (GameMenu's, with
// the on-screen keyboard for a pad) writes the room's draft (ChatOutbox) from
// the board's message row (room-say) and from the message box the Chat
// shortcut opens over any other screen of Ember's while in a room (quick-chat).
#include "ApplicationShell.hxx"
#include "MenuRows.hxx"
#include "RoomFeedback.hxx"
#include "../common/Localization.hxx"

namespace sf4e { namespace ui {
namespace {
constexpr const char* QuickChatRow = "quick-chat";
bool WritesChat(const std::string& id) { return id == "room-say" || id == QuickChatRow; }
}

bool ApplicationShell::OpenQuickChat(const ShellView& v) {
    const auto& screen = menu_.navigation.Screen();
    // The board has its own message row and the Chat screen its own box; the fighter selector draws
    // itself, with no rows of the shell's to hold the box.
    if (screen == "room" || screen == "room-chat" || screen == "selection" || !ChatTypable(v)) return false;
    quickChat_ = QuickChat::Opening;
    quickChatScreen_ = screen;
    return true;
}

// The box is a text row of the shell's own (MenuEntry::footer, as Retry save is), there only while
// it is open: the editor opens on it the frame after the shortcut, and Back or Accept closes it.
void ApplicationShell::QuickChatRows(const ShellView& v, std::vector<MenuEntry>& rows) {
    auto& nav = menu_.navigation;
    if (quickChat_ == QuickChat::Closed) return;
    // Another screen, the room gone or only read: the box goes, and the draft stays the room's.
    if (nav.Screen() != quickChatScreen_ || !ChatTypable(v)) {
        if (nav.EditingId() == QuickChatRow) nav.Cancel();
        quickChat_ = QuickChat::Closed;
        return;
    }
    rows.push_back(TextRow(QuickChatRow, loc::T("chat.hint"), outbox_.Draft(), room::MaximumChatBytes));
    rows.back().detail = loc::T("chat.say.detail");
    rows.back().wide = rows.back().footer = true;
    if (quickChat_ != QuickChat::Opening) return;
    quickChat_ = QuickChat::Open;
    // A question open over the screen keeps the editor shut, and FollowChatEditor closes the box again.
    quickChatFrom_ = nav.Focus();
    nav.Focus(QuickChatRow, rows);
    nav.Choose(rows);
}

// After the menu's frame: the editor's text is the draft as it is typed, its Accept sends it as the
// Chat screen's Enter does, and the box closed gives the focus back to the row it was opened over.
void ApplicationShell::FollowChatEditor(MenuAction& a, const ShellView& v, const Submit& submit, const std::vector<MenuEntry>& rows) {
    auto& nav = menu_.navigation;
    const double now = clock_.Now();
    if (WritesChat(nav.EditingId())) outbox_.Follow(nav.Draft(), now);
    if (a.kind == MenuAction::TextAccepted && WritesChat(a.id)) {
        outbox_.Edit(a.text.c_str(), now);
        if (outbox_.Queue(now)) FlushChat(v, submit);
        a = {};
    }
    if (quickChat_ == QuickChat::Open && nav.EditingId() != QuickChatRow) {
        quickChat_ = QuickChat::Closed;
        nav.Focus(quickChatFrom_, rows);
    }
}
} }
