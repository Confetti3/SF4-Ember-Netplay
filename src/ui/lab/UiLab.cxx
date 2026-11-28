// Ember's UI lab: the real shell (ApplicationShell, GameMenu, the V2 kit) in a
// window of its own, with made-up data and no game or network, so a layout can
// be tried at every screen size in seconds. Keyboard, mouse and an XInput pad
// work as in the game.
//
// F1 lab bar · F2 next size · F4 text size · F5 in a room · F6 picture · F12 screenshot
// --public: an Ember ID, a relay in Europe and five public rooms (Online play, Public rooms); with --profile noaccount the
//   list leads with the notice that ranked play needs Discord (--screen public-rooms, or create for its one line).
// --playback: a replay's strip and input lanes over the art, paused at half speed
// --caption: an export's caption (plates with classes, the line and Ember's mark) over the art
// --news stress: News (--screen news) also lists a release with a very long title and tag and a notes line that is one long word
// --rankings: an Ember ID with Rankings' answers (--screen rankings or rankings-board)
// --archive full|more|loading|failed|unsupported|empty|nobridge: Replays' Archive tab with the public archive's listing in
//   that state (--screen replay-archive, replay-archive-filter or replay-archive-fighter)
// --profile played|fresh|sixty|noaccount|unavailable|loading|unreachable: the player's levels (--screen card, fighters,
//   card-edit, card-looking, card-pins, awards or home; awards without it reads played)
// --friends full|requests|notifications|privateoffer|othergame|empty|noaccount|unavailable|loading|unreachable|offline: the player's friends in
//   that state (--screen friends, friends-add, friends-sent or friends-blocked; UiLabSocial.hxx); with --toasts the
//   requests and an invite arrive as toasts (--friends full --toasts); --screen tab-online/friends is the Settings panel;
//   --friends notifications --screen notifications lists Player 2's request and an invite waiting
// --player friend|room|stranger|asked|sent|blocked|nocard|nobody|several|reading|unreachable|unsupported: another player's
//   profile page in that state (--screen player-card, player-fighters, player-sets, player-awards or player-pick;
//   UiLabSocial.hxx); --screen sets is the player's own Sets tab
// --find recent|empty with --friends: Find a player's page (--screen friends-add) listing the players met lately, or none
//   (UiLabSocial.hxx); --friends full also reads each friend's card, which the Friends tab's panel draws
// --relation none|friend|sent|received|blocked with --points: every member of the room stands that way with the player, which the
//   post-match prompt's Add friend box says (--postmatch choose --points public --relation none)
// --levels: fighter points in the game's digits, bands on pictures and meters
//   (all of it shows in --size 3840x2160)
// --points public|private with --room or --arcade: every member's card as the bridge would have it, in a public room
//   or a private one (which shows none). Akira keeps their points private and Riley has no card yet; FRaccie's
//   own points are --profile's (played). On a wide window --screen room-members --keys enter opens a member's popout, and a
//   second enter their page; the relations go round the members (none, friend, request sent, received, blocked).
// --recovery launch|offer|download|install: the launch window, or the updater at that step
// --check report.txt (with --shot): appends each line cut short, text taller than its row and cards overlapping on the
//   last frame to the report, named by the shot, and exits 2 when there is any (lab/uilab-v2-check.sh tours every screen)
// --walk walk.txt: plays the in-game menu self-test's walk (MenuWalk), a created room joined at once,
//   and writes each step there; exits when it is done, 3 when a step failed
// --walk-from step: starts the walk at that step (a name its lines print), as a rerun of a failed one
// --supporter: Ember's supporter heart on the player's own card (--profile played, --screen card; needs an account's
//   points) and on member 4's (--points public with --room: the member list, the member's Panel and their page)
// --seats watch|none with --room: FRaccie watches table 2's game, or has no place in the Classic room
// UiLab.exe [--size WxH] [--scale 1.25] [--levels] [--room] [--arcade classic|arcade|king] [--seats empty|alone|duo|apart|rematch|full] [--postmatch choose|you|they|left] [--public] [--points public|private] [--supporter] [--rankings] [--profile state] [--friends state] [--find state] [--relation word] [--playback] [--caption] [--pip] [--picture 0|1|2] [--hide members|chat|both] [--hud 0|1] [--training] [--update] [--screen id] [--keys down,down,enter,click:x:y] [--shot file.bmp]
//   With --shot it plays --keys (one per 6 frames), saves the picture and exits.
// --trace trace.txt (with --shot): writes the screen and the focused row before the first key and after each one,
//   so a walk's presses can be counted without reading the pictures
#include "UiLabNews.hxx"
#include "UiLabSocial.hxx"
#include "../ApplicationShell.hxx"
#include "../ControllerNavigation.hxx"
#include "../FighterSelector.hxx"
#include "../MenuWalk.hxx"
#include "../RecoveryMenu.hxx"
#include "../ReplayPlaybackHud.hxx"
#include "../../common/WatchCaption.hxx"
#include "../SelectionArt.hxx"
#include "../TrainingPanel.hxx"
#include "../Theme.hxx"
#include "../V2.hxx"
#include "../../common/Localization.hxx"
#include <imgui.h>
#include <imgui_impl_dx9.h>
#include <imgui_impl_win32.h>
#include <windows.h>
#include <shellapi.h>
#include <xinput.h>
#include <d3d9.h>
#include <algorithm>
#include <array>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {
using namespace sf4e;
struct Size { int w, h; const char* name; };
// The design's screen sizes.
const Size Sizes[] = {{1280,800,"Deck"},{1280,720,"720p"},{1366,768,"Laptop"},{1920,1080,"1080p"},{1920,1200,"16:10"},{2560,1440,"1440p"},
    {2560,1080,"21:9"},{3440,1440,"21:9 QHD"},{3840,2160,"4K"},{5120,1440,"32:9"},{1024,768,"4:3"},{800,600,"Small"},{640,720,"Narrow"}};
