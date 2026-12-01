// The music choices as SettingsStore saves and loads them (MusicChoicesJson.hxx).
#include "../netplay/MusicChoicesJson.hxx"
#include "../netplay/PlayerPreferencesRead.hxx"
#include "../netplay/SettingsStore.hxx"
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include "test_support.hxx"
#include "temp_root.hxx"
using Json = nlohmann::json;
using Path = std::filesystem::path;
using sf4e::netplay::SettingsStore;

// The music choices: Endless lobby music's old on/off carries over as the
// menu music until a menu music is saved, each choice outside its range keeps
// its default, and My mix keeps the catalog's tracks once each, in order. A
// save of the other settings keeps the music the game thread holds.
static void MusicChoicesRoundTrip(const Path& root) {
    using namespace sf4e;
    using netplay::ReadMusicChoices;
    CHECK(ReadMusicChoices(Json::object()) == music::Choices() && music::Choices().menu == music::MenuMusic::Endless);
    CHECK(ReadMusicChoices({{"endlessLobbyMusic", true}}).menu == music::MenuMusic::Endless);
    CHECK(ReadMusicChoices({{"endlessLobbyMusic", false}}).menu == music::MenuMusic::Game);
    CHECK(ReadMusicChoices({{"endlessLobbyMusic", false}, {"menuMusic", 2}}).menu == music::MenuMusic::Mix);
    CHECK(ReadMusicChoices({{"endlessLobbyMusic", false}, {"menuMusic", 3}}).menu == music::MenuMusic::Game);
    CHECK(ReadMusicChoices({{"matchMusic", 4}}).match == music::MatchMusic::Random && ReadMusicChoices({{"matchMusic", -1}}).match == music::MatchMusic::Stage);
    CHECK(ReadMusicChoices({{"rematchMusic", 1}, {"stageModMusic", 1}}).rematch == music::Rematch::SameTrack && ReadMusicChoices({{"stageModMusic", "1"}}).mods == music::ModMusic::Mod);
    const auto mix = ReadMusicChoices({{"musicMix", {109, 22, 109, 101, "9", 4294967305LL, -1}}}).mix;
    CHECK((mix == std::vector<music::TrackId>{music::TrackId(109), music::TrackId(101)}));
    music::Choices chosen;
    chosen.menu = music::MenuMusic::Mix; chosen.match = music::MatchMusic::Opponents; chosen.rematch = music::Rematch::SameTrack; chosen.mods = music::ModMusic::Game;
    chosen.ToggleMix(music::StageTrack(9)); chosen.ToggleMix(music::FighterTrack(0)); chosen.ToggleMix(music::TrackId(22));
    CHECK(chosen.Valid() && chosen.mix.size() == 2 && chosen.InMix(music::StageTrack(9)));
    // Through the store, beside the old key, which a saved menu music outvotes.
    const auto folder = root / L"music";
    CHECK(std::filesystem::create_directory(folder));
    SettingsStore store(folder.wstring());
    Json written = {{"endlessLobbyMusic", true}};
    netplay::WriteMusicChoices(chosen, written);
    std::string error; Json loaded;
    CHECK(store.SaveLauncher(written, error) && store.LoadLauncher(loaded, error) && ReadMusicChoices(loaded) == chosen);
    netplay::PlayerPreferences preferences;
    CHECK(!netplay::ReadPlayerPreferences(loaded, preferences).fieldsFailed && preferences.music == chosen && preferences.Valid());
    auto repeated = chosen; repeated.mix.push_back(repeated.mix.front());
    preferences.music = repeated; CHECK(!preferences.Valid());
    // Settings saved elsewhere never change the music.
    netplay::PlayerPreferences current; current.music = chosen;
    CHECK(netplay::AcceptedPreferences(current, netplay::PlayerPreferences(), 1).music == chosen);
}
int main() {
    const auto root = MakeTempRoot(L"sf4e-music-choices-test-");
    CHECK(std::filesystem::create_directory(root));
    MusicChoicesRoundTrip(root);
    RemoveTempRoot(root);
    std::cout << "Music choices load, save and carry-over checks passed\n";
}
