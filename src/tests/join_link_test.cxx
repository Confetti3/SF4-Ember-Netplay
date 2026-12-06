// Unit tests for room links, tournament match links, public room links and
// Discord connect links handed over by a browser (JoinLink.hxx, TournamentLink.hxx) and their
// hand-over from a second launcher to a running game (JoinLinkMailbox.hxx), whose
// window it then brings forward (GameWindowSection.hxx).

#include "../common/JoinLink.hxx"
#include "../common/TournamentLink.hxx"
#include "../common/ReplayLink.hxx"
#ifdef _WIN32
#include "../platform/GameWindowSection.hxx"
#include "../platform/JoinLinkMailbox.hxx"
#endif

#include <cstdio>
#include <string>

#include "test_support.hxx"

using namespace sf4e::join_link;

static void TestCodesNormalizeLikeTheHelper() {
	CHECK(ParseCode("7K3M-0X1R-T9PZ") == "7K3M0X1RT9PZ");
	CHECK(ParseCode("7k3m0x1rt9pz") == "7K3M0X1RT9PZ");
	CHECK(ParseCode("7K3M-OXIR-T9PZ") == "7K3M0X1RT9PZ");
	CHECK(ParseCode("7K3M-0XLR-T9PZ") == "7K3M0X1RT9PZ");
	const char* refused[] = { "", "7K3M-0X1R-T9P", "7K3M-0X1R-T9PZZ", "7K3M-0X1R-T9PU", "7K3M 0X1R T9PZ",
		"7K3M_0X1R_T9PZ", "7K3M-0X1R-T9P\xC3\xA9", "sf4e3:AAAA" };
	for (const char* text : refused) CHECK(ParseCode(text).empty());
	CHECK(ParseCode(std::string(65, '7')).empty());
}

static void TestOnlyTheJoinLinkIsAccepted() {
	CHECK(ParseUri("ember://join/7K3M-0X1R-T9PZ") == "7K3M0X1RT9PZ");
	CHECK(ParseUri("EMBER://JOIN/7k3m-0x1r-t9pz/") == "7K3M0X1RT9PZ");
	CHECK(ParseUri("ember://join/7K3M0X1RT9PZ") == "7K3M0X1RT9PZ");
	const char* refused[] = {
		"", "ember://join/", "ember://join", "ember:join/7K3M-0X1R-T9PZ", "ember:/join/7K3M-0X1R-T9PZ",
		"ember://tournament/7K3M-0X1R-T9PZ", "ember://join/7K3M-0X1R-T9PZ//", "ember://join/7K3M-0X1R-T9PZ?x=1",
		"ember://join/7K3M-0X1R-T9PZ#7K3M", "ember://join/7K3M%2D0X1R-T9PZ", "ember://user@join/7K3M-0X1R-T9PZ",
		"ember://join:80/7K3M-0X1R-T9PZ", "ember://join/../7K3M-0X1R-T9PZ", "ember://join/7K3M-0X1R-T9PZ extra",
		"\"ember://join/7K3M-0X1R-T9PZ\"", "https://embernetplay.link/j#7K3M-0X1R-T9PZ", "ember://join/7K3M-0X1R-T9P\xC3\xA9",
		"ember://join/7K3M-0X1R-T9PZ\n", "emberx://join/7K3M-0X1R-T9PZ",
	};
	for (const char* uri : refused) CHECK(ParseUri(uri).empty());
	std::string nul = "ember://join/7K3M-0X1R-T9PZ";
	nul.insert(nul.begin() + 14, '\0');
	CHECK(ParseUri(nul).empty());
	CHECK(ParseUri("ember://join/" + std::string(52, '-') + "7K3M0X1RT9PZ").empty());
}

