#include "Dimps__Sound.hxx"
#include <cstring>
#include <vector>

#include "Dimps.hxx"
#include "../common/MusicVolume.hxx"

namespace Dimps { namespace Sound {
namespace {
void** soundSystem = nullptr;
int (__cdecl* play)(std::uint32_t, std::uint32_t) = nullptr;
int (__cdecl* isPlaying)(std::uint32_t) = nullptr;
void (__cdecl* stop)(std::uint32_t, int) = nullptr;
int (__cdecl* setPlayerScale)(std::uint32_t, float) = nullptr;
// Steam 1.05, static reading (Flavio's #113 for the menu music's four): Release
// 0x286620, Load 0x2865b0, Ready 0x286460, Play 0x286680 (thiscall), and a
// player's Pause 0x274e30 (cdecl: handle, 1 pauses and 0 resumes; it ignores
// the invalid handle -1).
void (__thiscall* releaseMenu)(MenuBgm*) = nullptr;
void (__thiscall* loadMenu)(MenuBgm*) = nullptr;
int (__thiscall* menuReady)(MenuBgm*) = nullptr;
void (__thiscall* playMenu)(MenuBgm*, int) = nullptr;
void (__cdecl* pausePlayer)(std::uint32_t, int) = nullptr;
// The options (Steam 1.05, static reading): the root "Game" event
// (App::GetRootEvent) holds its OptionData at +0x64, with the sound settings at +0x2c, a 12-byte object whose music level is the byte at +4.
// The Options screen copies them, sets the byte, commits the copy through
// OptionData::setSoundSetting 0x28f200 (thiscall; it checks every byte and
// puts the defaults back on a bad one), applies with 0x28ff60 (thiscall on
// the settings), and on leaving asks SaveDataController for a save
// (Dimps::Game::SaveDataController::RequestSave).
int (__thiscall* setSoundSetting)(void*, const void*) = nullptr;
void (__thiscall* applySound)(void*) = nullptr;
constexpr std::size_t SoundSettingsSize = 12, MusicLevelAt = 4;
// A sheet of Ember's own (Steam 1.05, static reading): SoundResource::Create
// 0x275e40 (cdecl: path, 0x4001, 0 for the battle music's back end, 0, 0),
// RequestSetup 0x275d60 and Update 0x275c10 (thiscall; Update returns 1 once
// ready, the state at +4 is -1 on a failure), the sheet's handle at +0x30
// (-1 for none) and its release, the resource's deleting destructor (vtable
// slot 0, thiscall with 1). The battle loader (0x1ef230 GetInstance, its
// getBankHandle 0x1eefb0: thiscall, 1 for the music table and the music id)
// holds the battle's own. A player (Dimps::Platform::Sound's GetNewPlayerHandle): PlayCue 0x2754c0
// (cdecl: sheet, cue, group 0 for music, player), Stop 0x274d80 (cdecl:
// player, 1 as the battle's end passes) and Free 0x274d30.
void* (__cdecl* createSheet)(const char*, int, int, int, int) = nullptr;
int (__thiscall* setupSheet)(void*) = nullptr;
int (__thiscall* updateSheet)(void*) = nullptr;
void* (__cdecl* battleLoader)() = nullptr;
std::uint32_t (__thiscall* bankHandle)(void*, int, int) = nullptr;
int (__cdecl* playCue)(std::uint32_t, int, int, std::uint32_t) = nullptr;
void (__cdecl* stopPlayer)(std::uint32_t, int) = nullptr;
int (__cdecl* freePlayer)(std::uint32_t) = nullptr;
template <std::size_t N>
bool Holds(std::uintptr_t at, const unsigned char (&bytes)[N]) { return std::memcmp(reinterpret_cast<const void*>(at), bytes, N) == 0; }
}

void Locate(HMODULE executable) {
    const auto base = reinterpret_cast<std::uintptr_t>(executable);
    // USFIV Steam 1.05. The boot sound setup at RVA 0x275690 stores the system
    // at 0x6ac348 with the GAME_SE sheet and its two players. The option menu
    // at RVA 0x224550 previews cues with IsPlaying, Stop(channel, 1), Play.
    soundSystem = reinterpret_cast<void**>(base + 0x6ac348);
    play = reinterpret_cast<int (__cdecl*)(std::uint32_t, std::uint32_t)>(base + 0x275640);
    isPlaying = reinterpret_cast<int (__cdecl*)(std::uint32_t)>(base + 0x275320);
    stop = reinterpret_cast<void (__cdecl*)(std::uint32_t, int)>(base + 0x2752f0);
    // Scales one player on top of master, slider and category volume, and
    // applies to a cue already playing. Every Play resets it to 1.
    setPlayerScale = reinterpret_cast<int (__cdecl*)(std::uint32_t, float)>(base + 0x275150);
    // Bound only where each function starts as this build's does.
    const unsigned char release[] = {0x56, 0x57, 0x8b, 0xf9, 0xe8}, load[] = {0x53, 0x8b, 0xd9, 0x57, 0x8d, 0x4b, 0x18},
        ready[] = {0x83, 0xc1, 0x18, 0xe8}, play[] = {0x55, 0x8b, 0xec, 0x53, 0x8b, 0x5d, 0x08}, pause[] = {0x55, 0x8b, 0xec, 0xa1, 0x48, 0xc3, 0xaa, 0x00};
    if (Holds(base + 0x286620, release) && Holds(base + 0x2865b0, load) && Holds(base + 0x286460, ready) && Holds(base + 0x286680, play)) {
        releaseMenu = reinterpret_cast<void (__thiscall*)(MenuBgm*)>(base + 0x286620);
        loadMenu = reinterpret_cast<void (__thiscall*)(MenuBgm*)>(base + 0x2865b0);
        menuReady = reinterpret_cast<int (__thiscall*)(MenuBgm*)>(base + 0x286460);
        playMenu = reinterpret_cast<void (__thiscall*)(MenuBgm*, int)>(base + 0x286680);
    }
    const unsigned char setSound[] = {0x55, 0x8b, 0xec, 0x56, 0x8b, 0xf1, 0x8b, 0x4e, 0x2c, 0x85},
        apply[] = {0x55, 0x8b, 0xec, 0x8a, 0x41, 0x04, 0x83, 0xec, 0x08, 0x84};
    if (Holds(base + 0x28f200, setSound) && Holds(base + 0x28ff60, apply)) {
        setSoundSetting = reinterpret_cast<int (__thiscall*)(void*, const void*)>(base + 0x28f200);
        applySound = reinterpret_cast<void (__thiscall*)(void*)>(base + 0x28ff60);
    }
    const unsigned char create[] = {0x55, 0x8b, 0xec, 0x6a, 0xff, 0x68}, setup[] = {0xc7, 0x41, 0x0c, 0x01, 0x00, 0x00, 0x00, 0xe9},
        update[] = {0x55, 0x8b, 0xec, 0x51, 0x53, 0x56, 0x8b, 0xf1, 0x8b, 0x46}, loader[] = {0xb8, 0x01, 0x00, 0x00, 0x00, 0x84, 0x05},
        bank[] = {0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0x83, 0xe8, 0x00, 0x56},
        cue[] = {0x55, 0x8b, 0xec, 0x83, 0x3d, 0x48, 0xc3, 0xaa, 0x00, 0x00}, stopIt[] = {0x55, 0x8b, 0xec, 0x83, 0x3d, 0x48, 0xc3, 0xaa, 0x00, 0x00, 0x74},
        freeIt[] = {0x55, 0x8b, 0xec, 0xa1, 0x48, 0xc3, 0xaa, 0x00, 0x85, 0xc0, 0x75};
    if (Holds(base + 0x275e40, create) && Holds(base + 0x275d60, setup) && Holds(base + 0x275c10, update) && Holds(base + 0x1ef230, loader) &&
        Holds(base + 0x1eefb0, bank) && Holds(base + 0x2754c0, cue) && Holds(base + 0x274d80, stopIt) && Holds(base + 0x274d30, freeIt)) {
        createSheet = reinterpret_cast<void* (__cdecl*)(const char*, int, int, int, int)>(base + 0x275e40);
        setupSheet = reinterpret_cast<int (__thiscall*)(void*)>(base + 0x275d60);
        updateSheet = reinterpret_cast<int (__thiscall*)(void*)>(base + 0x275c10);
        battleLoader = reinterpret_cast<void* (__cdecl*)()>(base + 0x1ef230);
        bankHandle = reinterpret_cast<std::uint32_t (__thiscall*)(void*, int, int)>(base + 0x1eefb0);
        playCue = reinterpret_cast<int (__cdecl*)(std::uint32_t, int, int, std::uint32_t)>(base + 0x2754c0);
        stopPlayer = reinterpret_cast<void (__cdecl*)(std::uint32_t, int)>(base + 0x274d80);
        freePlayer = reinterpret_cast<int (__cdecl*)(std::uint32_t)>(base + 0x274d30);
    }
    if (Holds(base + 0x274e30, pause)) pausePlayer = reinterpret_cast<void (__cdecl*)(std::uint32_t, int)>(base + 0x274e30);
}

bool PlaySystemCue(SystemCue cue, SystemChannel channel, float scale) {
    if (!soundSystem || !*soundSystem || !play || !isPlaying || !stop || !setPlayerScale) return false;
    const auto player = static_cast<std::uint32_t>(channel);
    if (isPlaying(player)) stop(player, 1);
    if (!play(static_cast<std::uint32_t>(cue), player)) return false;
    // The channel's player handles follow the sheet at +0x94.
    const auto handle = *reinterpret_cast<const std::uint32_t*>(static_cast<const char*>(*soundSystem) + 0x94 + 4 * player);
    if (scale < 1.f) setPlayerScale(handle, scale < 0.f ? 0.f : scale);
    return true;
}

bool MenuBgmKnown() { return releaseMenu != nullptr; }
bool PauseKnown() { return pausePlayer != nullptr; }
void ReleaseMenuBgm(MenuBgm* bgm) { if (bgm && releaseMenu) releaseMenu(bgm); }
void LoadMenuBgm(MenuBgm* bgm) { if (bgm && loadMenu) loadMenu(bgm); }
bool MenuBgmReady(MenuBgm* bgm) { return bgm && menuReady && menuReady(bgm); }
void PlayMenuBgm(MenuBgm* bgm) { if (bgm && playMenu) playMenu(bgm, 0); }
std::vector<std::uint32_t> MenuBgmPlayers(MenuBgm* bgm) {
    if (!bgm) return {};
    const auto* players = reinterpret_cast<const std::uint32_t*>(bgm);
    return {players[0], players[1]};
}
std::vector<std::uint32_t> BattleBgmPlayers(void* soundUnit) {
    std::vector<std::uint32_t> players;
    const char* bgm = soundUnit ? *reinterpret_cast<char* const*>(static_cast<const char*>(soundUnit) + 8) : nullptr;
    if (!bgm) return players;
    const auto* cues = *reinterpret_cast<const std::uint32_t* const*>(bgm + 8);
    const int count = *reinterpret_cast<const int*>(bgm + 0x10);
    for (int cue = 0; cues && cue < count && cue < 3; ++cue) players.push_back(cues[2 * cue]);
    return players;
}
void PausePlayers(const std::vector<std::uint32_t>& players, bool pause) {
    if (!pausePlayer) return;
    for (const auto player : players) pausePlayer(player, pause ? 1 : 0);
}
namespace {
// The options and their sound settings, each checked: none at boot or between events.
unsigned char* SoundSettings(void*& options) {
    options = nullptr;
    if (!setSoundSetting || !Dimps::App::GetRootEvent || !Dimps::App::RootEventReady()) return nullptr;
    auto* root = reinterpret_cast<unsigned char*>(Dimps::App::GetRootEvent());
    if (!root) return nullptr;
    options = *reinterpret_cast<void**>(root + 0x64);
    return options ? *reinterpret_cast<unsigned char**>(static_cast<unsigned char*>(options) + 0x2c) : nullptr;
}
}
int MusicLevel() {
    void* options = nullptr;
    const unsigned char* settings = SoundSettings(options);
    if (!settings) return -1;
    const int level = static_cast<signed char>(settings[MusicLevelAt]);
    return level >= 0 && level <= sf4e::music::TopVolumeLevel ? level : -1;
}
bool SetMusicLevel(int level) {
    if (level < 0 || level > sf4e::music::TopVolumeLevel) return false;
    void* options = nullptr;
    const unsigned char* settings = SoundSettings(options);
    if (!settings) return false;
    // A copy of the whole object, its table pointer too, as the Options screen makes one.
    alignas(4) unsigned char copy[SoundSettingsSize];
    std::memcpy(copy, settings, sizeof copy);
    copy[MusicLevelAt] = static_cast<unsigned char>(level);
    setSoundSetting(options, copy);
    // The live settings, read again, are what the game now holds and hears.
    unsigned char* live = *reinterpret_cast<unsigned char**>(static_cast<unsigned char*>(options) + 0x2c);
    if (!live) return false;
    applySound(live);
    return live[MusicLevelAt] == level;
}
bool SheetsKnown() { return createSheet != nullptr; }
SheetResource* LoadSheet(const char* path) {
    if (!createSheet || !soundSystem || !*soundSystem) return nullptr;
    void* resource = createSheet(path, 0x4001, 0, 0, 0);
    if (resource) setupSheet(resource);
    return static_cast<SheetResource*>(resource);
}
int PollSheet(SheetResource* resource) {
    if (!resource || !updateSheet) return -1;
    if (updateSheet(resource) == 1) return 1;
    return *reinterpret_cast<const int*>(reinterpret_cast<const char*>(resource) + 4) == -1 ? -1 : 0;
}
std::uint32_t SheetOf(SheetResource* resource) {
    return resource ? *reinterpret_cast<const std::uint32_t*>(reinterpret_cast<const char*>(resource) + 0x30) : ~0u;
}
void ReleaseSheet(SheetResource* resource) {
    if (!resource) return;
    using Destroy = void (__thiscall*)(void*, int);
    (*reinterpret_cast<Destroy* const*>(resource))[0](resource, 1);
}
std::uint32_t BattleBankSheet(int bank) {
    void* loader = battleLoader ? battleLoader() : nullptr;
    return loader ? bankHandle(loader, 1, bank) : ~0u;
}
bool PlayCue(std::uint32_t sheet, int cue, std::uint32_t player) { return playCue && sheet != ~0u && player != ~0u && playCue(sheet, cue, 0, player) == 1; }
void StopPlayer(std::uint32_t player) { if (stopPlayer && player != ~0u) stopPlayer(player, 1); }
void StopAndFree(std::uint32_t player) {
    if (!stopPlayer || player == ~0u) return;
    stopPlayer(player, 1);
    freePlayer(player);
}
float MusicVolume() {
    // The category volumes follow the system's first word, music (category 0) first,
    // as SetCategoryVolume (RVA 0x274f00) stores them, 0..1.
    if (!soundSystem || !*soundSystem) return 1.f;
    const float volume = *reinterpret_cast<const float*>(static_cast<const char*>(*soundSystem) + 4);
    return volume >= 0.f && volume <= 1.f ? volume : 1.f;
}
} }