IDirect3DDevice9* device = nullptr;
D3DPRESENT_PARAMETERS present{};
int resizeW = 0, resizeH = 0;

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, w, l)) return 1;
    if (msg == WM_SIZE && w != SIZE_MINIMIZED) { resizeW = LOWORD(l); resizeH = HIWORD(l); return 0; }
    // A size larger than the desktop (1920x1080 on a scaled 1080p screen) is kept, not cut to the screen.
    if (msg == WM_GETMINMAXINFO) { auto* info = reinterpret_cast<MINMAXINFO*>(l); info->ptMaxTrackSize = POINT{16384, 16384}; return 0; }
    if (msg == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(hwnd, msg, w, l);
}
void ResizeWindow(HWND hwnd, int w, int h) {
    RECT r{0, 0, w, h};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    SetWindowPos(hwnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
}
void Reset(int w, int h) {
    ImGui_ImplDX9_InvalidateDeviceObjects();
    present.BackBufferWidth = w; present.BackBufferHeight = h;
    device->Reset(&present);
    ImGui_ImplDX9_CreateDeviceObjects();
}
// The back buffer as a 32-bit BMP.
bool SaveShot(const std::string& path) {
    IDirect3DSurface9 *target = nullptr, *copy = nullptr;
    if (FAILED(device->GetRenderTarget(0, &target))) return false;
    D3DSURFACE_DESC desc{}; target->GetDesc(&desc);
    bool ok = SUCCEEDED(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr)) &&
        SUCCEEDED(device->GetRenderTargetData(target, copy));
    target->Release();
    D3DLOCKED_RECT pixels{};
    if (ok) ok = SUCCEEDED(copy->LockRect(&pixels, nullptr, D3DLOCK_READONLY));
    if (ok) {
        BITMAPFILEHEADER file{}; BITMAPINFOHEADER info{};
        file.bfType = 0x4d42; file.bfOffBits = sizeof(file) + sizeof(info); file.bfSize = file.bfOffBits + desc.Width * desc.Height * 4;
        info.biSize = sizeof(info); info.biWidth = desc.Width; info.biHeight = -static_cast<LONG>(desc.Height); info.biPlanes = 1; info.biBitCount = 32;
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(&file), sizeof(file)); out.write(reinterpret_cast<const char*>(&info), sizeof(info));
        for (UINT y = 0; y < desc.Height; ++y) out.write(static_cast<const char*>(pixels.pBits) + y * pixels.Pitch, desc.Width * 4);
        copy->UnlockRect();
    }
    if (copy) copy->Release();
    return ok;
}
// The first connected XInput pad's menu buttons, as the overlay hands them to the menu.
unsigned PadButtons() {
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        XINPUT_STATE state{};
        if (XInputGetState(i, &state) != ERROR_SUCCESS) continue;
        const auto b = state.Gamepad.wButtons;
        unsigned held = (b & XINPUT_GAMEPAD_DPAD_UP ? 1 : 0) | (b & XINPUT_GAMEPAD_DPAD_DOWN ? 2 : 0) |
            (b & XINPUT_GAMEPAD_DPAD_LEFT ? 4 : 0) | (b & XINPUT_GAMEPAD_DPAD_RIGHT ? 8 : 0);
        std::uint32_t physical = 0;
        // The XInput masks of common/PadKind.hxx sit 16 bits up for the face buttons.
        if (b & XINPUT_GAMEPAD_A) physical |= input::xinput::A;
        if (b & XINPUT_GAMEPAD_B) physical |= input::xinput::B;
        if (b & XINPUT_GAMEPAD_X) physical |= input::xinput::X;
        if (b & XINPUT_GAMEPAD_Y) physical |= input::xinput::Y;
        if (b & XINPUT_GAMEPAD_BACK) physical |= input::xinput::View;
        if (b & XINPUT_GAMEPAD_LEFT_SHOULDER) physical |= input::xinput::LB;
        if (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) physical |= input::xinput::RB;
        return ui::ControllerButtons(held, input::PadXInput, physical, input::MenuButtons{});
    }
    return 0;
}
unsigned KeyBit(const std::string& key) {
    using B = ui::MenuInput;
    const std::pair<const char*, unsigned> keys[] = {{"up",B::Up},{"down",B::Down},{"left",B::Left},{"right",B::Right},{"enter",B::Select},
        {"back",B::Back},{"x",B::Fighter},{"y",B::Options},{"view",B::Chat},{"lb",B::PrevTab},{"rb",B::NextTab},{"start",B::Start}};
    for (const auto& k : keys) if (key == k.first) return k.second;
    return 0;
}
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
// The menu art filling the window, standing in for the game behind a HUD or the
// training controls. A window that never comes to the front is put behind those
// made before it, so it is drawn after them.
void DrawLabBackdrop() {
    const auto* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos); ImGui::SetNextWindowSize(vp->Size);
    ImGui::Begin("Lab game", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ui::DrawMenuBackdrop();
    ImGui::End();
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
void ProfileSets(ui::ShellView& view, const std::string& state, const std::string& player = "Player 1") {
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
// --profile played|fresh|sixty|noaccount|unavailable|loading|unreachable: the player's
// points as the card and the Fighters tab show them (--screen card or fighters).
// played: twelve fighters, the main (Ryu) at 1986 points; fresh: counted, none played yet;
// sixty: the main in the top tier (the name is kept from the levels); loading: the first
// read in flight; unreachable: the first read failed.
void Profile(ui::ShellView& view, const std::string& state) {
    view.preferences.displayName = "Player 1";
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
    answer.loaded = !answer.loading && state != "unreachable";
    if (state == "unreachable") answer.error = "bridge_unreachable";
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
    for (const auto& pair : others) set(static_cast<int>(pair[0]), pair[1]);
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
// --levels: points as the game draws them (FIGHTER_LEVELS.md, Drawing points), wrapping across the window: the
// numbers 0, 7, 86, 412, 1986 and 12840 and 999999 as `<number> FP` and `<number> BP` at 24, 48 and 96 px (the digits'
// height), each row ending with a gain of +16 in the gold digits; the same once more with no art, as when the game's
// sheet is missing (the heading font's digits); then a band on a picture, `<number> FP` on a shade at its foot, with
// 0, 1, 4 and 6 digits and a narrow picture where the line shrinks to fit, each over a meter part way with a fresh end. The digits are the game's when the game folder (SF4E_GAME_DIR) has its ranked result archive.
void DrawLevels() {
    namespace v2 = ui::v2;
    const auto* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos); ImGui::SetNextWindowSize(vp->Size);
    ImGui::Begin("Lab levels", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground);
    auto* d = ImGui::GetWindowDrawList();
    const auto& c = v2::Colors();
    const float s = ui::Scale(), gap = std::round(8 * s), left = vp->Pos.x + 16 * s, right = vp->Pos.x + vp->Size.x - 16 * s;
    d->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), c.panel);
    ImVec2 at(left, vp->Pos.y + 16 * s);
    const std::uint64_t samples[] = {0, 7, 86, 412, 1986, 12840, 999999};
    const char* const labels[] = {"points.label", "points.account_label"};
    const auto row = [&](float height) {
        for (const char* label : labels) {
            for (const auto points : samples) {
                if (at.x + v2::LevelWidth(points, height, label) > right) at = ImVec2(left, at.y + height + gap);
                at.x += v2::Level(d, at, height, points, label) + gap;
            }
        }
        const float gain = std::round(height * .8f);
        if (at.x + 4 * gain > right) at = ImVec2(left, at.y + height + gap);
        at.x += v2::LevelGain(d, ImVec2(at.x, at.y + (height - gain) * .5f), gain, 16) + gap;
        at = ImVec2(left, at.y + height + 2 * gap);
    };
    for (const float height : {24.f, 48.f, 96.f}) row(height * s);
    // The fallback: the menu art taken away for one row.
    auto* art = ui::MenuArt();
    ui::SetMenuArt(nullptr);
    row(48.f * s);
    ui::SetMenuArt(art);
    const float tile = std::round(96 * s), bar = std::round(8 * s);
    const std::uint64_t bands[] = {0, 1, 4, 86, 1986, 999999};
    for (int i = 0; i < 6; ++i) {
        // The last picture is narrow, so the six digits shrink to fit.
        const float side = i == 5 ? std::round(64 * s) : tile;
        const ImVec2 low(left + i * (tile + gap), at.y), high(low.x + side, low.y + side);
        ui::DrawCharacterPortrait(i * 7, low, high, c.frame);
        v2::LevelBand(d, {low, high}, bands[i]);
        v2::Meter(d, {ImVec2(low.x, high.y + gap), ImVec2(high.x, high.y + gap + bar)}, .2f * i + .1f, .08f);
    }
    ImGui::End();
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) { std::wstring a = wide[i]; args.emplace_back(a.begin(), a.end()); }
    int width = 1280, height = 800;
    float textSize = 1;
    bool tv = false;  // --tv: TV mode
    bool newsStress = false;  // --news stress: News also lists a release with a very long title, tag and notes
    bool welcome = false, pad = false;  // --welcome: a fresh install's first run; --pad: the pad was used last (the on-screen keyboard)
    std::string points;  // --points public|private
    bool supporter = false;  // --supporter: Ember's supporter heart on the player's card and on member 4's
    std::string shot, keys, screen, recovery, check, walkFile, walkFrom, traceFile, profile, friendsState, archiveState, setsState, playerState, findState, relationState;
    bool inRoom = false, pip = false;
    std::string postMatch;  // --postmatch choose|you|they|left: the post-match prompt over the art, inside a first to 2
    int arcade = -1;  // --arcade classic|arcade|king: a room of that type
    std::string seats;  // --seats empty|alone|duo|apart|rematch|full: who sits where in it
    int pictureMode = 0;  // --picture 0|1|2: the watched game's picture Small, Big or Off
    std::string hidePanes;  // --hide members|chat|both: the room board's panels hidden
    int hud = -1;
    // --hud with --watching: a spectator's HUD; --faint: an unsettled class;
    // --playback with --classes: a replay that noted its players' classes
    bool watching = false, faint = false, classes = false;
    bool trainingPanel = false, update = false, publicLab = false, rankings = false, playback = false, caption = false, toasts = false, levels = false;  // --toasts: three notices, one a frame  // --update: Home offers a Nightly update
    // --training: the training controls over the art  // --hud <layout>: the match HUD (0 Ember strip, 1 split) over the art instead of the menus
    for (std::size_t i = 0; i < args.size(); ++i) {
        const bool more = i + 1 < args.size();
        if (args[i] == "--size" && more) std::sscanf(args[++i].c_str(), "%dx%d", &width, &height);
        else if (args[i] == "--scale" && more) textSize = static_cast<float>(std::atof(args[++i].c_str()));
        else if (args[i] == "--tv") tv = true;
        else if (args[i] == "--keys" && more) keys = args[++i];
        else if (args[i] == "--shot" && more) shot = args[++i];
        else if (args[i] == "--room") inRoom = true;
        else if (args[i] == "--postmatch" && more) { postMatch = args[++i]; inRoom = true; }
        else if (args[i] == "--picture" && more) pictureMode = std::atoi(args[++i].c_str());
        else if (args[i] == "--hide" && more) hidePanes = args[++i];
        else if (args[i] == "--pip") pip = true;
        else if (args[i] == "--arcade" && more) { ++i; arcade = static_cast<int>(args[i] == "king" ? room::RoomType::King : args[i] == "arcade" ? room::RoomType::Arcade : room::RoomType::Classic); }
        else if (args[i] == "--seats" && more) seats = args[++i];
        else if (args[i] == "--hud" && more) hud = std::atoi(args[++i].c_str());
        else if (args[i] == "--training") trainingPanel = true;
        else if (args[i] == "--public") publicLab = true;
        else if (args[i] == "--rankings") rankings = true;
        else if (args[i] == "--levels") levels = true;
        else if (args[i] == "--profile" && more) profile = args[++i];
        else if (args[i] == "--friends" && more) friendsState = args[++i];
        else if (args[i] == "--player" && more) playerState = args[++i];
        else if (args[i] == "--find" && more) findState = args[++i];
        else if (args[i] == "--relation" && more) relationState = args[++i];
        else if (args[i] == "--archive" && more) archiveState = args[++i];
        else if (args[i] == "--sets" && more) setsState = args[++i];
        else if (args[i] == "--points" && more) points = args[++i];
        else if (args[i] == "--supporter") supporter = true;
        else if (args[i] == "--playback") playback = true;
        else if (args[i] == "--caption") caption = true;
        else if (args[i] == "--watching") watching = true;
        else if (args[i] == "--faint") faint = true;
        else if (args[i] == "--classes") classes = true;
        else if (args[i] == "--screen" && more) screen = args[++i];
        else if (args[i] == "--update") update = true;
        else if (args[i] == "--news" && more) newsStress = args[++i] == "stress";
        else if (args[i] == "--recovery" && more) recovery = args[++i];
        else if (args[i] == "--toasts") toasts = true;
        else if (args[i] == "--welcome") welcome = true;
        else if (args[i] == "--pad") pad = true;
        else if (args[i] == "--check" && more) check = args[++i];
        else if (args[i] == "--walk" && more) walkFile = args[++i];
        else if (args[i] == "--walk-from" && more) walkFrom = args[++i];
        else if (args[i] == "--trace" && more) traceFile = args[++i];
    }
    WNDCLASSEXW wc{sizeof(wc), CS_CLASSDC, WindowProc, 0, 0, instance, nullptr, LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr, L"EmberUiLab", nullptr};
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"Ember UI lab", WS_OVERLAPPEDWINDOW, 40, 40, width, height, nullptr, nullptr, instance, nullptr);
    ResizeWindow(hwnd, width, height);
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    present.Windowed = TRUE; present.SwapEffect = D3DSWAPEFFECT_DISCARD; present.BackBufferFormat = D3DFMT_A8R8G8B8;
    present.BackBufferWidth = width; present.BackBufferHeight = height; present.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
    if (!d3d || FAILED(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &present, &device))) return 1;
    // Scripted shots read the render target, so their window stays hidden and never covers the desktop or a game.
    if (shot.empty()) ShowWindow(hwnd, SW_SHOWDEFAULT);

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX9_Init(device);
    // The repository's art: menu backdrop, emblem and prompts. Portraits need the game's files (SF4E_GAME_DIR).
    const char* game = std::getenv("SF4E_GAME_DIR");
    const std::string root = game ? game : "";
    ui::SelectionArt art(device, std::wstring(root.begin(), root.end()), L"" SF4E_LAB_ASSET_ROOT);
    ui::SetMenuArt(&art);

    ui::ApplicationShell shell;
    ui::ShellView view = FakeView();
    view.preferences.pictureMode = pictureMode;
    view.preferences.roomShowMembers = hidePanes != "members" && hidePanes != "both";
    view.preferences.roomShowChat = hidePanes != "chat" && hidePanes != "both";
    view.preferences.tvMode = tv;
    view.preferences.welcomed = !welcome;
    if (arcade > 0) ArcadeRoom(view, static_cast<room::RoomType>(arcade), seats);
    else if (inRoom || arcade == 0) {
        JoinRoom(view);
        // --seats watch|none in a Classic room: FRaccie gives table 1's seat to Morgan
        // and watches table 2's game, or has no place at all.
        if ((seats == "watch" || seats == "none") && view.room.members.size() > 4) {
            auto& t = view.room.tables[0]; auto& me = view.room.members[0]; auto& morgan = view.room.members[4];
            t.p1 = morgan.id; morgan.table = 0; morgan.seat = 0; morgan.status = room::MemberStatus::Seated;
            me.table = me.seat = -1; me.status = seats == "watch" ? room::MemberStatus::Watching : room::MemberStatus::Idle;
            if (seats == "watch") view.room.tables[1].spectators.push_back(me.id);
        }
    }
    // Table 1's game just ended on the WIN screen: FRaccie (P1) against Akira, game 1 of a first to 2.
    if (!postMatch.empty()) {
        auto& t = view.room.tables[0];
        t.phase = room::TablePhase::Playing; t.matchGeneration = 1; t.rules.format = room::SetFormat::Ft2; t.score[0] = t.score[1] = 0;
        // P1 won it: the prompt counts the game the room has not been told of yet.
        view.foughtGame = {0, 1, room::MatchResult::P1Win};
        t.ready[0] = postMatch == "you"; t.ready[1] = postMatch == "they";
        view.session.match = netplay::MatchState::Playing; view.atMainMenu = false;
    }
    if (update) { view.services.launchOffer = launcher::InstallOffer{updates::UpdateChannel::Nightly, "v1.6.0-nightly.3", "lab"}; view.services.installedVersion = "v1.5.0"; }
    if (newsStress) uilab::AddNewsStress(view.services.update.news);
    if (publicLab) PublicLab(view);
    // The helper's side for --public: each Ember ID request answered, the room list on asking.
    std::uint64_t identityAsked = 0;
    bool listAsked = false, hostAsked = false, leaveAsked = false;
    ui::MenuWalk walk;
    std::ofstream walkLog;
    if (!walkFile.empty()) walkLog.open(walkFile, std::ios::trunc);
    if (!walkFrom.empty() && !walk.StartAt(walkFrom)) { if (walkLog.is_open()) walkLog << "FAIL walk-from: no step named " << walkFrom << std::endl; return 3; }
    if (rankings) Rankings(view);
    if (!archiveState.empty()) Archive(view, archiveState);
    if (!profile.empty()) Profile(view, profile);
    else if (screen == "awards" || screen == "sets") Profile(view, "played");
    if (!profile.empty() || screen == "awards" || screen == "card" || screen == "sets") ProfileSets(view, setsState.empty() ? "full" : setsState);
    if (!friendsState.empty() && !uilab::Friends(view, friendsState)) return 4;
    if (!playerState.empty() && !uilab::Player(view, playerState)) return 4;
    if (!findState.empty() && !uilab::Find(view, findState)) return 4;
    // Another player's Sets tab lists the archive's sets under their name (Player 2, or Player 6 and Player 3 for friends).
    if (!playerState.empty()) {
        const std::string name = playerState == "room" ? "Player 3" : playerState == "friend" ? "Player 6" : playerState == "blocked" ? "Player 16" : "Player 2";
        ProfileSets(view, setsState.empty() ? "full" : setsState, name);
    }
    if (!points.empty()) {
        if (profile.empty()) Profile(view, "played");
        RoomPoints(view, points != "private", relationState, supporter);
    }
    // --supporter: the player's own answer carries the role too, which their card and their own member read.
    if (supporter && view.levels.loaded && view.levels.value.kind == netplay::levels::Own::Kind::Counted) view.levels.value.supporter = true;
    // Fighter select (--screen selection) with every fighter, costume and colour there.
    ui::FighterSelector selector;
    selection::Pick pick;
    selection::Availability available;
    available.ready = true; available.costumes = 5; available.colors[0] = available.colors[1] = 10; available.personalActions = 1;
    bool open = true, bar = shot.empty();
    std::size_t size = 0;
    std::vector<unsigned> script;
    // "click:x:y" in --keys clicks the mouse there instead of pressing a key.
    std::vector<ImVec2> clickAt;
    std::vector<std::string> keyNames;
    std::ofstream traceLog;
    if (!traceFile.empty()) traceLog.open(traceFile, std::ios::trunc);
    { std::stringstream list(keys); std::string key; while (std::getline(list, key, ',')) {
        keyNames.push_back(key);
        ImVec2 at(-FLT_MAX, -FLT_MAX);
        script.push_back(std::sscanf(key.c_str(), "click:%f:%f", &at.x, &at.y) == 2 ? 0 : KeyBit(key)); clickAt.push_back(at); } }
    const auto submit = [&](ui::ShellAction action) {
        // --trace names a replay the menu asked for, so a scripted click shows whether it sent one.
        if (const auto* asked = std::get_if<commands::Replay>(&action); asked && traceLog.is_open())
            traceLog << "  action: replay " << (asked->replay.mode == replay::Mode::Watch ? "watch " : "other ") << asked->replay.path << "\n";
        // Saving is instant here: the shell reads what it saved back from the view.
        if (const auto* saved = std::get_if<commands::SavePreferences>(&action)) view.preferences = saved->preferences;
        const auto* identity = std::get_if<commands::Identity>(&action);
        const auto* tournament = std::get_if<commands::Tournament>(&action);
        if (publicLab && identity) identityAsked = identity->identity.ticket;
        if (publicLab && tournament && tournament->tournament.op == netplay::tournament::Command::Op::RoomList) listAsked = true;
        // The walk's room opens at once, and leaving it closes it.
        hostAsked |= std::holds_alternative<commands::HostRoom>(action);
        leaveAsked |= std::holds_alternative<commands::LeaveRoom>(action);
        // The helper answers each Ember ID request at once.
        if (identity) { view.identityTicket = identity->identity.ticket; view.identityRequest = view.identity.requestId = view.identityTicket + 100; view.identity.ok = true; }
        return true;
    };
    int frame = 0, winFrame = -1;
    // --check: what the menus report on a frame, kept from the last one drawn.
    std::set<std::string> found;
    std::vector<std::tuple<std::string, ImVec2, ImVec2>> cards;
    const auto note = [&](const std::string& item, float need, float have, const char* what) {
        char line[96]; std::snprintf(line, sizeof(line), ": %s %.0f, has %.0f", what, need, have); found.insert(item + line);
    };
    if (!check.empty()) {
        ui::SetMenuTextProbe([&](const char* id, float text, float interior, float width, float available) {
            if (width > available + .5f) note(id, width, available, "needs width");
            if (text > interior + .5f) note(id, text, interior, "needs height");
        });
        ui::SetMenuCardProbe([&](const char* id, ImVec2 min, ImVec2 max) { cards.emplace_back(id, min, max); });
    }
    // The recovery window's state at the asked step: 1.3.0 found on Nightly, then fetched.
    ui::GameMenu recoveryMenu; recoveryMenu.navigation = ui::RecoveryNavigation(recovery != "launch");
    platform::ServiceSnapshot recoveryState;
    recoveryState.installedVersion = "1.2.0"; recoveryState.channel = launcher::UpdateChannel::Nightly;
    if (!recovery.empty() && recovery != "launch") {
        auto& u = recoveryState.update;
        u.ok = u.updateAvailable = true; u.latestVersion = "1.3.0"; u.expectedSha256.assign(64, 'a');
        u.releaseNotes = "New menus with categories\nSpeech for menus\nRoom board for Steam Deck and ultrawide";
    }
    if (recovery == "download" || recovery == "install") {
        recoveryState.pending = true; recoveryState.lastAction = platform::ServiceAction::InstallUpdate;
        recoveryState.updateStage = recovery == "download" ? launcher::UpdateStage::Downloading : launcher::UpdateStage::Extracting;
        recoveryState.stageDone = recovery == "download" ? 22439526 : 0; recoveryState.stageTotal = recovery == "download" ? 48758784 : 0;
        recoveryState.message = loc::T(recovery == "download" ? "services.downloading" : "services.installing");
    }
    for (MSG msg{}; msg.message != WM_QUIT;) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (msg.message == WM_QUIT) break;
        if (resizeW && resizeH) { Reset(resizeW, resizeH); width = resizeW; height = resizeH; resizeW = resizeH = 0; }
        // The game's scale rule, max(DPI, height / 1080), and a quarter larger in TV mode.
        if (ui::ApplyTheme((std::max)(ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd), height / 1080.f), textSize * (view.preferences.tvMode ? 1.25f : 1.f))) ImGui_ImplDX9_InvalidateDeviceObjects();
        art.Pump();
        ImGui_ImplDX9_NewFrame(); ImGui_ImplWin32_NewFrame();
        // Scripted shots keep the real mouse out of it: hovering a card focuses it.
        // A scripted key is held for 3 frames and released for 3, from frame 30 (a new screen ignores its first frames).
        const int scripted = frame - 30;
        const std::size_t step = scripted < 0 ? script.size() : static_cast<std::size_t>(scripted / 6);
        if (!shot.empty()) {
            const ImVec2 at = step < script.size() ? clickAt[step] : ImVec2(-FLT_MAX, -FLT_MAX);
            ImGui::GetIO().AddMousePosEvent(at.x, at.y);
            ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, at.x > -FLT_MAX && scripted % 6 == 1);
        }
        ImGui::NewFrame();
        found.clear(); cards.clear();
        // Scripted shots keep the real pad out of it too.
        const unsigned real = shot.empty() ? PadButtons() : 0;
        unsigned held = real;
        if (step < script.size() && scripted % 6 < 3) held |= script[step];
        if (walkLog.is_open() && frame > 30) held |= walk.Frame(shell.Navigation(), [&](bool pass, const std::string& name, const std::string& detail) {
            walkLog << (pass ? "PASS " : "FAIL ") << name << (detail.empty() ? "" : ": " + detail) << std::endl;
        });
        ui::SetMenuInput({held, ImGui::GetTime()});
        ui::SetMenuGlyphs(pad || real ? input::PadXInput : input::PadKeyboard, input::MenuButtons{});
        if (ImGui::IsKeyPressed(ImGuiKey_F1)) bar = !bar;
        if (ImGui::IsKeyPressed(ImGuiKey_F2)) { size = (size + 1) % std::size(Sizes); ResizeWindow(hwnd, Sizes[size].w, Sizes[size].h); }
        if (ImGui::IsKeyPressed(ImGuiKey_F4)) textSize = textSize >= 1.5f ? 1 : textSize + .25f;
        if (ImGui::IsKeyPressed(ImGuiKey_F5)) { inRoom = !inRoom; view = FakeView(); if (inRoom) JoinRoom(view); }
        if (frame == 2 && !screen.empty()) shell.Navigation().Push(screen);
        // The WIN screen comes once the room board has settled and the art is in, so a shot
        // shows the prompt's first seconds.
        if (!postMatch.empty() && !view.matchResult && frame >= 10 && art.MenuBackdrop().texture) { view.matchResult = true; winFrame = frame; }
        // "left": the opponent gives up the seat once the prompt is up.
        if (postMatch == "left" && winFrame >= 0 && frame == winFrame + 2) { view.room.tables[0].p2 = 0; view.room.members[1].table = view.room.members[1].seat = -1; }
        // As the Toasts board: a room notice, a match called and, newest, a Discord invitation.
        if (toasts && frame == 3) shell.Say(loc::T("notice.left_room"), ui::Tone::Success, 600, ui::ToastKind::Room);
        if (toasts && frame == 4) shell.Say(loc::T("tournament.assigned_notice"), ui::Tone::Pending, 600, ui::ToastKind::Match, {{loc::T("toast.open"), "tournament-matches", ""}, {loc::T("updates.launch_later")}});
        if (toasts && !friendsState.empty()) uilab::FriendsComing(view, frame);
        if (toasts && frame == 5) shell.Say(loc::T("discord.invitation_notice"), ui::Tone::Neutral, 600, ui::ToastKind::Invitation, {{loc::T("toast.join"), "discord-invitation", "invite-switch"}, {loc::T("updates.launch_later")}});
        if (identityAsked && identityAsked != view.identityTicket) {
            view.identityTicket = identityAsked; view.identityRequest = view.identity.requestId = identityAsked + 100; view.identity.ok = true;
        }
        if (listAsked) { listAsked = false; PublicRooms(view); }
        if (hostAsked) { hostAsked = false; JoinRoom(view); }
        if (leaveAsked) { leaveAsked = false; view = FakeView(); }
        const bool snap = ImGui::IsKeyPressed(ImGuiKey_F12);
        // The menu art stands in for a watched game's picture (F6).
        if (ImGui::IsKeyPressed(ImGuiKey_F6)) pip = !pip;
        view.watchedPicture = pip && view.preferences.pictureMode != netplay::PictureOff ? art.MenuBackdrop().texture : ImTextureID{};
        if (!recovery.empty()) {
            ui::DrawRecoveryMenu(recoveryMenu, recoveryState, recovery == "launch" ? loc::T("launcher.recovery_opened") : "", recovery != "launch", ui::Tone::Error, true);
        } else if (trainingPanel) {
            DrawLabBackdrop();
            // A Training battle with two recordings, as the render test's.
            training::View lab;
            lab.available = lab.ready = lab.checkpoint = true; lab.generation = 1;
            lab.lengths[0] = 120; lab.lengths[2] = 45; lab.on[0] = true; lab.playable = lab.replyable = 1u;
            // The dummy crouching and blocking everything, as the game reports it.
            lab.dummy.action = 1; lab.dummy.guard = 2; lab.dummy.counterHit = 0; lab.dummy.quickStand = 0; lab.dummy.super = 0; lab.dummy.revenge = 0;
            // A Combo check half way: a 3-hit combo, Ryu and E. Honda done, Dhalsim next.
            lab.check.frames = 132; lab.check.hits = 3; lab.check.running = true;
            lab.check.runs = {{0, false, true, 3}, {0, true, true, 3}, {3, false, true, 2}, {3, true, true, 3}, {7, false}, {7, true}};
            ui::DrawTrainingFlyout(lab, [](const training::Command&) { return true; });
        } else if (playback) {
            // The board's replay: paused at half speed in round 2, the lanes on.
            namespace in = replayinputs;
            ui::ReplayHudView replay;
            replay.shown = replay.armed = replay.paused = replay.inputsKnown = replay.lanes = true;
            replay.divisor = 2; replay.round = 1; replay.cursor = 1482; replay.stripAlpha = 1; replay.pad = pad;
            const replaylane::Row rows[] = {{in::Right | in::MK, in::MK, 3}, {in::Down | in::Right, 0, 2}, {in::Down | in::HP, in::HP, 1},
                {in::Left, 0, 14}, {0, 0, 6}, {in::Right | in::LP, in::LP, 2}, {in::Down, 0, 1}, {in::Down | in::Left | in::HK | in::LK, in::HK, 4}};
            for (int side = 0; side < 2; side++) { std::copy(std::begin(rows), std::end(rows), replay.rows[side]); replay.rowCount[side] = 8; }
            ui::DrawReplayStrip(replay);
            ui::DrawReplayLanes(replay);
            if (classes) {
                // What Watch draws over a replay that noted its players' classes (replay::WatchCaption).
                const std::string names[2] = {"Player 1", "Player 2"};
                const SkillBadge noted[2] = {SkillBadge::OfClass(7, true), SkillBadge::OfClass(8, true)};
                ui::DrawExportCaption(ui::ExportCaptionViewOf(replay::WatchCaption(names, noted, true), 0));
            }
            // After the HUD: a window that never comes to the front is put behind those made before it.
            DrawLabBackdrop();
        } else if (caption) {
            // An export's caption, as a replay video carries it.
            ui::ExportCaptionView shown;
            shown.names[0] = "Player 1"; shown.names[1] = "Player 2"; shown.line = "Ultra Street Fighter IV - Ember Netplay";
            shown.badges[0] = SkillBadge::OfClass(7, true); shown.badges[1] = SkillBadge::OfClass(8, true); shown.mark = true;
            ui::DrawExportCaption(shown);
            // After the caption: a window that never comes to the front is put behind those made before it.
            DrawLabBackdrop();
        } else if (levels) {
            DrawLevels();
        } else if (hud >= 0) {
            // A fight's HUD: the art stands in for the game behind it.
            DrawLabBackdrop();
            ui::MatchStripView strip;
            strip.names[0] = "Player 1"; strip.names[1] = "Player 2";
            strip.links[0] = NetworkLink::Wired; strip.links[1] = NetworkLink::Wireless;
            // Their classes as a public room shows them, A and A+ as --caption draws them; --faint: the
            // second Master, not played lately.
            strip.badges[0] = SkillBadge::OfClass(7, true); strip.badges[1] = faint ? SkillBadge::OfClass(9, false) : SkillBadge::OfClass(8, true);
            strip.pingMs = 96; strip.rollbackFrames = 2; strip.appliedDelay = 2; strip.layout = hud; strip.spectators = 3; strip.score = "2 - 1";
            // --watching: the same game as a spectator sees it, behind the stream and next in the queue.
            if (watching) { strip.spectator = true; strip.behindFrames = 12; strip.queuePosition = 1; strip.queueLength = 2; }
            // Room chat over the fight (FightChatFeed.hxx): a folded repeat, a watcher's line and this player's own, fading.
            ui::FightChatFeedView feed;
            feed.entries = {{"Player 2", loc::T("chat.quick.gg"), 2, false, 1}, {"Player 3", "that whiff punish was clean", 1, false, 1}, {"Player 1", loc::T("chat.quick.thanks"), 1, true, .6f}};
            ui::DrawFightChatFeed(feed, ui::MatchStripGeometry(strip).panel);
            ui::DrawMatchStrip(strip);
            if (toasts) shell.Background(view, view.room, submit);
        } else {
            if (!postMatch.empty()) {
                DrawLabBackdrop();
            }
            shell.Draw(view, &open, submit, [&] { selector.Draw(pick, false, &art, [&](int) { return available; }); });
        }
        open = true;
        // --trace: where the menu is before the first key and once each key has settled.
        if (traceLog.is_open() && (scripted == -1 || (scripted >= 0 && step < script.size() && scripted % 6 == 5))) {
            // On fighter select, the selector's own menu is the one moving.
            const auto& nav = shell.Navigation().Screen() == "selection" ? selector.Navigation() : shell.Navigation();
            const char* modes[] = {"", " [confirm]", " [choice]", " [edit]", " [read]"};
            traceLog << (scripted < 0 ? std::string("start") : std::to_string(step + 1) + " " + keyNames[step]) << " -> " << nav.Screen() << " / " << nav.Focus()
                << modes[static_cast<int>(nav.Mode())] << (nav.Choosing() ? " #" + std::to_string(nav.ChoiceIndex()) : std::string()) << "\n";
        }
        if (bar) {
            ImGui::SetNextWindowPos(ImVec2(8, 8), ImGuiCond_Always, ImVec2(0, 0));
            ImGui::SetNextWindowBgAlpha(.85f);
            ImGui::Begin("Lab", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
            ImGui::Text("%dx%d  text %.2f", width, height, textSize);
            ImGui::TextDisabled("F1 bar  F2 size  F4 text  F5 room  F6 picture  F12 shot");
            ImGui::End();
        }
        ImGui::EndFrame();
        device->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB(20, 19, 18), 1.f, 0);
        device->BeginScene(); ImGui::Render(); ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData()); device->EndScene();
        ++frame;
        if (snap) { char name[64]; std::snprintf(name, sizeof(name), "uilab-%d.bmp", frame); SaveShot(name); }
        // Scripted runs give the art time to load and the last key time to settle.
        if (!shot.empty() && frame > static_cast<int>(script.size()) * 6 + 60 && (postMatch.empty() || (winFrame >= 0 && frame > winFrame + 20)) && (!walkLog.is_open() || walk.Done()) && art.MenuBackdrop().texture) { SaveShot(shot); break; }
        // A walk without a shot ends the lab once its last step is said.
        if (shot.empty() && walkLog.is_open() && walk.Done()) break;
        device->Present(nullptr, nullptr, nullptr, nullptr);
    }
    // Two cards overlap when they cross without one holding the other (a card and its option strip).
    const auto inside = [](const auto& a, const auto& b) { return std::get<1>(a).x >= std::get<1>(b).x - .5f && std::get<1>(a).y >= std::get<1>(b).y - .5f &&
        std::get<2>(a).x <= std::get<2>(b).x + .5f && std::get<2>(a).y <= std::get<2>(b).y + .5f; };
    for (std::size_t i = 0; i < cards.size(); ++i) for (std::size_t j = i + 1; j < cards.size(); ++j) {
        const auto &a = cards[i], &b = cards[j];
        const float w = (std::min)(std::get<2>(a).x, std::get<2>(b).x) - (std::max)(std::get<1>(a).x, std::get<1>(b).x);
        const float h = (std::min)(std::get<2>(a).y, std::get<2>(b).y) - (std::max)(std::get<1>(a).y, std::get<1>(b).y);
        if (w > 1 && h > 1 && !inside(a, b) && !inside(b, a)) note(std::get<0>(a) + " over " + std::get<0>(b), w, h, "overlaps by");
    }
    if (!check.empty()) {
        // Named by the shot's file and the screen the shell was on.
        const std::string label = shot.substr(shot.find_last_of("\\/") + 1);
        std::ofstream report(check, std::ios::app);
        for (const auto& f : found) report << label << " " << width << "x" << height << " " << shell.Navigation().Screen() << " | " << f << "\n";
    }
    ImGui_ImplDX9_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext();
    device->Release(); d3d->Release();
    DestroyWindow(hwnd);
    return walk.Failed() ? 3 : found.empty() ? 0 : 2;
}