static void TestAPastedInvitationLinkIsRoutedToJoin() {
	const std::string code = "7K3M0X1RT9PZ";
	// The forms the helper reads (short_invite.rs), spaces inside the code included.
	const char* accepted[] = { "https://embernetplay.link/j#7K3M-0X1R-T9PZ", "https://embernetplay.link/j/7K3M-0X1R-T9PZ",
		"https://embernetplay.link/j/#7k3m0x1rt9pz", "HTTPS://WWW.EMBERNETPLAY.LINK/j#7K3M-0X1R-T9PZ", "embernetplay.link/j#7K3M-0X1R-T9PZ",
		"http://embernetplay.link/j/7K3M0X1RT9PZ/", "https://embernetplay.link/j#7K3M-OXIR-T9PZ",
		"https://embernetplay.link/x#7K3M-0X1R-T9PZ", "embernetplay.link/x/7k3m0x1rt9pz", "https://embernetplay.link/j#7K3M 0X1R T9PZ", "embernetplay.link/j# 7k3m 0x1r t9pz", "https://embernetplay.link/j#7K3M - 0X1R - T9PZ" };
	for (const char* text : accepted) CHECK(ParsePastedInvitation(text) == code);
	// A bare code is Join Room's: any 12-letter word reads as one, so it never joins from here.
	const char* refused[] = { "", "hello", "https://example.com/j#7K3M-0X1R-T9PZ", "https://embernetplay.link.evil/j#7K3M-0X1R-T9PZ",
		"https://embernetplay.link/y#7K3M-0X1R-T9PZ", "https://embernetplay.link/j#7K3M-0X1R-T9P", "https://embernetplay.link/r#brg_1/0123456789abcdef0123456789abcdef",
		"0123456789abcdef0123456789abcdef", "ember://join/7K3M-0X1R-T9PZ", "7K3M-0X1R-T9PZ", "7k3m0x1rt9pz", "7K3M 0X1R T9PZ", "personalized" };
	for (const char* text : refused) CHECK(ParsePastedInvitation(text).empty());
}

static void TestTheJoinScreenGetsTheShortLink() {
	CHECK(DisplayCode("7K3M0X1RT9PZ") == "7K3M-0X1R-T9PZ");
	CHECK(ShortLink("7K3M0X1RT9PZ") == "https://embernetplay.link/j#7K3M-0X1R-T9PZ");
	CHECK(ShortLink("").empty());
	CHECK(ShortLink("7K3M").empty());
	// SF4 Ember shows and copies the helper's /j# link as it is; another
	// product swaps only the prefix (SFV Ember's test covers /v#, SFxT Ember's /x#).
	CHECK(ProductShortLink("https://embernetplay.link/j#7K3M-0X1R-T9PZ") == "https://embernetplay.link/j#7K3M-0X1R-T9PZ");
	CHECK(ProductShortLink("").empty());
	CHECK(ProductShortLink("https://example.com/j#7K3M-0X1R-T9PZ") == "https://example.com/j#7K3M-0X1R-T9PZ");
}

static const char* const Bridge = "brg_0dbc0598-2312-4ce3-9df8-e160330565e6";
static const char* const Match = "emt_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a12";
static const char* const Room = "0123456789abcdef0123456789abcdef";

static void TestOnlyTheTournamentLinkIsAccepted() {
	using namespace sf4e::tournament_link;
	const std::string bridge = Bridge, match = Match;
	CHECK(IsBridgeId(bridge) && IsMatchId(match) && !IsMatchId(bridge) && !IsBridgeId(match));
	const std::string link = "ember://tournament/open?bridge=" + bridge + "&match=" + match;
	const MatchLink parsed = ParseLink(link);
	CHECK(parsed.Valid() && parsed.bridgeId == bridge && parsed.matchId == match);
	CHECK(ParseLink("ember://tournament/open?match=" + match + "&bridge=" + bridge).matchId == match);
	CHECK(ParseLink("EMBER://TOURNAMENT/OPEN/?bridge=" + bridge + "&match=" + match + "/").Valid());
	const std::string refused[] = {
		"", "ember://tournament/open", "ember://tournament/open?", "ember://tournament/open?bridge=" + bridge,
		link + "&extra=1", link + "&match=" + match, "ember://tournament/open?bridge=" + bridge + "&bridge=" + bridge,
		link + "#x", "ember://tournament/open?bridge=" + bridge + "&match=" + match.substr(0, 39),
		"ember://tournament/open?bridge=" + bridge + "&match=" + bridge,
		"ember://tournament/open?bridge=" + bridge + "&match=emt%5F6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a12",
		"ember://tournament/open?bridge=BRG_0DBC0598-2312-4CE3-9DF8-E160330565E6&match=" + match,
		"ember://tournament/open?bridge=brg_0dbc0598-2312-3ce3-9df8-e160330565e6&match=" + match,
		"ember://tournament/join?bridge=" + bridge + "&match=" + match, "ember://join/7K3M-0X1R-T9PZ",
		"ember://user@tournament/open?bridge=" + bridge + "&match=" + match, link + " ", link + "\n",
		"ember://tournament/open?bridge=" + bridge + "&&match=" + match, "ember://tournament/open?bridge==" + bridge + "&match=" + match,
		"ember://tournament/open?bridge=" + bridge + "&handoff=" + match, link + std::string(200, 'A'),
	};
	for (const auto& uri : refused) CHECK(!ParseLink(uri).Valid());
	std::string nul = link;
	nul.insert(nul.begin() + 30, '\0');
	CHECK(!ParseLink(nul).Valid());
	// The page's own link, as its Copy button gives it.
	const std::string page = std::string(PagePrefix()) + bridge + "/" + match;
	CHECK(ParsePageLink(page).matchId == match && ParsePageLink(page).bridgeId == bridge);
	CHECK(ParsePageLink("HTTPS://EmberNetplay.link/m#" + bridge + "/" + match + "/").Valid());
	const std::string refusedPages[] = {
		"https://embernetplay.link/m#" + bridge, "https://embernetplay.link/m#" + match + "/" + bridge,
		"https://embernetplay.link/j#" + bridge + "/" + match, "https://example.com/m#" + bridge + "/" + match,
		"http://embernetplay.link/m#" + bridge + "/" + match, page + "/x", page + " x",
	};
	for (const auto& text : refusedPages) CHECK(!ParsePageLink(text).Valid());
	// Pasted text may have spaces or quotes around either link.
	CHECK(ParsePasted("\"" + link + "\"").matchId == match);
	CHECK(ParsePasted("  " + page + " ").bridgeId == bridge);
	CHECK(!ParsePasted(match).Valid());
	CHECK(!ParsePasted("hello").Valid());
}

