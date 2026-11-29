#pragma once
// A page at moderation's door (docs/design/MODERATION.md, "Client"): what the
// code of conduct and the case behind a refusal say, as ModerationGate builds
// it, and the one function that draws it. The page is read, not walked: all of
// its words are on it at once, and only its actions are rows.
#include "MenuFeedback.hxx"
#include "MenuNavigation.hxx"
#include <optional>
#include <string>
#include <vector>

namespace sf4e { namespace ui {
struct ModerationNotice {
    // What the page is to the player, which colours the rule down its side:
    // something to read and go on from (the code of conduct, a mute), a
    // warning, or what keeps them out (a timeout, a ban).
    enum class Severity { Notice, Warning, Barred };
    // A heading over its text.
    struct Part { std::string heading, text; };
    // When a case ends: its label, the time or that none is set, and the note under a time.
    struct Fact { std::string label, value, note; };

    Severity severity = Severity::Notice;
    // The page's heading and the paragraph under it.
    std::string heading, lead;
    // The moderator's reason under its label, in their own words (player text); none on the code of conduct.
    std::optional<Part> reason;
    // The code of conduct's parts.
    std::vector<Part> parts;
    // None for a warning, which does not end, and for the code of conduct.
    std::optional<Fact> ends;
    // How to have a case looked at again; none on the code of conduct.
    std::optional<Part> appeal;
    // The row that is the page's one Ember button; empty on a page that only informs.
    std::string primary;

    // The page in reading order, for speech.
    std::vector<std::string> Words() const;
};

// Draws `notice` as its screen's body, `height` tall: the page in one centred
// column, all of it shown where it fits and scrolled by Up and Down (`held`,
// the menu's held buttons) and the wheel where it does not; and under it
// `rows`, the page's actions, as buttons on one line, the first at the right
// end.
void DrawModerationNotice(const ModerationNotice& notice, const std::vector<MenuEntry>& rows, MenuNavigation& navigation, MenuAction& action,
    float height, const MenuVisualFeedback& feedback, unsigned held);
} }
