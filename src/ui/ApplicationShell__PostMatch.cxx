#include "ApplicationShell.hxx"
#include "MenuRows.hxx"
#include "RoomControls.hxx"
#include "LatencyMark.hxx"
#include "Theme.hxx"
#include "MenuGlyphs.hxx"
#include "V2.hxx"
#include "MenuProbes.hxx"
#include "PostMatchPrompt.hxx"
#include "PostMatchRows.hxx"
#include "../common/Localization.hxx"
#include "../common/ProductIdentity.hxx"
#include "../session/RoomQueries.hxx"
#include <algorithm>
#include <cmath>
#include <iterator>

// The post-match prompt: over the WIN screen of a room game this PC fought,
// Rematch (Next game inside an unfinished set), Character select or Back to
// room, for PostMatchSeconds. A Rematch is the room's own Ready, so when both
// fighters choose it the next game starts with no stop on the room board.
// An Arcade pair that decides after a set (Table::deciding) answers the room's
// own question instead: Rematch or New opponent.
// Back to room never gives up the seat, so a Back mashed through the WIN costs
// nothing; leaving it is the board's Leave seat. No answer gives it up only
// where a set hands seats over by the queue (room::KeepsSeatAfterGame).
//
// Under the player's own answer, their Ultra for the next game: Left and Right
// step it, through the same pick the room's rows step, until they answer
// (ShellView::canChangeUltra). A game that goes on in place keeps the battle's
// Ultras, so a Rematch with a new one leaves the battle and the next game loads
// with it (rematch::GoesOnInPlace). Stepping does not stop the countdown: the
// ring is the WIN's own wait, which both games hold from the fighters' inputs
// for the prompt's time (rematch::AskingMs), and one press is all a change takes.
//
// The opponent's answer is the room's: their Ready, or the next game. Over a
// WIN that goes on in place the room shows neither until both chose, so a
// product whose battle sends each answer in its input (Branding::
// answersFromInput) shows the opponent's Rematch, or their decline, from it.
//
// At a table of pairs (room::TableSeats) every one of the four fighters gets
// the prompt, with a row for each of the three others; the next game goes on
// once all four chose Rematch, and the opponent's rules above hold for each.
//
// Where Branding::postMatchConfirmOnly, the buttons are the only answers: the
// focused one's confirm answers, and no single press (B, Y, Options) does.
namespace sf4e { namespace ui {
namespace {
// "In the room, not playing: A, B +3" for the members with no seat or queue place; empty when there are none.
std::string UnplacedText(const std::vector<const room::Member*>& unplaced) {
    constexpr std::size_t Named = 2;
    if (unplaced.empty()) return {};
    std::string names;
    for (std::size_t i = 0; i < unplaced.size() && i < Named; ++i) {
        NoteUserText(unplaced[i]->name);
        names += (i ? std::string(loc::T("postmatch.room_unplaced.separator")) : std::string()) + unplaced[i]->name;
    }
    if (unplaced.size() > Named) names += loc::Tf("postmatch.room_unplaced.more", unplaced.size() - Named);
    return loc::Tf("postmatch.room_unplaced", names);
}
// The prompt's time. The game's WIN waits as long for a fighter still asked,
// and a second more (rematch::AskingMs), so an answer in time always counts.
constexpr double PostMatchSeconds = 10;
// Rematch chosen: the prompt waits this long past its timer for the opponent's
// answer, and, both having chosen, for the next game to load.
constexpr double StartGraceSeconds = 15;
using room_controls::ExitFromPlace;

// What Branding::postMatchConfirmOnly means for this prompt, chosen once from
// the product: without direct answers only a button's confirm answers, so no
// single press does, the buttons draw the select glyph, the results do not
// start the question over, and they put no focus on Rematch.
struct PostMatchControls {
    bool directAnswers;         // B Back to room, Y Character select and Options New opponent answer without the focus
    bool shortcutGlyphs;        // a button draws the glyph of the press that answers it
    bool resetAnswersOnResults; // over the room's results, a Back that skipped the WIN is taken back
    bool preferAgainOnResults;  // the results screen puts the focus on Rematch
};
const PostMatchControls& PostMatchControlsOf() {
    static const PostMatchControls controls = [] {
        const bool direct = !ember::Product().branding.postMatchConfirmOnly;
        return PostMatchControls{direct, direct, direct, direct};
    }();
    return controls;
}
// The prompt's action as it answers: without direct answers, Back and those
// shortcuts are no action at all, so only a button's confirm answers. The
// presses that answer nothing (View's Add friend, the Ultra's step) stay.
MenuAction ConfirmOnly(const MenuAction& raw) {
    const bool direct = raw.kind == MenuAction::Back ||
        (raw.kind == MenuAction::Shortcut && (raw.delta == MenuInput::Fighter || raw.delta == MenuInput::Options));
    return direct && !PostMatchControlsOf().directAnswers ? MenuAction{} : raw;
}
// The other fighters of a game `local` fought, as the prompt keeps them; none
// when `local` did not fight it or one of its seats is empty.
std::vector<PostMatchOther> OthersOf(const std::vector<room::MemberId>& fighters, room::MemberId local) {
    std::vector<PostMatchOther> others;
    bool fought = false;
    for (const auto member : fighters) {
        if (!member) return {};
        if (member == local) fought = true;
        else others.push_back({member});
    }
    return fought ? others : std::vector<PostMatchOther>{};
}
// Every other fighter still holds a seat at `t`.
bool OthersSeated(const room::Table& t, const std::vector<PostMatchOther>& others) {
    return std::all_of(others.begin(), others.end(), [&](const PostMatchOther& o) { return room::SeatedAt(t, o.member); });
}
// The room has taken this game's result: the game is no longer live at its
// generation (the table left Playing and Paused, or moved on to another game).
bool ResultIn(const room::Table& t, std::uint64_t generation) {
    return !(t.matchGeneration == generation && (t.phase == room::TablePhase::Playing || t.phase == room::TablePhase::Paused));
}
// Table::keeper describes this game once the room has its result, or before
// it when the game cannot have ended the set (neither seat was a win from the
// goal); until then a keeper may be the last set's, not this one's. A rematch
// played on in the same battle stays live, so for its few seconds of Starting
// the score already counts this game (a short, harmless lag).
bool KeeperKnown(const room::Table& t, std::uint64_t generation) {
    if (ResultIn(t, generation)) return true;
    return t.rules.format != room::SetFormat::Unlimited &&
        (std::max)(t.score[0], t.score[1]) + 1 < static_cast<std::uint32_t>(t.rules.format);
}
// The glyph of the press each button answers to, drawn on it; none where the
// device has no such button (MenuShortcutGlyph). Without direct answers every
// answer is its button's confirm.
const char* ButtonGlyph(const std::string& id) {
    if (id == post_match_friend::RowId) return MenuShortcutGlyph(MenuInput::Chat);
    if (!PostMatchControlsOf().shortcutGlyphs) return MenuSelectGlyph();
    if (id == "fighter") return MenuShortcutGlyph(MenuInput::Fighter);
    if (id == "new-opponent") return MenuShortcutGlyph(MenuInput::Options);
    return id == "back" ? MenuBackGlyph() : MenuSelectGlyph();
}
// A seat's Ready for the next game. The room clears the Readies that started
// this one only when its match ends, after the WIN of a game that may go on in place.
bool Readied(const room::Table& t, int seat, std::uint64_t generation) {
    return seat >= 0 && seat < room::SeatCount(t) && ResultIn(t, generation) && room::Seat(t, seat).ready;
}
}

// As DrawPostMatch draws the body: the window is sized by it before it begins
// (PostMatchPanelFor), and the body draws its bar by the same needs and lines.
PostMatchBody LayOutPostMatch(const std::vector<MenuEntry>& entries, std::size_t buttons, std::size_t players, float width) {
    const float s = Scale(), rowHeight = 52 * s, glyph = 26 * s, font = 17 * s, gap = 12 * s;
    PostMatchBody body;
    body.width = width;
    float y = static_cast<float>(players) * (post_match_rows::RowHeight * s + 8 * s);
    // Add friend is a button at the opponent's right edge, not a row of the board.
    for (std::size_t i = buttons; i < entries.size(); ++i)
        if (entries[i].id != post_match_friend::RowId) y = LayOutBoardRow(entries[i], ImVec2(0, y), width).row.y1 + 8 * s;
    for (const auto& e : entries) body.words = (std::max)(body.words, v2::Paragraph(nullptr, ImVec2(), width, e.detail, 17 * s, v2::Colors().muted));
    y += body.words + 24 * s;
    for (std::size_t i = 0; i < buttons; ++i)
        body.needs.push_back((ButtonGlyph(entries[i].id) ? glyph + 10 * s : 0) + ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0, entries[i].label.c_str()).x + 24 * s);
    body.lines = v2::BarLines(width, body.needs, gap);
    body.barHeight = body.lines * (rowHeight + gap) - gap;
    // The focus frame reaches 4 px past a button: room for it under the last
    // line. Whole pixels, so the body's window, which takes whole pixels, holds it all.
    body.height = std::ceil(y + body.barHeight + 6 * s);
    return body;
}

// The answer this fighter has given to the prompt over the WIN, for the game it
// follows, as the runtime tells the room as it is made (NotePostMatchAnswer):
// the opponent's prompt then shows it at once, not when the game is over. The
// shell only states it, every frame the prompt is open; the runtime says it
// again until the room shows it (SayPostMatch). None without a prompt.
room::PostMatchSaid ApplicationShell::PostMatchAnswer() const {
    room::PostMatchSaid said;
    if (!postMatch_) return said;
    const auto& p = *postMatch_;
    said.table = static_cast<std::uint8_t>(p.table); said.generation = p.generation; said.game = p.game;
    said.word = p.left ? (p.after == AfterPostMatch::FighterSelect ? room::PostMatchWord::FighterSelect : room::PostMatchWord::Back) :
        p.chose || p.readied || p.starting ? room::PostMatchWord::Rematch : room::PostMatchWord::None;
    return said;
}

// What another fighter has answered, from every place the room shows it: the
// next game starting, their Ready in, the Arcade pair's Rematch, or the word they
// told over the WIN (Rematch, Character select or Back to room, for this game
// alone). A Rematch that is only a word is the room's Ready once the game is over.
room::PostMatchWord TheirAnswer(const room::Table& t, int theirs, bool deciding, const room::Member* member,
    const PostMatchOther& said, const PostMatchPrompt& p) {
    // The battle's input carries their answer where the game reads it there
    // (Branding::answersFromInput): a decline ends the WIN, so it outweighs a
    // Rematch they chose before it.
    if (said.declined && !p.starting) return room::PostMatchWord::Back;
    if (p.starting || said.chose || (theirs >= 0 && (Readied(t, theirs, p.generation) || (deciding && t.rematch[theirs])))) return room::PostMatchWord::Rematch;
    return member && member->postMatchGeneration == p.generation && member->postMatchGame == p.game ? member->postMatch : room::PostMatchWord::None;
}

void ApplicationShell::UpdatePostMatch(const ShellView& v, const room::Snapshot& snapshot, double now, const Submit& submit, bool* open) {
    using namespace netplay; auto& nav = menu_.navigation;
    // The battle went on to the rematch both chose: that WIN's prompt is done,
    // and the next game's WIN opens its own. The count starts again from none
    // when the battle closes, which ends no prompt: one both chose stays over
    // the main menu until the next game loads.
    if (v.gamesInPlace != gamesInPlaceSeen_) {
        if (v.gamesInPlace > gamesInPlaceSeen_ && postMatch_) ClosePostMatch(v, AfterPostMatch::None, open);
        gamesInPlaceSeen_ = v.gamesInPlace;
    }
    // Each WIN opens one prompt. Its end counts whether Ember shows or not,
    // or a prompt closed over one WIN would keep the next one's shut.
    if (!v.matchResult) matchResultSeen_ = false;
    const auto& fought = v.foughtGame;
    const bool onResultsRule = ember::Product().branding.rematchOnResults;
    if (fought.Active()) lastFought_ = fought;
    // The game is over and the room is in front: its results screen.
    const bool gameOver = !Fighting(v.session.match) && v.atMainMenu;
    if (open) {
        // Only over the game's WIN: the game over, the room is shown, not a new
        // prompt. It is the game's own table, which an Arcade set's loser left.
        if (v.matchResult && !matchResultSeen_ && Fighting(v.session.match) && fought.Active() && fought.table < static_cast<int>(snapshot.tables.size())) {
            const auto& t = snapshot.tables[fought.table];
            PostMatchPrompt prompt;
            prompt.table = fought.table; prompt.generation = fought.generation; prompt.result = fought.result;
            prompt.until = now + PostMatchSeconds; prompt.game = v.gamesInPlace;
            prompt.opened = now;
            prompt.failures = v.readyFailureSequence;
            // A set the result has already ended rotated its seats: the opponent is the set's.
            prompt.others = OthersOf(room::GameFighters(t, fought.generation), snapshot.localMember);
            if (!prompt.others.empty()) {
                postMatch_ = prompt; afterPostMatch_ = AfterPostMatch::None;
                promptedGeneration_ = fought.generation;
                if (nav.Screen() != "post-match") nav.Push("post-match");
                nav.Prefer("again");
            }
        }
        matchResultSeen_ = v.matchResult;
        // A game whose WIN asked nothing (it ended at once, or Ember was not
        // shown over it) asks on its results instead, while the room still
        // has that game as the table's latest and both fighters seated. A
        // cancelled game (a desync, a lost link) has no result to follow.
        if (onResultsRule && !postMatch_ && gameOver && v.session.match == MatchState::PostMatch && lastFought_.Active() &&
            lastFought_.generation != promptedGeneration_ && lastFought_.table < static_cast<int>(snapshot.tables.size())) {
            promptedGeneration_ = lastFought_.generation;
            const auto& t = snapshot.tables[lastFought_.table];
            auto others = OthersOf(room::GameFighters(t, lastFought_.generation), snapshot.localMember);
            if (!others.empty() && OthersSeated(t, others) && t.matchGeneration == lastFought_.generation &&
                lastFought_.result != room::MatchResult::Abort && room::SeatedAt(t, snapshot.localMember)) {
                PostMatchPrompt prompt;
                prompt.table = lastFought_.table; prompt.generation = lastFought_.generation; prompt.result = lastFought_.result;
                prompt.until = now + PostMatchSeconds;
                prompt.failures = v.readyFailureSequence;
                prompt.others = std::move(others);
                // Asked only now, so no answer costs no seat: without this
                // prompt the player would have stayed seated.
                prompt.onResults = prompt.resultsShown = prompt.answered = true;
                postMatch_ = prompt; afterPostMatch_ = AfterPostMatch::None;
                if (nav.Screen() != "post-match") nav.Push("post-match");
                nav.Prefer("again");
            }
        }
    }
    if (postMatch_) {
        auto& p = *postMatch_;
        const bool here = v.session.room == RoomState::Joined && p.table < static_cast<int>(snapshot.tables.size());
        // The room gone (closed, a kick, an invite switch): nothing to answer, no seat to leave.
        if (!here) { ClosePostMatch(v, AfterPostMatch::None, open); return; }
        const auto& t = snapshot.tables[p.table];
        const int mine = room::SeatOfMember(t, snapshot.localMember);
        // Each other fighter's seat (-1: gone from it), which is also their
        // machine's bit in the battle's input (GGPO's players in seat order).
        const auto seatOf = [&](const PostMatchOther& o) { return room::SeatOfMember(t, o.member); };
        const bool othersSeated = OthersSeated(t, p.others);
        if (p.result == room::MatchResult::Abort && fought.generation == p.generation) p.result = fought.result;
        // The others' answers as soon as the battle's input carries them, kept:
        // the battle reads them only until it decides.
        if (ember::Product().branding.answersFromInput && !p.onResults) {
            for (auto& o : p.others) {
                const int theirs = seatOf(o);
                if (theirs < 0) continue;
                o.chose |= (v.rematchChoices >> theirs & 1) != 0;
                o.declined |= (v.rematchDeclines >> theirs & 1) != 0;
            }
        }
        // The WIN over, the prompt goes on over the room's results
        // (Branding::rematchOnResults), so Rematch never needs the player to
        // find their table and Ready. Only shortcut controls restart the
        // question: confirmed decisions and their original deadline stand.
        // A single Back shortcut can be a leftover press to skip a scene.
        // With confirm-only controls, Back to room was a deliberate choice:
        // honour it, just like Character select, without a second question.
        // The WIN is over on either sign, as the Back below reads it: the game
        // reaches its main menu a frame or more before the match is PostMatch.
        if (onResultsRule && !p.onResults && (!Fighting(v.session.match) || v.atMainMenu) && !p.starting) {
            p.onResults = true;
            if (PostMatchControlsOf().resetAnswersOnResults) {
                if (p.left && p.after == AfterPostMatch::None) { p.left = false; p.answered = true; }
                if (!p.left) {
                    for (auto& o : p.others) o.chose = o.declined = false;
                    p.until = now + PostMatchSeconds;
                }
            }
        }
        // A press made to skip the WIN's scenes lands on the prompt as it
        // opens: for Branding::leaveGuardSeconds over the WIN only Rematch
        // counts, so such a press cannot end the pair's rematch in place.
        p.leaveGuarded = !p.onResults && Fighting(v.session.match) && now < p.opened + ember::Product().branding.leaveGuardSeconds;
        // Put in front on the results screen once, as the room comes back.
        if (p.onResults && !p.resultsShown && !p.left && open) {
            p.resultsShown = true;
            if (nav.Screen() != "post-match") {
                nav.Push("post-match");
                nav.Prefer("again");
            } else if (PostMatchControlsOf().preferAgainOnResults) nav.Prefer("again");
        }
        // The set's end as the room first shows it: the pair still together there
        // stayed (PostMatchPrompt::pairStayed); apart, the set's rotation moved them.
        if (!p.setSeen && t.lastSet.generation == p.generation) { p.setSeen = true; p.pairStayed = mine >= 0 && othersSeated; }
        // The pair's question answered Rematch by both: the room asks no more,
        // and the player's Rematch is their Ready for the next set.
        if (p.pairRematch && !t.deciding && mine >= 0 && othersSeated) {
            p.pairRematch = false;
            if (!Readied(t, mine, p.generation)) p.answered |= p.chose = SendReady(v, true, submit);
        }
        // The press counts until the room shows it: the runtime holds it while
        // the WIN plays out and resends it after. A Ready the room takes back
        // later can be pressed again.
        p.readied = mine >= 0 && (p.chose || Readied(t, mine, p.generation));
        if (p.chose && Readied(t, mine, p.generation)) p.chose = false;
        // A Rematch the runtime refused (it says why) is offered again while
        // the next game has not begun, with the start it promised taken back.
        if (v.readyFailureSequence != p.failures) {
            p.failures = v.readyFailureSequence;
            if (t.matchGeneration == p.generation) p.chose = p.starting = p.readied = false;
        }
        if (p.left) {
            if (!Fighting(v.session.match) || v.atMainMenu) ClosePostMatch(v, p.after, open);
            return;
        }
        const bool ready = mine >= 0 && (p.chose || p.pairRematch || Readied(t, mine, p.generation) || v.readyPress != netplay::ReadyPress::None);
        // Every fighter chose Rematch: the room starts the next game at once,
        // and the prompt covers the room and the game's main menu until the
        // game loads. The snapshot can bring the others' Readies and the new
        // game together. Over the WIN the others' choices arrive with their
        // inputs, and the battle restarts in place.
        const bool othersChose = othersSeated && std::all_of(p.others.begin(), p.others.end(), [&](const PostMatchOther& o) {
            const int theirs = seatOf(o);
            return Readied(t, theirs, p.generation) || t.matchGeneration != p.generation || (v.rematchChoices >> theirs & 1);
        });
        if (!p.starting && ready && othersChose) { p.starting = true; p.until = now + StartGraceSeconds; }
        const bool theyDeclined = std::any_of(p.others.begin(), p.others.end(), [](const PostMatchOther& o) { return o.declined; });
        if (p.starting ? (v.session.match == MatchState::Playing && t.matchGeneration != p.generation) || now >= p.until :
            t.matchGeneration != p.generation) ClosePostMatch(v, AfterPostMatch::None, open);
        // Having chosen, with the opponent's decline in: the battle goes back
        // to the room, where this Rematch stands as the player's Ready. The
        // prompt says so until the game is over, as for no answer.
        else if (!p.starting && ready && theyDeclined) {
            if ((!Fighting(v.session.match) && v.atMainMenu) || now >= p.until + StartGraceSeconds) ClosePostMatch(v, AfterPostMatch::None, open);
        }
        // Having chosen, wait for the others' answers: their own timers, and the
        // WIN they still play out, end later than this one.
        else if (!p.starting && ready && othersSeated) { if (now >= p.until + StartGraceSeconds) ClosePostMatch(v, AfterPostMatch::None, open); }
        // A WIN cut short ends the game before the timer: no answer by then is no answer.
        else if (!p.starting && (now >= p.until || ready || (gameOver && !p.onResults)))
            ClosePostMatch(v, ready || p.answered || room::KeepsSeatAfterGame(snapshot, t, p.generation, p.result, snapshot.localMember) ? AfterPostMatch::None : AfterPostMatch::LeaveSeat, open);
    }
    // What the prompt left to do waits for the game's end, in the room.
    if (!open || postMatch_ || afterPostMatch_ == AfterPostMatch::None || Fighting(v.session.match) || !v.atMainMenu) return;
    if (afterPostMatch_ == AfterPostMatch::FighterSelect) {
        nav.Home(); nav.Push("room"); nav.Push("selection"); selectionFresh_ = true; selectionOpenOn_ = RoomSelectionStart(v.room);
        afterPostMatch_ = AfterPostMatch::None;
        return;
    }
    const auto exit = ExitFromPlace(v);
    // Not seated any more (the set's rotation took the seat): nothing to leave.
    if (exit.table < 0 || !exit.seat) { afterPostMatch_ = AfterPostMatch::None; return; }
    // The room is still taking the game's result.
    if (!exit.allowed || exit.unready || !room_controls::RoomTakesNow(v, room::ActionKind::Unqueue, exit.table)) return;
    LeavePlace(v, submit);
    afterPostMatch_ = AfterPostMatch::None;
}

void ApplicationShell::ClosePostMatch(const ShellView& v, AfterPostMatch after, bool* open) {
    postMatch_.reset(); afterPostMatch_ = after;
    if (menu_.navigation.Screen() == "post-match") menu_.navigation.Return();
    // Over the WIN screen Ember steps aside; it comes back with the room once the game is over.
    if (open && netplay::Fighting(v.session.match)) *open = false;
}

PostMatchModel ApplicationShell::BuildPostMatch(const ShellView& v) const {
    PostMatchModel model;
    if (!postMatch_ || postMatch_->table < 0 || postMatch_->table >= static_cast<int>(v.room.tables.size())) return model;
    const auto& p = *postMatch_;
    const auto& t = v.room.tables[p.table];
    const int mine = room::SeatOfMember(t, v.room.localMember);
    const auto standing = room::StandingAfter(v.room, t, p.generation, p.result);
    const bool midSet = t.rules.format != room::SetFormat::Unlimited && !standing.over;
    const bool othersSeated = OthersSeated(t, p.others);
    // An Arcade or King of the hill room after a set: the pair decides when
    // nobody waited alone but others sit at the cabinets; a King loser arrives
    // already asking for a new opponent. Once one of them has left the table
    // for their cabinet the room has paired someone new, so there is nothing
    // to choose (an opponent gone from the cabinets has left, as in a Classic
    // room). A pair still seated together (nobody else to play, or the result
    // still on its way, as in an Unlimited game that may go on in place) has
    // the ordinary Rematch, as a Classic pair does. Cabinets seat no table of
    // pairs (only a private Classic room has them, room::PairsOfferedFor), so
    // the others here are the opponent alone.
    const bool cabinets = room::RulesOf(v.room).cabinets && !midSet;
    const bool deciding = cabinets && t.deciding && mine >= 0 && othersSeated;
    // Rematch and New opponent, and Y, follow the pair's answers as the
    // cabinet and the room's bar offer them (DescribeArcadeChoice).
    const auto answer = deciding ? room_controls::DescribeArcadeChoice(v, static_cast<std::size_t>(p.table), mine) : room_controls::ArcadeChoice{};
    const bool newOpponentOpen = answer.newOpponentOpen && !p.left;
    const bool othersMoved = std::any_of(p.others.begin(), p.others.end(), [&](const PostMatchOther& o) {
        return !room::SeatedAt(t, o.member) && room::CabinetOf(v.room, o.member) >= 0;
    });
    const bool rotates = cabinets && !deciding && (mine < 0 || othersMoved);
    // Chosen is a commitment to play on: Rematch, a Ready, or this PC's
    // press. Asking for a new opponent is an answer that Rematch can still
    // take back (RoomAuthority::ApplyRematch), so it is not.
    const bool readied = p.starting || (mine >= 0 && (p.chose || Readied(t, mine, p.generation) || v.readyPress != netplay::ReadyPress::None));
    const bool chosen = readied || p.left || (mine >= 0 && deciding && t.rematch[mine]);
    // Over the WIN a Ready already given plays the next game whatever else is
    // pressed: Back to room and Character select take nothing back there, so
    // they are not offered and do not replace the answer shown. Once the game
    // is over they close the prompt as ever.
    const bool committed = readied && netplay::Fighting(v.session.match);
    const bool askedNew = deciding && t.wantsNew[mine];
    const auto state = [&](bool answered, bool seated, int seat) {
        return std::string(loc::T(!seated ? "postmatch.state.left" : !answered ? "postmatch.state.choosing" :
            deciding ? room_controls::ArcadeAnswerKey(t, seat) : "postmatch.state.ready"));
    };
    // Every other fighter's row: what they answered, wherever the room shows it
    // (TheirAnswer); a decline read from the battle's input ends the WIN at once.
    std::vector<PostMatchOtherRow> others;
    for (std::size_t i = 0; i < p.others.size(); ++i) {
        const auto& other = p.others[i];
        PostMatchOtherRow row;
        row.probe = i == 0 ? std::string("pm-opponent") : "pm-other-" + std::to_string(i + 1);
        row.member = room::FindMember(v.room, other.member);
        row.seat = room::SeatOfMember(t, other.member);
        row.askedNew = deciding && row.seat >= 0 && t.wantsNew[row.seat];
        const auto said = TheirAnswer(t, row.seat, deciding, row.member, other, p);
        row.chose = said == room::PostMatchWord::Rematch;
        row.declined = other.declined && !p.starting;
        row.word = row.seat >= 0 && !row.chose && !row.askedNew && said != room::PostMatchWord::None ?
            std::string(loc::T(said == room::PostMatchWord::FighterSelect ? "postmatch.character_select" : "postmatch.back")) :
            state(row.chose || row.askedNew, row.seat >= 0, row.seat);
        others.push_back(std::move(row));
    }
    // Add friend, at the opponent's right edge (PostMatchFriend.hxx): a 1v1's alone, so the box and View ask one player.
    if (others.size() == 1)
        others.front().addFriend = post_match_friend::StateOf(post_match_friend::InputsOf(v, others.front().member, p.friendAsked && v.friends.refusals == p.friendRefusals));
    const bool theyChose = std::all_of(others.begin(), others.end(), [](const PostMatchOtherRow& o) { return o.chose; });
    const bool theyDeclined = std::any_of(others.begin(), others.end(), [](const PostMatchOtherRow& o) { return o.declined; });
    const auto* local = room::FindMember(v.room, v.room.localMember);
    // The one the title names: whoever has left, else whoever is still choosing (a 1v1's opponent either way).
    const auto named = std::find_if(others.begin(), others.end(), [&](const PostMatchOtherRow& o) { return othersSeated ? !o.chose : o.seat < 0; });
    const auto* namedMember = named != others.end() ? named->member : others.empty() ? nullptr : others.front().member;
    const std::string name = namedMember ? namedMember->name : loc::T("room.player");
    // Rematch needs every fighter still seated, and after a set nobody waiting for the seat.
    const char* refusal = p.starting ? nullptr : mine < 0 ? "postmatch.not_seated" : !othersSeated ? nullptr : !midSet && !t.queue.empty() ? "postmatch.queue_waiting" : nullptr;
    const bool again = p.starting || (mine >= 0 && othersSeated && !refusal);
    const char* leftAs = p.after == AfterPostMatch::FighterSelect ? "postmatch.character_select" : "postmatch.back";
    std::string title = p.left ? std::string(loc::T(leftAs)) : theyDeclined ? std::string(loc::T("postmatch.back")) :
        askedNew ? std::string(loc::T("room.new_opponent_chosen")) :
        chosen && theyChose ? loc::T("postmatch.starting") : !othersSeated ? loc::Tf("postmatch.opponent_left", name) :
        chosen ? loc::Tf("postmatch.waiting_for", name) : theyChose ? loc::Tf(midSet ? "postmatch.wants_next" : "postmatch.wants_rematch", name) :
        std::string(loc::T("postmatch.choose"));
    if (rotates && !p.left) {
        const auto place = room::PlaceOf(v.room, v.room.localMember);
        const auto* next = place.table >= 0 ? room::SeatOpponent(v.room, static_cast<std::uint8_t>(place.table), v.room.localMember) : nullptr;
        if (next) NoteUserText(next->name);
        title = next ? loc::Tf("postmatch.king.next", next->name) : std::string(loc::T("postmatch.king.waiting"));
    }
    // This PC's row: its choice, Back to room or Character select once made.
    std::string mineWord = p.left ? std::string(loc::T(leftAs)) : state(chosen || askedNew, mine >= 0, mine);
    // Once the room has the set's result and the pair is apart, each fighter's
    // chip says where they are now: playing someone (vs NAME), alone at a table
    // (waits) or off the cabinets (left). The set's rotation parted them only
    // when they were apart as the room first showed the set; a pair that stayed
    // to decide was parted by a New opponent, whoever won, so only a rotation's
    // winner still at this table stays on, and only a rotation says why below.
    const bool apart = rotates && t.lastSet.generation == p.generation;
    const bool rotated = apart && !p.pairStayed;
    if (apart) {
        const auto whereNow = [&](room::MemberId m) {
            if (rotated && m == t.lastSet.Winner() && room::SeatedAt(t, m)) return std::string(loc::T("postmatch.king.stays"));
            if (room::CabinetOf(v.room, m) < 0) return std::string(loc::T("postmatch.state.left"));
            const auto place = room::PlaceOf(v.room, m);
            const auto* other = place.kind == room::Place::Kind::Seat && place.table >= 0 ?
                room::SeatOpponent(v.room, static_cast<std::uint8_t>(place.table), m) : nullptr;
            if (!other) return std::string(loc::T("postmatch.king.waits"));
            NoteUserText(other->name);
            return loc::Tf("room.arcade_vs", other->name);
        };
        if (!p.left) mineWord = whereNow(v.room.localMember);
        for (std::size_t i = 0; i < others.size(); ++i) others[i].word = whereNow(p.others[i].member);
    }
    // The buttons are the prompt's only rows: the answers there are now. A
    // deciding pair's Rematch and New opponent are the room's own choice (the
    // cabinet's). Character select and Back to room are always rows, so a
    // device without the X or Y shortcut reaches every answer with the D-pad.
    std::vector<MenuEntry> rows;
    if (deciding) {
        rows.push_back(Row("rematch", loc::T("room.rematch"), answer.rematchDetail, answer.rematchOpen && !chosen));
        rows.push_back(Row("new-opponent", loc::T("room.new_opponent"), answer.newOpponentDetail, newOpponentOpen));
    } else if (!rotates)
        rows.push_back(Row("again", loc::T(midSet ? "postmatch.next_game" : "postmatch.rematch"),
            again ? std::string(loc::T(others.size() == 1 ? "postmatch.again.detail" : "postmatch.again.detail_all")) : refusal ? std::string(loc::T(refusal)) : loc::Tf("postmatch.opponent_left", name),
            again && !chosen));
    // After a rotation nothing is left to choose, so each button first says
    // what the room did: the winner plays whoever sits down next, the loser
    // the next player free.
    std::string rotation;
    if (rotated && !p.left)
        rotation = std::string(t.lastSet.Winner() == v.room.localMember ? loc::T("postmatch.rotate.winner") : loc::Tf("postmatch.rotate.loser", name)) + "\n";
    // A winner who keeps the fighter (Rules::winnerKeepsFighter) is told so here,
    // not only once the fighter select refuses another fighter.
    const bool keeps = KeeperKnown(t, p.generation) && room::KeepsFighter(v.room, v.room.localMember);
    rows.push_back(Row("fighter", loc::T("postmatch.character_select"),
        rotation + loc::T(keeps ? "selection.winner_keeps_fighter" : "postmatch.character_select.detail"), !p.left && !committed && !p.leaveGuarded));
    rows.push_back(Row("back", loc::T("postmatch.back"), rotation + loc::T(room::KeepsSeatAfterGame(v.room, t, p.generation, p.result, v.room.localMember) ? "postmatch.back.keep_seat" : "room.leave_seat.keep"), !p.left && !committed && !p.leaveGuarded));
    // A live Add friend box is a row of its own (PostMatchFriend.hxx).
    for (const auto& o : others)
        if (auto row = post_match_friend::RowOf(o.addFriend, o.member ? o.member->name : name)) rows.push_back(std::move(*row));
    // The Ultra is the one row after the buttons, so Left and Right step it
    // (a footer row, MenuGridCells) and the bar's own walk stays as it was.
    // It shows while it can change, and once Rematch has set it; where it
    // cannot change here (no seat, the runtime offers no prompt's WIN) or the
    // player went back to the room, which offers it, there is no row.
    const bool ultraOpen = v.canChangeUltra && mine >= 0 && !chosen && !p.left;
    if (v.ultraSteps && (ultraOpen || (chosen && !p.left))) {
        rows.push_back(Value("ultra", loc::T("selection.ultra_combo"), v.ultraName, loc::T(ultraOpen ? "postmatch.ultra.detail" : "postmatch.ultra.set"), ultraOpen));
        rows.back().wide = true;
    }
    model.open = true;
    model.mine = mine;
    model.chosen = chosen; model.committed = committed; model.theyChose = theyChose; model.theyDeclined = theyDeclined; model.again = again;
    model.ultraOpen = ultraOpen; model.newOpponentOpen = newOpponentOpen;
    model.local = local; model.others = std::move(others);
    model.title = std::move(title); model.mineWord = std::move(mineWord);
    // The set's score counts the game just played, whether the room has it yet or not. A set that never ends has no
    // score to show, and its pair plays on until someone leaves: the eyebrow names who is in the room with no seat or
    // queue place, so the table sees that someone came to play (Discord 2026-12-10). An Unlimited set that ends anyway
    // (an Arcade or King room, room::SetGoal) rotates by itself, so it names nobody.
    model.eyebrow = room::SetNeverEnds(v.room, t) ? UnplacedText(room::UnplacedMembers(v.room)) :
        t.rules.format == room::SetFormat::Unlimited ? std::string() : SetLengthText(t.rules.format) + " \xC2\xB7 " + SetScoreText(standing.score);
    model.rows = std::move(rows);
    model.buttons = MenuGridCells(model.rows);
    return model;
}

PostMatchPanel PostMatchPanelFor(const PostMatchModel& model) {
    const float s = Scale();
    const auto* vp = ImGui::GetMainViewport();
    PostMatchPanel panel;
    // In whole pixels, as the window takes its size.
    panel.size.x = std::floor((std::min)(vp->Size.x - 32 * s, 720 * s));
    const float cap = std::floor(vp->Size.y - 32 * s);
    if (!model.open) { panel.size.y = (std::min)(cap, std::ceil(420 * s)); return panel; }
    // The body is the panel's width less the menu's side margins, and the menu
    // keeps its own frame around it (GameMenu::ChromeHeight).
    panel.body = LayOutPostMatch(model.rows, model.buttons, model.Players(), std::floor(panel.size.x - 2 * v2::SideMargin(panel.size.x, s)));
    const float tall = std::ceil(GameMenu::ChromeHeight(panel.size.x, !model.eyebrow.empty()) + panel.body.height);
    panel.fits = tall <= cap;
    panel.size.y = (std::min)(tall, cap);
    return panel;
}

// Add friend (View, or A on its box): the same request a room member's popout sends, through the friends panel, so it is gated,
// logged and answered in words as that one is. The answer to the rematch, the countdown and the focus stay as they were; the
// box turns to Request sent at once, and a refusal brings the button back (BuildPostMatch reads both from the prompt).
void ApplicationShell::AddPostMatchFriend(const ShellView& v, const PostMatchModel& model, const Submit& submit) {
    const auto* asked = model.FriendToAsk();
    if (!postMatch_ || !asked || !asked->member) return;
    const auto* opponent = asked->member;
    const bool accepts = asked->addFriend.kind == post_match_friend::State::Kind::Accept;
    if (!friends_.RequestMember(v, opponent->card.ToString(), opponent->name, accepts, submit)) return;
    postMatch_->friendAsked = true; postMatch_->friendRefusals = v.friends.refusals;
    // The button's row goes with its state: a focus left on it would land on whatever follows, so it goes back to the first button.
    if (menu_.navigation.Focus() == post_match_friend::RowId) menu_.navigation.Focus(model.rows.front().id, model.rows);
}

void ApplicationShell::DrawPostMatch(const ShellView& v, const PostMatchFrame& frame, double now, const Submit& submit, bool* open) {
    const auto& model = frame.model;
    if (!model.open || !postMatch_) { menu_.navigation.Return(); return; }
    const auto p = *postMatch_;
    const int seconds = static_cast<int>(std::ceil((std::max)(0.0, p.until - now)));
    // The hints name the presses that answer (ConfirmOnly lets none of the direct ones through without direct answers).
    const bool direct = PostMatchControlsOf().directAnswers;
    std::vector<std::pair<unsigned, std::string>> shortcuts;
    if (direct && !model.committed) shortcuts.push_back({MenuInput::Fighter, loc::T("postmatch.character_select")});
    if (direct && model.newOpponentOpen) shortcuts.push_back({MenuInput::Options, loc::T("room.new_opponent")});
    if (const auto* asked = model.FriendToAsk()) shortcuts.push_back({MenuInput::Chat, loc::T(post_match_friend::LabelOf(asked->addFriend.kind))});
    menu_.shortcutHints = ShortcutHints(shortcuts);
    menu_.backHint = direct ? std::string(loc::T("postmatch.back")) : std::string(); menu_.exitName.clear(); menu_.ownsBack = true;
    // The fighters with their answers beside the countdown ring, the focused
    // button's words, and the buttons in a row, over the dimmed WIN screen. B
    // is the Back to room button (or, without direct answers, nothing), so the
    // header has no Back.
    GameMenu::Body board;
    menu_.backInert = true; menu_.headerChips.clear();
    menu_.eyebrow = model.eyebrow;
    const auto* vp = ImGui::GetMainViewport();
    // Behind the prompt, a veil the WIN screen shows through, or the shell's
    // own ground (ShellTheme::promptOnGround).
    const int veil = ember::ProductTheme().promptOnGround ? static_cast<int>(WindowGroundAlpha * 255 + .5f) : 140;
    ImGui::GetBackgroundDrawList()->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), palette::InkAt(veil));
    // The panel was sized for this content before it began (Draw). Where it
    // all fits, the body's content height is known before the body is drawn,
    // so its scroll is right from the prompt's first frame (GameMenu::bodyContent).
    menu_.bodyContent = frame.panel.fits ? frame.panel.body.height : 0;
    board = [&](const std::vector<MenuEntry>& entries, MenuNavigation& nav, MenuAction& action, float, const MenuVisualFeedback& feedback) {
        const float s = Scale(), rowHeight = 52 * s, playerHeight = post_match_rows::RowHeight * s;
        const auto& c = v2::Colors(); auto* d = ImGui::GetWindowDrawList();
        const ImVec2 at = ImGui::GetCursorScreenPos(); const float width = ImGui::GetContentRegionAvail().x;
        // The countdown beside the two rows: a ring that empties over the ten
        // seconds, red for the last three.
        const float ring = 64 * s;
        const ImVec2 centre(at.x + width - ring * .5f, at.y + playerHeight + 4 * s);
        d->AddCircle(centre, 26 * s, c.button, 48, 5 * s);
        if (!p.starting && !p.left && !model.theyDeclined && seconds > 0) {
            const float left = static_cast<float>((std::min)(1.0, (std::max)(0.0, (p.until - now) / PostMatchSeconds)));
            d->PathArcTo(centre, 26 * s, -1.5707963f, -1.5707963f + 6.2831853f * left, 48);
            d->PathStroke(seconds <= 3 ? c.danger : c.accent, 0, 5 * s);
            const std::string number = std::to_string(seconds);
            const ImVec2 size = HeadingFont()->CalcTextSizeA(24 * s, FLT_MAX, 0, number.c_str());
            d->AddText(HeadingFont(), 24 * s, ImVec2(centre.x - size.x * .5f, centre.y - size.y * .5f), c.text, number.c_str());
        }
        // The fighters' answers are pictures of the state, not rows: the title says them too.
        // A 1v1 opponent's row ends in the Add friend box (PostMatchRows.hxx); a live one is pressed below, with the buttons.
        std::vector<post_match_rows::Player> players = {{"pm-you", model.local, model.chosen, model.mine >= 0, p.left, model.mineWord}};
        for (const auto& o : model.others) players.push_back({o.probe.c_str(), o.member, o.chose, o.seat >= 0, o.declined, o.word, o.addFriend});
        float y = at.y;
        std::optional<v2::Box> addFriend;
        for (const auto& player : players) {
            const v2::Box r{ImVec2(at.x, y), ImVec2(at.x + width - ring - 16 * s, y + playerHeight)};
            if (const auto live = post_match_rows::DrawPlayer(v, d, r, player)) addFriend = live;
            y += playerHeight + 8 * s;
        }
        // The Ultra for the next game, under the players' answers.
        for (std::size_t i = model.buttons; i < entries.size(); ++i)
            if (entries[i].id != post_match_friend::RowId)
                y = menu_.DrawBoardRow(entries, entries[i], ImVec2(at.x, y), width, action, {{}, feedback.Enabled(entries[i]), false, true, true}).box.max.y + 8 * s;
        // What the focused button does, in the room the longest one takes, so
        // the buttons stay put while the focus moves. The panel laid the body
        // out at its whole width; a capped panel's scroll bar takes some of
        // that, and the body is laid out again for what is left.
        const PostMatchBody body = std::floor(width) == frame.panel.body.width ? frame.panel.body : LayOutPostMatch(entries, model.buttons, model.Players(), width);
        const auto focused = std::find_if(entries.begin(), entries.end(), [&](const MenuEntry& e) { return e.id == nav.Focus(); });
        if (focused != entries.end()) v2::Paragraph(d, ImVec2(at.x, y + 8 * s), width, focused->detail, 17 * s, c.muted);
        y += body.words + 24 * s;
        // The buttons in a bar, each with the glyph of its own press, set apart from
        // the players' rows: on one line where every label fits beside its glyph, else
        // on as few as let them (v2::BarLines), as the room's action bar does.
        const float glyph = 26 * s, font = 17 * s, gap = 12 * s, barHeight = body.barHeight;
        const auto places = v2::BarPlaces({ImVec2(at.x, y), ImVec2(at.x + width, y + barHeight)}, body.needs, gap, body.lines, rowHeight);
        // On a screen too short for the whole panel (its height is capped by
        // the screen's, in Draw) a wrapped bar can reach below it, so the focused button scrolls
        // into view when the focus moves, the button moves in the panel's content
        // (the bar or the words over it took another line) or the panel changes
        // size; a scroll of the player's own stays put between.
        PostMatchBarView shown;
        shown.focus = nav.Focus();
        const ImVec2 panel = ImGui::GetWindowSize();
        shown.panelWidth = std::round(panel.x); shown.panelHeight = std::round(panel.y);
        for (std::size_t i = 0; i < model.buttons; ++i) {
            if (entries[i].id != shown.focus) continue;
            // In whole pixels, so the player's own scroll never reads as a move.
            const float top = ImGui::GetWindowPos().y - ImGui::GetScrollY();
            shown.top = std::round(places[i].min.y - top); shown.bottom = std::round(places[i].max.y - top);
        }
        const bool reveal = !(shown == postMatchBarShown_);
        postMatchBarShown_ = shown;
        // A button, a bar's or the opponent's Add friend: its glyph and word in the box, pressed through PressEntry.
        const auto button = [&](const MenuEntry& e, const v2::Box& b) {
            ReportMenuCard(e.id.c_str(), b.min, b.max);
            const bool hovered = PressEntry(nav, entries, e, b, action, reveal).hovered, enabled = feedback.Enabled(e);
            v2::Button(d, b, "", v2::ButtonKind::Secondary, e.id == nav.Focus(), hovered, enabled);
            const char* press = ButtonGlyph(e.id);
            const float mark = press ? glyph + 10 * s : 0, room = b.W() - mark - 24 * s;
            const float text = (std::min)(room, ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0, e.label.c_str()).x);
            const float x = b.min.x + (b.W() - mark - text) * .5f;
            if (press) DrawPromptGlyph(d, press, ImVec2(x, b.min.y + (b.H() - glyph) * .5f), glyph, MenuArt(), s);
            v2::Text(d, ImVec2(x + mark, b.min.y + (b.H() - font) * .5f), room, e.label, font, enabled ? c.text : c.muted);
        };
        for (std::size_t i = 0; i < model.buttons; ++i) button(entries[i], places[i]);
        if (addFriend)
            for (const auto& e : entries)
                if (e.id == post_match_friend::RowId) button(e, *addFriend);
        // The focus frame reaches 4 px past a button: the scroll keeps room for it under the last line.
        ImGui::SetCursorScreenPos(ImVec2(at.x, y + barHeight)); ImGui::Dummy(ImVec2(width, 6 * s));
    };
    ReportMenuCardText("pm-title", model.title);
    ReportMenuCardText("pm-eyebrow", model.eyebrow);
    const auto a = ConfirmOnly(menu_.Draw(model.title.c_str(), model.rows, "", {}, static_cast<int>(model.buttons), {}, board, false, 70, Tone::Pending));
    menu_.ownsBack = false; menu_.eyebrow.clear(); menu_.bodyContent = 0;
    AnswerDialog(submit);
    // Over the WIN the choice stays shown until the game is over (UpdatePostMatch).
    const auto leave = [&](AfterPostMatch after) {
        // Still guarded (Branding::leaveGuardSeconds): a press from the WIN's scenes.
        if (p.left || model.committed || p.leaveGuarded) return;
        if (!netplay::Fighting(v.session.match)) { ClosePostMatch(v, after, open); return; }
        // Back or Character select takes back a pair's Rematch: the room's
        // answer may still end its question, but it readies nobody here.
        postMatch_->pairRematch = false;
        postMatch_->left = true; postMatch_->after = after;
    };
    // B and Y answer at once (with direct answers: ConfirmOnly).
    if (a.kind == MenuAction::Back) leave(AfterPostMatch::None);
    else if (a.kind == MenuAction::Shortcut && a.delta == MenuInput::Fighter) leave(AfterPostMatch::FighterSelect);
    // The room's Rematch or New opponent: the same answer as the cabinet's (RoomAction).
    else if (a.kind == MenuAction::Shortcut && a.delta == MenuInput::Options && model.newOpponentOpen) {
        postMatch_->pairRematch = false; RoomAction({MenuAction::Activate, "new-opponent"}, v, submit);
    }
    // View asks the opponent to be friends from anywhere in the prompt, as pressing the box does.
    else if (a.kind == MenuAction::Shortcut && a.delta == MenuInput::Chat) AddPostMatchFriend(v, model, submit);
    else if (a.kind == MenuAction::Activate) {
        if (a.id == "again" && model.again && !model.chosen) {
            selectedTable_ = p.table; postMatch_->answered |= postMatch_->chose = SendReady(v, true, submit);
        }
        else if (a.id == "rematch" || a.id == "new-opponent") { postMatch_->pairRematch = a.id == "rematch"; RoomAction(a, v, submit); }
        else if (a.id == "fighter") leave(AfterPostMatch::FighterSelect);
        else if (a.id == "back") leave(AfterPostMatch::None);
        else if (a.id == post_match_friend::RowId) AddPostMatchFriend(v, model, submit);
    }
    // The Ultra steps the pick the next game's Ready carries, as the room's rows do.
    else if (a.kind == MenuAction::Adjust && a.id == "ultra" && model.ultraOpen)
        StepPick({SelectionStep::Field::Ultra, a.delta}, submit);
}
} }