static void TestOnlyThePublicRoomLinkIsAccepted() {
	using namespace sf4e::tournament_link;
	const std::string bridge = Bridge, room = Room;
	CHECK(IsRoomId(room) && !IsRoomId(bridge) && !IsRoomId(Match) && !IsBridgeId(room));
	const std::string link = "ember://room/open?bridge=" + bridge + "&room=" + room;
	const RoomLink parsed = ParseRoomLink(link);
	CHECK(parsed.Valid() && parsed.bridgeId == bridge && parsed.roomId == room);
	// Either order, any case of the scheme, a browser's trailing slashes.
	CHECK(ParseRoomLink("ember://room/open?room=" + room + "&bridge=" + bridge).roomId == room);
	CHECK(ParseRoomLink("EMBER://ROOM/OPEN/?bridge=" + bridge + "&room=" + room + "/").Valid());
	CHECK(ParseRoomLink("Ember://Room/Open?bridge=" + bridge + "&room=" + room).bridgeId == bridge);
	const std::string refused[] = {
		"", "ember://room/open", "ember://room/open?", "ember://room/open?bridge=" + bridge, "ember://room/open?room=" + room,
		link + "&extra=1", link + "&room=" + room, "ember://room/open?bridge=" + bridge + "&bridge=" + bridge,
		"ember://room/open?room=" + room + "&room=" + room, link + "#x", link + " ", link + "\n", " " + link,
		"ember://room/open?bridge=" + bridge + "&room=" + room.substr(0, 31),
		"ember://room/open?bridge=" + bridge + "&room=" + room + "0",
		"ember://room/open?bridge=" + bridge + "&room=0123456789ABCDEF0123456789ABCDEF",
		"ember://room/open?bridge=" + bridge + "&room=0123456789abcdef0123456789abcdeg",
		"ember://room/open?bridge=" + bridge + "&room=" + bridge, "ember://room/open?bridge=" + bridge + "&room=" + Match,
		"ember://room/open?bridge=" + bridge + "&room=0123456789abcdef0123456789abcde%66",
		"ember://room/open?bridge=BRG_0DBC0598-2312-4CE3-9DF8-E160330565E6&room=" + room,
		"ember://room/open?bridge=brg_0dbc0598-2312-3ce3-9df8-e160330565e6&room=" + room,
		"ember://room/open?bridge=" + std::string(Match) + "&room=" + room, "ember://room/open?bridge=" + room + "&room=" + room,
		"ember://room/open?bridge=" + bridge + "&match=" + room, "ember://room/open?Bridge=" + bridge + "&room=" + room,
		"ember://room/open?bridge=" + bridge + "&&room=" + room, "ember://room/open?bridge==" + bridge + "&room=" + room,
		"ember://room/open?bridge=" + bridge + "&handoff=" + room, "ember://room/open?bridge=" + bridge + "&room=",
		"ember://room/join?bridge=" + bridge + "&room=" + room, "ember://room/openx?bridge=" + bridge + "&room=" + room,
		"ember://user@room/open?bridge=" + bridge + "&room=" + room, "ember://room:80/open?bridge=" + bridge + "&room=" + room,
		"ember://room/open/../open?bridge=" + bridge + "&room=" + room, "ember:room/open?bridge=" + bridge + "&room=" + room,
		"ember://tournament/open?bridge=" + bridge + "&room=" + room, "ember://tournament/open?bridge=" + bridge + "&match=" + Match,
		"ember://discord/connect?bridge=" + bridge, "ember://join/7K3M-0X1R-T9PZ", link + std::string(200, 'A'),
	};
	for (const auto& uri : refused) CHECK(!ParseRoomLink(uri).Valid());
	std::string nul = link;
	nul.insert(nul.begin() + 20, '\0');
	CHECK(!ParseRoomLink(nul).Valid());
	// The page's own link, as its Copy button gives it.
	const std::string page = std::string(RoomPagePrefix()) + bridge + "/" + room;
	CHECK(ParseRoomPageLink(page).roomId == room && ParseRoomPageLink(page).bridgeId == bridge);
	// The link a room shares reads back as the room, through the pasted form too.
	CHECK(RoomPageUrl(bridge, room) == page);
	CHECK(ParseRoomPasted(RoomPageUrl(bridge, room)).bridgeId == bridge && ParseRoomPasted(RoomPageUrl(bridge, room)).roomId == room);
	CHECK(RoomPageUrl("", room).empty() && RoomPageUrl(bridge, "").empty() && RoomPageUrl(bridge, "b").empty() && RoomPageUrl("brg_1", room).empty());
	CHECK(ParseRoomPageLink("HTTPS://EmberNetplay.link/R#" + bridge + "/" + room + "/").Valid());
	const std::string refusedPages[] = {
		"https://embernetplay.link/r#", "https://embernetplay.link/r#" + bridge, "https://embernetplay.link/r#" + room,
		"https://embernetplay.link/r#" + room + "/" + bridge, "https://embernetplay.link/r#" + bridge + "/" + Match,
		"https://embernetplay.link/r#" + bridge + "/" + room.substr(0, 31), "https://embernetplay.link/r#" + bridge + "/" + room + "0",
		"https://embernetplay.link/r#" + bridge + "/0123456789ABCDEF0123456789ABCDEF",
		"https://embernetplay.link/m#" + bridge + "/" + room, "https://embernetplay.link/j#" + bridge + "/" + room,
		"https://embernetplay.link/start#" + bridge, "https://example.com/r#" + bridge + "/" + room,
		"http://embernetplay.link/r#" + bridge + "/" + room, "https://embernetplay.link/r/" + bridge + "/" + room,
		page + "/x", page + " x", page + "?x=1", "https://embernetplay.link/r#" + bridge + "//" + room,
		"https://embernetplay.link/r#" + bridge + "/%30" + room.substr(1), "https://embernetplay.link/r#" + bridge + "/" + room + std::string(200, 'A'),
	};
	for (const auto& text : refusedPages) CHECK(!ParseRoomPageLink(text).Valid());
	// Pasted text may have spaces or quotes around either link.
	CHECK(ParseRoomPasted("\"" + link + "\"").roomId == room);
	CHECK(ParseRoomPasted("  " + page + " ").bridgeId == bridge);
	CHECK(ParseRoomPasted(" \"" + page + "/\" ").roomId == room);
	CHECK(!ParseRoomPasted("").Valid() && !ParseRoomPasted("hello").Valid() && !ParseRoomPasted(room).Valid());
	CHECK(!ParseRoomPasted("a " + link).Valid() && !ParseRoomPasted(link + " b").Valid());
	// A room link is no match, connect or room-code link, and none of them is a room link.
	const std::string match = "ember://tournament/open?bridge=" + bridge + "&match=" + Match;
	CHECK(!ParseLink(link).Valid() && !ParsePasted(link).Valid() && !ParsePasted(page).Valid());
	CHECK(ParseConnectLink(link).empty() && ParseConnectPasted(link).empty() && ParseConnectPasted(page).empty());
	CHECK(ParseUri(link).empty());
	CHECK(!ParseRoomPasted(match).Valid() && !ParseRoomPasted(std::string(PagePrefix()) + bridge + "/" + Match).Valid());
	CHECK(!ParseRoomPasted("ember://discord/connect?bridge=" + bridge).Valid());
}

