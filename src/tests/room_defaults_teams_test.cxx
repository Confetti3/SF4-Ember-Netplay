// Teams and the pairs' play as room defaults and a template's (netplay::RoomPreferences): Create keeps a room of pairs
// and how its pairs play between rooms. Teams is written only for Pairs, and a room of singles writes no pair play, so
// a document without the keys (every SF4 and SFV one) reads as 1v1 and Scramble, and the defaults' document gains no
// key, so it saves byte for byte as it did; a value that is no Teams or pair play does not read.
// A room of pairs writes its pair play, Scramble too, so a Scramble chosen survives a restart; one saved without it
// (before Tag was what pairs start at) reads as Tag, as a room switched to pairs starts (room::RulesSwitchedTo).
// A template's Teams fits it: public or private, only a template of pairs keeps Tag at its tables.
// WithRoomTeams switches the defaults' Teams and starts both sets of rules at its pair play; WithRoomTemplate copies
// every room setting of a template into the defaults.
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
	// The public rules of a room of pairs, at Scramble, write it.
	CHECK(document["roomDefaults"]["publicRules"].at("pairPlay") == 0);
	netplay::PlayerPreferences read;
	CHECK(netplay::ReadRoomPreferences(document, read) && read.roomTeams == room::Teams::Pairs &&
		read.tableRules.pairPlay == room::PairPlay::Tag && read.publicTableRules.pairPlay == room::PairPlay::Scramble &&
		read.roomTemplates.size() == 1 && read.roomTemplates[0] == saved);
	// A Scramble chosen at pairs is kept.
	auto scramble = pairs;
	scramble.tableRules.pairPlay = room::PairPlay::Scramble;
	const Json scrambled{{"roomDefaults", netplay::RoomPreferences(scramble)}};
	CHECK(scrambled["roomDefaults"].at("pairPlay") == 0);
	CHECK(netplay::ReadRoomPreferences(scrambled, read) && read.tableRules.pairPlay == room::PairPlay::Scramble);
	// Pairs saved before Tag was their start, without the pair play: Tag, at the defaults, the public rules and the
	// template's tables.
	auto older = scrambled;
	older["roomDefaults"].erase("pairPlay");
	older["roomDefaults"]["publicRules"].erase("pairPlay");
	for (auto& table : older["roomDefaults"]["templates"][0]["tables"]) table.erase("pairPlay");
	read = netplay::PlayerPreferences();
	CHECK(netplay::ReadRoomPreferences(older, read) && read.roomTeams == room::Teams::Pairs && read.tableRules.pairPlay == room::PairPlay::Tag &&
		read.publicTableRules.pairPlay == room::PairPlay::Tag && read.roomTemplates.size() == 1 &&
		read.roomTemplates[0].tables.rules[0].pairPlay == room::PairPlay::Tag);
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

	for (const auto mode : {room::PairPlay::DuoVsSolo, room::PairPlay::CoopTraining}) {
		auto custom = document;
		custom["roomDefaults"]["pairPlay"] = static_cast<int>(mode);
		CHECK(netplay::ReadRoomPreferences(custom, read) && read.tableRules.pairPlay == mode);
		custom["roomDefaults"]["publicRules"]["pairPlay"] = static_cast<int>(mode);
		CHECK(!netplay::ReadRoomPreferences(custom, read));
	}
	for (const char* key : {"teams", "pairPlay"})
		for (const Json& invalid : {Json(std::string(key) == "teams" ? 2 : 4), Json(-1), Json("1"), Json(true)}) {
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
	// A public room plays pairs too.
	auto publicPairs = saved;
	publicPairs.isPublic = true;
	publicPairs.tables = netplay::TableSetup::Same(defaults.tableRules);
	CHECK(saved.Valid() && publicPairs.Valid());

	// Switching the defaults' Teams: pairs start at Tag, public rules too; a Scramble chosen after stays while they
	// stay pairs; singles go back to Scramble.
	auto switched = netplay::WithRoomTeams(defaults, room::Teams::Pairs);
	CHECK(switched.roomTeams == room::Teams::Pairs && switched.tableRules.pairPlay == room::PairPlay::Tag &&
		switched.publicTableRules.pairPlay == room::PairPlay::Tag);
	switched.tableRules.pairPlay = room::PairPlay::Scramble;
	CHECK(netplay::WithRoomTeams(switched, room::Teams::Pairs).tableRules.pairPlay == room::PairPlay::Scramble);
	switched = netplay::WithRoomTeams(switched, room::Teams::Singles);
	CHECK(switched.roomTeams == room::Teams::Singles && switched.tableRules == defaults.tableRules &&
		switched.publicTableRules == defaults.publicTableRules);

	// Every room setting of a template reaches the defaults; its first table's rules are the defaults of its kind.
	netplay::RoomTemplate every = saved;
	every.capacity = 6; every.delayPolicy = room::DelayPolicy::Shared; every.wiredOnly = true; every.maxPingMs = 150; every.friendsHidden = true;
	every.tables.rules[0].roundCount = 5;
	CHECK(every.Valid());
	const netplay::PlayerPreferences applied = netplay::WithRoomTemplate(defaults, every);
	CHECK(applied.roomName == every.roomName && applied.roomCapacity == 6 && !applied.roomPublic &&
		applied.roomDelayPolicy == room::DelayPolicy::Shared && applied.roomTableCount == 2 && applied.roomWiredOnly &&
		applied.roomMaxPingMs == 150 && applied.roomFriendsHidden && applied.roomTeams == room::Teams::Pairs &&
		applied.tableRules == every.tables.rules[0] &&
		applied.publicTableRules == room::RulesSwitchedTo(defaults.publicTableRules, room::Teams::Pairs));
	netplay::RoomTemplate publicRoom = single;
	publicRoom.isPublic = true;
	publicRoom.tables.rules[0].roundCount = 7;
	const netplay::PlayerPreferences madePublic = netplay::WithRoomTemplate(applied, publicRoom);
	CHECK(madePublic.roomPublic && madePublic.roomTeams == room::Teams::Singles && madePublic.publicTableRules.roundCount == 7 &&
		madePublic.tableRules == room::RulesAt(every.tables.rules[0], room::Teams::Singles));

	if (TEST_FAILURES()) { std::printf("%d failures\n", TEST_FAILURES()); return 1; }
	std::printf("Room defaults teams passed.\n");
	return 0;
}
