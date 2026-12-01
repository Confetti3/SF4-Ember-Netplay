#include "UpdatePolicy.hxx"

namespace sf4e { namespace platform {

UpdatePolicy::UpdatePolicy() {
    store_.load = [] { return LoadUpdatePreferences(); };
    store_.saveLastCheck = [](std::uint64_t time) { std::string error; return SaveLastUpdateCheck(time, error); };
    store_.saveSkipped = [](const std::string& tag) { std::string error; return SaveSkippedUpdate(tag, error); };
}

UpdatePolicy::Due UpdatePolicy::DueAt(std::uint64_t now) const {
    const auto saved = store_.load();
    if (!saved.checkAtLaunch) return Due::TurnedOff;
    const bool rested = !saved.lastCheck || now < saved.lastCheck || now - saved.lastCheck >= CheckCooldownSeconds;
    return rested ? Due::Check : Due::Resting;
}

UpdatePolicy::Finding UpdatePolicy::Finish(launcher::UpdateChannel channel, const launcher::UpdateCheckResult& result, std::uint64_t now) {
    if (!result.ok) return {Finding::Kind::Failed, std::nullopt};
    // The launch question never asks to go back.
    auto offer = result.goesBack ? std::nullopt : launcher::OfferFrom(channel, result);
    const bool skipped = offer && offer->tag == store_.load().skipped;
    // An offer starts no cooldown: the player's answer does (Later), so one they never saw is found again next launch.
    if (offer && !skipped) return {Finding::Kind::Offer, std::move(offer)};
    store_.saveLastCheck(now);
    return {skipped ? Finding::Kind::Skipped : Finding::Kind::NothingToOffer, std::nullopt};
}

bool UpdatePolicy::Later(std::uint64_t now) {
    return store_.saveLastCheck(now);
}

bool UpdatePolicy::Skip(const std::string& tag) {
    return store_.saveSkipped(tag);
}

} }