// What chat apps wrap around a pasted link comes off; the link itself stays as it was.
static void TestPastedTextIsTidied() {
	using sf4e::pasted_link::Tidied;
	using namespace sf4e::tournament_link;
	const std::string shortLink = "https://embernetplay.link/j#7K3M-0X1R-T9PZ";
	const std::string zeroWidth = "\xE2\x80\x8B", bom = "\xEF\xBB\xBF", nbsp = "\xC2\xA0", rlm = "\xE2\x80\x8F";
	CHECK(Tidied(shortLink) == shortLink);
	CHECK(Tidied(shortLink + "\r\n") == shortLink && Tidied("\t" + shortLink + " ") == shortLink);
	CHECK(Tidied(bom + shortLink + zeroWidth) == shortLink && Tidied(nbsp + shortLink + rlm + nbsp) == shortLink);
	CHECK(Tidied("https://embernetplay.link/j#7K3M" + zeroWidth + "-0X1R-T9PZ") == shortLink);
	CHECK(Tidied("<" + shortLink + ">") == shortLink && Tidied("(" + shortLink + ").") == shortLink && Tidied("\"" + shortLink + "\",") == shortLink);
	// Steam's link filter and its escaped '#'.
	CHECK(Tidied("https://steamcommunity.com/linkfilter/?u=https%3A%2F%2Fembernetplay.link%2Fj%237K3M-0X1R-T9PZ") == shortLink);
	CHECK(Tidied("https://steamcommunity.com/linkfilter/?url=https%3A%2F%2Fembernetplay.link%2Fj%237K3M-0X1R-T9PZ&x=1") == shortLink);
	CHECK(Tidied("https://embernetplay.link/j%237K3M-0X1R-T9PZ") == shortLink);
	// Escapes elsewhere, and text around the link, are left for the parsers to refuse.
	CHECK(Tidied("https://example.com/j%237K3M") == "https://example.com/j%237K3M");
	CHECK(Tidied(shortLink + "%23") == shortLink + "%23");
	CHECK(Tidied("https://steamcommunity.com/linkfilter/?u=https%3A%2F%2Fembernetplay.link%2Fj%237K3M%0A") ==
		"https://steamcommunity.com/linkfilter/?u=https%3A%2F%2Fembernetplay.link%2Fj%237K3M%0A");
	// A no-break space between words stays one; only invisible marks go from inside.
	CHECK(Tidied("7K3M" + nbsp + "0X1R") == "7K3M" + nbsp + "0X1R");
	CHECK(Tidied("join me " + shortLink) == "join me " + shortLink);
	CHECK(Tidied("sf4e3:AbC-_9") == "sf4e3:AbC-_9" && Tidied("") == "" && Tidied(zeroWidth + " ") == "");
	// A room link pasted with a line end, from Steam, or with its '#' escaped.
	const std::string bridge = Bridge, room = Room, page = std::string(RoomPagePrefix()) + bridge + "/" + room;
	CHECK(ParseRoomPasted(page + "\r\n").roomId == room);
	CHECK(ParseRoomPasted("https://embernetplay.link/r%23" + bridge + "/" + room).roomId == room);
	CHECK(ParseRoomPasted("https://steamcommunity.com/linkfilter/?u=https%3A%2F%2Fembernetplay.link%2Fr%23" + bridge + "%2F" + room).bridgeId == bridge);
}

