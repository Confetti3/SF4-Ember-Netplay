#pragma once
// What a game shows of an answer from the player's account bridge apart from the game's own (AccountRoutes.hxx): who a
// player is and how they stand with this player, never their levels. That bridge serves another game (SFV Ember's and
// SFxT Ember's is SF4 Ember's production bridge), so the points, tiers, fighters, main fighter, class, award counters
// and records it keeps are that game's, and a fighter index from it names a fighter of that game's roster. The runtime
// passes every answer from it through one of these before anything reads it, so each game shows its own fighter and
// account levels and no other game's (docs/design/FRIENDS.md, "Friends on an account bridge apart").
//
// Cards, friends and search hits are kept by naming what stays, so a fact a later bridge adds stays behind until it is
// named here.
// A received request keeps its games together: it is how the player tells who is asking, and it is never drawn as a
// level or a record.
//
// C++17, no Windows headers: tested on its own (account_routes_test.cxx).
#include "Friends.hxx"
#include "Levels.hxx"
#include "Profiles.hxx"

#include <optional>
#include <utility>
#include <vector>

namespace sf4e { namespace netplay {

// A card the account bridge answered: the name, flag, since, how they play, the supporter heart, the relation, the
// friendship and the friend code, marked as another game's (levels::CardGame::Other).
inline levels::Card AccountCard(levels::Card card) {
	levels::Card kept;
	kept.game = levels::CardGame::Other;
	kept.relation = card.relation;
	kept.name = std::move(card.name);
	kept.country = card.country;
	kept.supporter = card.supporter;
	kept.hasSince = card.hasSince;
	kept.since = card.since;
	kept.hasStyle = card.hasStyle;
	kept.style = std::move(card.style);
	kept.friendId = std::move(card.friendId);
	kept.friendCode = std::move(card.friendCode);
	return kept;
}

// A look-up's cards from a bridge that keeps `game`'s levels: as answered from the game's own bridge, each as
// AccountCard keeps it from an account bridge apart.
inline std::vector<std::optional<levels::Card>> CardsFrom(levels::CardGame game, std::vector<std::optional<levels::Card>> cards) {
	if (game == levels::CardGame::Other)
		for (auto& card : cards)
			if (card) card = AccountCard(std::move(*card));
	return cards;
}

// A friend the account bridge lists: the friendship, the name, the flag and where they are.
inline friends::Friend AccountFriend(friends::Friend entry) {
	friends::Friend kept;
	kept.id = std::move(entry.id);
	kept.name = std::move(entry.name);
	kept.country = entry.country;
	kept.since = entry.since;
	kept.presence = std::move(entry.presence);
	return kept;
}

// The friends state the account bridge answered, its friends as AccountFriend keeps them.
inline friends::State AccountState(friends::State state) {
	for (auto& entry : state.friends) entry = AccountFriend(std::move(entry));
	return state;
}

// A search the account bridge answered (by friend code): each player's card token, name, flag and since.
inline profiles::SearchAnswer AccountSearch(profiles::SearchAnswer answer) {
	for (auto& hit : answer.players) {
		profiles::Hit kept;
		kept.card = std::move(hit.card);
		kept.name = std::move(hit.name);
		kept.country = hit.country;
		kept.since = hit.since;
		hit = std::move(kept);
	}
	return answer;
}

} }
