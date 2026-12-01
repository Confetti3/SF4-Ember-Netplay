#pragma once

#include <optional>
#include <string>
#include "GameMenu.hxx"
#include "../launcher/update/InstallOffer.hxx"
#include "../platform/ApplicationServices.hxx"

namespace sf4e { namespace ui {

// The question the game asks when its launch check found an update: Version X
// is available, with Update now, Later and Skip this version. It owns which
// offer was asked about and whether the question is on screen; the policy that
// decided to offer it, and the answers' effects, live in ApplicationServices.
//
// It asks only where a player is free to answer: on Home with no room, match,
// editor or other dialog, and after the launch-time settings notice. An offer is
// asked once per run; Later asks again on a later launch (the policy's cooldown,
// which Later starts, and the saved skip decide whether that run offers it). A
// skip is not final until the service has saved it: a refused or unsaved skip
// puts the offer back.
class UpdatePrompt {
public:
    struct Place {
        bool home = false;            // the screen is Home
        bool free = false;            // no room, match, Training or pad setup
        bool uncovered = false;       // no editor, reader, confirmation, choice or dialog open
        bool settingsNoticeDone = false;
        bool Open() const { return home && free && uncovered && settingsNoticeDone; }
    };
    // Withdrawn: the question closed without the player answering it.
    enum class Answer { UpdateNow, Skip, Later, Withdrawn };

    // The offer to ask about now, or nothing.
    std::optional<launcher::InstallOffer> Due(const platform::ServiceSnapshot& services, const Place& place) const;
    // The dialog for `offer`, installed being the version on this PC.
    static NoticeDialog Dialog(const launcher::InstallOffer& offer, const std::string& installed);
    // The question went on screen, as the menu's notice `notice` (GameMenu::NoticeSerial).
    void Asked(const launcher::InstallOffer& offer, unsigned notice) { open_ = offer; notice_ = notice; }
    bool Open() const { return open_.has_value(); }
    // The question closed: the offer it was about. It is asked about again
    // unless the caller settles it (Settle) or sends a skip (Skipping).
    std::optional<launcher::InstallOffer> Close();
    // The offer was answered for this run and is not asked about again.
    void Settle(const launcher::InstallOffer& offer) { done_ = offer; }
    // A skip of `offer` was queued, when the service had counted `failuresSeen` failed skips.
    // The offer is held back until the service answers (Resolve).
    void Skipping(const launcher::InstallOffer& offer, unsigned failuresSeen) { skip_ = Sent{offer, failuresSeen}; }
    // Reads the service's answer to a queued skip: settled once the offer is gone,
    // or, when the skip failed, the offer is asked about again and the reason is returned.
    std::optional<std::string> Resolve(const platform::ServiceSnapshot& services);
    // What a closed notice's result means for the open question, `closed` being
    // the notice that closed. Update now and Skip are their buttons; Later and
    // Back are Later. A notice that took the question's place, or a close with
    // no result, is no answer (Withdrawn): the question is asked again when
    // Home is free, and nothing rests.
    Answer AnswerOf(NoticeResult result, unsigned closed) const;

private:
    struct Sent { launcher::InstallOffer offer; unsigned failuresSeen; };
    std::optional<launcher::InstallOffer> open_, done_;
    unsigned notice_ = 0;
    std::optional<Sent> skip_;
};

} }
