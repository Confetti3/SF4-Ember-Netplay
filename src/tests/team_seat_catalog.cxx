// SF4's roster as a game whose pick is a team of two (docs/design/TEAM_SEAT.md), as SFxT's is: the Ultra carries the
// partner's fighter id, the personal action and win quote its costume and colour, and the lineup is the pick's fighter,
// then that partner. For TeamSeatOn and UiRenderTeam; its Catalog() links ahead of SF4's (sf4e_catalog), as
// product_rules_product.cxx's Product() links ahead of SF4 Ember's. Only what the screens read is the team's: a pick is
// valid whenever both fighters exist and differ, and nothing about it is normalised. Its seats carry SFxT's payload
// (docs/design/SEAT_PAYLOAD.md): ten palette ids for each of the two fighters, each 0 to 63 (PaletteIds), for
// SeatPayloadTest, and a table rule of its own as SFxT's gems are (Plain: under its second choice every id is 0).
// It plays tables of pairs, two players a side, a side never on one fighter twice (docs/design/PAIR_TABLES.md), for
// RoomPairTablesTest.

#include "../common/GameCatalog.hxx"
#include "../common/FighterCatalog.hxx"
#include "../common/RoomRules.hxx"
#include "../common/StageCatalog.hxx"

namespace {
using sf4e::selection::Pick;

bool Different(int point, int partner) { return ember::ValidFighter(point) && ember::ValidFighter(partner) && point != partner; }
bool ValidTeam(const Pick& pick, bool) { return Different(pick.fighter, pick.ultra); }
bool NoLock(int, const sf4e::selection::Availability&) { return false; }
bool Owned(const Pick& pick, bool, const sf4e::selection::Availability&, const sf4e::selection::InstalledContent*) { return Different(pick.fighter, pick.ultra); }
bool Unchanged(Pick&, bool, const sf4e::selection::Availability*, const sf4e::selection::InstalledContent*) { return false; }
int StageAsChosen(int choice, std::uint32_t, const sf4e::selection::RandomPool&, const sf4e::selection::InstalledContent*, const std::vector<std::int64_t>&) { return choice; }
const char* FighterName(int fighter) { return sf4e::selection::FindFighter(fighter)->name; }
// Every byte one of the game's 64 palette entries, and 0 under the Plain rule.
bool PaletteIds(const Pick&, const sf4e::selection::SeatPayload& payload, std::uint8_t gameRule) {
	for (const std::uint8_t id : payload) if (id > (gameRule == 1 ? 0 : 63)) return false;
	return true;
}
constexpr const char* PlainChoices[] = {"Any colours", "Plain"};
constexpr ember::GameRule Plain = {"Colours", "Plain tables play the default colours.", PlainChoices, 2};

// A side of a table of pairs fields two different fighters (each player's point).
bool DifferentPoints(const Pick& lead, const Pick& partner) { return lead.fighter != partner.fighter; }

// The point, then the partner; a partner that is not another fighter of the roster is none (-1).
ember::Lineup Team(const Pick& pick) {
	return {{{pick.fighter, pick.costume, pick.color}, {Different(pick.fighter, pick.ultra) ? pick.ultra : -1, pick.personalAction, pick.winQuote}}, 2};
}

constexpr ember::GameCatalog Teams = {
	sf4e::selection::FighterCount,
	sf4e::selection::CostumeLimit,
	sf4e::selection::CostumeLimit,
	// The partner rides in the Ultra: every fighter is an Ultra choice.
	sf4e::selection::FighterCount,
	&ValidTeam,
	&sf4e::selection::ValidStage,
	{0, 1, 2, 3},
	sf4e::selection::RandomStageId,
	&NoLock,
	&Owned,
	&Unchanged,
	&StageAsChosen,
	&FighterName,
	&sf4e::selection::CostumeCount,
	sf4e::selection::RosterDisplayOrder,
	sf4e::room::RoundCounts,
	sizeof(sf4e::room::RoundCounts) / sizeof(sf4e::room::RoundCounts[0]),
	sf4e::room::RoundTimes,
	sizeof(sf4e::room::RoundTimes) / sizeof(sf4e::room::RoundTimes[0]),
	false,
	false,
	false,
	&Team,
	// Ten palette ids for each of the two fighters.
	20,
	&PaletteIds,
	&Plain,
	&DifferentPoints,
};
static_assert(ember::Usable(Teams), "The team catalog must fit the shared code's limits");
}

namespace ember {
const GameCatalog& Catalog() { return Teams; }
}
