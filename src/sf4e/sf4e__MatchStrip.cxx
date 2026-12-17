#include "sf4e__MatchStrip.hxx"

#include "../common/GameCatalog.hxx"
#include "../common/Localization.hxx"
#include "../ui/MenuRows.hxx"

namespace sf4e {
namespace {
// "Game 2 · First to 3 · Rounds 2, 99 s · Gems: Casual": the game of the set while it runs, the set's length, the
// rounds and their time, and the game's own rule where it has one.
std::string TermsOf(const NetplayStatus::Terms& terms) {
    std::vector<std::string> parts;
    if (terms.game) parts.push_back(loc::Tf("match.game_n", static_cast<int>(terms.game)));
    parts.push_back(ui::SetLengthText(terms.format));
    parts.push_back(loc::Tf("room.rules_summary_no_edition", static_cast<int>(terms.roundCount), static_cast<int>(terms.roundTime)));
    if (const ember::GameRule* game = ember::Catalog().gameRule)
        parts.push_back(loc::Tf("room.v2.part_state", std::string(game->name), std::string(ui::GameRuleChoiceName(*game, terms.gameRule))));
    std::string line;
    for (const auto& part : parts) line += (line.empty() ? "" : " \xc2\xb7 ") + part;
    return line;
}
}

ui::MatchStripView MatchStripOf(const NetplayStatus& status, const netplay::PlayerPreferences& preferences) {
    ui::MatchStripView strip;
    const auto badge = [&](const MatchSide& seat) { return preferences.classEmblems ? seat.badge : SkillBadge(); };
    for (int side = 0; side < 2; ++side) {
        const MatchSide& lead = status.matchSeats[side];
        strip.names[side] = lead.name; strip.links[side] = lead.link; strip.badges[side] = badge(lead);
    }
    // A side with a partner (its own seat 2 or 3 in the HUD order NetplayStatus fills) is its fighters, lead first,
    // each with their own link. Co-op's second human is at 2 and the right side stays empty; 2v1 is 0+2 against solo 1.
    for (std::size_t side = 0; side < 2; ++side) {
        if (status.matchSeats[side + 2].name.empty()) continue;
        for (const std::size_t seat : {side, side + 2}) {
            const MatchSide& fighter = status.matchSeats[seat];
            const SeatLink& link = status.seatLinks[seat];
            strip.team[side].push_back({fighter.name, fighter.link, badge(fighter), link.pingMs, link.interrupted});
        }
    }
    if ((!strip.team[0].empty() || !strip.team[1].empty()) && status.terms) strip.terms = TermsOf(*status.terms);
    if (status.hasMatchScore) strip.score = ui::SetScoreText(status.matchScore);
    strip.rollbackFrames = status.rollbackFrames;
    strip.pingMs = status.pingMs; strip.appliedDelay = status.appliedDelay;
    strip.spectator = status.spectator; strip.behindFrames = status.spectatorBacklog; strip.ownDelays = status.ownDelays;
    strip.queuePosition = status.queuePosition; strip.queueLength = status.queueLength;
    strip.size = preferences.matchHudSize; strip.raised = preferences.matchHudRaised; strip.anchor = preferences.matchHudAnchor;
    strip.layout = preferences.matchHudLayout; strip.nameOffset = preferences.matchHudNameOffset; strip.spectators = status.spectators;
    strip.notice = status.lastError; strip.noticeSeverity = static_cast<int>(status.lastErrorSeverity);
    strip.connectionWarning = status.connectionWarning; strip.predictionStalled = status.predictionStalled;
    strip.disconnectCountdownMs = status.disconnectCountdownMs;
    return strip;
}
}
