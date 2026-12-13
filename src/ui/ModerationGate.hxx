#pragma once
#include "MenuNavigation.hxx"
#include "ModerationNotice.hxx"
#include "ShellAction.hxx"
#include "../netplay/Moderation.hxx"
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace sf4e { namespace ui {
struct ShellView;

// The door moderation keeps on public rooms (docs/design/MODERATION.md,
// "Client"). A create or ticket the bridge refused for the code of conduct or
// a moderator's case is held by the public rooms panel while the gate takes
// the player through the refusal: the conduct screen asks them to accept the
// code, and the case screen shows the case behind the refusal, read from their
// standing: a warning to acknowledge, or the ban, timeout or mute that keeps
// them out until it ends. Each screen is a page to read (Notice,
// ModerationNotice.hxx) over its actions (Rows). Once they accepted or
// acknowledged, Update says the held request goes again; a second refusal
// (another warning) starts over.
class ModerationGate {
public:
    using Submit = std::function<bool(ShellAction)>;
    static constexpr const char* ConductScreen = "public-conduct";
    static constexpr const char* CaseScreen = "public-case";
    static bool Owns(const std::string& screen) { return screen == ConductScreen || screen == CaseScreen; }
    // Whether a create or ticket refused with `failure` goes through the gate.
    static bool Handles(const std::string& failure);
    // A create or ticket to `bridge` was refused with `failure`, which Handles.
    void Refused(const std::string& failure, const std::string& bridge);
    // Every frame, on `screen`: sends the request waiting (its identity past
    // `lastRequest`, which it advances), takes its answer, and gives up on one
    // left unanswered, or on a screen the player left with Back. True when the
    // held request is to go again now.
    bool Update(const ShellView& view, const std::string& screen, const Submit& submit, double now, std::uint64_t& lastRequest);
    // The player is somewhere in the gate: on its screens or waiting for an answer.
    bool Active() const { return step_ != Step::Idle; }
    // The player is on one of its screens, as opposed to waiting for an answer or done.
    bool Showing() const { return step_ == Step::Conduct || step_ == Step::Case; }
    // The screen to open, once.
    bool TakeScreen(std::string& screen);
    // What went wrong, once.
    bool TakeSaid(std::string& text);
    // The screen's actions, the one its page asks for first: Accept and Not
    // now under the code of conduct, I understand under a warning, and Back.
    std::vector<MenuEntry> Rows(const std::string& screen, std::string& title) const;
    // What the screen's page says: the code of conduct, or the case shown.
    ModerationNotice Notice(const std::string& screen) const;
    static ModerationNotice ConductNotice();
    static ModerationNotice CaseNotice(const netplay::moderation::Case& shown);
    // True when the row was the gate's own. Accepting, acknowledging and
    // leaving each return from the gate's screen.
    bool Activate(const MenuAction& action, MenuNavigation& navigation);
    // What the wait says while a request is in flight; false when none is.
    bool Status(std::string& status) const;
    // Drops whatever the gate held: the shell was hidden or the player left public rooms.
    void Reset();
private:
    // Reading, Accepting and Acknowledging are requests; Conduct and Case wait on their screens.
    enum class Step { Idle, Reading, Conduct, Accepting, Case, Acknowledging };
    void Say(std::string text);
    Step step_ = Step::Idle;
    std::string bridge_, screen_, said_;
    // The case the case screen shows.
    netplay::moderation::Case case_;
    // The refusal waited on a warning, which the standing read shows before any other case.
    bool warning_ = false;
    // The request in flight: its identity (0 before it is sent) and when it went.
    std::uint64_t sent_ = 0;
    double sentAt_ = 0;
};
} }
