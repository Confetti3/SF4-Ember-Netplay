#pragma once

// What Ember's shared code knows of the game's picks: how many fighters it
// has, how far its costume, colour and Ultra numbers go, its own rules for a
// whole pick and for a stage, what the player owns, and the facts the shared
// screens show of a fighter. The room model, the session protocol, the room
// host, the runtime and the shell check and name picks through these rather
// than through SF4's tables, so a game with a longer roster (SFV's) or other
// stages needs no change to them.
//
// Each game defines Catalog() once, in its own source (SF4's is
// src/product/Sf4Catalog.cxx), and every executable that checks a pick links
// that definition, and a binary without a catalog fails to link instead of
// running with no roster. A game may fill its catalog at run time (SFV reads
// its content lists), so nothing is sized from it: per-fighter tables hold
// MaxFighters entries, and only the checks read fighterCount.
//
// C++11 and no game header: the Linux room host compiles it with g++ alone.

#include "RoomRules.hxx"
#include "SeatPayload.hxx"
#include "SelectionPick.hxx"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace sf4e { namespace selection {
struct Availability;
struct InstalledContent;
class RandomPool;
} }

namespace ember {

// Fighter ids travel and are saved as one byte (ConfirmedCharaConditions::
// charaID), and 255 stands for none (the room host's NoFighter), so a game
// has at most 255 fighters. Per-fighter tables are this size.
constexpr int MaxFighters = 255;

// The fighters a pick shows (docs/design/TEAM_SEAT.md), its lead first: the
// one fighter of a game whose pick is one (SF4, SFV), or a team's point and
// partner (SFxT). A fighter not shared is -1, a costume or colour not known 0.
// Plain aggregates, so C++11 code reads them.
constexpr int MaxLineup = 2;
struct LineupFighter {
	int fighter, costume, color;
};
struct Lineup {
	LineupFighter fighters[MaxLineup];
	int size;
};
// A lineup of one fighter, as a pick of one fighter shows it.
constexpr Lineup OneFighter(int fighter, int costume, int color) {
	return {{{fighter, costume, color}, {-1, 0, 0}}, 1};
}

// A table rule the game defines (GameCatalog::gameRule): its row's name and
// detail, and the names of its choices, numbered from 0 (the default). English,
// as the game's own words are (fighterName).
struct GameRule {
	const char* name;
	const char* detail;
	const char* const* choices;
	int choiceCount;
};

struct GameCatalog {
	// Fighters are numbered 0 to fighterCount - 1, the game's own ids; at
	// most MaxFighters.
	int fighterCount;
	// Costume and colour numbers a room shows are below these, the game's
	// own and custom ones alike; any other reads as not shared.
	int costumeLimit;
	int colorLimit;
	// Ultra numbers a room shows are below this.
	int ultraChoices;
	// The game's rules for a pick from the network (editionSelect is the
	// room's rule) and for a stage id from the network or a saved choice.
	bool (*validPick)(const sf4e::selection::Pick& pick, bool editionSelect);
	bool (*validStage)(std::int64_t id);
	// The fighters whose faces invite a player on the public rooms setup card.
	int showcaseFighters[4];

	// The stage choice that stands for Random, which resolveStage turns into
	// a stage before it is sent, so it is never valid on the wire; -1 when
	// the game offers no Random stage.
	int randomStage;
	// The player's own content: whether they may play the fighter at all,
	// and whether they own the whole pick, from what the game reports they
	// own (GameState::FighterAvailability) and the custom content installed
	// here (installed may be null). A Ready is refused on either.
	bool (*fighterLocked)(int fighter, const sf4e::selection::Availability& availability);
	bool (*availablePick)(const sf4e::selection::Pick& pick, bool editionSelect,
		const sf4e::selection::Availability& availability, const sf4e::selection::InstalledContent* installed);
	// Makes the pick valid under the edition rule, and owned where
	// availability is given; true when it changed it. A Random fighter's
	// remembered look is fitted to the rolled fighter with it.
	bool (*normalizePick)(sf4e::selection::Pick& pick, bool editionSelect,
		const sf4e::selection::Availability* availability, const sf4e::selection::InstalledContent* installed);
	// The stage P1 sends for a choice: randomStage becomes one of the pool's
	// stages by roll (installed may be null), any other choice a valid stage.
	// `unavailable` holds the stages a seated player at P1's table cannot
	// load (the runtime's unavailableStages, empty where every copy has every
	// stage): a game whose installs can differ rolls Random only over the
	// others, and returns randomStage itself when none is left. SF4's
	// installs never differ, and its catalog ignores it.
	int (*resolveStage)(int choice, std::uint32_t roll, const sf4e::selection::RandomPool& pool,
		const sf4e::selection::InstalledContent* installed, const std::vector<std::int64_t>& unavailable);

