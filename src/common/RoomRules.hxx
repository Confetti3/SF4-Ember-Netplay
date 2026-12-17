#pragma once
#include "RoomLimits.hxx"
#include <cstddef>
#include <cstdint>

namespace sf4e { namespace room {
// A table's set length: Unlimited, or first to N for N from 1 to
// MaxSetLength. Lengths without a name here are first to that many games.
enum class SetFormat : std::uint8_t { Ft1 = 1, Ft2 = 2, Ft3 = 3, Ft4 = 4, Ft5 = 5, Ft10 = 10, Unlimited = 0 };
// The longest set: first to 10 (best of 19). The bridge has the same limit
// (ember_protocol matches::MAX_GAMES_TO_WIN); keep them equal.
constexpr int MaxSetLength = 10;
inline bool ValidGamesToWin(long long games) { return games >= 1 && games <= MaxSetLength; }
inline bool ValidSetFormat(long long format) { return format == static_cast<int>(SetFormat::Unlimited) || ValidGamesToWin(format); }
// Whose input delay a room's games are played at. Shared: both fighters play at
// the higher of their two Ready delays (MatchDelay). Own: each fighter plays at
// the delay they chose, and the other side's rollback absorbs the difference.
enum class DelayPolicy : std::uint8_t { Shared = 0, Own };
// A room's type (room::Snapshot::type), chosen when it is created and fixed
// for its life. Classic: tables with queues. Arcade: sixteen one-player
// cabinets, and whoever sits down plays the player who has waited longest.
// King of the hill: the same, and a set's winner stays for the next
// challenger. What each allows is room::RulesOf's (session/RoomQueries.hxx).
// The numbers are the wire's and the saved ones ("arcade", "room_type",
// RoomSummary.room_type, publicType); a type is added at the end.
enum class RoomType : std::uint8_t { Classic = 0, Arcade, King };
inline bool ValidRoomType(long long type) { return type >= 0 && type <= static_cast<int>(RoomType::King); }

// Who plays a room's games (docs/design/PAIR_TABLES.md): a rule of the whole
// room (room::Snapshot::teams), set by its host (SetTeams). Singles: one player
// a side, every room of SF4 and SFV. Pairs: two a side, each player one
// fighter of their side's team, at half as many tables (TableLimit); only in a
// game that plays them (GameCatalog::validPair) and only in a Classic room,
// private or public (PairsOffered). The number is the wire's ("teams", only for Pairs).
enum class Teams : std::uint8_t { Singles = 0, Pairs };
// How players share a team (Rules::pairPlay). On the wire, omitted is
// Scramble (also the only value for singles). In private Classic rooms a
// pair can also face a solo opponent or practise together against a dummy.
enum class PairPlay : std::uint8_t { Scramble = 0, Tag, DuoVsSolo, CoopTraining };
// Every choice of each, in the order the settings step through them.
constexpr Teams AllTeams[] = {Teams::Singles, Teams::Pairs};
constexpr PairPlay PairPlays[] = {PairPlay::Scramble, PairPlay::Tag, PairPlay::DuoVsSolo, PairPlay::CoopTraining};
constexpr bool PrivatePairPlay(PairPlay play) {
    return play == PairPlay::DuoVsSolo || play == PairPlay::CoopTraining;
}
// A table's seat facts in one place (C++14 constexpr): the active seat count,
// which side each seat plays, its teammate and the seat across, and the order
// a board walks its rows. Opponent is -1 for a solo seat and for Co-opTraining.
struct TableLayout {
    int seats;
    bool sameSide;
    bool scored;
    int side[4];
    int teammate[4];
    int opponent[4];
    int walk[4];
    constexpr int Seats() const { return seats; }
    constexpr int Side(int seat) const { return seat >= 0 && seat < seats ? side[seat] : -1; }
    constexpr int Teammate(int seat) const { return seat >= 0 && seat < seats ? teammate[seat] : -1; }
    constexpr int Opponent(int seat) const { return seat >= 0 && seat < seats ? opponent[seat] : -1; }
    constexpr bool SameSide() const { return sameSide; }
    constexpr bool Scored() const { return scored; }
    constexpr int Walk(int row) const { return row >= 0 && row < seats ? walk[row] : -1; }
    // One player a side (Singles), or the team rows of Pairs (Tag, Scramble,
    // DuoVsSolo, Co-op Training).
    constexpr bool IsSingles() const { return seats == 2 && !sameSide; }
    constexpr bool IsTeam() const { return !IsSingles(); }
    // A seat with no teammate: a Singles player or a DuoVsSolo solo.
    constexpr bool SoloSeat(int seat) const { return seat >= 0 && seat < seats && teammate[seat] < 0; }
    constexpr bool HasSoloSeat() const {
        for (int seat = 0; seat < seats; ++seat) if (SoloSeat(seat)) return true;
        return false;
    }
};
constexpr TableLayout LayoutOf(Teams teams, PairPlay play) {
    if (teams != Teams::Pairs)
        return TableLayout{2, false, true, {0, 1, -1, -1}, {-1, -1, -1, -1}, {1, 0, -1, -1}, {0, 1, -1, -1}};
    if (play == PairPlay::CoopTraining)
        return TableLayout{2, true, false, {0, 0, -1, -1}, {1, 0, -1, -1}, {-1, -1, -1, -1}, {0, 1, -1, -1}};
    if (play == PairPlay::DuoVsSolo)
        return TableLayout{3, false, true, {0, 1, 0, -1}, {2, -1, 0, -1}, {1, 0, 1, -1}, {0, 2, 1, -1}};
    return TableLayout{4, false, true, {0, 1, 0, 1}, {2, 3, 0, 1}, {1, 0, 3, 2}, {0, 2, 1, 3}};
}
constexpr int PlayersAt(Teams teams, PairPlay play) {
    return LayoutOf(teams, play).Seats();
}
// Whether `number` (the wire's and saved documents' number) names one of
// `choices`: the one range check every reader makes before it casts it.
// (C++14: the room model's targets build with it.)
template <class Choice, std::size_t N>
constexpr bool NumberedChoice(const Choice (&choices)[N], long long number) {
    for (std::size_t i = 0; i < N; ++i) if (static_cast<long long>(choices[i]) == number) return true;
    return false;
}
constexpr bool ValidTeams(long long number) { return NumberedChoice(AllTeams, number); }
constexpr bool ValidPairPlay(long long number) { return NumberedChoice(PairPlays, number); }
enum class RotationMode : std::uint8_t { WinnerStays = 0, LoserStays, BothRotate };
// Whether a Classic table's rotation keeps a set's winner (won) or loser
// seated after the set; the room moves the others to the back of the queue.
inline bool RotationKeeps(RotationMode mode, bool won) {
    return mode == RotationMode::WinnerStays ? won : mode == RotationMode::LoserStays && !won;
}
// The round times a table offers, shortest first. The longest, about 2.7
// hours, is also every game's in a Practice room (room::Snapshot::practice),
// whose games end only when the time runs out.
constexpr std::uint16_t RoundTimes[] = {30, 60, 99, 300, 9999};
constexpr std::uint16_t DefaultRoundTime = 99;
constexpr std::uint16_t PracticeRoundTime = 9999;
inline bool ValidRoundTime(long long time) {
    for (const auto offered : RoundTimes) if (time == offered) return true;
    return false;
}
// The round counts a table offers; 99 plays on with no end.
constexpr std::uint8_t RoundCounts[] = {1, 3, 5, 7, 15, 99};
inline bool ValidRoundCount(long long count) {
    for (const auto offered : RoundCounts) if (count == offered) return true;
    return false;
}
// A room's Max ping (room::Snapshot::maxPingMs): off, then each limit its host
// can choose, in milliseconds.
constexpr std::uint16_t MaxPingChoices[] = {0, 80, 100, 120, 150, 200};
constexpr int MaxPingChoiceCount = static_cast<int>(sizeof(MaxPingChoices) / sizeof(MaxPingChoices[0]));
inline bool MaxPingValid(long long ms) {
    for (const auto offered : MaxPingChoices) if (ms == offered) return true;
    return false;
}
// The choice `delta` steps from `ms` (a value that is not one steps from off):
// held at either end, or round from the last to off when `wrap`.
inline std::uint16_t StepMaxPing(long long ms, int delta, bool wrap) {
    int index = 0;
    for (int i = 0; i < MaxPingChoiceCount; ++i) if (ms == MaxPingChoices[i]) index = i;
    const int next = wrap ? ((index + delta) % MaxPingChoiceCount + MaxPingChoiceCount) % MaxPingChoiceCount :
        (index + delta < 0 ? 0 : index + delta >= MaxPingChoiceCount ? MaxPingChoiceCount - 1 : index + delta);
    return MaxPingChoices[next];
}
// A rule the game itself defines (GameCatalog::gameRule): a number below
// MaxGameRuleChoices, whose meaning and names are the game's. 0 is the game's
// default, and every room of a game that defines none (SF4, SFV) keeps 0.
constexpr int MaxGameRuleChoices = 8;
inline bool ValidGameRule(long long rule) { return rule >= 0 && rule < MaxGameRuleChoices; }
struct Rules {
    SetFormat format = SetFormat::Unlimited;
    RotationMode rotation = RotationMode::WinnerStays;
    bool editionSelect = true;
    std::uint8_t roundCount = 3;
    std::uint16_t roundTime = DefaultRoundTime;
    // After each game both fighters are asked Rematch, Character select or
    // Back to room over the WIN screen (ui/PostMatchPrompt.hxx).
    bool instantRematch = true;
    // An Arcade or King of the hill room's option, as at a real arcade: a
    // set's winner stays with the fighter they won with and may change only
    // the Ultra and the look (room::KeepsFighter). Off reads as before.
    bool winnerKeepsFighter = false;
    // The game's own rule (ValidGameRule; SFxT: its gem rule, ember/SfxtGems.hxx).
    std::uint8_t gameRule = 0;
    // How the table's pairs play (PairPlay), at a table of pairs.
    PairPlay pairPlay = PairPlay::Scramble;
    // The one test of a set of rules, for the room that applies them, the
    // wire and saved room defaults that read them, and the settings that
    // write them.
    bool Valid() const {
        return ValidSetFormat(static_cast<int>(format)) && rotation <= RotationMode::BothRotate &&
            ValidRoundCount(roundCount) && ValidRoundTime(roundTime) && ValidGameRule(gameRule) &&
            ValidPairPlay(static_cast<int>(pairPlay));
    }
    bool operator==(const Rules& rhs) const {
        return format == rhs.format && rotation == rhs.rotation && editionSelect == rhs.editionSelect &&
            roundCount == rhs.roundCount && roundTime == rhs.roundTime && instantRematch == rhs.instantRematch &&
            winnerKeepsFighter == rhs.winnerKeepsFighter && gameRule == rhs.gameRule &&
            pairPlay == rhs.pairPlay;
    }
};
// The pair play a table of `teams` holds before anybody chose one: a table of
// singles has none, so Scramble; a table of pairs starts at Tag, what pairs
// play (players, 2026-12-11). The wire's absent pair play stays Scramble: only
// a switch of Teams (RulesSwitchedTo) and saved room defaults without one
// (netplay::ReadTableRules) start here.
inline PairPlay StartingPairPlay(Teams teams) { return teams == Teams::Pairs ? PairPlay::Tag : PairPlay::Scramble; }
// The rules as a table of `teams` plays them: a table of singles has no pair
// play; a table of pairs keeps the one it has.
inline Rules RulesAt(Rules rules, Teams teams) {
    if (teams != Teams::Pairs) rules.pairPlay = StartingPairPlay(teams);
    return rules;
}
// The rules a table keeps when its room's Teams changes to `teams`: its pair
// play starts over (StartingPairPlay), as nobody chose it for these teams yet.
// The room's host switching it (SetTeams), and Create's Teams or a template
// switching the room defaults (netplay::WithRoomTeams).
inline Rules RulesSwitchedTo(Rules rules, Teams teams) {
    rules.pairPlay = StartingPairPlay(teams);
    return rules;
}
// A public room's tables start at first to 2, winner stays, so its queue
// moves without the host finding Table options first.
inline Rules PublicRoomRules() {
    Rules rules;
    rules.format = SetFormat::Ft2;
    rules.rotation = RotationMode::WinnerStays;
    return rules;
}
} }
