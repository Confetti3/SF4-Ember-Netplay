// The UI lab's made-up data (UiLabFixtures.hxx).
#include "UiLabFixtures.hxx"
#include "UiLabNews.hxx"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace uilab {
using namespace sf4e;
// A ShellView with a player, a controller and nothing running.
ui::ShellView FakeView() {
    ui::ShellView view;
    view.controllerReady = view.canChangeController = view.canEditPreferences = view.canEditSelection = view.canChangeUltra = view.canOpenRoom = view.helperReady = true;
    view.controller = "Xbox pad";
    view.preferences.displayName = "FRaccie";
    // This PC's own confirmed online games: fewer than the account's rated games, which the bridge counts from every PC.
    view.preferences.record.wins = 312; view.preferences.record.losses = 198;
    view.automaticCountry = CountryCode::Parsed("BE");
    view.automaticArea = Area::EuropeWest;
    view.selectionSummary = "Ryu / Original / Color 01 / Ultra I";
    // The pick the room's Ultra button and Table options' Ultra row step and open.
    view.fighterName = "Ryu"; view.ultraName = "Ultra I: Metsu Hadoken"; view.ultraSteps = view.colorSteps = true;
    view.selectedPick.fighter = 0; view.selectedPick.ultra = 0;
    // The card's title and icon are the awards worn (the shell shows a worn award only once it is earned), and Home's news is the release check's.
    // The awards come from the points (--profile played reaches levels in most families), the Wins family worn (--screen awards).
    view.preferences.wornTitle = view.preferences.wornIcon = "wins";
    // The installed build, which Home's corner and Help and about name with its kind (VersionLine).
    view.services.installedVersion = "1.5.0";
    // Five releases as the update check lists them (UiLabNews.hxx); --news stress puts a very long one in front.
    view.services.update.news = uilab::NewsReleases();
    // Replays: matches played and watched, the first three a set (newest first).
    auto archive = std::make_shared<std::vector<platform::replays::ArchivedReplay>>();
    const auto replay = [&](const char* file, const char* date, std::uint64_t time, const char* a, const char* b, int fa, int fb, int sa, int sb, bool spectated, bool seen) {
        platform::replays::ArchivedReplay r; r.path = file; r.label = date; r.time = time; r.names[0] = a; r.names[1] = b; r.fighters[0] = fa; r.fighters[1] = fb;
        r.provenance = spectated ? replayfiles::Provenance::Spectated : replayfiles::Provenance::Played; r.watched = seen; r.summary = replayinputs::Summary{}; r.summary->scored = true; r.summary->score[0] = sa; r.summary->score[1] = sb;
        r.summary->rounds = static_cast<std::uint32_t>(sa + sb); r.summary->frames = 60 * 75 * r.summary->rounds; archive->push_back(r);
    };
    replay("C:/replays/4.replay", "2026-10-21 21:14", 5000, "FRaccie", "Player 2", 0, 16, 2, 1, false, false);
    replay("C:/replays/3.replay", "2026-10-21 21:02", 4300, "FRaccie", "Player 2", 0, 16, 0, 2, false, true);
    replay("C:/replays/2.replay", "2026-10-21 20:51", 3600, "Player 2", "FRaccie", 16, 0, 1, 2, false, false);
    replay("C:/replays/1.replay", "2026-10-21 20:30", 1000, "Player 2", "Jimbo", 16, 13, 2, 0, true, false);
    replay("C:/replays/0.replay", "2026-10-20 22:10", 100, "Mo", "Ash", 6, 1, 1, 2, true, true);
    view.replays.archive = archive; view.replays.ready = true;
    return view;
}
// A joined room with four tables, sixteen members and some chat (the render test's sample room).
void JoinRoom(ui::ShellView& view) {
    view.session.room = netplay::RoomState::Joined; view.session.control = netplay::Health::Healthy; view.session.generation.room = 1;
    view.room.roomEpoch = 42; view.room.name = "Friday Night Fights"; view.room.capacity = 16; view.room.host = view.room.localMember = 1;
    view.canEditPreferences = false; view.canReady = true; view.localSlot = 0; view.invitation = "sf4://lab-only";
    for (int i = 0; i < 4; ++i) {
        auto& t = view.room.tables[i]; t.id = i; t.revision = 1;
        t.phase = i == 0 ? room::TablePhase::Waiting : i == 1 ? room::TablePhase::Playing : room::TablePhase::Idle;
        if (i < 2) { t.p1 = i * 2 + 1; t.p2 = i * 2 + 2; t.score[0] = i * 2; t.score[1] = i; }
    }
    const char* names[] = {"FRaccie","Akira","Jamie","Alex","Morgan","Riley","Sam","Jordan","Casey","Taylor","Robin","Ash","Sky","Reese","Avery","Drew"};
    const char* countries[] = {"BE","JP","GB","US","FR","DE","NL","BR","KR","ES","IT","PL","CA","MX","SE","AU"};
    for (int i = 1; i <= 16; ++i) {
        room::Member m; m.id = i; m.name = names[i - 1]; m.host = i == 1; m.fighter = (i - 1) * 2; m.mainFighter = (i + 7) % 44;
        m.country = CountryCode::Parsed(countries[i - 1]);
        // Ultra I, II and Double in turn; every fourth player has not shared theirs.
        m.ultra = i % 4 == 0 ? -1 : (i - 1) % 3;
        if (i <= 4) { m.table = (i - 1) / 2; m.seat = (i - 1) % 2; m.status = i < 3 ? room::MemberStatus::Seated : room::MemberStatus::Playing; }
        m.link = static_cast<NetworkLink>(i % 3);
        // Sets won and lost in the room, on the cards of those who have played one.
        if (i <= 6) { m.setsWon = static_cast<std::uint16_t>(i % 4); m.setsLost = static_cast<std::uint16_t>(i % 3); }
        // Class marks and pings, as a public room shows them.
        m.badge = i == 2 ? SkillBadge::Developer() : i == 3 ? SkillBadge::Placing() : i < 9 ? SkillBadge::OfClass(static_cast<std::uint8_t>(i), i % 2 == 0) : SkillBadge{};
        // Member 2 is the opponent, checked below; member 3 is measured through a relay, member 5 not measured yet.
        if (i > 1) { session::MemberLatency l; l.incarnation = m.incarnation; l.state = i == 5 ? session::MemberLatency::State::Measuring : session::MemberLatency::State::Value; l.rttMs = i == 5 ? 0 : 20 + i * 13 % 190; l.relay = i % 3 == 0; view.memberLatency[m.id] = l; }
        view.room.members.push_back(m);
    }
    // This PC's connection check against its opponent (member 2): direct, 9 ms, 1.2 ms jitter, so their row shows the match's own figure.
    view.probeStatus = "ready"; view.recommendedDelay = 2; view.probeRoute = sf4e::RouteKind::Direct; view.probeP50Us = 9000; view.probeP95Us = 11000; view.probeJitterUs = 1200;
    const char* chat[] = {"Welcome! Grab a table or join a queue.", "Good games. I'll watch the next one.", "Ready for another set?", "Let's run it back!"};
    for (int i = 0; i < 12; ++i) view.room.chat.push_back({static_cast<std::uint64_t>(i + 1), static_cast<room::MemberId>(i % 16 + 1), chat[i % 4]});
}
// An Arcade or King of the hill room (Arcade.dc.html): nine members at
// cabinets in four pairs that need not be neighbours, and one waiting. In
// Arcade this PC's pair has finished a set and its opponent chose Rematch; in
// King of the hill every pair plays and Player 2 holds the top slot.
// --seats picks another state instead: empty, alone, duo, apart, rematch, full.
void ArcadeRoom(ui::ShellView& view, room::RoomType type, const std::string& seats) {
    JoinRoom(view);
    const bool full = seats == "full";
    view.room.type = type; view.room.name = type == room::RoomType::King ? "King of the hill" : "FRaccie's arcade"; view.room.members.resize(full ? 16 : 9);
    const char* names[] = {"FRaccie", "Player 2", "Jimbo", "Deck01", "Ash", "Mo", "Lena", "TJ", "Rook", "Sven", "Marn", "Kaz", "Nia", "Otto", "Yui", "Bram"};
    for (auto& m : view.room.members) { m.id = static_cast<room::MemberId>(&m - view.room.members.data() + 1); m.name = names[m.id - 1]; m.table = m.seat = -1; m.status = room::MemberStatus::Idle; }
    for (std::size_t i = 0; i < room::TableCount; ++i) view.room.tables[i] = {}, view.room.tables[i].id = static_cast<std::uint8_t>(i), view.room.tables[i].revision = 1;
    const bool king = type == room::RoomType::King;
    // Cabinet, member, table, seat, streak.
    const int arcade[][5] = {{0, 2, 0, 0, 0}, {9, 3, 0, 1, 0}, {2, 4, 1, 0, 0}, {5, 5, 1, 1, 0}, {3, 6, 4, 0, 0}, {6, 7, 2, 0, 0}, {14, 8, 2, 1, 0}, {11, 1, 3, 0, 0}, {12, 9, 3, 1, 0}};
    const int hill[][5] = {{0, 2, 0, 0, 5}, {8, 3, 0, 1, 0}, {2, 4, 1, 0, 2}, {3, 5, 1, 1, 0}, {5, 6, 2, 0, 3}, {13, 7, 2, 1, 0}, {10, 8, 3, 0, 1}, {15, 9, 3, 1, 0}, {6, 1, 4, 0, 1}};
    std::vector<std::array<int, 5>> list;
    for (int k = 0; k < 9; ++k) list.push_back({(king ? hill : arcade)[k][0], (king ? hill : arcade)[k][1], (king ? hill : arcade)[k][2], (king ? hill : arcade)[k][3], (king ? hill : arcade)[k][4]});
    if (seats == "empty") list.clear();
    else if (seats == "alone") list = {{0, 1, 0, 0, 0}};
    else if (seats == "duo" || seats == "rematch") list = {{0, 1, 0, 0, king ? 3 : 0}, {1, 2, 0, 1, 0}};
    else if (seats == "apart") list = {{0, 1, 0, 0, king ? 2 : 0}, {15, 2, 0, 1, 0}};
    else if (full) { list.clear(); for (int k = 0; k < 16; ++k) list.push_back({k, k + 1, k / 2, k % 2, king && k % 2 == 0 ? 8 - k / 2 : 0}); }
    for (const auto& c : list) {
        auto& t = view.room.tables[c[2]]; auto& m = view.room.members[c[1] - 1];
        (c[3] ? t.p2 : t.p1) = m.id;
        view.room.cabinets[c[0]] = m.id; view.room.streaks[c[0]] = static_cast<std::uint16_t>(c[4]);
        m.table = static_cast<std::int8_t>(c[2]); m.seat = static_cast<std::int8_t>(c[3]);
    }
    for (auto& t : view.room.tables) {
        if (!t.p1 && !t.p2) continue;
        t.phase = t.p1 && t.p2 && t.id != 3 ? room::TablePhase::Playing : t.p1 && t.p2 ? room::TablePhase::Waiting : room::TablePhase::Idle;
        if (king && t.p1 && t.p2) t.phase = room::TablePhase::Playing;
        for (const auto id : {t.p1, t.p2}) if (id) view.room.members[id - 1].status = t.phase == room::TablePhase::Playing ? room::MemberStatus::Playing : room::MemberStatus::Seated;
    }
    view.room.tables[0].score[0] = 1; view.room.tables[2].score[0] = 2; view.room.tables[2].score[1] = 1;
    if (seats == "rematch") { view.room.tables[0].phase = room::TablePhase::Waiting; view.room.tables[0].deciding = true; view.room.tables[0].rematch[1] = true; view.room.tables[0].score[0] = 2; }
    else if (!seats.empty()) { if (king) view.room.topSlot = list.empty() ? -1 : 0; }
    if (full) for (std::size_t k = 0; k < room::TableCount; ++k) view.room.tables[k].score[0] = static_cast<std::uint32_t>(k % 3), view.room.tables[k].score[1] = static_cast<std::uint32_t>(k % 2);
    else if (king) { view.room.topSlot = 0; view.room.tables[3].score[1] = 1; }
    else { view.room.tables[3].deciding = true; view.room.tables[3].rematch[1] = true; view.room.tables[4].waitingSince = 1; }
    for (auto& line : view.room.chat) line.sender = static_cast<room::MemberId>((line.sender - 1) % view.room.members.size() + 1);
}
// --points: the cards of the room's members, by token (Member::card). The others' points are made up from their
// fighter and main; the local member has no token, so the board reads their own points (--profile) as it would.
void RoomPoints(ui::ShellView& view, bool listed, const std::string& relationState, bool supporter) {
    view.room.serverOwned = listed;
    constexpr std::uint64_t starts[netplay::levels::TierCount] = {0, 200, 700, 1500, 2500};
    const std::uint64_t spread[] = {3480, 1986, 860, 412, 230, 86, 19};
    // The friends' cards (--friends) stay beside the members'.
    auto cards = view.memberCards ? std::make_shared<netplay::levels::CardMap>(*view.memberCards) : std::make_shared<netplay::levels::CardMap>();
    for (auto& m : view.room.members) {
        if (m.id == view.room.localMember) continue;
        m.card = CardToken::Parsed("c1.lab" + std::to_string(m.id));
        if (m.name == "Riley") continue;
        netplay::levels::Card card;
        std::map<int, std::uint64_t> played{{m.fighter, spread[m.id % 7]}, {m.mainFighter, spread[(m.id + 3) % 7]}, {(m.id * 5) % 44, 41}};
        // Akira has played nothing: a card is still public, at 0.
        if (m.name == "Akira") played.clear();
        std::uint64_t account = 0;
        for (const auto& one : played) {
            std::uint8_t tier = 0;
            while (tier + 1 < netplay::levels::TierCount && one.second >= starts[tier + 1]) ++tier;
            card.fighters.push_back({static_cast<std::uint8_t>(one.first), one.second, tier});
            account += one.second;
        }
        card.account = {account, 0};
        card.awards.games = m.id % 2 ? 100u : 10u; card.awards.wins = 50; card.awards.bestStreak = 5; card.awards.peakClass = 3 + m.id % 6;
        using netplay::levels::Relation;
        static const Relation relations[] = {Relation::None, Relation::Friend, Relation::Sent, Relation::Received, Relation::Blocked};
        card.relation = relations[m.id % 5];
        // --relation none|friend|sent|received|blocked: every member stands that way with the player (the post-match prompt's Add friend).
        static const char* const words[] = {"none", "friend", "sent", "received", "blocked"};
        for (std::size_t kind = 0; kind < 5; ++kind)
            if (relationState == words[kind]) card.relation = relations[kind];
        // What a bridge offering profiles adds: the name, how they play, what they wear and the record with the viewer. Riley wears a
        // family nobody reached (drawn at no level), and Akira shows no chips.
        card.name = m.name;
        card.hasStyle = m.name != "Akira";
        card.style.device = static_cast<netplay::profiles::Device>(1 + m.id % 4);
        card.style.link = m.id % 2 ? netplay::profiles::Link::Wired : netplay::profiles::Link::WiFi;
        card.style.area = Area::EuropeWest;
        card.style.looking = static_cast<std::uint8_t>(m.id % 2 ? netplay::profiles::LookingLongSets | netplay::profiles::LookingTeach : netplay::profiles::LookingRanked);
        card.worn.title = "wins"; card.worn.icon = m.id % 3 ? "streak" : "friends";
        card.awards.rival = 12; card.awards.opponents = 30;
        card.hasSince = true; card.since = 1740787200;
        // --supporter: member 4's card carries the role, as the bridge sends it.
        card.supporter = supporter && m.id == 4;
        card.hasVersus = m.id % 2 == 0; card.versus.won = 3; card.versus.lost = 5; card.versus.lastAt = 1700000000 - 7200;
        (*cards)[m.card.ToString()] = card;
    }
    view.memberCards = cards;
}
// A trusted Ember ID and a relay in Europe; PublicRooms lists rooms once asked.
void PublicLab(ui::ShellView& view) {
    auto& id = view.identity;
    id.known = true; id.state = "ready"; id.emberId = "emb1_lab"; id.bridges = {{"brg_1", "https://bridge.example", "Example"}};
    view.netReport.reported = view.netReport.relayConnected = view.netReport.udp = true; view.netReport.relay = "euc1"; view.netReport.nat = NatClass::Open;
}
void PublicRooms(ui::ShellView& view) {
    const auto room = [](const char* id, const char* name, const char* host, Area area, unsigned members, unsigned capacity, unsigned playing) {
        netplay::publicrooms::Room r; r.id = id; r.name = name; r.hostName = host; r.area = area; r.members = members; r.capacity = capacity; r.playing = playing;
        r.hasDetails = true; r.setFormat = 2; r.rotation = 0; r.createdAt = 100; r.type = room::RoomType::Classic;
        for (unsigned i = 0; i < members; ++i) r.fighters.push_back(static_cast<int>(i * 5 % 44));
        return r;
    };
    auto& list = view.publicRooms;
    list.bridge = "brg_1"; list.loading = false; list.listedAt = 1300; ++list.listed;
    // Rooms in the player's area (Europe West), next to it, far from it, and one whose creator hid theirs.
    list.rooms = {room("a", "EU Monday Night Fights", "Player 2", Area::EuropeWest, 6, 8, 2), room("b", "Ultra only, AE2012 welcome", "Daigo-fan", Area::EuropeEast, 3, 4, 1),
        room("c", "Beginners, ask anything", "Sven", Area::None, 2, 12, 0), room("d", "East coast casuals", "Marn", Area::NaEast, 8, 8, 3), room("e", "Tokyo late night", "Kaz", Area::EastAsia, 5, 10, 2)};
    // Each type of room on the board: Arcade cabinets and a King of the hill among the Classic tables.
    list.rooms[0].type = room::RoomType::Arcade; list.rooms[4].type = room::RoomType::King;
    // Quick join's facts (docs/design/QUICK_JOIN.md): a range of classes, one class alone, and none listed.
    list.rooms[0].classes = {0, 3, 4, 5, 6, 7};
    list.rooms[1].classes = {6, 6, 6}; list.rooms[1].waiting = {{6, Area::EuropeEast}};
    list.rooms[3].classes = {2, 4, 7, 8, 9, 9, 10, 10};
}
// --archive full|more|loading|failed|unsupported|empty|nobridge: the public replay archive on a trusted service, as
// Replays' Archive tab reads it (--screen replay-archive): a tournament set with the bridge's score, online matches of
// two players (one with each side's flag and class) and one player's session, newest first. more: a next page is loading;
// nobridge: no service is set up, so the tab says to set up the Ember ID.
void Archive(ui::ShellView& view, const std::string& state) {
    namespace ar = netplay::archive;
    view.replays.ready = true;
    view.preferences.classEmblems = true;
    if (state == "nobridge") return;
    auto& id = view.identity;
    id.known = true; id.state = "ready"; id.emberId = "emb1_lab"; id.fingerprint = "lab";
    id.bridges = {{"brg_1", "https://bridge.example", "Example"}};
    auto& status = view.archiveBrowse;
    status.bridge = "brg_1";
    status.state = state == "loading" ? ar::Status::State::Loading : state == "failed" ? ar::Status::State::Failed :
        state == "unsupported" ? ar::Status::State::Unsupported : ar::Status::State::Listed;
    if (state == "failed") status.error = "bridge_unreachable";
    if (state == "unsupported") status.error = ar::Unsupported;
    ++status.revision;
    if (status.state != ar::Status::State::Listed) return;
    unsigned counter = 0;
    const auto game = [&](std::uint64_t at, const char* a, const char* b, int fighterA, int fighterB, const char* countryA, const char* countryB, int classA, int classB) {
        ar::Game g;
        char digest[80]; std::snprintf(digest, sizeof(digest), "%064x", ++counter);
        g.digest = digest; g.url = std::string("https://archive.example/games/") + digest + ".emberreplay";
        g.savedAt = at; g.size = 90000;
        g.names = {{a, b}}; g.fighters = {{fighterA, fighterB}}; g.countries = {{countryA, countryB}}; g.classes = {{classA, classB}};
        return g;
    };
    auto listing = std::make_shared<ar::Listing>();
    const std::uint64_t now = 1700000000;
    for (const std::uint64_t at : {now - 5400, now - 4800, now - 4200}) {
        auto g = game(at, "Player 1", "Player 2", at % 3 ? 17 : 0, 12, "BE", "GB", 8, 0);
        g.set = "emt_a"; g.event = "Sample Cup"; g.round = "Top 8"; g.phase = "Winners";
        listing->games.push_back(g);
    }
    listing->sets["emt_a"].score = {{2, 1}};
    listing->games.push_back(game(now - 3000, "Player 3", "Player 4", 2, 5, "JP", "NL", 10, 6));
    listing->games.push_back(game(now - 2700, "Player 4", "Player 3", 5, 2, "NL", "JP", 6, 10));
    for (const std::uint64_t at : {now - 9000, now - 8000, now - 7000})
        listing->games.push_back(game(at, "Player 5", "", 9 + static_cast<int>(at % 4), 20, "GB", "", 4, 0));
    listing->games.push_back(game(now - 20000, "Player 6", "Player 7", 33, 21, "GB", "GB", 0, 0));
    std::sort(listing->games.begin(), listing->games.end(), [](const ar::Game& a, const ar::Game& b) { return a.savedAt > b.savedAt; });
    listing->events = {"Sample Cup"}; listing->countries = {"BE", "GB", "JP", "NL"};
    listing->total = 5200; listing->matching = state == "empty" ? 0 : 5200;
    if (state == "empty") listing->games.clear();
    if (state == "more") listing->next = "1700000000.0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    status.loadingMore = state == "more";
    status.listing = listing;
}
// --sets full|few|none|loading|failed|unsupported: the player's recent sets as the Card tab asks the archive for them (the
// profile's second slot, by the name Player 1), on a trusted service. full: six sets, a tournament set among online ones;
// few: two; none: the archive holds none under the name; loading: the first page on its way; failed: unreachable;
// unsupported: the service keeps no archive. Without it --profile reads full.
void ProfileSets(ui::ShellView& view, const std::string& state, const std::string& player) {
    namespace ar = netplay::archive;
    view.replays.ready = true;
    view.preferences.classEmblems = true;
    view.unixNow = 1700100000;
    auto& id = view.identity;
    id.known = true; id.state = "ready"; id.emberId = "emb1_lab"; id.fingerprint = "lab";
    id.bridges = {{"brg_1", "https://bridge.example", "Example"}};
    auto& status = view.profileSets;
    status.bridge = "brg_1";
    status.filter = ar::Filter::Named(player);
    status.state = state == "loading" ? ar::Status::State::Loading : state == "failed" ? ar::Status::State::Failed :
        state == "unsupported" ? ar::Status::State::Unsupported : ar::Status::State::Listed;
    if (state == "failed") status.error = "bridge_unreachable";
    if (state == "unsupported") status.error = ar::Unsupported;
    ++status.revision;
    if (status.state != ar::Status::State::Listed) return;
    unsigned counter = 0;
    const auto game = [&](std::uint64_t at, const char* a, const char* b, int fighterA, int fighterB, const char* countryA, const char* countryB, int classA, int classB) {
        ar::Game g;
        char digest[80]; std::snprintf(digest, sizeof(digest), "%064x", ++counter);
        g.digest = digest; g.url = std::string("https://archive.example/games/") + digest + ".emberreplay";
        g.savedAt = at; g.size = 90000;
        g.names = {{a, b}}; g.fighters = {{fighterA, fighterB}}; g.countries = {{countryA, countryB}}; g.classes = {{classA, classB}};
        return g;
    };
    auto listing = std::make_shared<ar::Listing>();
    const std::uint64_t now = view.unixNow;
    if (state != "none") {
        // Online sets: games of the same two players within half an hour are one set.
        for (const std::uint64_t at : {now - 7200, now - 6900, now - 6600}) listing->games.push_back(game(at, player.c_str(), "Player 7", 0, 20, "DE", "US", 8, 8));
        listing->games.push_back(game(now - 90000, "Player 4", player.c_str(), 12, 0, "SE", "DE", 6, 8));
        if (state != "few") {
            for (const std::uint64_t at : {now - 200000, now - 199500}) listing->games.push_back(game(at, player.c_str(), "Player 9", 0, 3, "DE", "JP", 8, 0));
            for (const std::uint64_t at : {now - 400000, now - 399000}) {
                auto g = game(at, "Player 8", player.c_str(), 5, 0, "FR", "DE", 6, 8);
                g.set = "emt_a"; g.event = "Weekly 12"; g.round = "Top 8"; g.phase = "Winners";
                listing->games.push_back(g);
            }
            listing->sets["emt_a"].score = {{1, 2}};
            listing->games.push_back(game(now - 500000, player.c_str(), "Player 5", 0, 7, "DE", "GB", 8, 7));
            listing->games.push_back(game(now - 600000, "Player 6", player.c_str(), 21, 0, "ES", "DE", 5, 8));
        }
    }
    std::sort(listing->games.begin(), listing->games.end(), [](const ar::Game& a, const ar::Game& b) { return a.savedAt > b.savedAt; });
    status.listing = listing;
}
// An Ember ID on a trusted service (lab --rankings), and Rankings' answers from
// it: FRaccie at B+ and listed, a board of sixteen by class as the design board,
// the account points board with FRaccie in it, and FRaccie's settled rating.
void Rankings(ui::ShellView& view) {
    auto& id = view.identity;
    id.known = true; id.state = "ready"; id.emberId = "emb1_lab"; id.fingerprint = "lab";
    id.bridges = {{"brg_1", "https://bridge.example", "Example"}};
    auto& r = view.rankings;
    r.bridge = "brg_1"; r.emberId = id.emberId;
    auto& s = r.standing.value;
    s.kind = netplay::rankings::Standing::Kind::Ranked; s.classesShown = true; s.badge = SkillBadge::OfClass(8, true);
    s.listed = true; s.listing = {"FRaccie", CountryCode::Parsed("BE")};
    r.standing.loaded = true; r.standing.revision = r.standing.finished = 1;
    const std::tuple<const char*, const char*, int> players[] = {{"Shoryu_Ken","JP",10},{"Vulpecula","FR",10},{"MrPalm","US",9},{"Kaido","KR",9},
        {"TigerKnee","GB",9},{"NightOwl","MX",8},{"Rekka","BR",8},{"Pudding","NL",8},{"Gief4Life","PL",7},{"Tandem","DE",7},{"Ochre","CA",6},
        {"FRaccie","BE",6},{"Sonic Hurricane","ES",6},{"Aegis","IT",6},{"Bunbun","SE",5},{"Ninety9","US",5}};
    auto board = std::make_shared<std::vector<netplay::rankings::BoardEntry>>();
    for (const auto& p : players)
        board->push_back({{std::get<0>(p), CountryCode::Parsed(std::get<1>(p))}, static_cast<std::uint8_t>(std::get<2>(p)), std::string(std::get<0>(p)) == "FRaccie"});
    r.board.value = board; r.board.loaded = true; r.board.revision = r.board.finished = 1;
    auto points = std::make_shared<netplay::rankings::PointsBoard>();
    std::uint64_t value = 48210;
    for (std::size_t i = 0; i < std::size(players); ++i, value = value * 83 / 100) {
        const auto& p = players[i];
        const std::uint8_t tier = value >= 10000 ? 4 : value >= 5000 ? 3 : value >= 2000 ? 2 : value >= 500 ? 1 : 0;
        points->lines.push_back({static_cast<std::uint32_t>(i + 1), {std::get<0>(p), CountryCode::Parsed(std::get<1>(p))},
            static_cast<std::uint8_t>(std::get<2>(p)), value, tier, i % 3 ? std::string("card_") + std::get<0>(p) : std::string()});
    }
    points->total = 1342;
    r.points.value = points; r.points.loaded = true; r.points.revision = r.points.finished = 1;
    netplay::rankings::OwnRating own;
    own.takesPart = own.settled = true;
    own.rating = 1712.4; own.deviation = 58.3; own.volatility = 0.061; own.band = 6;
    own.upAt = 1750.0; own.downBelow = 1650.0; own.faintInDays = 23;
    own.playedAt = static_cast<std::uint64_t>(std::time(nullptr)) - 3 * 3600;
    const std::tuple<double, int> opponents[] = {{1450,3},{1580,5},{1700,6},{1790,7},{1920,8},{2080,10}};
    for (const auto& [opponent, band] : opponents) {
        const double expected = 1 / (1 + std::pow(10.0, (opponent - own.rating) / 400));
        own.examples.push_back({opponent, static_cast<std::uint8_t>(band), {1.0, 32 * (1 - expected)}, {1.0, -32 * expected}});
    }
    r.rating.value.rating = own; r.rating.loaded = true; r.rating.revision = r.rating.finished = 1;
}
// --profile played|fresh|sixty|one|five|noaccount|unavailable|noservice|loading|unreachable: the
// player's points as the card and the Fighters tab show them (--screen card or fighters).
// played: twelve fighters, the main (Ryu) at 1986 points; one: the main alone; five: the main and
// four others; fresh: counted, none played yet; sixty: the main in the top tier (the name is kept
// from the levels); noservice: the Ember ID turned off, so no read of the points is
// ever sent; loading: the first read in flight; unreachable: the first read failed.
void Profile(ui::ShellView& view, const std::string& state) {
    view.preferences.displayName = "Player 1";
    view.preferences.mainFighter = 0;
    // How the card says the player plays (Edit card's choices and what the game measures) and what it shows: Stick, wired in
    // Europe, looking for long sets and a teacher, the Wins family worn as title and Matches as icon, two families chosen.
    view.preferences.cardDevice = 2; view.preferences.cardLooking = netplay::profiles::LookingLongSets | netplay::profiles::LookingTeach;
    view.preferences.wornTitle = "wins"; view.preferences.wornIcon = "matches"; view.preferences.cardPins = {"rank", "wins"};
    view.ownLink = NetworkLink::Wired;
    view.netReport.reported = true; view.netReport.relay = "euc1";
    view.preferences.country = CountryPreference();
    view.automaticCountry = CountryCode::Parsed("DE");
    auto& answer = view.levels;
    answer.loading = state == "loading";
    answer.loaded = !answer.loading && state != "unreachable" && state != "noservice";
    if (state == "unreachable") answer.error = "bridge_unreachable";
    if (state == "noservice") { auto& id = view.identity; id.known = true; id.state = "disabled"; }
    answer.revision = answer.finished = 1;
    if (!answer.loaded) return;
    auto& own = answer.value;
    own.kind = state == "noaccount" ? netplay::levels::Own::Kind::NoAccount : state == "unavailable" ? netplay::levels::Own::Kind::Unavailable : netplay::levels::Own::Kind::Counted;
    if (own.kind != netplay::levels::Own::Kind::Counted) return;
    // The account's frame from its points, on its own tiers (500, 2000, 5000, 10000).
    const auto accountFrame = [&] {
        constexpr std::uint64_t accountStarts[netplay::levels::TierCount] = {0, 500, 2000, 5000, 10000};
        auto& a = own.account;
        a.tier = 0;
        while (a.tier + 1 < netplay::levels::TierCount && a.points >= accountStarts[a.tier + 1]) ++a.tier;
        a.floor = accountStarts[a.tier];
        a.next = a.tier + 1 < netplay::levels::TierCount ? accountStarts[a.tier + 1] : 0;
    };
    if (state == "fresh") { accountFrame(); return; }
    // The lab stands in for the bridge, which decides tiers: Ash from 0, Copper from 200, Silver from 700, Gold
    // from 1500, Ember from 2500. A point is a game, and a win another.
    constexpr std::uint64_t starts[netplay::levels::TierCount] = {0, 200, 700, 1500, 2500};
    const auto set = [&](int fighter, std::uint64_t points) {
        auto& l = own.fighters[fighter];
        l.points = points;
        l.tier = 0;
        while (l.tier + 1 < netplay::levels::TierCount && points >= starts[l.tier + 1]) ++l.tier;
        l.floor = starts[l.tier];
        l.next = l.tier + 1 < netplay::levels::TierCount ? starts[l.tier + 1] : 0;
        l.games = static_cast<std::uint64_t>(points / 1.5);
        l.wins = points - l.games;
        l.since = 1700000000 + static_cast<std::uint64_t>(fighter) * 86400;
    };
    set(0, state == "sixty" ? 12840 : 1986);
    const std::uint64_t others[][2] = {{5, 3480}, {12, 860}, {7, 412}, {20, 230}, {3, 86}, {30, 41}, {40, 19}, {17, 7}, {9, 3}, {26, 2}, {33, 1}};
    const std::size_t played = state == "one" ? 0 : state == "five" ? 4 : std::size(others);
    for (std::size_t i = 0; i < played; ++i) set(static_cast<int>(others[i][0]), others[i][1]);
    // The account's points are every game of every fighter.
    for (const auto& level : own.fighters) {
        own.account.points += level.points;
        own.account.games += level.games;
        own.account.wins += level.wins;
    }
    own.account.since = 1700000000;
    // The best run of wins and the highest class ever shown, which the awards read.
    own.awards = {own.account.games, own.account.wins, state == "sixty" ? 22u : 7u};
    own.awards.peakClass = 6;
    own.awards.rival = 40;
    own.awards.opponents = 60;
    // The opponent played most (every counted state but fresh).
    own.hasMostPlayed = true;
    own.mostPlayed.card = "c1.lab_rival"; own.mostPlayed.name = "Player 7"; own.mostPlayed.country = CountryCode::Parsed("US");
    own.mostPlayed.badge = SkillBadge::OfClass(8, true); own.mostPlayed.won = 41; own.mostPlayed.lost = 33;
    accountFrame();
}
}
