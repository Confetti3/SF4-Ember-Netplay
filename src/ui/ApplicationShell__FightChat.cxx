// Fight chat's part of the shell (docs/design/FIGHT_CHAT.md): sending a quick
// line, and room chat over a fight as the feed or the message box. Chat is
// drawn on every frame the overlay draws, whether Ember is shown or not; quick
// lines go only on a frame Ember is hidden (the overlay drops them while it is shown).
#include "ApplicationShell.hxx"
#include "RoomFeedback.hxx"
#include "../common/Localization.hxx"

namespace sf4e { namespace ui {
namespace {
// The room takes one chat line a second from each member (RoomAuthority::ApplyChat).
constexpr double QuickLineSeconds = 1;
}

// A quick line goes now or not at all: one the room cannot take at this moment,
// or a second inside the room's one a second, is dropped rather than sent after
// the moment it was for. Whether quick lines are on was decided by the pad update
// that asked for them (FightChatInput.hxx); only the room's rules apply here.
void ApplicationShell::SendQuickLines(unsigned slots, const ShellView& v, const Submit& submit) {
    if (!slots || ChatGateOf(v) != ChatGate::Writable) return;
    for (int slot = 0; slot < quickchat::Slots; ++slot) {
        if (!(slots & (1u << slot))) continue;
        const double now = clock_.Now();
        if (now - lastQuickLineAt_ < QuickLineSeconds) return;
        const QuickLine line = preferences_.fightChat.slots[slot];
        room::Action request;
        request.table = static_cast<std::uint8_t>(selectedTable_);
        request.kind = room::ActionKind::Chat;
        request.quick = line;
        request.text = quickchat::RowOf(line).english;
        if (SendRoom(std::move(request), v, submit)) lastQuickLineAt_ = now;
    }
}

FightChatTold ApplicationShell::DrawFightChat(const ShellView& v, const FightChatSeat& seat, const Submit& submit) {
    const auto& chat = preferences_.fightChat;
    const double now = clock_.Now();
    const bool shown = seat.fighting && chat.scope != netplay::FightChatPreferences::Scope::Off;
    fightFeed_.Update(transcript_, shown, now);
    FightChatTold told;
    // The message key in effect opens the box where the fight has nothing over it, and the room has a box for this member.
    const auto key = chat.KeyInEffect();
    if (seat.fighting && seat.clear && seat.focused && ChatTypable(v)) told.opener = choices::RowOf(netplay::FightChatKeys, key).virtualKey;
    // The audience is worked out only for a fight that shows chat.
    if (!shown || !seat.clear) return told;
    const FightChatAudience audience = AudienceOf(v.room, chat.scope);
    std::string typing = RoomTypingText(v.room, v.roomElapsedMs, [&](room::MemberId member) { return !muted_.count(member) && audience.Hears(member); });
    if (!seat.open || !told.opener) {
        FightChatFeedView feed = fightFeed_.View(transcript_, muted_, audience, preferences_.chatFilter, now);
        feed.typing = std::move(typing);
        if (told.opener) feed.prompt = loc::Tf("fightchat.prompt", FightChatKeyName(key));
        DrawFightChatFeed(feed, seat.strip);
        return told;
    }
    FightChatBoxView box;
    box.recent = RecentFightChat(transcript_, muted_, audience, preferences_.chatFilter);
    box.typing = std::move(typing);
    const bool sending = outbox_.Sending(now);
    box.note = loc::T(sending ? "chat.sending" : seat.fighter ? "fightchat.note" : "fightchat.note_watching");
    box.noteTone = sending ? Tone::Pending : Tone::Neutral;
    const FightChatBoxKeys keys = DrawFightChatBox(box, outbox_, now, seat.strip);
    // Enter is the Chat screen's Send, and closes the box whatever came of it: a message that could not go is still the draft.
    if (keys.send && outbox_.Queue(now)) FlushChat(v, submit);
    told.close = keys.send || keys.close;
    return told;
}
} }
