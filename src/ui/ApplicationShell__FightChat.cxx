// Fight chat's part of the shell (docs/design/FIGHT_CHAT.md): room chat over a
// fight as the feed or the message box. Chat is drawn on every frame the
// overlay draws, whether Ember is shown or not.
#include "ApplicationShell.hxx"
#include "RoomFeedback.hxx"
#include "../common/Localization.hxx"

namespace sf4e { namespace ui {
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
