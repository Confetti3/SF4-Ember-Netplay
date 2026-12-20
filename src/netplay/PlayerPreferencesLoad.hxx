#pragma once
#include "PlayerPreferences.hxx"
#include "BoolPreferenceJson.hxx"
#include "ButtonPromptPreference.hxx"
#include "CardPreferenceJson.hxx"
#include "ControllerMappings.hxx"
#include "CountryPreferenceJson.hxx"
#include "DxvkPreferenceJson.hxx"
#include "MatchHudPreference.hxx"
#include "MusicChoicesJson.hxx"
#include "ProfileRecordJson.hxx"
#include "PublicRoomFilterJson.hxx"
#include "RoomPreferences.hxx"
#include "SpeechPreferenceJson.hxx"
#include "FightChatPreferenceJson.hxx"
#include "../common/ButtonLayoutJson.hxx"
#include <cstdint>
#include <functional>
#include <nlohmann/json.hpp>

namespace sf4e { namespace netplay {

namespace preference_load {
inline int ClampedInt(const nlohmann::json& saved, const char* key, int fallback, int low, int high) {
    const int value = saved.contains(key) && saved[key].is_number_integer() ? saved[key].get<int>() : fallback;
    return value >= low && value <= high ? value : fallback;
}
inline std::string Text(const nlohmann::json& saved, const char* key) {
    return saved.contains(key) && saved[key].is_string() ? saved[key].get<std::string>() : std::string();
}
}

// The interface preferences from a saved profile. Each setting loads on its
// own: one that cannot be read (a value of the wrong type) keeps its default
// and the settings after it still load. Returns false when any setting could
// not be read. rejected hears of each saved button layout left out.
using LayoutRejected = std::function<void(unsigned index, gamepads::LayoutLoadError error)>;
inline bool LoadPlayerPreferences(const nlohmann::json& saved, PlayerPreferences& preferences, const LayoutRejected& rejected = {}) {
    using namespace preference_load;
    bool allRead = true;
    const auto setting = [&](auto&& read) {
        try { read(); } catch (...) { allRead = false; }
    };
    for (const auto& boolean : BoolPreferences) setting([&] { ReadBoolPreference(saved, preferences, boolean); });
    setting([&] { preferences.buttonPrompts = ReadButtonPrompts(saved); });
    setting([&] { preferences.controllerMappings = ReadControllerMappings(saved); });
    setting([&] { preferences.buttonLayouts = gamepads::ReadLayouts(saved, [&](unsigned index, gamepads::LayoutLoadError error) { if (rejected) rejected(index, error); }); });
    setting([&] { preferences.layoutProfiles = gamepads::ReadProfiles(saved); });
    setting([&] {
        const int hudSize = saved.value("matchHudSize", 1);
        preferences.matchHudSize = hudSize >= 0 && hudSize <= 2 ? hudSize : 1;
    });
    setting([&] { preferences.panelKey = ClampedInt(saved, "panelKey", DefaultPanelKey, 0, PanelKeyCount - 1); });
    setting([&] { preferences.matchHudAnchor = ClampedInt(saved, "matchHudAnchor", 0, 0, MaxMatchHudAnchor); });
    setting([&] { preferences.pictureSpot = ClampedInt(saved, "pictureSpot", 0, 0, 11); });
    // Before pictureMode there was the bool watchedPicture, off by default: everyone starts on Small now.
    setting([&] { preferences.pictureMode = ClampedInt(saved, "pictureMode", PictureSmall, PictureSmall, PictureOff); });
    setting([&] { preferences.wornTitle = Text(saved, "wornTitle"); });
    setting([&] { preferences.wornIcon = Text(saved, "wornIcon"); });
    for (int part = 0; part < GameThemePartCount; ++part)
        setting([&] { preferences.gameThemes[part] = Text(saved, GameThemeKeys[part]); });
    setting([&] { preferences.roomColumn = ClampedInt(saved, "roomColumn", DefaultRoomColumn, MinRoomColumn, MaxRoomColumn); });
    setting([&] { preferences.roomSplit = ClampedInt(saved, "roomSplit", DefaultRoomSplit, MinRoomSplit, MaxRoomSplit); });
    setting([&] { preferences.matchHudLayout = ClampedInt(saved, "matchHudLayout", 1, 0, 1); });
    setting([&] { preferences.matchHudNameOffset = ReadMatchHudNameOffset(saved); });
    setting([&] { preferences.country = ReadCountryPreference(saved); });
    setting([&] { preferences.area = ReadAreaPreference(saved); });
    setting([&] {
        const auto since = saved.find("shareReplaysSince");
        preferences.shareReplaysSince = since != saved.end() && since->is_number_unsigned() ? since->get<std::uint64_t>() : 0;
    });
    setting([&] { preferences.speech = ReadSpeechPreferences(saved); });
    setting([&] { preferences.dxvk = ReadDxvkPreferences(saved); });
    setting([&] { preferences.fightChat = ReadFightChatPreferences(saved); });
    setting([&] { ReadCardPreferences(saved, preferences); });
    setting([&] { preferences.roomFilter = ReadRoomFilter(saved); });
    setting([&] { preferences.music = ReadMusicChoices(saved); });
    setting([&] {
        const int volume = saved.value("readySoundVolume", 100);
        preferences.readySoundVolume = volume >= 10 && volume <= 100 ? volume / 10 * 10 : 100;
    });
    setting([&] { preferences.mainFighter = ClampedInt(saved, "mainFighter", 0, 0, selection::FighterCount - 1); });
    setting([&] { preferences.interfaceScale = InterfaceScaleOrDefault(saved.value("interfaceScale", 1.f)); });
    setting([&] { preferences.trainingWidth = TrainingWidthOrAuto(ClampedInt(saved, "trainingWidth", TrainingWidthAuto, TrainingWidthAuto, MaxTrainingWidth)); });
    return allRead;
}

// The preferences as a save writes them to the launcher's settings
// (OverlayPrefs::QueuePlayerPreferences): LoadPlayerPreferences reads them
// back, and the room defaults with ReadRoomPreferences.
inline nlohmann::json PlayerPreferencesJson(const PlayerPreferences& preferences) {
    nlohmann::json values={{"displayName", preferences.displayName}, {"mainFighter",preferences.mainFighter}, {"inputDelay", preferences.inputDelay}, {"autoInputDelay", preferences.autoInputDelay}, {"autoDelayStyle", preferences.autoDelayStyle},
        {"opponentDelay", preferences.opponentDelay},
        {"editionSelect", preferences.lobby.editionSelect ? 1 : 0}, {"roundCount", preferences.lobby.roundCount},
        {"roundTimeIntegral", preferences.lobby.roundTime},
        {"matchHudSize",preferences.matchHudSize},{"panelKey",preferences.panelKey},{"matchHudAnchor",preferences.matchHudAnchor},{"pictureSpot",preferences.pictureSpot},{"pictureMode",preferences.pictureMode},{"wornTitle",preferences.wornTitle},{"wornIcon",preferences.wornIcon},{"roomColumn",preferences.roomColumn},{"roomSplit",preferences.roomSplit},{"matchHudLayout",preferences.matchHudLayout},{"matchHudNameOffset",preferences.matchHudNameOffset},{"readySoundVolume",preferences.readySoundVolume},{"shareReplaysSince",preferences.shareReplaysSince},
        {"interfaceScale", preferences.interfaceScale}, {"trainingWidth", preferences.trainingWidth}, {"roomDefaults", RoomPreferences(preferences)}};
    WriteBoolPreferences(preferences, values);
    WriteButtonPrompts(preferences, values);
    WriteCountryPreference(preferences, values);
    WriteAreaPreference(preferences, values);
    WriteSpeechPreferences(preferences, values);
    WriteDxvkPreferences(preferences, values);
    WriteFightChatPreferences(preferences, values);
    WriteCardPreferences(preferences, values);
    WriteRoomFilter(preferences, values);
    WriteMusicChoices(preferences.music, values);
    for (int part = 0; part < GameThemePartCount; ++part) values[GameThemeKeys[part]] = preferences.gameThemes[part];
    values["controllerMappings"] = preferences.controllerMappings;
    values["buttonLayouts"] = gamepads::LayoutsToJson(preferences.buttonLayouts);
    values["layoutProfiles"] = gamepads::ProfilesToJson(preferences.layoutProfiles);
    if (preferences.record.available) values["onlineRecord"] = ProfileRecordJson(preferences.record);
    return values;
}

// The same preferences for the player to save: a save of each would write
// the same (PlayerPreferencesJson), so every saved preference is compared,
// one added later too. Left out is what the player does not edit: the game
// thread's own parts (WithGameThreadParts) and the lobby's old copy of the
// table rules, which the shell fills in as it sends (ApplicationShell::PreferencesToSend).
inline bool SamePreferences(const PlayerPreferences& a, const PlayerPreferences& b) {
    PlayerPreferences compared = WithGameThreadParts(a, b);
    compared.lobby = b.lobby;
    return PlayerPreferencesJson(compared) == PlayerPreferencesJson(b);
}

} }