static void TestOnlyTheConnectLinkIsAccepted() {
	using namespace sf4e::tournament_link;
	const std::string bridge = Bridge, link = "ember://discord/connect?bridge=" + bridge;
	CHECK(ParseConnectLink(link) == bridge);
	CHECK(ParseConnectLink("EMBER://DISCORD/CONNECT/?bridge=" + bridge + "/") == bridge);
	const std::string refused[] = {
		"", "ember://discord/connect", "ember://discord/connect?", "ember://discord/connect?bridge=",
		link + "&extra=1", link + "&bridge=" + bridge, link + "#x", link + " ", link + "\n",
		"ember://discord/connect?bridge=" + bridge.substr(0, 39), "ember://discord/connect?bridge=" + std::string(Match),
		"ember://discord/connect?bridge=BRG_0DBC0598-2312-4CE3-9DF8-E160330565E6",
		"ember://discord/connect?bridge=brg%5F0dbc0598-2312-4ce3-9df8-e160330565e6",
		"ember://discord/connect?Bridge=" + bridge, "ember://discord/connect?match=" + bridge,
		"ember://discord/connectx?bridge=" + bridge, "ember://discord/remove?bridge=" + bridge,
		"ember://user@discord/connect?bridge=" + bridge, "ember://tournament/open?bridge=" + bridge,
		"https://embernetplay.link/start#" + bridge, link + std::string(200, 'A'),
	};
	for (const auto& uri : refused) CHECK(ParseConnectLink(uri).empty());
	std::string nul = link;
	nul.insert(nul.begin() + 30, '\0');
	CHECK(ParseConnectLink(nul).empty());
	// A connect link is neither a room nor a match link.
	CHECK(ParseUri(link).empty() && !ParseLink(link).Valid());
	// Pasted: the page's own link, as its Copy button gives it, or the ember:
	// link, with spaces or quotes around either.
	const std::string page = std::string(ConnectPagePrefix()) + bridge;
	CHECK(ParseConnectPasted(page) == bridge && ParseConnectPasted(" \"" + page + "/\" ") == bridge);
	CHECK(ParseConnectPasted("HTTPS://EmberNetplay.link/START#" + bridge) == bridge);
	CHECK(ParseConnectPasted("\"" + link + "\"") == bridge);
	// The site's name a site sends after the bridge ID is read past, escaped
	// as a browser or mail client copies it.
	const std::string named[] = {
		page + "/BluMint", " \"" + page + "/BluMint/\" ", page + "/x", page + "/Start.gg%20EU",
		page + "/BluMint%20(staging)", page + "/%E3%83%96%E3%83%AB",
	};
	for (const auto& text : named) CHECK(ParseConnectPasted(text) == bridge);
	const std::string refusedPages[] = {
		"", "hello", bridge, "https://embernetplay.link/start", "https://embernetplay.link/start#",
		"https://embernetplay.link/start#" + std::string(Match), "https://embernetplay.link/m#" + bridge,
		"https://example.com/start#" + bridge, "http://embernetplay.link/start#" + bridge, page + " x",
		page + "?x=1", page + "//", page + "/a/b", page + "/Blu Mint", page + "/x\ny",
		"https://embernetplay.link/start#" + bridge.substr(0, 39) + "/BluMint",
		"https://embernetplay.link/start#" + bridge.substr(0, 39), page + "/" + std::string(256, 'A'),
	};
	for (const auto& text : refusedPages) CHECK(ParseConnectPasted(text).empty());
	// A line end a copy picked up after the link is not part of it.
	CHECK(ParseConnectPasted(page + "/x\n") == bridge);
	CHECK(!ParsePasted(page).Valid());
}

