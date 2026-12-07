#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "../common/Country.hxx"
#include "../common/GameCatalog.hxx"
#include "../common/SkillBadge.hxx"
#include "AwardCounters.hxx"
#include "Profiles.hxx"

namespace sf4e { namespace netplay { namespace levels {

// The frame tiers, Ash to Ember (v2::TierColor): tier 0 to TierCount - 1.
constexpr int TierCount = 5;
// At most this many card look-ups in one request.
constexpr std::size_t MaxLookup = 16;

// One count of points: a fighter's (FP) or the account's (BP). Points 0: nothing
// counted yet.
struct Level {
	// A game is worth 1 and a win against the same class or a higher one 1 more,
	// as the bridge counts it: games to games + wins.
	std::uint64_t points = 0;
	std::uint64_t games = 0, wins = 0;
	// The frame colour, 0 to TierCount - 1, as the bridge decides it, the points
	// at which that tier begins (0 at tier 0), and those at which the next tier
	// begins; next is 0 at the last tier.
	std::uint8_t tier = 0;
	std::uint64_t floor = 0, next = 0;
	// Unix seconds of the first counted game; 0 while there is none.
	std::uint64_t since = 0;
};

// The opponent the account has played the most, as the points answer names
// them: a card token to open their profile by, what the card shows of them, and
// the games between the two from this account's side (won + lost is the games
// count, at least 1).
struct MostPlayed {
	std::string card, name;
	CountryCode country;
	SkillBadge badge;
	std::uint64_t won = 0, lost = 0;
};

// The player's own points, as GET /v1/points/me answers them.
struct Own {
	enum class Kind : std::uint8_t {
		// No Discord account is connected to the Ember ID.
		NoAccount,
		Counted,
		// No answer yet, or the service has no points.
		Unavailable,
	} kind = Kind::Unavailable;
	// Counted: the account's points, on its own tier thresholds. Points 0 while
	// no game is counted.
	Level account;
	// The counters the milestone awards are reached from (Awards.hxx), exact:
	// the account's games and wins again, the best run of wins, the highest
	// class ever shown, the most games against one opponent and the opponents
	// played. Each is 0 from a bridge that does not send it, and while there is
	// none.
	awards::Counters awards;
	// The opponent played most, when the bridge names one (hasMostPlayed): absent
	// before any counted game, from a bridge that does not send it, and when none
	// can be shown.
	bool hasMostPlayed = false;
	MostPlayed mostPlayed;
	// The player holds Ember's supporter role (the bridge reads it from Discord); false from a bridge that does not send it.
	bool supporter = false;
	// Indexed by fighter id, 0 to the catalog's fighterCount - 1 (at most ember::MaxFighters).
	std::array<Level, ember::MaxFighters> fighters{};
};

// What a card shows of the account, and of one fighter.
struct CardAccount {
	std::uint64_t points = 0;
	std::uint8_t tier = 0;
};

struct CardFighter {
	std::uint8_t fighter = 0;
	std::uint64_t points = 0;
	std::uint8_t tier = 0;
};

enum class Relation : std::uint8_t { None, Friend, Sent, Received, Blocked };

// Another player's card from a look-up. A card is public: its points are
// always drawn. The members after `relation` are what a bridge offering
// `profiles` adds (docs/design/PROFILE.md): each is empty, none, 0 or false when
// the bridge did not say, so a card from an older bridge shows its points,
// fighters and relation alone and a screen draws only what is there.
//
// Whose game the card's levels are. This: the game's own bridge answered, and the
// points, fighters, class, awards and record are this game's. Other: an account
// bridge apart from the game's answered (netplay/AccountFacts.hxx), whose levels
// are another game's, so the card carries none and says who the player is only.
enum class CardGame : std::uint8_t { This, Other };

struct Card {
	CardGame game = CardGame::This;
	CardAccount account;
	// The fighters played, ascending; empty when none is.
	std::vector<CardFighter> fighters;
	// The counters behind their awards: games, wins, best run and class exactly (a
	// card's record shows them; the class is 0 for a player not in ranking), the
	// most games against a rival and the opponents faced as the milestone they
	// reached. 0 from a bridge that does not send them.
	awards::Counters awards;
	Relation relation = Relation::None;
	// The name, flag and class they show, for a page opened by something that
	// did not know them (a search, a request, a name).
	std::string name;
	CountryCode country;
	SkillBadge badge;
	// They hold Ember's supporter role: a heart on their card. False from a bridge that does not send it.
	bool supporter = false;
	// Their main fighter, one of the catalog's, when hasMain.
	bool hasMain = false;
	std::uint8_t main = 0;
	// When they came to Ember: unix seconds, the first of that month; when hasSince.
	bool hasSince = false;
	std::uint64_t since = 0;
	// The award families they wear, and the (at most four) they show; no pins is Automatic.
	profiles::Worn worn;
	std::vector<std::string> pins;
	// How they play, when the bridge sent it (hasStyle); no chips otherwise.
	bool hasStyle = false;
	profiles::Style style;
	// Their record with the viewer, from the viewer's side; hasVersus only after a first counted game.
	bool hasVersus = false;
	profiles::Versus versus;
	// The friendship's id ("fr_") when `relation` is Friend and the bridge said it; empty otherwise.
	std::string friendId;
	// The player's friend code on the account bridge, XXXX-XXXX, when their card here shows it (a game bridge whose
	// friends live on another one: docs/design/PROFILE.md, "The friend code on a card"); empty otherwise. Another
	// player met here asks them to be friends by it.
	std::string friendCode;
};

// Cards by card token, for the tokens the bridge has a card for.
using CardMap = std::map<std::string, Card>;

// A public room table's last set as the room shows it: its generation (0
// before any) and the card tokens of its two fighters, each empty when that
// fighter carries none or has left. Only these two cards change when it ends.
struct LastSet {
	std::uint64_t generation = 0;
	std::string p1, p2;
};

} } }
