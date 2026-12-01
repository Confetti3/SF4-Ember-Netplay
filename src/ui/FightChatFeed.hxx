#pragma once
// Room chat over a fight (docs/design/FIGHT_CHAT.md): the newest few messages
// said since the fight began, each shown for a few seconds and then fading,
// with a member's repeated line folded into one ("GG x2"). It reads the
// transcript the shell keeps whether or not Ember is shown, and owns only when
// each message first arrived. Drawn where the fight's message box is not open
// (FightChatBox.hxx), never over Ember's own windows.
#include "ChatTranscript.hxx"
#include "MenuNavigation.hxx"
#include "Theme.hxx"
#include "../netplay/PlayerPreferences.hxx"
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace sf4e { namespace ui {
struct FightChatEntry {
    std::string name, text;
    unsigned repeats = 1;
    bool own = false;
    // 1 while it stands, down to 0 over its fade.
    float alpha = 1;
    // Who said it: a repeat folds only into the same member's line.
    room::MemberId sender = 0;
};
struct FightChatFeedView {
    std::vector<FightChatEntry> entries;
    // Under the lines, each left out when empty: who of the audience is writing a message
    // ("Player 2 is typing..."), and how to answer where the message box is offered.
    std::string typing, prompt;
    bool Empty() const { return entries.empty() && typing.empty(); }
};

// Who the feed listens to: everyone, or the members at one table (its fighters,
// queue and watchers) while this player has a place there.
struct FightChatAudience {
    bool everyone = true;
    std::set<room::MemberId> members;
    bool Hears(room::MemberId sender) const { return everyone || members.count(sender) > 0; }
};
// The audience `scope` gives in `room`: the table this PC's member fights at,
// queues for or watches. With no such table MyTable hears the whole room, as a
// fight of this PC's is always at a table it has a place at.
FightChatAudience AudienceOf(const room::Snapshot& room, netplay::FightChatPreferences::Scope scope);

class FightChatFeed {
public:
    static constexpr std::size_t MaximumShown = 3;
    static constexpr double ShownSeconds = 6, FadeSeconds = 1;
    // Every frame. `fighting`: a fight this PC plays or watches is on. Each fight
    // starts after the transcript's newest message, so nothing said before it
    // shows over it; a message's time is when this feed first saw it, and each
    // frame moves the mark to the newest message, so a line is stamped once.
    void Update(const ChatTranscript& transcript, bool fighting, double now);
    // What to draw now: none outside a fight or with Off; a muted member's lines
    // never; each message's text as the Chat screen shows it (ChatLineText).
    FightChatFeedView View(const ChatTranscript& transcript, const std::set<room::MemberId>& muted, const FightChatAudience& audience,
        bool filtered, double now) const;
private:
    bool fighting_ = false;
    // The newest message sequence the last Update took in: only lines above it are new.
    std::uint64_t seen_ = 0;
    std::map<std::uint64_t, double> arrived_;
};

// The conversation as the message box shows it over its field: the newest
// MaximumRecentFightChat messages the audience said, whenever they were said,
// oldest first, worded and folded as the feed's and none of them fading.
constexpr std::size_t MaximumRecentFightChat = 5;
std::vector<FightChatEntry> RecentFightChat(const ChatTranscript& transcript, const std::set<room::MemberId>& muted, const FightChatAudience& audience,
    bool filtered);

// The dark ground fight chat stands on over the game, at `opacity` (0 to 1).
ImU32 FightChatGround(float opacity);
// Where fight chat's `width` by `height` goes: under the life bar, the portrait
// and the game's own name and Ultra badge beneath them,
// on the left, clear of the timer, unless the match strip's panel is there
// (`strip`, where the strip placed it; not valid when there is none); then on
// the right. Returns its top left corner.
ImVec2 PlaceFightChat(const MatchStripBox& strip, float width, float height);
// One message at `at`: the sender's name in their colour (this player's own
// in the ready green), then what they said wrapped within `width`. Returns
// the size it took, which FightChatLineSize gives without drawing.
ImVec2 FightChatLineSize(const FightChatEntry& entry, float width);
ImVec2 DrawFightChatLine(ImDrawList* draw, ImVec2 at, float width, const FightChatEntry& entry);
// The feed: each line, then the typing and prompt lines, on a dark pill of its own.
void DrawFightChatFeed(const FightChatFeedView& view, const MatchStripBox& strip);

// A message key as the player reads it: its keycap, or its name in their language (None reads Off).
std::string FightChatKeyName(netplay::FightChatPreferences::Key key);
// Settings' fight chat rows: Chat in matches, Message key, Quick lines and the
// line of each of the four quick slots. They sit with the room chat's own
// settings, which a room leaves open. With Chat in matches Off the rows under
// it read off and are not offered (FightChatPreferences::KeyInEffect, QuickLinesOn).
std::vector<MenuEntry> FightChatRows(const netplay::FightChatPreferences& chat, bool enabled);
// Left or Right on one of those rows; false for any other row.
bool AdjustFightChat(const std::string& id, int delta, netplay::FightChatPreferences& chat);
} }
