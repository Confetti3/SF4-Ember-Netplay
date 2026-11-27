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
    // My mix, in the player's order: each track of the catalog at most once.
    std::vector<TrackId> mix;

    bool Valid() const {
        if (menu > MenuMusic::Mix || match > MatchMusic::Random || rematch > Rematch::SameTrack || mods > ModMusic::Game) return false;
        for (std::size_t i = 0; i < mix.size(); ++i)
            if (!Find(mix[i]) || std::find(mix.begin(), mix.begin() + i, mix[i]) != mix.begin() + i) return false;
        return true;
    }
    bool InMix(const TrackId& track) const { return std::find(mix.begin(), mix.end(), track) != mix.end(); }
    // Adds a catalog track to the end of My mix, or takes it out.
    void ToggleMix(const TrackId& track) {
        const auto at = std::find(mix.begin(), mix.end(), track);
        if (at != mix.end()) mix.erase(at);
        else if (Find(track)) mix.push_back(track);
    }
    bool operator==(const Choices& other) const {
        return menu == other.menu && match == other.match && rematch == other.rematch && mods == other.mods && mix == other.mix;
    }
    bool operator!=(const Choices& other) const { return !(*this == other); }
};

} }