	// A fighter's name as every screen shows it; only for a fighter the
	// catalog has (ValidFighter).
	const char* (*fighterName)(int fighter);
	// How many of a fighter's costumes are the game's own, numbered from 0;
	// a costume past them is custom content or not one the game knows.
	int (*costumeCount)(int fighter);
	// Every fighter once, in the order the game's own select screen lists
	// them; fighterCount entries.
	const int* rosterOrder;

	// The table rules the game can play, which the shell offers and no
	// other: round counts and round times in seconds, shortest first, each
	// one a room accepts (room::ValidRoundCount, ValidRoundTime).
	const std::uint8_t* roundCounts;
	int roundCountChoices;
	const std::uint16_t* roundTimes;
	int roundTimeChoices;
	// The game's fighters have editions, so a table's Edition select rule
	// means something.
	bool editions;
	// The game asks its fighters Rematch, Character select or Back to room
	// over its result screen, so a table's Instant rematch rule plays.
	bool rematchInPlace;
	// Copies of the game can lack some of its stages (SFV's installs differ,
	// and GameState::MissingStages names this copy's). Where they cannot, as
	// in SF4, a member's list of missing stages reads as none wherever it
	// arrives (room::MissingStagesFrom), so no room ever holds one.
	bool stagesCanBeMissing;
	// The fighters a pick shows, for a game whose pick is more than one
	// fighter (SFxT's team: the point, then the partner). A game declares its
	// lineup's size here, the same for every pick it is given. Null for a pick
	// of one fighter (SF4, SFV): its fighter in its costume and colour.
	// The same lineup names the fighters credited for a confirmed 1v1 game.
	Lineup (*lineup)(const sf4e::selection::Pick& pick);
	// The bytes every seat's pick carries beside it (SeatPayload.hxx,
	// docs/design/SEAT_PAYLOAD.md): exactly this many, at most
	// MaxSeatPayloadBytes, the same for every pick. 0 for a game whose pick
	// is all its battle needs (SF4, SFV): its seats carry none, and nothing
	// new is on the wire.
	int seatPayloadBytes;
	// The game's rule for the payload beside `pick` from the network, asked
	// once its size is right (ValidSeatPick), under the table's gameRule.
	// Null where seatPayloadBytes is 0.
	bool (*validSeatPayload)(const sf4e::selection::Pick& pick, const sf4e::selection::SeatPayload& payload,
		std::uint8_t gameRule);
	// The table rule the game defines (room::Rules::gameRule), which the
	// table's options offer; null for a game with none (SF4, SFV), whose
	// tables keep 0.
	const GameRule* gameRule;
	// Whether the game plays tables of pairs, two players a side, each one
	// fighter of their side's team (docs/design/PAIR_TABLES.md), and the
	// fighters a side may field: the lead's pick and the partner's (SFxT: two
	// different fighters). Null for a game that plays one player a side (SF4,
	// SFV): no room offers it pairs, and nothing new is on the wire.
	bool (*validPair)(const sf4e::selection::Pick& lead, const sf4e::selection::Pick& partner);
	// Maps the shared Practice time to an unlimited clock outside the ordinary time choices.
	bool unlimitedPractice = false;
};

// A catalog the shared code can use: a roster that fits MaxFighters,
// positive limits, every rule and fact, and a roster order. A game checks its
// catalog with this where it defines or fills it (SF4's at compile time,
// Sf4Catalog.cxx).
constexpr bool Usable(const GameCatalog& catalog) {
	return catalog.fighterCount > 0 && catalog.fighterCount <= MaxFighters && catalog.costumeLimit > 0 &&
		catalog.colorLimit > 0 && catalog.ultraChoices > 0 && catalog.validPick != nullptr && catalog.validStage != nullptr &&
		catalog.fighterLocked != nullptr && catalog.availablePick != nullptr && catalog.normalizePick != nullptr &&
		catalog.resolveStage != nullptr && catalog.fighterName != nullptr && catalog.costumeCount != nullptr &&
		catalog.rosterOrder != nullptr && catalog.roundCounts != nullptr && catalog.roundCountChoices > 0 &&
		catalog.roundTimes != nullptr && catalog.roundTimeChoices > 0 && catalog.seatPayloadBytes >= 0 &&
		catalog.seatPayloadBytes <= static_cast<int>(sf4e::selection::MaxSeatPayloadBytes) &&
		(catalog.seatPayloadBytes == 0 || catalog.validSeatPayload != nullptr) &&
		(catalog.gameRule == nullptr || (catalog.gameRule->name != nullptr && catalog.gameRule->choices != nullptr &&
			catalog.gameRule->choiceCount >= 2 && catalog.gameRule->choiceCount <= sf4e::room::MaxGameRuleChoices));
}

const GameCatalog& Catalog();

inline bool ValidFighter(std::int64_t id) { return id >= 0 && id < Catalog().fighterCount; }
// The game's fighters in its own select screen's order (rosterOrder), for a range-for.
struct RosterView {
	const int* first;
	const int* last;
	const int* begin() const { return first; }
	const int* end() const { return last; }
};
inline RosterView RosterOrder() { return {Catalog().rosterOrder, Catalog().rosterOrder + Catalog().fighterCount}; }
// A player's main: one of the fighters, or -1 before they choose one (ember::UnsetMain).
inline bool ValidMain(std::int64_t id) { return id == -1 || ValidFighter(id); }

// The fighters `pick` shows (GameCatalog::lineup): its own fighter alone
// where the game's pick is one.
inline Lineup LineupOf(const sf4e::selection::Pick& pick) {
	return Catalog().lineup ? Catalog().lineup(pick) : OneFighter(pick.fighter, pick.costume, pick.color);
}
// How many fighters every pick of this game shows (GameCatalog::lineup).
inline int LineupSize() { return LineupOf(sf4e::selection::Pick()).size; }

// Whether a table's game rule is one the game has: one of its choices, or 0
// for a game with none.
inline bool GameRuleChoice(std::int64_t rule) {
	const GameRule* gameRule = Catalog().gameRule;
	return gameRule ? rule >= 0 && rule < gameRule->choiceCount : rule == 0;
}

// Table rules this game can play at a table of `teams`: valid rules
// (room::Rules::Valid) whose game rule is one of the game's choices, and whose
// pair play is Scramble unless the table is one of pairs in a game that plays
// them (validPair): no table of singles, and no SF4 or SFV table, holds Tag.
// The room's authority takes no others.
inline bool PlayableRules(const sf4e::room::Rules& rules, sf4e::room::Teams teams) {
	return rules.Valid() && GameRuleChoice(rules.gameRule) &&
		(rules.pairPlay == sf4e::room::PairPlay::Scramble || (teams == sf4e::room::Teams::Pairs && Catalog().validPair));
}

// Whether a seat's pick from the network, and the payload beside it, are ones
// the game plays (editionSelect and gameRule are the table's rules): the
// game's pick rule, the payload's size the catalog's, and the game's payload
// rule where it has one. The one check at every boundary a pick crosses: the
// member's send, the room's authority and each participant's entry into the
// match.
inline bool ValidSeatPick(const sf4e::selection::Pick& pick, const sf4e::selection::SeatPayload& payload, bool editionSelect,
	std::uint8_t gameRule) {
	const GameCatalog& catalog = Catalog();
	if (!GameRuleChoice(gameRule) || !catalog.validPick(pick, editionSelect)) return false;
	if (payload.size() != static_cast<std::size_t>(catalog.seatPayloadBytes)) return false;
	return catalog.seatPayloadBytes == 0 || catalog.validSeatPayload(pick, payload, gameRule);
}

// The fighter's name, or `fallback` for an id the catalog does not have.
inline const char* FighterNameOr(int fighter, const char* fallback) {
	return ValidFighter(fighter) ? Catalog().fighterName(fighter) : fallback;
}

// The game plays this many rounds, or rounds this many seconds long.
inline bool PlayableRoundCount(long long count) {
	for (int i = 0; i < Catalog().roundCountChoices; ++i) if (Catalog().roundCounts[i] == count) return true;
	return false;
}
inline bool PlayableRoundTime(long long seconds) {
	for (int i = 0; i < Catalog().roundTimeChoices; ++i) if (Catalog().roundTimes[i] == seconds) return true;
	return false;
}

} // namespace ember
