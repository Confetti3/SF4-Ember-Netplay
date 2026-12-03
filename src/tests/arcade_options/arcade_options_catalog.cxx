// PROTOTYPE (arcade_options/ArcadeOptions.hxx): team_seat_catalog.cxx's team catalog with SFxT's names for SF4's 44
// ids, SFxT's first 44 fighters in its own order, for UiRenderArcadeOptionsTest, whose faces folder puts SFxT's face for
// each of them under the SF4 code of the same id. Nothing else reads it.

#include "../../common/GameCatalog.hxx"
#include "../../common/FighterCatalog.hxx"
#include "../../common/RoomRules.hxx"
#include "../../common/StageCatalog.hxx"

namespace {
using sf4e::selection::Pick;

bool Different(int point, int partner) { return ember::ValidFighter(point) && ember::ValidFighter(partner) && point != partner; }
bool ValidTeam(const Pick& pick, bool) { return Different(pick.fighter, pick.ultra); }
bool NoLock(int, const sf4e::selection::Availability&) { return false; }
bool Owned(const Pick& pick, bool, const sf4e::selection::Availability&, const sf4e::selection::InstalledContent*) { return Different(pick.fighter, pick.ultra); }
bool Unchanged(Pick&, bool, const sf4e::selection::Availability*, const sf4e::selection::InstalledContent*) { return false; }
int StageAsChosen(int choice, std::uint32_t, const sf4e::selection::RandomPool&, const sf4e::selection::InstalledContent*, const std::vector<std::int64_t>&) { return choice; }
// SFxT's fighters 0 to 43 (its roster's order: the Street Fighter side, then the Tekken side).
const char* const Names[sf4e::selection::FighterCount] = {"Ryu", "Ken", "Chun-Li", "Cammy", "Guile", "Abel", "Dhalsim", "Sagat",
	"Rolento", "Ibuki", "Poison", "Hugo", "Rufus", "Zangief", "Vega", "Juri", "Akuma", "Sakura", "Blanka", "Balrog", "M. Bison",
	"Guy", "Cody", "Elena", "Dudley", "Kazuya", "Nina", "Asuka", "Lili", "Heihachi", "Kuma", "Paul", "Law", "King", "Marduk",
	"Hwoarang", "Steve", "Bob", "Julia", "Jin", "Xiaoyu", "Ogre", "Lars", "Alisa"};
const char* FighterName(int fighter) { return fighter >= 0 && fighter < sf4e::selection::FighterCount ? Names[fighter] : ""; }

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
};
static_assert(ember::Usable(Teams), "The team catalog must fit the shared code's limits");
}

namespace ember {
const GameCatalog& Catalog() { return Teams; }
}
