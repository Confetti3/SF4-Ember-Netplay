#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include "UiPreferencesStore.hxx"
#include "../launcher/update/InstallOffer.hxx"

namespace sf4e { namespace platform {

// When the game looks for an update on its own and whether it tells the player,
// in one place. Every answer reads the saved preferences, so the Settings row
// and a run of the game agree.
//
// A check runs at most once per launch, when the preference is on and the
// question was not put to rest within CheckCooldownSeconds. Two things rest it:
// a check that reached GitHub and had nothing to ask the player (no newer
// release, or only the one they skipped), and the player's Later. A check that
// failed leaves no time behind, and neither does one whose offer was never
// answered (the game closed first, or the player was in a room until then), so
// the next launch checks again whatever the cooldown. A found update is
// presented unless it is the version the player skipped; a newer release is a
// new question.
class UpdatePolicy {
public:
    static constexpr std::uint64_t CheckCooldownSeconds = 6 * 60 * 60;
    // Where the three saved fields live; the preferences file unless a test
    // supplies its own. The saved time is when the question was last put to rest.
    struct Store {
        std::function<UpdatePreferences()> load;
        std::function<bool(std::uint64_t time)> saveLastCheck;
        std::function<bool(const std::string& tag)> saveSkipped;
    };
    // Whether a launch check runs, or why not.
    enum class Due { Check, TurnedOff, Resting };
    // What a finished launch check came to. Failed: GitHub was not reached, or
    // its answer could not be used. NotNewer: this PC has the channel's newest
    // release. StepBack: the channel's release is older, which the launch
    // question never asks about. Unverifiable: a newer release whose package
    // has no digest, or whose tag cannot travel. Skipped: the release the
    // player skipped. Offer: the question, and the only kind with an `offer`.
    struct Finding {
        enum class Kind { Failed, NotNewer, StepBack, Unverifiable, Skipped, Offer };
        Kind kind;
        std::optional<launcher::InstallOffer> offer;
    };
    UpdatePolicy();
    explicit UpdatePolicy(Store store) : store_(std::move(store)) {}

    // At `now` (unix seconds). The clock going backwards reads as a cooldown
    // that has passed, never as one that never ends.
    Due DueAt(std::uint64_t now) const;
    // A launch check finished with `result`: what it came to, and the question
    // rested from `now` when there is nothing to ask the player.
    Finding Finish(launcher::UpdateChannel channel, const launcher::UpdateCheckResult& result, std::uint64_t now);
    // The player answered Later: the question rests from `now`.
    bool Later(std::uint64_t now);
    // The player chose to skip this release.
    bool Skip(const std::string& tag);

private:
    Store store_;
};

} }
