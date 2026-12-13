#pragma once
#include <cstdint>

#include "MusicCatalog.hxx"

// A battle's track changed while it runs, where no rollback peer shares the
// battle (Training, an offline battle, a replay). The chosen bank's sheet is
// made then and polled each tick on the game thread (the game reads its file
// on its own file thread); once ready, its first cue plays on a player of
// Ember's own, taken as the battle loads, while OwnPlay holds the battle's
// players paused. A sheet given up goes to Retired (MoveTheme.hxx). Plain
// code: the game side (sf4e__Music.cxx) makes the native calls. C++11.
namespace sf4e { namespace music {
template <class Resource>
class LiveTrack {
public:
    static const std::uint32_t NoHandle = 0xffffffffu;
    // The battle loads with this player (NoHandle when none was free: the
    // battle keeps choosing the next battle's track).
    void Reserved(std::uint32_t player) { player_ = player; }
    bool Works() const { return player_ != NoHandle; }
    std::uint32_t Player() const { return player_; }

    // A catalog track asked for; the next tick makes its sheet.
    void Ask(const TrackId& track) { asked_ = track; }
    TrackId TakeAsk() { const TrackId track = asked_; asked_ = TrackId(); return track; }
    // `track`'s sheet, just made, loads in place of one still loading, which
    // is returned to retire (nullptr for none).
    Resource* Load(const TrackId& track, Resource* sheet) {
        Resource* old = loading_;
        loading_ = sheet;
        loadingTrack_ = sheet ? track : TrackId();
        return old;
    }
    // Another choice (an own file, the battle's own track): nothing asked or
    // loading is wanted any more.
    Resource* Cancel() { asked_ = TrackId(); return Load(TrackId(), nullptr); }
    Resource* Loading() const { return loading_; }

    // The loading sheet polled ready with its handle: its track is the one
    // to play from now, and the sheet played before is returned to retire
    // (its player is stopped first, at the next tick, as the track changes).
    Resource* Loaded(Resource* sheet, std::uint32_t handle) {
        if (!sheet || sheet != loading_) return nullptr;
        if (handle == NoHandle) return Failed(sheet);
        Resource* old = current_;
        current_ = sheet;
        track_ = loadingTrack_;
        handle_ = handle;
        loading_ = nullptr;
        loadingTrack_ = TrackId();
        return old;
    }
    // The loading sheet polled failed: returned to retire.
    Resource* Failed(Resource* sheet) {
        if (!sheet || sheet != loading_) return nullptr;
        return Load(TrackId(), nullptr);
    }
    // The track whose sheet is ready, and that sheet's handle.
    const TrackId& Track() const { return track_; }
    std::uint32_t Handle() const { return handle_; }

    // The battle ended: its player to stop and free, and every sheet to retire.
    struct Release { std::uint32_t player = NoHandle; Resource* loading = nullptr; Resource* current = nullptr; };
    Release End() {
        Release release;
        release.player = player_;
        release.loading = loading_;
        release.current = current_;
        *this = LiveTrack();
        return release;
    }
private:
    std::uint32_t player_ = NoHandle, handle_ = NoHandle;
    TrackId asked_, loadingTrack_, track_;
    Resource* loading_ = nullptr;
    Resource* current_ = nullptr;
};
} }
