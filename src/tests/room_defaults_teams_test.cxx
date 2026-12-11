// Teams and the pairs' play as room defaults and a template's (netplay::RoomPreferences): Create keeps a room of pairs
// and how its pairs play between rooms. Teams is written only for Pairs and the pair play only for Tag, so a document
// without the keys (every SF4 and SFV one) reads as 1v1 and Scramble, and the defaults' document gains no key, so it
// saves byte for byte as it did; a value that is no Teams or pair play does not read.
// (A missing table rule keeps the value it reads over, as every table rule does: a first load starts from Scramble.)
// A template's Teams fits it: a public one plays singles, and only a template of pairs keeps Tag at its tables.
// WithRoomTemplate copies every room setting of a template into the defaults.
#include "../netplay/RoomPreferences.hxx"

#include <cstdio>

#include "test_support.hxx"

using Json = nlohmann::json;
using namespace sf4e;

int main() {
	netplay::PlayerPreferences defaults;
	netplay::RoomTemplate single;
	single.name = "Singles"; single.roomName = "Room";
	single.tables = netplay::TableSetup::Same(defaults.tableRules);
	defaults.roomTemplates = {single};
	const Json plainDefaults = netplay::RoomPreferences(defaults);
	CHECK(!plainDefaults.contains("teams") && !plainDefaults.contains("pairPlay") && defaults.roomTeams == room::Teams::Singles);
	CHECK(!plainDefaults["templates"][0].contains("teams") && !plainDefaults["templates"][0]["tables"][0].contains("pairPlay"));

	auto pairs = defaults;
	pairs.roomTeams = room::Teams::Pairs;
	pairs.tableRules.pairPlay = room::PairPlay::Tag;
	netplay::RoomTemplate saved;
	saved.name = "Tag pairs"; saved.roomName = "Four friends"; saved.teams = room::Teams::Pairs; saved.tableCount = 2;
	auto tag = defaults.tableRules;
	tag.pairPlay = room::PairPlay::Tag;
	saved.tables = netplay::TableSetup::Same(tag);
	pairs.roomTemplates = {saved};
	const Json document{{"roomDefaults", netplay::RoomPreferences(pairs)}};
	CHECK(document["roomDefaults"].at("teams") == 1 && document["roomDefaults"].at("pairPlay") == 1);
	CHECK(document["roomDefaults"]["templates"][0].at("teams") == 1 && document["roomDefaults"]["templates"][0]["tables"][0].at("pairPlay") == 1);
	netplay::PlayerPreferences read;
	CHECK(netplay::ReadRoomPreferences(document, read) && read.roomTeams == room::Teams::Pairs &&
		read.tableRules.pairPlay == room::PairPlay::Tag && read.roomTemplates.size() == 1 && read.roomTemplates[0] == saved);
	// A template that differs only in Teams is another template.
	auto singles = saved;
	singles.teams = room::Teams::Singles;
	CHECK(!(singles == saved));

	auto plain = document;
	plain["roomDefaults"].erase("teams");
	plain["roomDefaults"].erase("pairPlay");
	plain["roomDefaults"]["templates"][0].erase("teams");
	for (auto& table : plain["roomDefaults"]["templates"][0]["tables"]) table.erase("pairPlay");
	// Read as a player's first load does (a missing table rule keeps the value read over, as every table rule does).
	read = netplay::PlayerPreferences();
	CHECK(netplay::ReadRoomPreferences(plain, read) && read.roomTeams == room::Teams::Singles &&
		read.tableRules.pairPlay == room::PairPlay::Scramble && read.roomTemplates.size() == 1 &&
		read.roomTemplates[0].teams == room::Teams::Singles && read.roomTemplates[0].tables.rules[0].pairPlay == room::PairPlay::Scramble);

	for (const char* key : {"teams", "pairPlay"})
		for (const Json& invalid : {Json(2), Json(-1), Json("1"), Json(true)}) {
			auto bad = document;
			bad["roomDefaults"][key] = invalid;
			CHECK(!netplay::ReadRoomPreferences(bad, read));
		}
	// A template whose Teams cannot be read is left out, and the defaults still load.
	auto badTemplate = document;
	badTemplate["roomDefaults"]["templates"][0]["teams"] = 3;
	CHECK(netplay::ReadRoomPreferences(badTemplate, read) && read.roomTeams == room::Teams::Pairs && read.roomTemplates.empty());
	// So is one of singles whose tables keep Tag.
	auto tagSingles = document;
	tagSingles["roomDefaults"]["templates"][0].erase("teams");
	CHECK(!singles.Valid() && netplay::ReadRoomPreferences(tagSingles, read) && read.roomTemplates.empty());
	// A public room plays singles.
	auto publicPairs = saved;
	publicPairs.isPublic = true;
	publicPairs.tables = netplay::TableSetup::Same(defaults.tableRules);
	CHECK(saved.Valid() && !publicPairs.Valid());

	// Every room setting of a template reaches the defaults; its first table's rules are the defaults of its kind.
	netplay::RoomTemplate every = saved;
	every.capacity = 6; every.delayPolicy = room::DelayPolicy::Shared; every.wiredOnly = true; every.maxPingMs = 150; every.friendsHidden = true;
	every.tables.rules[0].roundCount = 5;
	CHECK(every.Valid());
	const netplay::PlayerPreferences applied = netplay::WithRoomTemplate(defaults, every);
	CHECK(applied.roomName == every.roomName && applied.roomCapacity == 6 && !applied.roomPublic &&
		applied.roomDelayPolicy == room::DelayPolicy::Shared && applied.roomTableCount == 2 && applied.roomWiredOnly &&
		applied.roomMaxPingMs == 150 && applied.roomFriendsHidden && applied.roomTeams == room::Teams::Pairs &&
		applied.tableRules == every.tables.rules[0] && applied.publicTableRules == defaults.publicTableRules);
	netplay::RoomTemplate publicRoom = single;
	publicRoom.isPublic = true;
	publicRoom.tables.rules[0].roundCount = 7;
	const netplay::PlayerPreferences madePublic = netplay::WithRoomTemplate(applied, publicRoom);
	CHECK(madePublic.roomPublic && madePublic.roomTeams == room::Teams::Singles && madePublic.publicTableRules.roundCount == 7 &&
		madePublic.tableRules == every.tables.rules[0]);

	if (TEST_FAILURES()) { std::printf("%d failures\n", TEST_FAILURES()); return 1; }
	std::printf("Room defaults teams passed.\n");
	return 0;
}
