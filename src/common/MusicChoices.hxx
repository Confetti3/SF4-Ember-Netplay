#pragma once
#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>
#include "MusicCatalog.hxx"

// What the player chose to hear, saved with their preferences on this PC
// only (docs/design/MUSIC_PLAYER.md). music::Plan reads it. C++11:
// PlayerPreferences.hxx includes it.
namespace sf4e { namespace music {

// At the menus and in rooms: the game's menu track, a theme of the lobby's
// pool that changes after every match (Endless lobby music), or My mix.
enum class MenuMusic : unsigned char { Game, Endless, Mix };
// In a battle: the stage's own, the theme of this PC's fighter, of the other
// fighter, My mix, or any track.
enum class MatchMusic : unsigned char { Stage, Yours, Opponents, Mix, Random };
// The next battle with the same fighters on the same stage: a track picked
// again, or the one that played.
enum class Rematch : unsigned char { NewTrack, SameTrack };
// A stage mod that brings its own music: play it, or the game's track of the
// stage it stands in for.
enum class ModMusic : unsigned char { Mod, Game };
// Which of the four choices a change sets.
enum class Setting : unsigned char { Menu, Match, Rematch, Mods };
// Each choice, in Setting's order: where it is saved (the netplay section) and
// how the phone names it, and its last value.
struct SettingInfo { Setting setting; const char* key; int last; };
constexpr SettingInfo Settings[] = {
    {Setting::Menu, "menuMusic", static_cast<int>(MenuMusic::Mix)},
    {Setting::Match, "matchMusic", static_cast<int>(MatchMusic::Random)},
    {Setting::Rematch, "rematchMusic", static_cast<int>(Rematch::SameTrack)},
    {Setting::Mods, "stageModMusic", static_cast<int>(ModMusic::Game)},
};
static_assert(sizeof(Settings) / sizeof(Settings[0]) == 4 && Settings[0].setting == Setting::Menu && Settings[1].setting == Setting::Match &&
    Settings[2].setting == Setting::Rematch && Settings[3].setting == Setting::Mods, "Settings follows Setting's order");
// My mix, saved and named by the phone as one more choice.
constexpr const char* MixKey = "musicMix";

struct Choices {
    // Endless lobby music was on by default before there was a choice.
    MenuMusic menu = MenuMusic::Endless;
    MatchMusic match = MatchMusic::Stage;
    Rematch rematch = Rematch::NewTrack;
    ModMusic mods = ModMusic::Mod;
    // My mix, in the player's order: each track of the catalog or own file at most once.
    std::vector<TrackId> mix;
    // The player's own music folder as UTF-8; empty for the Music folder in
    // Ember's data folder.
    std::string folder;

    bool Valid() const {
        for (const auto& s : Settings) if (Get(s.setting) > s.last) return false;
        for (std::size_t i = 0; i < mix.size(); ++i)
            if ((!Find(mix[i]) && !mix[i].IsOwn()) || std::find(mix.begin(), mix.begin() + i, mix[i]) != mix.begin() + i) return false;
        return true;
    }
    int Get(Setting setting) const {
        switch (setting) {
        case Setting::Menu: return static_cast<int>(menu);
        case Setting::Match: return static_cast<int>(match);
        case Setting::Rematch: return static_cast<int>(rematch);
        case Setting::Mods: return static_cast<int>(mods);
        }
        return -1;
    }
    // One choice set; false, and nothing changed, for a value not among its choices.
    bool Set(Setting setting, int value) {
        if (value < 0 || value > Settings[static_cast<int>(setting)].last) return false;
        switch (setting) {
        case Setting::Menu: menu = static_cast<MenuMusic>(value); break;
        case Setting::Match: match = static_cast<MatchMusic>(value); break;
        case Setting::Rematch: rematch = static_cast<Rematch>(value); break;
        case Setting::Mods: mods = static_cast<ModMusic>(value); break;
        }
        return true;
    }
    bool InMix(const TrackId& track) const { return std::find(mix.begin(), mix.end(), track) != mix.end(); }
    // Adds a catalog track or an own file to the end of My mix, or takes it out.
    void ToggleMix(const TrackId& track) {
        const auto at = std::find(mix.begin(), mix.end(), track);
        if (at != mix.end()) mix.erase(at);
        else if (Find(track) || track.IsOwn()) mix.push_back(track);
    }
    bool operator==(const Choices& other) const {
        return menu == other.menu && match == other.match && rematch == other.rematch && mods == other.mods && mix == other.mix && folder == other.folder;
    }
    bool operator!=(const Choices& other) const { return !(*this == other); }
};

// Where the music comes from, until the game closes: the game's own, or
// another app's (System media, platform/SystemMedia.hxx), whose session the
// buttons then work while the game's music holds paused. Not saved.
enum class Source : unsigned char { Game, System };

} }