#ifdef _WIN32
// The launcher's hand-over to a running game, under names of the test's own.
static void TestARunningGameReceivesTheLink() {
	using sf4e::platform::DeliverJoinLink;
	using sf4e::platform::JoinLinkMailbox;
	const std::wstring id = std::to_wstring(GetCurrentProcessId());
	const std::wstring section = L"Local\\SF4EmberJoinLinkTest" + id, ready = L"Local\\SF4EmberJoinLinkTestReady" + id;
	// No game listening: the launcher hears so.
	CHECK(!DeliverJoinLink("7K3M0X1RT9PZ", section.c_str(), ready.c_str()));
	JoinLinkMailbox mailbox(section.c_str(), ready.c_str());
	CHECK(mailbox.Open());
	CHECK(mailbox.Take().empty());
	CHECK(DeliverJoinLink("7K3M0X1RT9PZ", section.c_str(), ready.c_str()));
	CHECK(mailbox.Take() == "7K3M0X1RT9PZ");
	CHECK(mailbox.Take().empty());
	// The newest of two wins; nothing but a canonical code is sent.
	CHECK(DeliverJoinLink("7K3M0X1RT9PZ", section.c_str(), ready.c_str()));
	CHECK(DeliverJoinLink("ABCDEFGHJKMN", section.c_str(), ready.c_str()));
	CHECK(mailbox.Take() == "ABCDEFGHJKMN");
	CHECK(mailbox.Take().empty());
	CHECK(!DeliverJoinLink("7K3M-0X1R-T9PZ", section.c_str(), ready.c_str()));
	CHECK(!DeliverJoinLink("", section.c_str(), ready.c_str()));
	CHECK(mailbox.Take().empty());
	// A match link travels in its own slot, checked on both ends.
	using sf4e::platform::DeliverMatchLink;
	using sf4e::platform::MatchLinkMailbox;
	const std::wstring matchSection = L"Local\\SF4EmberMatchLinkTest" + id, matchReady = L"Local\\SF4EmberMatchLinkTestReady" + id;
	const auto link = sf4e::tournament_link::Checked(Bridge, Match);
	CHECK(!DeliverMatchLink(link, matchSection.c_str(), matchReady.c_str()));
	MatchLinkMailbox links(matchSection.c_str(), matchReady.c_str());
	CHECK(links.Open() && !links.Take().Valid());
	CHECK(DeliverMatchLink(link, matchSection.c_str(), matchReady.c_str()));
	const auto taken = links.Take();
	CHECK(taken.bridgeId == Bridge && taken.matchId == Match);
	CHECK(!links.Take().Valid());
	sf4e::tournament_link::MatchLink bad = link;
	bad.matchId = "not-a-match";
	CHECK(!DeliverMatchLink(bad, matchSection.c_str(), matchReady.c_str()));
	// Another process of the player's could write the slot; a malformed one is dropped.
	sf4e::platform::MatchLinkSlot forged = {};
	std::memcpy(forged.bridge, Bridge, 40);
	std::memcpy(forged.match, "x", 1);
	CHECK(sf4e::platform::DeliverSlot(forged, matchSection.c_str(), matchReady.c_str()));
	CHECK(!links.Take().Valid());
	// So does a public room link, checked on both ends.
	using sf4e::platform::DeliverPublicRoomLink;
	using sf4e::platform::PublicRoomLinkMailbox;
	const std::wstring roomSection = L"Local\\SF4EmberPublicRoomLinkTest" + id, roomReady = L"Local\\SF4EmberPublicRoomLinkTestReady" + id;
	const auto roomLink = sf4e::tournament_link::CheckedRoom(Bridge, Room);
	CHECK(roomLink.Valid());
	CHECK(!DeliverPublicRoomLink(roomLink, roomSection.c_str(), roomReady.c_str()));
	PublicRoomLinkMailbox roomLinks(roomSection.c_str(), roomReady.c_str());
	CHECK(roomLinks.Open() && !roomLinks.Take().Valid());
	CHECK(DeliverPublicRoomLink(roomLink, roomSection.c_str(), roomReady.c_str()));
	const auto takenRoom = roomLinks.Take();
	CHECK(takenRoom.bridgeId == Bridge && takenRoom.roomId == Room);
	CHECK(!roomLinks.Take().Valid());
	// The newest of two wins.
	CHECK(DeliverPublicRoomLink(roomLink, roomSection.c_str(), roomReady.c_str()));
	CHECK(DeliverPublicRoomLink(sf4e::tournament_link::CheckedRoom(Bridge, "fedcba9876543210fedcba9876543210"), roomSection.c_str(), roomReady.c_str()));
	CHECK(roomLinks.Take().roomId == "fedcba9876543210fedcba9876543210" && !roomLinks.Take().Valid());
	sf4e::tournament_link::RoomLink badRoom = roomLink;
	badRoom.roomId = "not-a-room";
	CHECK(!DeliverPublicRoomLink(badRoom, roomSection.c_str(), roomReady.c_str()));
	badRoom = roomLink;
	badRoom.bridgeId = Match;
	CHECK(!DeliverPublicRoomLink(badRoom, roomSection.c_str(), roomReady.c_str()));
	// Another process of the player's could write the slot: a match ID or a
	// room ID of the wrong length is dropped.
	sf4e::platform::PublicRoomLinkSlot forgedRoom = {};
	std::memcpy(forgedRoom.bridge, Bridge, 40);
	std::memcpy(forgedRoom.room, Match, 40);
	CHECK(sf4e::platform::DeliverSlot(forgedRoom, roomSection.c_str(), roomReady.c_str()));
	CHECK(!roomLinks.Take().Valid());
	std::memset(forgedRoom.room, 'a', sizeof(forgedRoom.room));
	CHECK(sf4e::platform::DeliverSlot(forgedRoom, roomSection.c_str(), roomReady.c_str()));
	CHECK(!roomLinks.Take().Valid());
	// A connect link travels in a slot of its own too.
	using sf4e::platform::ConnectLinkMailbox;
	using sf4e::platform::DeliverConnectLink;
	const std::wstring connectSection = L"Local\\SF4EmberConnectLinkTest" + id, connectReady = L"Local\\SF4EmberConnectLinkTestReady" + id;
	CHECK(!DeliverConnectLink(Bridge, connectSection.c_str(), connectReady.c_str()));
	ConnectLinkMailbox connects(connectSection.c_str(), connectReady.c_str());
	CHECK(connects.Open() && connects.Take().empty());
	CHECK(DeliverConnectLink(Bridge, connectSection.c_str(), connectReady.c_str()));
	CHECK(connects.Take() == Bridge && connects.Take().empty());
	CHECK(!DeliverConnectLink(Match, connectSection.c_str(), connectReady.c_str()));
	sf4e::platform::ConnectLinkSlot forgedConnect = {};
	std::memcpy(forgedConnect.bridge, Match, 40);
	CHECK(sf4e::platform::DeliverSlot(forgedConnect, connectSection.c_str(), connectReady.c_str()));
	CHECK(connects.Take().empty());
}

