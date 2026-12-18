// Room chat written with the menu's text editor (GameMenu's, with
// the on-screen keyboard for a pad), which writes the room's draft (ChatOutbox) from
// the Chat screen's empty compose row, the board's message row (room-say) and
// the message box the Chat shortcut opens over any other screen of Ember's
// while in a room (quick-chat). Their Accept is the only send of text accepted there.
#include "ApplicationShell.hxx"
#include "MenuRows.hxx"
#include "RoomFeedback.hxx"
#include "../common/Localization.hxx"

namespace sf4e { namespace ui {
namespace {
constexpr const char* QuickChatRow = "quick-chat";
// The rows whose editor writes the draft: the Chat screen's, the board's and the box's.
bool WritesChat(const std::string& id) { return id == "compose" || id == "room-say" || id == QuickChatRow; }
}

void ApplicationShell::SendChatDraft(const ShellView& v, const Submit& submit) {
    if (outbox_.Queue(clock_.Now())) FlushChat(v, submit);
}

bool ApplicationShell::OpenQuickChat(const ShellView& v) {
    const auto& screen = menu_.navigation.Screen();
    // The board has its own message row and the Chat screen its own box; the fighter selector draws
    // itself, with no rows of the shell's to hold the box.
    if (screen == "room" || screen == "room-chat" || screen == "selection" || !ChatTypable(v)) return false;
    quickChat_ = QuickChatBox{screen};
    return true;
}

// The box is a text row of the shell's own (MenuEntry::footer, as Retry save is), there only while
// it is open: the editor opens on it the frame after the shortcut, and Back or Accept closes it.
void ApplicationShell::QuickChatRows(const ShellView& v, std::vector<MenuEntry>& rows) {
    auto& nav = menu_.navigation;
    if (!quickChat_) return;
    // Another screen, the room gone or only read: the box goes, and the draft stays the room's.
    if (nav.Screen() != quickChat_->screen || !ChatTypable(v)) {
        if (nav.EditingId() == QuickChatRow) nav.Cancel();
        quickChat_.reset();
        return;
    }
    // Shut while the draft is on its way, as the Chat screen's compose row is, so it is not sent twice.
    rows.push_back(TextRow(QuickChatRow, loc::T("chat.hint"), outbox_.Draft(), room::MaximumChatBytes, !outbox_.DraftHeld(clock_.Now())));
    rows.back().detail = loc::T("chat.say.detail");
    rows.back().wide = rows.back().footer = true;
    if (quickChat_->opened) return;
    quickChat_->opened = true;
    // A question open over the screen, or the draft on its way, keeps the editor shut, and FollowChatEditor closes the box again.
    quickChat_->from = nav.Focus();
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
        SendChatDraft(v, submit);
        a = {};
    }
    if (quickChat_ && quickChat_->opened && nav.EditingId() != QuickChatRow) {
        nav.Focus(quickChat_->from, rows);
        quickChat_.reset();
    }
}
} }
