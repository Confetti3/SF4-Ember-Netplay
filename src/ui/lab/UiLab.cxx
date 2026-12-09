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
// --moderation conduct|warning|mute|timeout|ban|long: the page at moderation's door (ui/ModerationNotice.hxx). The
//   lab opens Public rooms as --public does and asks for the first room; its bridge refuses for the code of conduct
//   or for a case of that kind (long: a ban whose reason is as long as one gets, so the page scrolls), and --keys
//   go on from the page (enter on a warning asks to acknowledge it)
// --rankings: an Ember ID with Rankings' answers (--screen rankings or rankings-board)
// --archive full|more|loading|failed|unsupported|empty|nobridge: Replays' Archive tab with the public archive's listing in
//   that state (--screen replay-archive, replay-archive-filter or replay-archive-fighter)
// --profile played|fresh|sixty|one|five|noaccount|unavailable|noservice|loading|unreachable: the player's levels (--screen card,
//   fighters, card-edit, card-looking, card-pins, awards or home; awards without it reads played); --main none|<id>: the main
//   (Ryu, 0, without it), none for a player who has not chosen one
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
// --hud 0|1: a fight's HUD with room chat's feed over it; --chatbox: the message box its key opens there instead,
//   with the conversation, a member typing and a draft (keys type into it; --watching words it for a spectator);
//   --team 0|1: a table of pairs' four fighters as Player 1's or Player 2's copy sees them, --quiet: no chat over it,
//   --ground RRGGBB: a flat colour in place of the art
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
// --lang tag: the interface language (en, ja, ru, ...) instead of the system's
// --supporter: Ember's supporter heart on the player's own card (--profile played, --screen card; needs an account's
//   points) and on member 4's (--points public with --room: the member list, the member's Panel and their page)
// --seats watch|none with --room: FRaccie watches table 2's game, or has no place in the Classic room
// UiLab.exe [--size WxH] [--scale 1.25] [--levels] [--room] [--arcade classic|arcade|king] [--seats empty|alone|duo|apart|rematch|full] [--postmatch choose|you|they|left] [--public] [--points public|private] [--supporter] [--rankings] [--profile state] [--friends state] [--find state] [--relation word] [--playback] [--caption] [--pip] [--picture 0|1|2] [--hide members|chat|both] [--hud 0|1] [--training] [--meter] [--update] [--screen id] [--keys down,down,enter,click:x:y] [--shot file.bmp]
//   With --shot it plays --keys (one per 6 frames), saves the picture and exits.
// --trace trace.txt (with --shot): writes the screen and the focused row before the first key and after each one,
//   so a walk's presses can be counted without reading the pictures
#include "UiLabFixtures.hxx"
#include "UiLabModeration.hxx"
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
#include "../SelectionArtD3D9.hxx"
#include "../TrainingPanel.hxx"
#include "../TrainingPanelSf4.hxx"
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
#include <optional>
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
        return ui::ControllerButtons(held, input::PadXInput, input::xinput::Physical(b), input::MenuButtons{});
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
// The menu art filling the window, standing in for the game behind a HUD or the
// training controls. A window that never comes to the front is put behind those
// made before it, so it is drawn after them.
// --ground RRGGBB: one flat colour in place of the art, so a shot taken over black and over white gives the HUD's own
// pixels and their coverage, to lay over a frame of the game.
std::optional<ImU32> labGround;
void DrawLabBackdrop() {
    const auto* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos); ImGui::SetNextWindowSize(vp->Size);
    ImGui::Begin("Lab game", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBringToFrontOnFocus);
    if (labGround) ImGui::GetWindowDrawList()->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), *labGround);
    else ui::DrawMenuBackdrop();
    ImGui::End();
}
// --meter: the Training HUD over the art (the frame meter and the lab's key strip, the library's, as SFV Ember and SFxT
// Ember draw them over their Training) after one exchange as SFxT's Training measured it (run t21, 2026-12-04): Player 2's
// crouching medium kick (6 startup, 5 active, 16 recovery) blocked by Player 1, who never attacks; the lab's pages as
// both games offer them (input history, the classic meter's inputs, the guard pose), the meter's options as saved.
training::View MeterLabView() {
    using training::ActorStatus;
    training::FrameMeter meter;
    training::FighterSample stand;
    stand.valid = true; stand.status = ActorStatus::Stand; stand.action = 0; stand.posture = 0; stand.timeScale = 1;
    stand.basicActionInhibited = false; stand.untilActionable = training::UntimedFrames;
    training::FighterSample kick = stand;
    kick.status = ActorStatus::Skill; kick.action = 272; kick.posture = 1; kick.basicActionInhibited = true; kick.commandMove = 1;
    kick.firstActiveFrame = 6; kick.lastActiveFrame = 11; kick.totalFrames = 27; kick.boundaryProvenance = training::BoundaryProvenance::BacActionHeader;
    training::FighterSample guard = stand;
    guard.status = ActorStatus::DamageGuard; guard.posture = 1; guard.basicActionInhibited = true;
    int tick = 0;
    const auto step = [&](const training::FighterSample& p1, const training::FighterSample& p2) { meter.Observe(++tick, {{p1, p2}}); };
    for (int i = 0; i < 12; ++i) step(stand, stand);
    for (int frame = 0; frame < 27; ++frame) {
        kick.actionFrame = static_cast<float>(frame);
        kick.hits = frame < 6 ? bac::HitPhase::Before : frame < 11 ? bac::HitPhase::Out : bac::HitPhase::Done;
        step(frame >= 6 && frame < 24 ? guard : stand, kick);
    }
    for (int i = 0; i < 30; ++i) step(stand, stand);
    training::View view;
    view.available = view.ready = true; view.generation = 1;
    view.meter = meter.View();
    return view;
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
    // SF4's lab, whose pages the lab's Training shots show.
    sf4e::ui::InstallSf4TrainingPages();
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
    std::string shot, keys, screen, recovery, check, walkFile, walkFrom, traceFile, profile, friendsState, archiveState, setsState, playerState, findState, relationState, lang, mainChoice;
    std::string moderationState;  // --moderation conduct|warning|mute|timeout|ban|long
    bool inRoom = false, pip = false;
    std::string postMatch;  // --postmatch choose|you|they|left: the post-match prompt over the art, inside a first to 2
    int arcade = -1;  // --arcade classic|arcade|king: a room of that type
    std::string seats;  // --seats empty|alone|duo|apart|rematch|full: who sits where in it
    int pictureMode = 0;  // --picture 0|1|2: the watched game's picture Small, Big or Off
    std::string hidePanes;  // --hide members|chat|both: the room board's panels hidden
    int hud = -1;
    // --hud with --watching: a spectator's HUD; --faint: an unsettled class;
    // --playback with --classes: a replay that noted its players' classes
    bool watching = false, faint = false, classes = false, chatBox = false;
    // --hud with --team <seat>: a table of pairs' match as the copy of seat 0 (Player 1) or 1 (Player 2) sees it, Player 3
    // lagging and Player 4's link interrupted;
    // --quiet: no room chat over it
    int teamView = -1;
    bool quiet = false;
    bool trainingPanel = false, meterLab = false, update = false, publicLab = false, rankings = false, playback = false, caption = false, toasts = false, levels = false;  // --toasts: three notices, one a frame  // --update: Home offers a Nightly update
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
        else if (args[i] == "--team" && more) teamView = std::atoi(args[++i].c_str());
        else if (args[i] == "--quiet") quiet = true;
        else if (args[i] == "--ground" && more) {
            const unsigned rgb = static_cast<unsigned>(std::strtoul(args[++i].c_str(), nullptr, 16));
            labGround = IM_COL32((rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff, 255);
        }
        else if (args[i] == "--training") trainingPanel = true;
        else if (args[i] == "--meter") meterLab = true;
        else if (args[i] == "--public") publicLab = true;
        else if (args[i] == "--moderation" && more) moderationState = args[++i];
        else if (args[i] == "--rankings") rankings = true;
        else if (args[i] == "--levels") levels = true;
        else if (args[i] == "--profile" && more) profile = args[++i];
        else if (args[i] == "--main" && more) mainChoice = args[++i];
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
        else if (args[i] == "--chatbox") chatBox = true;
        else if (args[i] == "--faint") faint = true;
        else if (args[i] == "--classes") classes = true;
        else if (args[i] == "--screen" && more) screen = args[++i];
        else if (args[i] == "--lang" && more) lang = args[++i];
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
    ui::SelectionArt art(ui::D3D9TextureUploader(device), std::wstring(root.begin(), root.end()), L"" SF4E_LAB_ASSET_ROOT);
    ui::SetMenuArt(&art);

    ui::ApplicationShell shell;
    ui::ShellView view = uilab::FakeView();
    if (!lang.empty()) view.languagePreference = lang;
    view.preferences.pictureMode = pictureMode;
    view.preferences.roomShowMembers = hidePanes != "members" && hidePanes != "both";
    view.preferences.roomShowChat = hidePanes != "chat" && hidePanes != "both";
    view.preferences.tvMode = tv;
    view.preferences.welcomed = !welcome;
    if (arcade > 0) uilab::ArcadeRoom(view, static_cast<room::RoomType>(arcade), seats);
    else if (inRoom || arcade == 0) {
        uilab::JoinRoom(view);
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
    // --moderation: Public rooms, where the first press asks for the first room listed, which the door refuses.
    std::optional<uilab::ModerationLab> moderationDoor;
    if (!moderationState.empty()) {
        const auto door = uilab::Moderation(moderationState);
        if (!door) return 4;
        moderationDoor.emplace(*door);
        publicLab = true; screen = "public-rooms"; keys = keys.empty() ? "enter" : "enter," + keys;
    }
    if (publicLab) uilab::PublicLab(view);
    // The helper's side for --public: each Ember ID request answered, the room list on asking.
    std::uint64_t identityAsked = 0;
    bool listAsked = false, hostAsked = false, leaveAsked = false;
    ui::MenuWalk walk;
    std::ofstream walkLog;
    if (!walkFile.empty()) walkLog.open(walkFile, std::ios::trunc);
    if (!walkFrom.empty() && !walk.StartAt(walkFrom)) { if (walkLog.is_open()) walkLog << "FAIL walk-from: no step named " << walkFrom << std::endl; return 3; }
    if (rankings) uilab::Rankings(view);
    if (!archiveState.empty()) uilab::Archive(view, archiveState);
    if (!profile.empty()) uilab::Profile(view, profile);
    else if (screen == "awards" || screen == "sets") uilab::Profile(view, "played");
    if (!mainChoice.empty()) view.preferences.mainFighter = mainChoice == "none" ? -1 : std::atoi(mainChoice.c_str());
    if (!profile.empty() || screen == "awards" || screen == "card" || screen == "sets") uilab::ProfileSets(view, setsState.empty() ? "full" : setsState);
    // No service to read points from: the Ember ID is off (the sets' service with it).
    if (profile == "noservice") { view.identity = {}; view.identity.known = true; view.identity.state = "disabled"; }
    if (!friendsState.empty() && !uilab::Friends(view, friendsState)) return 4;
    if (!playerState.empty() && !uilab::Player(view, playerState)) return 4;
    if (!findState.empty() && !uilab::Find(view, findState)) return 4;
    // Another player's Sets tab lists the archive's sets under their name (Player 2, or Player 6 and Player 3 for friends).
    if (!playerState.empty()) {
        const std::string name = playerState == "room" ? "Player 3" : playerState == "friend" ? "Player 6" : playerState == "blocked" ? "Player 16" : "Player 2";
        uilab::ProfileSets(view, setsState.empty() ? "full" : setsState, name);
    }
    if (!points.empty()) {
        if (profile.empty()) uilab::Profile(view, "played");
        uilab::RoomPoints(view, points != "private", relationState, supporter);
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
        if (moderationDoor && tournament) moderationDoor->Asked(tournament->tournament);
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
        if (ImGui::IsKeyPressed(ImGuiKey_F5)) { inRoom = !inRoom; view = uilab::FakeView(); if (inRoom) uilab::JoinRoom(view); }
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
        if (listAsked) { listAsked = false; uilab::PublicRooms(view); }
        if (moderationDoor) {
            moderationDoor->Answer(view.publicRooms);
            // The scripted keys start on the next frame: the first is pressed on the first room.
            if (frame == 29) shell.Navigation().Prefer("pr-room:a");
        }
        if (hostAsked) { hostAsked = false; uilab::JoinRoom(view); }
        if (leaveAsked) { leaveAsked = false; view = uilab::FakeView(); }
        const bool snap = ImGui::IsKeyPressed(ImGuiKey_F12);
        // The menu art stands in for a watched game's picture (F6).
        if (ImGui::IsKeyPressed(ImGuiKey_F6)) pip = !pip;
        view.watchedPicture = pip && view.preferences.pictureMode != netplay::PictureOff ? art.MenuBackdrop().texture : ImTextureID{};
        if (!recovery.empty()) {
            ui::DrawRecoveryMenu(recoveryMenu, recoveryState, recovery == "launch" ? loc::T("launcher.recovery_opened") : "", recovery != "launch", ui::Tone::Error, true);
        } else if (meterLab) {
            static const training::View lab = MeterLabView();
            ember::TrainingFeatures features;
            features.inputHistory = features.classicInputs = features.proximityGuard = true;
            ui::SetTrainingFeatures(features);
            ui::DrawTrainingHud(lab, false, false);
            // After the HUD: a window that never comes to the front is put behind those made before it.
            DrawLabBackdrop();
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
            replay.offer.inputs = replay.offer.takeover = replay.offer.meter = true; // SF4's replay player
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
            // --team: the four fighters, long names among them, each with their own link as that seat's copy hears it (its
            // own fighter has no ping).
            if (teamView >= 0) {
                const bool first = teamView == 0;
                strip.team[0] = {{"Player 1", NetworkLink::Wired, strip.badges[0], first ? -1 : 74, false},
                    {"Player 3 with a long name", NetworkLink::Wireless, SkillBadge::OfClass(5, true), first ? 186 : 192, false}};
                strip.team[1] = {{"Player 2", NetworkLink::Wireless, strip.badges[1], first ? 74 : -1, false},
                    {"Player 4 with a long name", NetworkLink::Unknown, SkillBadge(), -1, true}};
                strip.pingMs = 186; strip.connectionWarning = true; strip.disconnectCountdownMs = 4400;
                strip.terms = "Game 2 \xc2\xb7 First to 2 \xc2\xb7 Rounds 2, 99 s \xc2\xb7 Gems: Casual";
            }
            // Room chat over the fight (FightChatBox.hxx): a folded repeat, a watcher's line and this player's own, fading,
            // with Player 2 writing; or the message box over the same conversation, which the lab's keys type into.
            ui::FightChatFeedView feed;
            feed.entries = {{"Player 2", loc::T("chat.quick.gg"), 2, false, 1}, {"Player 3", "that whiff punish was clean", 1, false, 1}, {"Player 1", loc::T("chat.quick.thanks"), 1, true, .6f}};
            feed.typing = loc::Tf("chat.typing.one", "Player 2"); feed.prompt = loc::Tf("fightchat.prompt", ui::FightChatKeyName(netplay::FightChatPreferences::Key::Enter));
            if (chatBox) {
                static ui::ChatOutbox outbox = [] { ui::ChatOutbox drafted; drafted.Edit("close one, run it back?", 0); return drafted; }();
                ui::FightChatBoxView box;
                box.recent = feed.entries;
                for (auto& entry : box.recent) entry.alpha = 1;
                box.recent.insert(box.recent.begin(), ui::FightChatEntry{"Player 2", "that last round was a robbery and you know it, I had the read on the wake up and still ate the ultra", 1, false, 1});
                box.typing = feed.typing;
                box.note = loc::T(watching ? "fightchat.note_watching" : "fightchat.note");
                ui::DrawFightChatBox(box, outbox, ImGui::GetTime(), ui::MatchStripGeometry(strip).panel);
            } else if (!quiet) ui::DrawFightChatFeed(feed, ui::MatchStripGeometry(strip).panel);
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
