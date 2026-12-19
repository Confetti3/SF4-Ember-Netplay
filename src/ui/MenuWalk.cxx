#include "MenuWalk.hxx"
#include <cstring>
#include <iterator>

namespace sf4e { namespace ui {
namespace {
// Arrive waits for `screen`; Open selects `focus` and waits for `screen` (none:
// the game takes over, as Training does); Popup selects `focus` until a choice
// opens, then closes it; Back presses Back until `screen`; Confirm selects
// `focus`, answers Yes and waits for the screen to change.
enum class Kind { Arrive, Open, Popup, Back, Confirm };
// `path`: a later step needs it done (it moves the menu on), so a walk started
// past it still runs it; a detour leaves the menu where it found it.
struct Step { const char* name; const char* focus; const char* screen; Kind kind; int seconds; bool path; };
// A focus ending in '-' matches any row it starts (the first member: "member-").
const Step Steps[] = {
    {"home", nullptr, "home", Kind::Arrive, 20, true},
    {"settings", "settings", "tab-account", Kind::Open, 5, false},
    {"settings panel", "tab-interface/screen", "tab-interface/screen", Kind::Open, 5, false},
    {"value popup", "language", nullptr, Kind::Popup, 5, false},
    {"settings back", nullptr, "home", Kind::Back, 5, false},
    {"online", "online", "online", Kind::Open, 5, true},
    {"create", "create", "create", Kind::Open, 5, true},
    {"room", "host", "room", Kind::Open, 60, true},
    {"member popout", "member-", nullptr, Kind::Popup, 5, false},
    {"leave room", "leave", nullptr, Kind::Confirm, 30, true},
    {"back home", nullptr, "home", Kind::Back, 5, true},
    {"training", "training", nullptr, Kind::Open, 5, true},
};
// A press is held four frames, then nothing for eight, so the menu sees each once.
constexpr int Hold = 4, Rest = 8, Second = 60;
bool Matches(const std::string& id, const char* focus) {
    const std::size_t n = std::strlen(focus);
    return focus[n - 1] == '-' ? id.compare(0, n, focus) == 0 : id == focus;
}
}

bool MenuWalk::StartAt(const std::string& step) {
    for (std::size_t i = 0; i < std::size(Steps); ++i) {
        if (step != Steps[i].name) continue;
        start_ = i; step_ = 0;
        while (step_ < start_ && !Steps[step_].path) ++step_;
        return true;
    }
    return false;
}

unsigned MenuWalk::Press(unsigned button) { holding_ = button; hold_ = Hold; rest_ = Rest; return button; }

unsigned MenuWalk::Fail(const std::string& detail, const Say& say) {
    // A step on the way to the start fails as itself: the rerun did not get there.
    say(false, Steps[step_].name, detail);
    done_ = failed_ = true;
    return 0;
}

void MenuWalk::Next(const MenuNavigation& nav, const Say& say) {
    // Steps on the way to the start are not said: the run reports from where it began.
    if (step_ >= start_) say(true, Steps[step_].name, nav.Screen() + (nav.Focus().empty() ? "" : ", " + nav.Focus()));
    seeking_ = true; closing_ = false; frames_ = presses_ = 0; before_.clear(); trail_.clear(); skip_.clear(); stuck_ = 0; direction_ = MenuInput::Down;
    // Before the start only the steps later ones need run.
    do ++step_; while (step_ < start_ && !Steps[step_].path);
    done_ = step_ == std::size(Steps);
}

unsigned MenuWalk::Frame(const MenuNavigation& nav, const Say& say) {
    if (done_) return 0;
    ++frames_;
    if (hold_ > 0) { --hold_; return holding_; }
    if (rest_ > 0) { --rest_; return 0; }
    const Step& s = Steps[step_];
    using B = MenuInput;
    if (frames_ > (s.seconds + 30) * Second) return Fail("stuck on " + nav.Screen() + ", " + nav.Focus(), say);
    // Already there (a room joined while its row was being found): nothing to press.
    if (seeking_ && s.kind == Kind::Open && s.screen && nav.Screen() == s.screen) seeking_ = false;
    if (seeking_ && s.focus) {
        if (Matches(nav.Focus(), s.focus) && nav.Focus() != skip_) { seeking_ = false; frames_ = 0; from_ = nav.Screen(); return Press(B::Select); }
        if (++presses_ > 150) return Fail(std::string("no row ") + s.focus + " on " + nav.Screen() + " via" + trail_, say);
        // Down walks the column, then Up from where it stopped; then the next tab. A room's
        // board is not a column: Up and Down leave an area for its neighbour (the bar's Up is
        // the last table) and a card's Right does not reach Members, which RB steps to, as
        // a pad does. So on a board Right walks an area (the action bar to Leave room), then
        // Down, then RB goes on to the next area (Floor, Bar, Members, Chat, round).
        const std::string at = nav.Screen() + "/" + nav.Focus();
        const bool board = nav.Screen().compare(0, 4, "room") == 0;
        if (board) {
            // Stuck: the other of Right and Down (the bar runs sideways, the rest down), then RB.
            if (at != before_) { stuck_ = 0; if (before_.empty() || direction_ == B::NextTab) direction_ = B::Right; }
            else direction_ = ++stuck_ == 1 ? (direction_ == B::Right ? B::Down : B::Right) : B::NextTab;
        } else {
            if (at == before_) direction_ = direction_ == B::Down ? B::Up : direction_ == B::Up ? B::NextTab : B::Down;
            else if (direction_ != B::Up) direction_ = B::Down;
        }
        before_ = at;
        trail_ += " " + std::to_string(direction_) + ">" + nav.Focus();
        return Press(direction_);
    }
    seeking_ = false;
    const bool late = frames_ > s.seconds * Second;
    switch (s.kind) {
    case Kind::Arrive: case Kind::Open:
        if (!s.screen || nav.Screen() == s.screen) Next(nav, say);
        else if (late) return Fail("on " + nav.Screen() + ", not " + s.screen, say);
        return 0;
    case Kind::Back:
        if (nav.Screen() == s.screen) { Next(nav, say); return 0; }
        return late ? Fail("on " + nav.Screen() + ", not " + s.screen, say) : Press(B::Back);
    case Kind::Popup:
        if (closing_) { if (!nav.Asking()) Next(nav, say); return nav.Asking() ? Press(B::Back) : 0; }
        if (nav.Choosing()) { say(true, std::string(s.name) + " open", nav.DialogId()); closing_ = true; return Press(B::Back); }
        // Your own member row only informs: a row family ("member-") goes on to the next one.
        if (frames_ > Second && s.focus[std::strlen(s.focus) - 1] == '-') { skip_ = nav.Focus(); seeking_ = true; frames_ = presses_ = 0; before_.clear(); trail_.clear(); stuck_ = 0; return 0; }
        return late ? Fail("no choice opened on " + nav.Focus(), say) : 0;
    case Kind::Confirm:
        if (nav.Confirming()) return Press(nav.ConfirmSelected() ? B::Select : B::Right);
        if (nav.Screen() != from_) Next(nav, say);
        else if (late) return Fail("still on " + nav.Screen(), say);
        return 0;
    }
    return 0;
}
} }