// The running game's window, for the launcher to bring forward after a hand-over.
static void TestTheLauncherFindsTheGameWindow() {
	using sf4e::platform::GameWindowPublisher;
	using sf4e::platform::GameWindowRecord;
	using sf4e::platform::ReadGameWindow;
	const std::wstring name = L"Local\\SF4EmberGameWindowTest" + std::to_wstring(GetCurrentProcessId());
	GameWindowRecord record{ 1, 1 };
	// No game: nothing to read.
	CHECK(!ReadGameWindow(record, name.c_str()) && record.pid == 0 && record.window == 0);
	GameWindowPublisher publisher(name.c_str());
	// A game whose window is not known yet publishes nothing.
	publisher.Publish(nullptr);
	CHECK(!ReadGameWindow(record, name.c_str()));
	publisher.Publish(reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x1234)));
	CHECK(ReadGameWindow(record, name.c_str()) && record.pid == GetCurrentProcessId() && record.window == 0x1234);
	// A new window replaces the old one.
	publisher.Publish(reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x5678)));
	CHECK(ReadGameWindow(record, name.c_str()) && record.window == 0x5678);
}
#endif

static void TestReplayLinks() {
	using namespace sf4e::replay_link;
	const std::string path = "C:\\Users\\Me\\Documents\\USF4 Replays\\2026-10-05_23-35-03_69991186.usf4replay";
	const std::string link = MakeReplayLink(path);
	CHECK(link.compare(0, 25, "ember://replay/open?file=") == 0 && link.find(' ') == std::string::npos);
	CHECK(ParseReplayLink(link) == path);
	CHECK(ParseReplayLink("EMBER://REPLAY/OPEN?file=D%3A%5Cr%5Cmatch.emberreplay") == "D:\\r\\match.emberreplay");
	// A set's pack is imported, not played.
	CHECK(ParseReplayLink("ember://replay/open?file=D%3A%5Cr%5Cset.EMBERPACK") == "D:\\r\\set.EMBERPACK");
	CHECK(IsSetPack("D:\\r\\set.EMBERPACK") && !IsSetPack("D:\\r\\match.emberreplay") && !IsSetPack(".emberpack"));
	CHECK(ParseReplayLink("ember://replay/open?file=D%3A%5Cr%5Cmatch.txt").empty());
	CHECK(ParseReplayLink("ember://replay/open?file=").empty());
	CHECK(ParseReplayLink("ember://replay/open?file=a%0A.emberreplay").empty());
	CHECK(ParseReplayLink("ember://replay/open?file=a%2.emberreplay").empty());
	CHECK(ParseReplayLink("ember://replay/open?file=a%22b.emberreplay").empty());
	CHECK(ParseReplayLink("ember://join/7K3M-0X1R-T9PZ").empty());
	// Only a file on a drive of this PC: no share, no device path, no stream, no relative path.
	CHECK(ParseReplayLink(MakeReplayLink("\\\\server\\share\\a.emberreplay")).empty());
	CHECK(ParseReplayLink(MakeReplayLink("\\\\?\\C:\\r\\a.emberreplay")).empty());
	CHECK(ParseReplayLink(MakeReplayLink("\\\\.\\pipe\\a.emberreplay")).empty());
	CHECK(ParseReplayLink(MakeReplayLink("//server/share/a.emberreplay")).empty());
	CHECK(ParseReplayLink(MakeReplayLink("C:\\r\\a.txt:x.emberreplay")).empty());
	CHECK(ParseReplayLink(MakeReplayLink("r\\a.emberreplay")).empty());
	CHECK(ParseReplayLink(MakeReplayLink("C:/r/a.emberreplay")) == "C:/r/a.emberreplay");
	CHECK(ParseReplayLink(std::string("ember://replay/open?file=") + std::string(1100, 'a') + ".emberreplay").empty());
}

