#pragma once
#include <cstdint>
#include <mutex>
#include <optional>
#include "../common/BattlePause.hxx"
#include "../netplay/SessionController.hxx"
#include "../common/MenuInputCapture.hxx"

namespace sf4e { namespace ui {

inline bool PassiveOverlayShown(bool shellVisible, bool trainingControlsOpen, bool nativePaused) {
    return !shellVisible && !trainingControlsOpen && !nativePaused;
}

// A hint for the first seconds of a state (a watched game): due from when the
// state begins until `seconds` later, and again only once it has ended and
// begun anew. `now` in seconds, from a clock that never goes back and that
// survives the hint's owner (not ImGui's, which a DX9 reset restarts).
class TimedHint {
public:
    explicit TimedHint(double seconds) : seconds_(seconds) {}
    bool Due(bool active, double now) { return Left(active, now) > 0; }
    // The seconds it has left; 0 when it is not due.
    double Left(bool active, double now) {
        if (active && !active_) since_ = now;
        active_ = active;
        return active && now - since_ < seconds_ ? seconds_ - (now - since_) : 0;
    }
private:
    double seconds_, since_ = 0;
    bool active_ = false;
};

// A hidden pointer and where it was hidden: shown again once the mouse moves
// more than Slack render pixels from there (8: past a bumped desk, short of a
// deliberate move). A pointer first seen after the hiding is where the move is
// measured from. `at` is the mouse in render pixels, none while it is off the
// window.
class MovedPointer {
public:
    struct Point { float x = 0, y = 0; };
    static constexpr float Slack = 8.f;
    void Hide(std::optional<Point> at) { hidden_ = true; start_ = at; }
    // Whether it is still hidden this frame; call once a frame.
    bool Hidden(std::optional<Point> at) {
        if (hidden_ && at && !start_) start_ = at;
        else if (hidden_ && at && Squared(*at, *start_) > Slack * Slack) hidden_ = false;
        return hidden_;
    }
private:
    static float Squared(Point a, Point b) { return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y); }
    bool hidden_ = false;
    std::optional<Point> start_;
};

// The pointer hidden for a state (a fight): hidden when the
// state begins, shown again once the mouse moves (MovedPointer), and shown for
// the rest of that state and whenever it is not active, so menus and an
// unfocused window have it. One call a frame on the drawing thread.
class HiddenPointer {
public:
    using Point = MovedPointer::Point;
    // Whether the pointer is hidden this frame.
    bool Hidden(bool active, std::optional<Point> at) {
        if (active && !active_) latch_.Hide(at);
        active_ = active;
        return latch_.Hidden(at) && active;
    }
private:
    MovedPointer latch_;
    bool active_ = false;
};

// The pointer hidden while a pad is played: a fresh pad press hides it wherever
// Ember draws, and the mouse moving (MovedPointer) shows it until the next
// press, so a held or released button keeps it hidden. Keys do neither, since
// keyboard players still use the mouse. One call a frame on the drawing thread.
class PadPointer {
public:
    bool Hidden(bool pad, std::optional<MovedPointer::Point> at) {
        if (pad && !pad_) latch_.Hide(at);
        pad_ = pad;
        return latch_.Hidden(at);
    }
private:
    MovedPointer latch_;
    bool pad_ = false;
};

// The pointer over the game as every game's overlay keeps it, decided once a
// frame on the drawing thread (Win32Input.hxx's KeepOverlayPointer applies it):
// - a room game this PC fights, with the focus and nothing over it (no menu,
//   training controls or pause: PassiveOverlayShown), hides it as it starts
//   (HiddenPointer); a Practice match's table keeps it, for its F6 chip;
// - a pad press hides it anywhere else Ember draws (PadPointer); keys never do;
// - the mouse moving shows it again;
// - a game this PC only watches, with the focus and nothing over it, keeps it
//   shown and free, so it can leave for another monitor, and no press hides it.
// Elsewhere Ember owns it while it takes it (`taken`) or hides it: the game's
// own cursor handling would put the arrow back on every mouse move.
struct PointerFrame {
    // The room game on screen, as this PC is in it.
    enum class Game { None, Fought, Table, Watched } game = Game::None;
    bool focused = false;
    // Nothing of Ember's nor the game's pause is over the game (PassiveOverlayShown).
    bool passive = false;
    // A pad's button is held (RuntimeSnapshot::padHeld).
    bool padHeld = false;
    // Ember takes the pointer this frame: its menu or training controls with
    // the focus, or a part of its HUD under the pointer.
    bool taken = false;
};
// What becomes of the pointer this frame: left free and shown, owned by Ember
// (or given back to the game), and hidden.
struct PointerChoice { bool free = false, owned = false, hidden = false; };
class OverlayPointer {
public:
    PointerChoice Update(const PointerFrame& frame, std::optional<MovedPointer::Point> at) {
        using Game = PointerFrame::Game;
        const bool fight = frame.game != Game::None && frame.focused && frame.passive;
        const bool watched = fight && frame.game == Game::Watched;
        const bool fightHides = fight_.Hidden(fight && frame.game == Game::Fought, at);
        const bool padHides = pad_.Hidden(frame.focused && !watched && frame.padHeld, at);
        PointerChoice choice;
        choice.hidden = frame.focused && (fightHides || padHides);
        choice.free = watched;
        choice.owned = !watched && (frame.taken || choice.hidden);
        return choice;
    }
private:
    HiddenPointer fight_;
    PadPointer pad_;
};

// "F10 or Start" shows this long each time it applies again, such as when
// Ember's menu closes, and fades out over its last half second.
constexpr double ShortcutHintSeconds = 4, ShortcutHintFadeSeconds = .5;
inline float ShortcutHintAlpha(double secondsLeft) {
    return secondsLeft <= 0 ? 0.f : static_cast<float>(secondsLeft < ShortcutHintFadeSeconds ? secondsLeft / ShortcutHintFadeSeconds : 1);
}

// Presentation state survives device recreation. Only native menu states may
// capture input; rendering never changes session or simulation state.
class OverlayPresentation {
public:
    // context: where the game is (input::MenuContext). The menu is shown at
    // the main menu, over an export, over a Practice match this PC fights and
    // over a game it only watches.
    void Update(input::MenuContext context, netplay::MatchState match, bool offline, bool focused) {
        reopened_ = false;
        const bool atMenu = input::MenuShownIn(context);
        const bool fighting = input::FightKeepsMenuAway(netplay::Fighting(match), context);
        // The menu comes back after a game, once it can be shown. A game cut
        // short (its room closed, its connection or the helper was lost) has
        // no PostMatch and goes straight back to None: the menu comes back
        // all the same, so the player is not left at the game's own menu.
        if (match != previousMatch_) {
            if (match == netplay::MatchState::PostMatch) reopen_ = "a match ended";
            else if (match == netplay::MatchState::None && previousMatch_ != netplay::MatchState::PostMatch) reopen_ = "a game was cut short";
        }
        if (offline && !previousOffline_) { requested_ = false; why_ = "Play Offline"; }
        if (fighting) { requested_ = false; why_ = "a game is starting or running"; }
        // The native foreground query drops for a frame or two during menu
        // transitions. Hiding the shell on each drop re-armed every input gate
        // and strobed the room controls, so availability falls only after a
        // sustained absence. A fight or Play Offline still hides immediately,
        // and so does the end of a fight the menu is shown over (a Practice
        // match, a watched game), once it is no longer one.
        awayFrames_ = atMenu ? 0 : awayFrames_ + 1;
        const bool wasAvailable = available_;
        available_ = !fighting && (atMenu || (available_ && awayFrames_ < AwayFrames));
        if (available_ != wasAvailable && !fighting) why_ = available_ ? "the main menu is in front" : "the main menu is no longer in front";
        focused_ = focused;
        if (available_ && reopen_) { requested_ = true; why_ = reopen_; reopen_ = nullptr; reopened_ = true; }
        previousMatch_ = match;
        previousOffline_ = offline;
    }
    bool Reopened() const { return reopened_; }
    bool Available() const { return available_; }
    // Drawn while the game has lost focus (alt-tab), so the room stays on
    // screen, and the pad still drives it there (Open, Close); only the keys
    // and the mouse need focus, and the caller gates those.
    bool Visible() const { return available_ && requested_; }
    // F10's toggle: a key, so only with the focus. The words say why, for the
    // log; Why() is the latest of them.
    void Toggle(const char* why = "F10") { if (available_ && focused_) { requested_ = !requested_; why_ = why; } }
    void Open(const char* why = "opened") { if (available_) { requested_ = true; why_ = why; } }
    void Close(const char* why = "closed") { requested_ = false; why_ = why; }
    // The menu comes back once the main menu is in front again, as after a
    // game: the player left a room's Training for the room (F10, "Back to
    // room"), which goes through the game's main menu.
    void ReopenWhenBack(const char* why) { reopen_ = why; }
    const char* Why() const { return why_; }
    // Consecutive updates away from the main menu before the shell hides: ~0.5 s at 60 fps.
    static constexpr unsigned AwayFrames = 30;
private:
    bool requested_ = true, available_ = false, focused_ = true;
    unsigned awayFrames_ = 0;
    const char* why_ = "";
    bool reopened_ = false, previousOffline_ = false;
    // Why the menu comes back once it can be shown; null when it does not.
    const char* reopen_ = nullptr;
    netplay::MatchState previousMatch_ = netplay::MatchState::None;
};

// The game's pads and Ember's menu: one owner, under one lock, for what both
// threads touch. The menu holds the pads while it is shown or an open waits
// for a frame's answer, and only where the game thread last placed it.
//
// The game thread asks for opens (the pad's Start wants the shell, the native
// Network item its Play page, the native Training item Training select; opens
// before the next frame coalesce, and Training outranks Play, which outranks
// Controls) and says, first in each pad update, where the game is.
// The menu may hold the pads only where the presentation is available: never
// while a match is prepared or played (but for a Practice match this PC
// fights, whose fighter gives the game neutral input while the menu is
// open, and a game it only watches, which takes no input from it), nor after
// it until the game is back at the main menu or over an export, and
// elsewhere only for AwayFrames,
// which ride out the native menu's brief drops. So what the drawing thread
// last published never holds the pads once the menu has gone, even with no
// frame drawn to say it hid.
//
// The drawing thread takes the opens, then publishes the menu shown or not
// together with the opens it answered, in one step. An open therefore holds
// the pads from the moment it is asked until the frame that took it has
// shown the menu, with no moment between where a reader sees neither.
class MenuPads {
public:
    enum class Kind : int { None = 0, Controls = 1, Play = 2, Training = 3 };
    struct Taken { Kind kind = Kind::None; std::uint32_t through = 0; };
    // Game thread.
    void Request(Kind kind) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (kind > kind_) kind_ = kind;
        ++posted_;
    }
    void Place(input::MenuContext context, bool fighting) {
        std::lock_guard<std::mutex> lock(mutex_);
        const bool away = input::FightKeepsMenuAway(fighting, context);
        if (away) away_ = OverlayPresentation::AwayFrames;
        else if (input::MenuShownIn(context)) away_ = 0;
        else if (away_ < OverlayPresentation::AwayFrames) ++away_;
        startOpens_ = !away && input::ControllerOpensMenu(context);
    }
    // Start opens the menu where the game was last placed.
    bool StartOpens() const { std::lock_guard<std::mutex> lock(mutex_); return startOpens_; }
    // Drawing thread.
    Taken Take() {
        std::lock_guard<std::mutex> lock(mutex_);
        const Taken taken{kind_, posted_};
        kind_ = Kind::None;
        return taken;
    }
    // `anywhere`: what is shown is a window shown wherever the game is (Music
    // settings' own window), so it holds the pads away from the menu's places too.
    void Publish(bool shown, const Taken& taken, bool anywhere = false) {
        std::lock_guard<std::mutex> lock(mutex_);
        shown_ = shown; anywhere_ = shown && anywhere; answered_ = taken.through;
    }
    // The overlay is gone (a display reset): the opens waiting are dropped and
    // nothing is shown until a frame says so again.
    void Reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        kind_ = Kind::None; answered_ = posted_; shown_ = anywhere_ = false;
    }
    // Any thread: the menu holds the pads, and it takes them, which it also
    // does where Start opens it; they are then polled behind another window.
    bool Holds() const { std::lock_guard<std::mutex> lock(mutex_); return HoldsLocked(); }
    bool Takes() const { std::lock_guard<std::mutex> lock(mutex_); return HoldsLocked() || startOpens_; }
private:
    bool HoldsLocked() const { return anywhere_ || (away_ < OverlayPresentation::AwayFrames && (shown_ || posted_ != answered_)); }
    mutable std::mutex mutex_;
    Kind kind_ = Kind::None;
    std::uint32_t posted_ = 0, answered_ = 0;
    bool shown_ = false, anywhere_ = false, startOpens_ = false;
    // Updates away from where the menu can be shown. Until the first pad
    // update nothing reads the pads, and an open asked for then holds them as
    // at the main menu.
    unsigned away_ = 0;
};
} }
