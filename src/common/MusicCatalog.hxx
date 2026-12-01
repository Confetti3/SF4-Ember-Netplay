#pragma once
#include <string>
#include <vector>

// The game's own music as one list (docs/design/MUSIC_PLAYER.md): its stages'
// tracks, then its fighters' themes, each with a TrackId. The list is the
// game's, defined once per game as Catalog() is (Tracks(); SF4's, its stages'
// and fighters' banks, is Sf4MusicCatalog.cxx), and a game without music of
// its own defines it empty. A track id is saved (My mix) on this PC only and
// never sent. A file of the player's own music folder (MusicFolder.hxx) has a
// TrackId of its own, by its path in the folder, and is no catalog track.
// C++11: PlayerPreferences.hxx includes it.
namespace sf4e { namespace music {

// A stage's track is its native stage id; a fighter's is FighterBase plus the
// fighter's native id. None is -1. An own file's is -1 with its path from the
// music folder, its parts joined by '/', in UTF-8: the same file has the same
// id wherever the folder is.
struct TrackId {
    int value;
    std::string own;
    TrackId() : value(-1) {}
    explicit TrackId(int v) : value(v) {}
    static TrackId Own(std::string path) { TrackId id; id.own = path; return id; }
    bool IsOwn() const { return !own.empty(); }
    bool operator==(const TrackId& other) const { return value == other.value && own == other.own; }
    bool operator!=(const TrackId& other) const { return !(*this == other); }
};
const int FighterBase = 100;
enum class TrackKind : unsigned char { Stage, Fighter };
struct Track {
    TrackId id;
    TrackKind kind;
    // The stage's or the fighter's native id.
    int source;
    // The stage's or the fighter's name, as the game's menus show it.
    const char* name;
    // The bank, relative to a layer of the game folder.
    std::string path;
};

// The game's tracks, stages' first, in the order the music player lists them.
const std::vector<Track>& Tracks();
inline const Track* Find(const TrackId& id) {
    for (const auto& track : Tracks()) if (track.id == id) return &track;
    return nullptr;
}
// The catalog's track with this id (one read from a file or a phone), or none.
inline TrackId TrackFrom(int value) { return Find(TrackId(value)) ? TrackId(value) : TrackId(); }
// An own file's track by its path in the folder (one read from a file), or
// none for what is no MP3's name or could leave the folder: a drive or
// root, a backslash, or an empty, "." or ".." part.
inline TrackId OwnTrack(const std::string& path) {
    if (path.size() < 4 || path.find_first_of("\\:") != std::string::npos) return TrackId();
    std::string extension = path.substr(path.size() - 4);
    for (auto& c : extension) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (extension != ".mp3") return TrackId();
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = path.find('/', start);
        const std::string part = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (part.empty() || part == "." || part == "..") return TrackId();
        if (end == std::string::npos) return TrackId::Own(path);
        start = end + 1;
    }
}
// The track of a stage or a fighter of the game, by its native id, or none.
inline TrackId SourceTrack(TrackKind kind, int source) {
    for (const auto& track : Tracks()) if (track.kind == kind && track.source == source) return track.id;
    return TrackId();
}
// A stock stage's track, or none.
inline TrackId StageTrack(int stage) { return SourceTrack(TrackKind::Stage, stage); }
inline TrackId FighterTrack(int fighter) { return SourceTrack(TrackKind::Fighter, fighter); }

// The themes the game's online lobby plays (Dimps::GameEvents::Network::LobbySoundPlayer):
// the native stages 1 to 21, the lobby's own count and deliberately not
// selection::VersusStageCount, which also counts the Training stage and the
// stages the game added later, and every fighter's.
const int LobbyStageCount = 21;
inline bool InLobbyPool(const Track& track) {
    return track.kind == TrackKind::Fighter || (track.source >= 1 && track.source <= LobbyStageCount);
}

} }
