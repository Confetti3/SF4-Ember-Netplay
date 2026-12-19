#include "sf4e__Music.hxx"

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <intrin.h>
#include <detours/detours.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "spdlog/spdlog.h"

#include "sf4e__MenuMusic.hxx"
#include "../common/MenuReload.hxx"
#include "../common/LiveTrack.hxx"
#include "../common/MoveTheme.hxx"
#include "../common/MusicFolder.hxx"
#include "../common/MusicVolume.hxx"
#include "../common/OwnPlay.hxx"
#include "../common/MusicTickPlan.hxx"
#include "../common/PauseTell.hxx"
#include "sf4e__MusicVoice.hxx"
#include "sf4e__NetplayFacade.hxx"
#include "sf4e__Platform.hxx"
#include "../training/ConfirmedSamples.hxx"
#include "../Dimps/Dimps__Game.hxx"
#include "../Dimps/Dimps__Game__Battle__System.hxx"
#include "../Dimps/Dimps__GameEvents.hxx"
#include "../Dimps/Dimps__Sound.hxx"
#include "../netplay/SettingsStore.hxx"
#include "../platform/SystemMedia.hxx"
#include "../platform/Utf8.hxx"
#include "../training/GameFiles.hxx"

namespace sf4e { namespace Music {
namespace {
using rSystem = Dimps::Game::Battle::System;

// The battle music player's constructor (Steam 1.05, RVA 0x192630, thiscall),
// from Flavio's #113: it copies {sheet, mode} and makes three cue players for
// mode 1, the stage banks' three tracks, or one for mode 0. A fighter's bank
// has one cue, so it needs mode 0, or a change of track (the Ultra or the
// low-time music) plays a cue the bank lacks and the music stops. Its one
// caller that builds the battle's player returns to RVA 0x1928e8.
struct BgmInit { std::uint32_t sheet; int mode; };
static_assert(sizeof(BgmInit) == 8, "The player's init is two 32-bit fields");
using BgmConstructor = void* (__thiscall*)(void*, const BgmInit*);
BgmConstructor construct = nullptr;
std::uintptr_t constructCaller = 0;
bool attached = false;
// A fighter's bank is the battle's: the next player made gets one cue.
std::atomic<bool> fighterBank{false};
// This PC's seat in a room match, Player 2's or else Player 1's (offline, watching), read on the game thread
// (the match's endpoints are the runtime's) for the battle's music, which may load on another.
std::atomic<int> localSide{0};

void* __fastcall ConstructBgm(void* self, void*, const BgmInit* init) {
    if (init && fighterBank && reinterpret_cast<std::uintptr_t>(_ReturnAddress()) == constructCaller) {
        BgmInit oneCue = *init;
        oneCue.mode = 0;
        return construct(self, &oneCue);
    }
    return construct(self, init);
}

// The code a track's bank is loaded by: its path between "BGM_" and ".csb".
const std::string& CodeOf(const music::Track& track) {
    static const std::vector<std::string> codes = [] {
        std::vector<std::string> list;
        const std::size_t head = std::strlen("battle/sound/bgm/BGM_"), tail = std::strlen(".csb");
        for (const auto& one : music::Tracks()) list.push_back(one.path.substr(head, one.path.size() - head - tail));
        return list;
    }();
    return codes[static_cast<std::size_t>(&track - music::Tracks().data())];
}

// What the game is told and what it plays. The runtime's tick, the battle
// loader (BattleBankCode), CloseBattle and the GGPO callbacks (ObserveFrame)
// each reach it, so everything is behind the lock, and no call into the game
// is made while it is held.
std::mutex lock;
music::Choices choices;
// The game's tracks found as the game started, and with them the own files
// found in the music folder (installed); which folder that was; each scan of
// it counted, so only the last one's files are kept.
music::Installed installed, gameTracks;
std::vector<music::OwnFile> ownFiles;
std::string folderInUse;
unsigned scans = 0;
std::mt19937 rolls;
bool started = false;
// An own file on Ember's voice, over the game's paused music, and a file
// that would not play, not tried again until the folder is read again.
music::OwnPlay own;
music::TrackId failedTrack;
// The menus: the track the entry points at (none: the game's own), and its
// bank loaded again at the main menu once it changed (MenuReload.hxx).
music::TrackId menuTrack;
music::MenuReload menuReload;
// The player's own Pause, and the players it was told to; a press to write
// in the log with what the next tick tells.
music::PauseTell pauses;
// Where the music comes from. With System media another app's music plays,
// the buttons go to it and `pauses` holds the game's players paused.
music::Source source = music::Source::Game;
bool notePause = false;
// Where the runtime's tick found the game: at the main menu, and in a battle
// no rollback peer shares (`offline`), where its track can change while it runs.
bool atMenu = false, offline = false;
// The game's Options music level, read each tick (Dimps::Sound::MusicLevel).
int volumeLevel = -1;
// A level set from the music controls, saved once it has settled for a
// second, as the Options screen saves once on leaving; 0 for none to save.
ULONGLONG volumeSetAt = 0;
// The battle before, and the next battle's track asked for.
music::Before before;
// The battle under way, from when its music loads (ChooseBank) to its close:
// whether its music was chosen, the track it plays and the one its own players
// play, and for a fighter's theme from a move (MoveTheme.hxx) its fighters by
// side, its sheet when Ember made it and the frames read until confirmed.
// A new one each battle.
struct BattleMusic {
    bool chosen = false;
    music::TrackId track, players;
    int fighters[2] = {-1, -1};
    Dimps::Sound::SheetResource* themeSheet = nullptr;
    training::ConfirmedSamples samples;
};
BattleMusic thisBattle;
// A battle frame ran since the last battle closed: its players are read even
// where its music did not load through BattleBankCode. Set without the lock.
std::atomic<bool> battleOpen{false};
// The theme from a move and whether this battle is read for it (also read
// without the lock), and a battle's track changed while it runs (LiveTrack.hxx).
music::MoveTheme move;
std::atomic<bool> moveWatch{false};
music::LiveTrack<Dimps::Sound::SheetResource> live;
// Sheets Ember made and gave up, released once they no longer load.
music::Retired<Dimps::Sound::SheetResource> retired;

// Lock held. The entry follows menuTrack.
void PointMenu() {
    const auto* track = music::Find(menuTrack);
    MenuMusic::Game().Point(track ? track->path.c_str() : nullptr);
}
// Lock held. The menus' track is `track` from now on: the entry points at it
// and, at the main menu, it loads at once.
void ChangeMenu(music::TrackId track) {
    menuTrack = track;
    PointMenu();
    menuReload.Ask();
}
// Lock held. In a battle no peer shares, `track` plays from now: the
// battle's own players go on with theirs, an own file plays on the voice,
// and another track once its sheet is made and ready (the next ticks).
void ChangeBattle(const music::TrackId& track) {
    thisBattle.track = before.played = track;
    if (track != thisBattle.players && !track.IsOwn() && track != live.Track()) { live.Ask(track); return; }
    retired.Add(live.Cancel());
    if (track == thisBattle.players) own.End();
    else own.Start(track);
}
// Lock held. What the battle plays now, for when a change could not be made.
music::TrackId Heard() {
    const auto& now = own.Now();
    return music::Find(now) || now.IsOwn() ? now : thisBattle.players;
}
Dimps::Sound::MenuBgm* MenuBgm() {
    void* app = Dimps::GameEvents::MainMenu::exitMethods.GetApp ? Dimps::GameEvents::MainMenu::exitMethods.GetApp() : nullptr;
    return app ? reinterpret_cast<Dimps::Sound::MenuBgm*>(Dimps::GameEvents::MainMenu::GetAppSoundManager(app)) : nullptr;
}
void* BattleSoundUnit() {
    rSystem* system = rSystem::staticMethods.GetSingleton ? rSystem::staticMethods.GetSingleton() : nullptr;
    return system ? (system->*rSystem::publicMethods.GetUnitByIndex)(rSystem::U_SOUND) : nullptr;
}
namespace fs = std::filesystem;
// The folder the player chose, or Ember's Music folder, made the first time it is used.
fs::path FolderOf(const std::string& chosen) {
    if (!chosen.empty()) return fs::u8path(chosen);
    const fs::path folder = fs::path(netplay::SettingsStore::DefaultDirectory()) / L"Music";
    std::error_code ignored;
    fs::create_directories(folder, ignored);
    return folder;
}
// Lock held. The folder is read on a thread of its own; its files join the
// tracks when it is done. Without the game's pause no own file plays, as
// the game's music would go on under it.
void ReadFolder() {
    const unsigned scan = ++scans;
    const std::string chosen = choices.folder;
    std::thread([scan, chosen] {
        const fs::path folder = FolderOf(chosen);
        auto files = music::ScanFolder(folder);
        std::lock_guard<std::mutex> hold(lock);
        if (scan != scans) return;
        folderInUse = platform::WideToUtf8(folder.wstring());
        ownFiles = Dimps::Sound::PauseKnown() ? std::move(files) : std::vector<music::OwnFile>();
        installed = gameTracks;
        for (const auto& file : ownFiles) installed.push_back(file.id);
        failedTrack = music::TrackId();
    }).detach();
}
// Lock held. What the voice reads for `track`, on its own thread: an own file.
std::function<std::vector<std::uint8_t>()> LoaderOf(const music::TrackId& track) {
    const auto* file = music::FindOwn(ownFiles, track);
    const std::string path = file ? file->path : std::string();
    return [path] {
        std::vector<std::uint8_t> bytes;
        std::ifstream in(fs::u8path(path), std::ios::binary);
        if (in) bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        return bytes;
    };
}
// The battle's fighters by side from its request, -1 for none the catalog knows.
void Fighters(music::Battle& battle) {
    rSystem* system = rSystem::staticMethods.GetSingleton ? rSystem::staticMethods.GetSingleton() : nullptr;
    auto** request = system ? rSystem::GetRequest(system) : nullptr;
    for (int side = 0; side < 2; ++side) {
        const int id = request && *request ? Dimps::Game::Request::GetFighterId(*request, side) : -1;
        battle.fighters[side] = selection::FindFighter(id) ? id : -1;
    }
    battle.localSide = localSide;
}
}

void Install() {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    // push ebp; mov ebp, esp; push -1; push 0x902938 (its unwind table).
    const unsigned char native[] = {0x55, 0x8b, 0xec, 0x6a, 0xff, 0x68, 0x38, 0x29, 0x90, 0x00};
    if (std::memcmp(reinterpret_cast<const void*>(base + 0x192630), native, sizeof native) != 0) {
        spdlog::warn("Music: the battle music player's constructor holds other bytes than this game build's; battle music stays the game's");
        return;
    }
    construct = reinterpret_cast<BgmConstructor>(base + 0x192630);
    constructCaller = base + 0x1928e8;
    attached = DetourAttach(reinterpret_cast<PVOID*>(&construct), reinterpret_cast<PVOID>(ConstructBgm)) == NO_ERROR;
    if (!attached) spdlog::warn("Music: the hook on the battle music player's constructor could not be attached; battle music stays the game's");
}

void Start(const music::Choices& saved) {
    wchar_t exe[MAX_PATH] = {};
    const std::filesystem::path game = GetModuleFileNameW(nullptr, exe, MAX_PATH) ? std::filesystem::path(exe).parent_path() : std::filesystem::path();
    music::Installed found;
    std::error_code ignored;
    for (const auto& track : music::Tracks())
        for (const char* layer : training::GameLayers)
            if (!game.empty() && std::filesystem::is_regular_file(game / layer / track.path, ignored)) { found.push_back(track.id); break; }
    spdlog::info("Music: {} of the game's {} music banks found", found.size(), music::Tracks().size());
    std::lock_guard<std::mutex> hold(lock);
    gameTracks = installed = std::move(found);
    rolls.seed(static_cast<unsigned>(GetTickCount64() ^ GetCurrentProcessId()));
    choices = saved;
    started = true;
    // The menu has not loaded its music yet: the entry is enough.
    menuTrack = music::MenuTrack(choices, installed, rolls(), music::TrackId());
    PointMenu();
    ReadFolder();
}

void Use(const music::Choices& saved) {
    std::lock_guard<std::mutex> hold(lock);
    const bool menuChanged = saved.menu != choices.menu || music::MenuList(saved, installed) != music::MenuList(choices, installed);
    const bool folderChanged = saved.folder != choices.folder;
    choices = saved;
    if (started && folderChanged) ReadFolder();
    // A menu track still in the new list keeps playing.
    if (started && menuChanged && !music::Has(music::MenuList(choices, installed), menuTrack))
        ChangeMenu(music::MenuTrack(choices, installed, rolls(), menuTrack));
}

namespace {
// Lock held. `track` plays: at once at the menus or in a battle no peer
// shares, else in the next battle.
void PlayTrack(const music::TrackId& track) {
    if (!music::Has(installed, track)) return;
    if (thisBattle.chosen && offline && live.Works()) ChangeBattle(track);
    else if (thisBattle.chosen) before.queued = track;
    else ChangeMenu(track);
}
// Lock held. The track `step` away: in a battle through its list from the next
// battle's track asked for, else from what it plays; at the menus through
// theirs. With the game's own menu track chosen, through every track until the
// next match ends, when the game's own plays again.
music::TrackId Stepped(int step) {
    if (thisBattle.chosen)
        return music::Step(music::MatchList(choices, installed), before.queued != music::TrackId() ? before.queued : thisBattle.track, step);
    const auto list = music::MenuList(choices, installed);
    return music::Step(list.empty() ? installed : list, menuTrack, step);
}
// Explorer opens away from the game thread, with COM as the shell asks, and
// only on a folder: the folder is its argument, never run itself.
void OpenFolder(const std::string& chosen) {
    std::thread([chosen] {
        const fs::path folder = FolderOf(chosen);
        std::error_code ignored;
        if (!fs::is_directory(folder, ignored)) return;
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
        const std::wstring argument = L"\"" + folder.wstring() + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", argument.c_str(), nullptr, SW_SHOWNORMAL);
        if (com) CoUninitialize();
    }).detach();
}
// A pause, a resume or a change of source: the next tick logs it, and Ember's
// voice holds or goes on with it. Lock held.
void PauseChanged() {
    notePause = true;
    if (own.Asked()) MusicVoice::Pause(pauses.Holding());
}
// The other app's button for one of the player's, with System media as the source.
std::optional<media::Order> SessionOrder(music::Button button) {
    switch (button) {
    case music::Button::Pause: return media::Order::Pause;
    case music::Button::Play: return media::Order::Play;
    case music::Button::Next: return media::Order::Next;
    case music::Button::Previous: return media::Order::Previous;
    case music::Button::OpenFolder:
    case music::Button::Rescan: break;
    }
    return std::nullopt;
}
}

void Press(music::Button button) {
    const auto order = SessionOrder(button);
    bool toSession = false;
    {
        std::lock_guard<std::mutex> hold(lock);
        toSession = order && source == music::Source::System;
    }
    // Outside the lock: the service takes it on its own thread.
    if (toSession) { platform::system_media::Ask(*order); return; }
    std::lock_guard<std::mutex> hold(lock);
    if (!started) return;
    switch (button) {
    case music::Button::Pause:
    case music::Button::Play:
        // The players are told in the next tick; Ember's voice now.
        if (!Dimps::Sound::PauseKnown()) spdlog::info("Music: a request was refused because the game's music pause is not bound");
        else pauses.Pause(button == music::Button::Pause);
        PauseChanged();
        return;
    case music::Button::Next: PlayTrack(Stepped(1)); return;
    case music::Button::Previous: PlayTrack(Stepped(-1)); return;
    case music::Button::Rescan: ReadFolder(); return;
    case music::Button::OpenFolder: OpenFolder(choices.folder); return;
    }
}

void PlayNext(const music::PlayNext& next) {
    std::lock_guard<std::mutex> hold(lock);
    if (started) PlayTrack(next.track);
}

void ChooseSource(const music::ChooseSource& choice) {
    // System media only once this PC shows it; the screens show why not.
    const auto service = platform::system_media::Read()->service;
    std::lock_guard<std::mutex> hold(lock);
    // Another app's music is the source while the game's music and Ember's voice hold paused
    // through the same pause as Pause; they go on as the game is the source again, unless the
    // player's own Pause holds.
    const auto chosen = music::ChosenSource(source, choice.source, service);
    if (chosen == source) return;
    source = chosen;
    const bool system = source == music::Source::System;
    pauses.Hold(system);
    spdlog::info("Music: the music comes from {}", system ? "another app" : "the game");
    PauseChanged();
}

void SetVolume(const music::Volume& volume) {
    // The game's own setting, set as its Options screen does, outside the lock.
    const bool set = Dimps::Sound::SetMusicLevel(volume.level);
    std::lock_guard<std::mutex> hold(lock);
    if (set) { volumeLevel = volume.level; volumeSetAt = GetTickCount64(); }
}

namespace {
using MenuCall = music::MenuReload::Call;
// One tick: the plan from the models, and what the executor needs beside it from the game side.
struct GameTick {
    music::TickPlan<Dimps::Sound::SheetResource> plan;
    MenuCall call = MenuCall::None;
    Dimps::Sound::MenuBgm* bgm = nullptr;
    std::optional<music::Players> players;
    std::function<std::vector<std::uint8_t>()> loader;
    std::string livePath;
    Dimps::Sound::SheetResource* themePolled = nullptr;
    bool paused = false, held = false, note = false;
};
// What a tick's native calls found, for Settle: whether the plan's theme or
// live track started, each sheet polled (1 ready, 0 loading, below 0 failed:
// Dimps::Sound::PollSheet) with its handle once ready, the live track's sheet
// made, the given-up sheets still loading, and whether the menu's bank played.
struct TickResults {
    struct Poll { int state = 0; std::uint32_t sheet = music::MoveTheme::NoHandle; };
    bool started = false, menuPlayed = false;
    Poll live, theme;
    Dimps::Sound::SheetResource* liveSheet = nullptr;
    std::vector<Dimps::Sound::SheetResource*> stillLoading;
};
TickResults::Poll PollOf(Dimps::Sound::SheetResource* sheet) {
    TickResults::Poll poll;
    poll.state = Dimps::Sound::PollSheet(sheet);
    if (poll.state == 1) poll.sheet = Dimps::Sound::SheetOf(sheet);
    return poll;
}

// The tick's native calls, outside the lock, in the plan's order (MusicTickPlan.hxx).
TickResults Run(GameTick& tick) {
    TickResults results;
    auto& plan = tick.plan;
    const auto none = music::MoveTheme::NoHandle;
    // If a player turns out not to hold a pause while it streams, the fallback is to
    // stop the game's music and load it again (Release, Load, Play) when the voice stops.
    if (plan.themeStop != none) Dimps::Sound::StopAndFree(plan.themeStop);
    if (plan.liveStop != none) Dimps::Sound::StopPlayer(plan.liveStop);
    if (plan.voiceStop) MusicVoice::Stop();
    Dimps::Sound::PausePlayers(plan.resume, false);
    if (plan.start) switch (plan.output) {
    case music::Output::Voice:
        MusicVoice::Play(std::move(tick.loader));
        MusicVoice::Pause(tick.paused);
        break;
    case music::Output::Theme: {
        // The theme plays as music on the player taken as the battle loaded, which the battle's end frees.
        const std::uint32_t sheet = plan.borrowed ? Dimps::Sound::BattleBankSheet(music::ThemeCue.bank) : plan.sheet;
        results.started = Dimps::Sound::PlayCue(sheet, 0, plan.player);
        break;
    }
    case music::Output::Live:
        // A track changed in the battle plays on Ember's player, which the battle's end frees. A
        // cue starts with its player's pause as it was, so the player is resumed first; a pause
        // that holds is told again below.
        Dimps::Sound::PausePlayers({plan.player}, false);
        results.started = Dimps::Sound::PlayCue(plan.sheet, 0, plan.player);
        break;
    }
    Dimps::Sound::PausePlayers(plan.hold, true);
    if (plan.livePolled) results.live = PollOf(plan.livePolled);
    if (plan.liveLoad != music::TrackId()) results.liveSheet = tick.livePath.empty() ? nullptr : Dimps::Sound::LoadSheet(tick.livePath.c_str());
    if (tick.themePolled) results.theme = PollOf(tick.themePolled);
    for (auto* sheet : plan.release) {
        if (Dimps::Sound::PollSheet(sheet) == 0) results.stillLoading.push_back(sheet);
        else Dimps::Sound::ReleaseSheet(sheet);
    }
    if (tick.call == MenuCall::Reload || tick.call == MenuCall::FallBack) { Dimps::Sound::ReleaseMenuBgm(tick.bgm); Dimps::Sound::LoadMenuBgm(tick.bgm); }
    else if (tick.call == MenuCall::Play && Dimps::Sound::MenuBgmReady(tick.bgm)) {
        Dimps::Sound::PlayMenuBgm(tick.bgm);
        results.menuPlayed = true;
    }
    for (const auto* calls : {&plan.told, &plan.themeTold, &plan.liveTold}) {
        Dimps::Sound::PausePlayers(calls->resume, false);
        Dimps::Sound::PausePlayers(calls->pause, true);
    }
    if (tick.note) {
        const bool pause = tick.paused;
        auto handles = pause ? plan.told.pause : plan.told.resume;
        const auto& mine = pause ? plan.liveTold.pause : plan.liveTold.resume;
        handles.insert(handles.end(), mine.begin(), mine.end());
        const auto valid = std::count_if(handles.begin(), handles.end(), [](std::uint32_t handle) { return handle != ~0u; });
        const char* place = !tick.players ? "no" : tick.players->where == music::Where::Battle ? "the battle's" : "the main menu's";
        spdlog::info("Music: {} told to {} of {} music players ({} with a handle){}{}", pause ? "pause" : "resume", handles.size(), place, valid,
            Dimps::Sound::PauseKnown() ? "" : "; the game's pause is not this build's", tick.held ? "; they stay held under Ember's own music or a menu load" : "");
    }
    return results;
}

// Lock held. What the tick's native calls found, told to the models in the plan's order.
void Settle(const GameTick& tick, const TickResults& results) {
    const auto& plan = tick.plan;
    if (plan.start && plan.output == music::Output::Theme) {
        if (results.started) move.Playing();
        else own.End();
    }
    if (plan.start && plan.output == music::Output::Live && !results.started) {
        spdlog::warn("Music: the battle's new track would not play; its music goes on");
        own.End();
        thisBattle.track = before.played = thisBattle.players;
    }
    bool liveFailed = false;
    if (plan.livePolled && live.Loading() == plan.livePolled) {
        if (results.live.state == 1 && results.live.sheet != music::MoveTheme::NoHandle) {
            retired.Add(live.Loaded(plan.livePolled, results.live.sheet));
            own.Start(live.Track());
        } else if (results.live.state != 0) {
            retired.Add(live.Failed(plan.livePolled));
            liveFailed = true;
        }
    }
    if (plan.liveLoad != music::TrackId()) {
        retired.Add(live.Load(plan.liveLoad, results.liveSheet));
        liveFailed = liveFailed || !results.liveSheet;
    }
    if (liveFailed) {
        spdlog::warn("Music: the battle's new track did not load; its music goes on");
        thisBattle.track = before.played = Heard();
    }
    if (tick.themePolled && thisBattle.themeSheet == tick.themePolled) {
        if (results.theme.state == 1) move.Loaded(results.theme.sheet);
        else if (results.theme.state < 0) move.Failed();
    }
    for (auto* sheet : results.stillLoading) retired.StillLoading(sheet);
    if (results.menuPlayed) menuReload.Played();
}
}

void Tick(bool atMainMenu, bool noPeer) {
    const int level = Dimps::Sound::MusicLevel();
    NetplayFacade::RuntimeMatchEndpoints seats;
    localSide = NetplayFacade::GetRuntimeMatchEndpoints(seats) && seats.localSlot == 1 ? 1 : 0;
    bool battle, saveVolume;
    {
        std::lock_guard<std::mutex> hold(lock);
        atMenu = atMainMenu;
        offline = noPeer;
        volumeLevel = level;
        saveVolume = music::VolumeSaveDue(volumeSetAt, GetTickCount64(), atMainMenu, noPeer);
        if (!started) return;
        battle = thisBattle.chosen;
    }
    // Not while the save data controller is busy with another request (a replay's read), and not in an online
    // match: the save shows the game's saving note. Marking the data changed writes nothing, so the save is
    // started too, as a battle's replay save starts it (6: no unlock messages first).
    using SaveData = Dimps::Game::SaveDataController;
    if (saveVolume && SaveData::staticMethods.GetSingleton) {
        SaveData* saves = SaveData::staticMethods.GetSingleton();
        if (saves && !(saves->*SaveData::publicMethods.Busy)()) {
            (saves->*SaveData::publicMethods.RequestSave)();
            (saves->*SaveData::publicMethods.StartOperation)(6);
            std::lock_guard<std::mutex> hold(lock);
            volumeSetAt = 0;
        }
    }
    // The game's music players here: a battle's, or the main menu's.
    auto* bgm = atMainMenu ? MenuBgm() : nullptr;
    std::optional<music::Players> players;
    if (battle || battleOpen) players = music::Players{music::Where::Battle, Dimps::Sound::BattleBgmPlayers(BattleSoundUnit())};
    else if (atMainMenu) players = music::Players{music::Where::Menu, Dimps::Sound::MenuBgmPlayers(bgm)};
    GameTick tick;
    tick.bgm = bgm;
    {
        std::lock_guard<std::mutex> hold(lock);
        tick.call = menuReload.Tick(Dimps::Sound::MenuBgmKnown(), atMainMenu, GetTickCount64());
        if (tick.call == MenuCall::Reload) pauses.Pause(false);
        // A bank that does not load in ten seconds: the game's own once, then nothing more.
        if (tick.call == MenuCall::FallBack || tick.call == MenuCall::GiveUp)
            spdlog::warn("Music: the menu's bank did not load in 10 s{}", tick.call == MenuCall::FallBack ? "; the game's own music plays instead" : "");
        if (tick.call == MenuCall::FallBack) { menuTrack = music::TrackId(); PointMenu(); }
        // The menus load their music again, or the voice could not play: the game's music goes on.
        if (tick.call == MenuCall::Reload || tick.call == MenuCall::FallBack) own.End();
        if (MusicVoice::Failed()) { const auto failed = own.VoiceFailed(); if (failed != music::TrackId()) failedTrack = failed; }
        // An own file chosen for the menus plays once their music is loaded.
        if (atMainMenu && !thisBattle.chosen && menuTrack.IsOwn() && !menuReload.Busy() && !own.Asked() && menuTrack != failedTrack) own.Start(menuTrack);
        // The player's own Pause: the game's players, unless Ember's own music holds them or the
        // menus load their music again, and the theme's and the live player.
        tick.plan = music::PlanTick(own, players, menuReload.Loading(), move, live, retired, pauses);
        if (tick.plan.start && tick.plan.output == music::Output::Voice) tick.loader = LoaderOf(tick.plan.track);
        if (const auto* track = music::Find(tick.plan.liveLoad)) tick.livePath = track->path;
        if (move.IsLoading()) tick.themePolled = thisBattle.themeSheet;
        tick.players = players;
        tick.paused = pauses.Holding();
        tick.held = menuReload.Loading() || own.Playing();
        tick.note = std::exchange(notePause, false);
    }
    const TickResults results = Run(tick);
    std::lock_guard<std::mutex> hold(lock);
    Settle(tick, results);
}

void BattleClosed() {
    music::MoveTheme::Release theme;
    music::LiveTrack<Dimps::Sound::SheetResource>::Release changed;
    Dimps::Sound::SheetResource* sheet = nullptr;
    {
        std::lock_guard<std::mutex> hold(lock);
        // Ember's players and sheets go with the battle, played or not.
        theme = move.End();
        changed = live.End();
        sheet = thisBattle.themeSheet;
        thisBattle = BattleMusic();
        moveWatch = false;
    }
    Dimps::Sound::StopAndFree(theme.player);
    Dimps::Sound::StopAndFree(changed.player);
    std::lock_guard<std::mutex> hold(lock);
    if (theme.resource) retired.Add(sheet);
    retired.Add(changed.loading);
    retired.Add(changed.current);
    battleOpen = false;
    fighterBank = false;
    // The battle's players go with it; a pause the menu's players were told
    // is resumed when the menu is back.
    pauses.Pause(false);
    pauses.Forget(music::Where::Battle);
    pauses.Forget(music::Where::Theme);
    pauses.Forget(music::Where::Live);
    own.End();
    own.Gone(music::Where::Battle);
    // Endless lobby music and My mix play another track after every match; the
    // menu loads it as it starts its music again.
    if (started) {
        // With the game's own track chosen, a track Next or Previous stepped to
        // ends with the match.
        menuTrack = choices.menu == music::MenuMusic::Game ? music::TrackId() : music::MenuTrack(choices, installed, rolls(), menuTrack);
        PointMenu();
    }
}

namespace {
const char* ChooseBank(int stage, bool modBank, const char* gameCode, const char*& themePath, bool& watch, bool& changes) {
    music::Battle battle;
    battle.stage = music::StageTrack(stage);
    battle.modBank = modBank;
    Fighters(battle);
    std::lock_guard<std::mutex> hold(lock);
    if (!started || !attached) return gameCode;
    // Once a battle: a second load of its music plays what the first chose.
    if (!thisBattle.chosen) {
        thisBattle.chosen = true;
        thisBattle.track = music::MatchTrack(choices, battle, installed, rolls(), before);
        before.battle = battle;
        before.played = thisBattle.track;
        before.queued = music::TrackId();
        // What the battle's own players play, and whether its track can change while it runs.
        thisBattle.players = music::Find(thisBattle.track) ? thisBattle.track : modBank ? music::TrackId() : battle.stage;
        changes = offline && Dimps::Sound::SheetsKnown() && Dimps::Sound::PauseKnown();
        pauses.Pause(false);
        // An own file plays over the stage's music, held paused.
        own.End();
        if (thisBattle.track.IsOwn()) own.Start(thisBattle.track);
        thisBattle.fighters[0] = battle.fighters[0]; thisBattle.fighters[1] = battle.fighters[1];
        const auto* theme = music::Find(music::FighterTrack(music::ThemeCue.fighter));
        if (theme && move.Wanted(thisBattle.fighters[0], thisBattle.fighters[1]) && Dimps::Sound::SheetsKnown() && Dimps::Sound::PauseKnown()) {
            moveWatch = watch = true;
            // The battle's own music is that theme already: its sheet is the game's.
            if (thisBattle.track == theme->id) move.Borrow();
            else themePath = theme->path.c_str();
        }
        spdlog::info("Music: battle on stage {} plays {}", stage, music::Find(thisBattle.track) ? music::Find(thisBattle.track)->path
            : thisBattle.track.IsOwn() ? std::string("a file of the music folder") : std::string("its own bank"));
    }
    const auto* track = music::Find(thisBattle.track);
    fighterBank = track && track->kind == music::TrackKind::Fighter;
    return track ? CodeOf(*track).c_str() : gameCode;
}
}

const char* BattleBankCode(int stage, bool modBank, const char* gameCode) {
    const char* themePath = nullptr;
    bool watch = false, changes = false;
    const char* code = ChooseBank(stage, modBank, gameCode, themePath, watch, changes);
    // Players are taken where the battle loader takes its own, never in the battle: taking one
    // recycles the game's idle players, which a pause leaves idle. They come through Ember's
    // hook on the pool (sf4e__Platform.cxx), as every player does. The theme's sheet is made
    // here too; a battle no peer shares takes one more player, for a track changed while it
    // runs, whose sheet is made then (the game reads its file on its own file thread).
    if (watch || changes) {
        auto* sheet = watch && themePath ? Dimps::Sound::LoadSheet(themePath) : nullptr;
        const std::uint32_t player = watch ? sf4e::Platform::Sound::GetNewPlayerHandle() : music::MoveTheme::NoHandle;
        const std::uint32_t changing = changes ? sf4e::Platform::Sound::GetNewPlayerHandle() : music::MoveTheme::NoHandle;
        std::lock_guard<std::mutex> hold(lock);
        if (sheet) { thisBattle.themeSheet = sheet; move.Loading(); }
        if (watch) move.Reserved(player);
        live.Reserved(changing);
    }
    return code;
}

void ObserveFrame(void* battle, int stateFrame, int lastConfirmedInput) {
    if (battle) battleOpen = true;
    if (!moveWatch || !battle) return;
    using Actor = Dimps::Game::Battle::Chara::Actor;
    using Unit = Dimps::Game::Battle::Chara::Unit;
    auto* system = static_cast<rSystem*>(battle);
    Unit* unit = (system->*rSystem::publicMethods.GetCharaUnit)();
    std::array<training::FighterSample, 2> fighters;
    for (unsigned side = 0; side < 2 && unit; ++side) {
        Actor* actor = (unit->*Unit::publicMethods.GetActorByIndex)(side);
        if (!actor) continue;
        auto& sample = fighters[side];
        sample.status = (actor->*Actor::publicMethods.GetStatus)();
        sample.action = sample.status == Actor::AS_SKILL ? (actor->*Actor::publicMethods.GetActionID)() : -1;
        Dimps::Math::FixedPoint value{};
        (actor->*Actor::publicMethods.GetActionFrame)(&value);
        sample.actionFrame = Dimps::Math::FixedToFloat(&value);
        sample.valid = true;
    }
    std::lock_guard<std::mutex> hold(lock);
    const auto met = [&](const std::array<training::FighterSample, 2>& frame) {
        for (int side = 0; side < 2; ++side)
            if (frame[side].valid && move.Confirmed(thisBattle.fighters[side], frame[side].action, frame[side].actionFrame)) {
                // The tick plays it, over Ember's voice if that plays.
                own.Start(music::MoveTrack);
                pauses.Pause(false);
                moveWatch = false;
                return;
            }
    };
    // A frame of an offline battle, a replay or a watched match is final.
    if (stateFrame <= 0) { met(fighters); return; }
    thisBattle.samples.Capture(stateFrame, fighters);
    int frame = 0;
    std::array<training::FighterSample, 2> next;
    while (moveWatch && thisBattle.samples.Next(lastConfirmedInput, frame, next)) met(next);
}

music::Status Read() {
    music::Status status;
    status.battleWorks = attached;
    status.menuWorks = Dimps::Sound::MenuBgmKnown() && !MenuMusic::Game().Unavailable();
    status.pauseWorks = Dimps::Sound::PauseKnown();
    std::lock_guard<std::mutex> hold(lock);
    status.installed = installed;
    status.folder = folderInUse;
    status.own = ownFiles;
    status.place = thisBattle.chosen ? music::Place::Battle : atMenu ? music::Place::Menu : music::Place::Elsewhere;
    status.playing = own.Asked() ? own.Track() : thisBattle.chosen ? thisBattle.track : menuTrack;
    status.paused = pauses.Paused();
    status.queued = thisBattle.chosen ? before.queued : music::TrackId();
    status.live = thisBattle.chosen && offline && live.Works();
    status.volume = volumeLevel;
    status.source = source;
    return status;
}

} }
