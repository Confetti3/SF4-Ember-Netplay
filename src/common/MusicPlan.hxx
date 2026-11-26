#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "MusicChoices.hxx"

// Which of the game's tracks plays, from the player's choices and what is on
// screen (docs/design/MUSIC_PLAYER.md). Plain code: the game side
// (sf4e__Music.cxx) and the screens only read its answers.
namespace sf4e { namespace music {

// The tracks whose banks this PC has, in catalog order, then the own files
// found in the music folder, in their ids' order.
typedef std::vector<TrackId> Installed;
inline bool Has(const std::vector<TrackId>& tracks, const TrackId& track) {
    for (const auto& one : tracks) if (one == track) return true;
    return false;
}
// A file of the own music folder as it was found (MusicFolder.hxx: ScanFolder).
struct OwnFile {
    TrackId id;
    // From its tags (title and artist), else the file's name.
    std::string title;
    // Where it is, as UTF-8.
    std::string path;
};
inline const OwnFile* FindOwn(const std::vector<OwnFile>& files, const TrackId& id) {
    for (const auto& file : files) if (file.id == id) return &file;
    return nullptr;
}
// My mix's own files the folder does not hold (any more): they stay in the
// mix, are skipped, and are shown as missing.
inline std::vector<TrackId> MissingFiles(const std::vector<TrackId>& mix, const std::vector<OwnFile>& found) {
    std::vector<TrackId> missing;
    for (const auto& track : mix) if (track.IsOwn() && !FindOwn(found, track)) missing.push_back(track);
    return missing;
}

// What a choice plays from, in order. At the menus: Endless lobby music's
// pool or My mix, nothing for the game's own track. In a battle: My mix, or
// every track for any other choice (Random rolls from it, Next and Previous
// step through it).
inline std::vector<TrackId> MenuList(const Choices& choices, const Installed& installed) {
    std::vector<TrackId> list;
    if (choices.menu == MenuMusic::Mix) { for (const auto& track : choices.mix) if (Has(installed, track)) list.push_back(track); }
    else if (choices.menu == MenuMusic::Endless) { for (const auto& track : installed) if (Find(track) && InLobbyPool(*Find(track))) list.push_back(track); }
    return list;
}
inline std::vector<TrackId> MatchList(const Choices& choices, const Installed& installed) {
    if (choices.match != MatchMusic::Mix) return installed;
    std::vector<TrackId> list;
    for (const auto& track : choices.mix) if (Has(installed, track)) list.push_back(track);
    return list;
}
// The track `delta` places from `from`, wrapping round; from a track not in
// the list, the first going on and the last going back. None in an empty list.
inline TrackId Step(const std::vector<TrackId>& list, const TrackId& from, int delta) {
    const int count = static_cast<int>(list.size());
    if (!count) return TrackId();
    int at = -1;
    for (int i = 0; i < count; ++i) if (list[i] == from) at = i;
    if (at < 0) return delta < 0 ? list.back() : list.front();
    return list[static_cast<std::size_t>(((at + delta) % count + count) % count)];
}
// A track of the list by `roll`, another than `avoid` whenever the list has one.
inline TrackId Roll(const std::vector<TrackId>& list, std::uint32_t roll, const TrackId& avoid) {
    std::vector<TrackId> others;
    for (const auto& track : list) if (track != avoid) others.push_back(track);
    if (others.empty()) return list.empty() ? TrackId() : list.front();
    return others[roll % others.size()];
}

// What the menus play next: none for the game's own track.
inline TrackId MenuTrack(const Choices& choices, const Installed& installed, std::uint32_t roll, const TrackId& last) {
    return Roll(MenuList(choices, installed), roll, last);
}

// What the game side reports to the screens (sf4e__Music.cxx: Read).
enum class Place : unsigned char { Menu, Battle, Elsewhere };
struct Status {
    // The menus' music can be changed and paused: the game's table entry and
    // functions are this build's. The battle's can be changed: its player's
    // constructor is hooked. Pause and Resume: the sound player's pause is
    // this build's.
    bool menuWorks = false, battleWorks = false, pauseWorks = false;
    Installed installed;
    // The own music folder in use, and the files found in it.
    std::string folder;
    std::vector<OwnFile> own;
    Place place = Place::Elsewhere;
    // What the music player had the game play; none for the game's own (or a
    // stage mod's).
    TrackId playing;
    bool paused = false;
    // In a battle, the next battle's track that Next or Previous asked for.
    TrackId queued;
    // In a battle no rollback peer shares: Next, Previous and Play next
    // change its track at once, and nothing is queued.
    bool live = false;
    // The game's Options music volume level (MusicVolume.hxx), -1 while it
    // cannot be read or set.
    int volume = -1;
    // With System, the buttons work another app's music and the game's holds paused.
    Source source = Source::Game;
};

// A battle as the game loads its music.
struct Battle {
    // The stage whose music the game loads: a stock stage, or the one a stage mod stands in for.
    TrackId stage;
    // The game loads a stage mod's own bank.
    bool modBank = false;
    // The fighters by side, -1 for none the catalog knows.
    int fighters[2] = {-1, -1};
    // This PC's seat; a match it only watches counts from Player 1's.
    int localSide = 0;
    bool operator==(const Battle& other) const {
        return stage == other.stage && modBank == other.modBank && fighters[0] == other.fighters[0] && fighters[1] == other.fighters[1];
    }
};
// The battle before, what played in it, and the track Next or Previous asked
// for since (none if neither did).
struct Before {
    Battle battle;
    TrackId played;
    TrackId queued;
};

// What a battle plays. None: the stage mod's own bank, as the game loads it.
// A track Next or Previous asked for plays first. With Same track, the same
// fighters on the same stage keep what played. A fighter's theme, My mix or a
// roll this PC lacks gives way to the stage's track.
inline TrackId MatchTrack(const Choices& choices, const Battle& battle, const Installed& installed, std::uint32_t roll, const Before& before) {
    if (Has(installed, before.queued)) return before.queued;
    if (battle.modBank && choices.mods == ModMusic::Mod) return TrackId();
    if (choices.rematch == Rematch::SameTrack && before.battle == battle && Has(installed, before.played)) return before.played;
    TrackId wanted;
    switch (choices.match) {
    case MatchMusic::Stage: wanted = battle.stage; break;
    case MatchMusic::Yours: wanted = FighterTrack(battle.fighters[battle.localSide ? 1 : 0]); break;
    case MatchMusic::Opponents: wanted = FighterTrack(battle.fighters[battle.localSide ? 0 : 1]); break;
    case MatchMusic::Mix:
    case MatchMusic::Random: wanted = Roll(MatchList(choices, installed), roll, before.played); break;
    }
    return Has(installed, wanted) ? wanted : battle.stage;
}

} }
