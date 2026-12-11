#pragma once
// The post-match prompt's own types (ApplicationShell__PostMatch.cxx): what it
// remembers of the game it follows, what it shows each frame, and the panel
// that frame is laid out in before it is drawn. The shell keeps one prompt
// (ApplicationShell::postMatch_) and draws it on its own screen, "post-match".
#include "MenuNavigation.hxx"
#include "PostMatchFriend.hxx"
#include "../session/RoomModel.hxx"
#include <imgui.h>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sf4e { namespace ui {

// What Back to room, Character select or no answer leaves to do once the
// game is over and the room takes it: leave the seat, or open fighter select.
enum class AfterPostMatch { None, LeaveSeat, FighterSelect };

// Another fighter of the game the prompt follows: the opponent of a 1v1, or
// each of the three others at a table of pairs (room::GameFighters), with their
// answer as the battle's input carried it (Branding::answersFromInput), kept
// for this prompt: the battle reads it only until it decides, and a decline
// ends the WIN at once.
struct PostMatchOther {
    room::MemberId member = 0;
    bool chose = false, declined = false;
};

// The prompt opened over the WIN screen (ShellView::matchResult). It keeps the
// table and the other fighters of the game it follows, and the generation of
// that game: a new one at the table ends it, unless every fighter chose
// Rematch, when it stays until that game is loading.
struct PostMatchPrompt {
    int table = -1;
    // In seat order; the first is the opponent of a 1v1 (and of an Arcade or
    // King pair, which are always 1v1).
    std::vector<PostMatchOther> others;
    std::uint64_t generation = 0;
    // Its place in the battle (ShellView::gamesInPlace when it opened), which a
    // rematch in place leaves on the same generation.
    std::uint32_t game = 0;
    // The game's result, once the runtime has it (FoughtGame::result).
    room::MatchResult result = room::MatchResult::Abort;
    double until = 0;
    // When it opened over the WIN, and whether Back to room and Character
    // select still wait out Branding::leaveGuardSeconds from then (set each
    // frame by UpdatePostMatch; never on the room's results).
    double opened = 0;
    bool leaveGuarded = false;
    bool chose = false, starting = false;
    // The room shows this fighter's Ready for the game (or the press just made),
    // as of the last update: what the answer told to the room is read from.
    bool readied = false;
    // An Arcade pair's Rematch chosen here (Table::deciding): once both
    // chose it the room asks no more, and the prompt readies the player.
    bool pairRematch = false;
    // The runtime's Ready failures seen so far: a new one takes back the
    // choice, but the player still answered (no seat left for no answer).
    std::uint64_t failures = 0;
    bool answered = false;
    // Back to room or Character select over the WIN: the prompt shows the
    // choice until the game is over, then does `after`.
    bool left = false;
    AfterPostMatch after = AfterPostMatch::None;
    // The room's record of the set this game ended, as first seen: whether
    // the pair was still seated together then (they stayed to decide, or play
    // on). A pair that stayed and was parted later was parted by a New
    // opponent, not by the set's rotation, so no rotation words apply.
    bool setSeen = false, pairStayed = false;
    // On the room's results once the WIN is over (Branding::rematchOnResults):
    // the answers over the WIN no longer stand, the room's Readies do. shown:
    // the prompt has been put in front on the results screen.
    bool onResults = false, resultsShown = false;
    // Add friend (or Accept request) was pressed here and went out: its box says Request sent (or Friends) from then on,
    // unless the friends' refusals moved on from `friendRefusals`, the count when it was pressed (the button comes back).
    bool friendAsked = false;
    std::uint64_t friendRefusals = 0;
};

// What another fighter has answered over this WIN, from the one place each way
// the room shows it: the next game starting, their Ready, an Arcade pair's
// Rematch (Rematch), the answer their battle input carried (`said`), or the word
// they told for this game (Rematch, Character select or Back to room); None
// while they are still choosing. `theirs` is their seat, or -1 when they have
// none; `member` their room record, null when they are gone.
room::PostMatchWord TheirAnswer(const room::Table& table, int theirs, bool deciding, const room::Member* member,
    const PostMatchOther& said, const PostMatchPrompt& prompt);

// The prompt's focused button last frame, where it stood in the panel's
// content (not scrolled) and the panel's size: a change scrolls the button
// into view.
struct PostMatchBarView {
    std::string focus;
    float top = 0, bottom = 0, panelWidth = 0, panelHeight = 0;
    bool operator==(const PostMatchBarView& o) const {
        return focus == o.focus && top == o.top && bottom == o.bottom && panelWidth == o.panelWidth && panelHeight == o.panelHeight;
    }
};

// Another fighter's row on the prompt, the one model of them: the id its words
// are probed under, who (null: gone from the room), their seat (-1: gone from
// it), what they answered (chose: Rematch; declined: Back to room over the WIN,
// while not starting; askedNew: a deciding pair's New opponent), the words
// their chip says and the box at its right edge (a 1v1 opponent's Add friend).
struct PostMatchOtherRow {
    std::string probe;
    const room::Member* member = nullptr;
    int seat = -1;
    bool chose = false, declined = false, askedNew = false;
    std::string word;
    post_match_friend::State addFriend;
};

// What the prompt shows this frame (ApplicationShell::BuildPostMatch): its
// title and eyebrow, every fighter's answer, its rows (the buttons, then the
// Ultra) and the rules they were built by. Not open without a prompt.
struct PostMatchModel {
    bool open = false;
    int mine = -1;
    bool chosen = false, again = false, ultraOpen = false, newOpponentOpen = false;
    // Every other fighter chose Rematch; one of them declined over the WIN: the
    // countdown stops.
    bool theyChose = false, theyDeclined = false;
    // Over the WIN with this PC's Ready given: Back and Character select are not offered.
    bool committed = false;
    const room::Member* local = nullptr;
    // The other fighters, in seat order: the opponent of a 1v1 alone.
    std::vector<PostMatchOtherRow> others;
    std::string title, eyebrow, mineWord;
    std::vector<MenuEntry> rows;
    std::size_t buttons = 0;

    // The players' rows: this PC's, then every other fighter's.
    std::size_t Players() const { return 1 + others.size(); }
    // The other fighter whose Add friend box can be pressed (its row is among `rows`), or null.
    const PostMatchOtherRow* FriendToAsk() const {
        for (const auto& o : others)
            if (o.addFriend.Live()) return &o;
        return nullptr;
    }
};

// The prompt's body laid out `width` wide: the `players`' rows (this PC's and
// every other fighter's), the Ultra row under them, room for the longest
// detail, and the buttons' bar on as few lines as their labels let it (each
// button's need). height is all of it, in whole pixels.
struct PostMatchBody { float width = 0; std::vector<float> needs; int lines = 1; float words = 0, barHeight = 0, height = 0; };
PostMatchBody LayOutPostMatch(const std::vector<MenuEntry>& entries, std::size_t buttons, std::size_t players, float width);

// The prompt's panel for a model: as tall as all its content and the menu's
// frame around it (GameMenu::ChromeHeight), capped by the screen's height, in
// whole pixels. body is its content laid out at the panel's width; fits says
// the cap left all of it in sight, so nothing scrolls.
struct PostMatchPanel { ImVec2 size; PostMatchBody body; bool fits = false; };
PostMatchPanel PostMatchPanelFor(const PostMatchModel& model);

// One frame of the prompt, built once (ApplicationShell::Draw sizes the window
// by it, DrawPostMatch draws it).
struct PostMatchFrame { PostMatchModel model; PostMatchPanel panel; };

} }
