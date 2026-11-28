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
        if (menu > MenuMusic::Mix || match > MatchMusic::Random || rematch > Rematch::SameTrack || mods > ModMusic::Game) return false;
        for (std::size_t i = 0; i < mix.size(); ++i)
            if ((!Find(mix[i]) && !mix[i].IsOwn()) || std::find(mix.begin(), mix.begin() + i, mix[i]) != mix.begin() + i) return false;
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

// What the music player (Settings, the F12 panel, the phone) asks of the
// game (commands::Music): one change of the choices, one of its buttons, a
// track of the library to play next, for the own music folder: pick it,
// open it in Explorer, read it again; or a level of the game's music volume
// (MusicVolume.hxx).
// The folder itself is set only by the folder picker's answer.
enum class Ask : unsigned char { Change, Pause, Play, Next, Previous, PlayNext, PickFolder, OpenFolder, Rescan, Volume };
// Which choice a Change sets: one of the four to `value`, or `track` added to
// My mix or taken out.
enum class Setting : unsigned char { Menu, Match, Rematch, Mods, Mix };
struct Request {
    Ask ask = Ask::Change;
    // With Change.
    Setting setting = Setting::Menu;
    int value = 0;
    // With Change of My mix, and with PlayNext.
    TrackId track;
    // With Volume: 0..9.
    int level = 0;
};
// A Change applied to the choices as they are now, so two senders never
// write over each other's. False for anything out of range.
inline bool Apply(const Request& request, Choices& choices) {
    if (request.ask != Ask::Change) return false;
    const int v = request.value;
    switch (request.setting) {
    case Setting::Menu: if (v < 0 || v > static_cast<int>(MenuMusic::Mix)) return false; choices.menu = static_cast<MenuMusic>(v); return true;
    case Setting::Match: if (v < 0 || v > static_cast<int>(MatchMusic::Random)) return false; choices.match = static_cast<MatchMusic>(v); return true;
    case Setting::Rematch: if (v < 0 || v > static_cast<int>(Rematch::SameTrack)) return false; choices.rematch = static_cast<Rematch>(v); return true;
    case Setting::Mods: if (v < 0 || v > static_cast<int>(ModMusic::Game)) return false; choices.mods = static_cast<ModMusic>(v); return true;
    case Setting::Mix: if (!Find(request.track) && !request.track.IsOwn()) return false; choices.ToggleMix(request.track); return true;
    }
    return false;
}

} }
