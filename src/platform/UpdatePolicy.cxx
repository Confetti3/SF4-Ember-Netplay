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
    const bool restOver = !saved.lastCheck || now < saved.lastCheck || now - saved.lastCheck >= CheckCooldownSeconds;
    return restOver ? Due::Check : Due::Resting;
}

UpdatePolicy::Finding UpdatePolicy::Finish(launcher::UpdateChannel channel, const launcher::UpdateCheckResult& result, std::uint64_t now) {
    using Kind = Finding::Kind;
    if (!result.ok) return {Kind::Failed, std::nullopt};
    auto offer = launcher::OfferFrom(channel, result);
    const Kind kind = !result.updateAvailable ? Kind::NotNewer : result.goesBack ? Kind::StepBack : !offer ? Kind::Unverifiable :
        offer->tag == store_.load().skipped ? Kind::Skipped : Kind::Offer;
    // An offer starts no cooldown: the player's answer does (Later), so one they never saw is found again next launch.
    if (kind == Kind::Offer) return {kind, std::move(offer)};
    store_.saveLastCheck(now);
    return {kind, std::nullopt};
}

bool UpdatePolicy::Later(std::uint64_t now) {
    return store_.saveLastCheck(now);
}

bool UpdatePolicy::Skip(const std::string& tag) {
    return store_.saveSkipped(tag);
}

} }