static void TestResolvedReplayTargets() {
 using namespace sf4e::replay_link;
 const std::string link="C:\\replays\\alias.emberreplay";
 const auto check=[&](const ReplayTarget& target,const std::string& expected) {
  CHECK(ResolveReplayPath(link,[&](const std::string& requested) { CHECK(requested==link);return target; })==expected);
 };
 check(ReplayTarget("D:\\archive\\real.emberreplay",true,true),"D:\\archive\\real.emberreplay");
 check(ReplayTarget("R:\\share\\real.emberreplay",false,true),""); // mapped network drive
 check(ReplayTarget("\\\\server\\share\\real.emberreplay",false,true),""); // junction to network target
 check(ReplayTarget("\\\\?\\UNC\\server\\real.emberreplay",false,true),"");
 check(ReplayTarget("C:\\archive\\directory.emberreplay",true,false),"");
 check(ReplayTarget("C:\\archive\\real.txt",true,true),"");
 check(ReplayTarget{},""); // missing/broken target
 CHECK(ResolveReplayPath(link,[](const std::string&)->ReplayTarget {throw 1;}).empty());
}

int main() {
	TestReplayLinks();
 TestResolvedReplayTargets();
	TestCodesNormalizeLikeTheHelper();
	TestOnlyTheJoinLinkIsAccepted();
	TestAPastedInvitationLinkIsRoutedToJoin();
	TestTheJoinScreenGetsTheShortLink();
	TestOnlyTheTournamentLinkIsAccepted();
	TestOnlyThePublicRoomLinkIsAccepted();
	TestPastedTextIsTidied();
	TestOnlyTheConnectLinkIsAccepted();
#ifdef _WIN32
	TestARunningGameReceivesTheLink();
	TestTheLauncherFindsTheGameWindow();
#endif
	std::printf("join_link_test: all tests passed\n");
	return 0;
}
