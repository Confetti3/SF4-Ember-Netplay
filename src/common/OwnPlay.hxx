#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

#include "MusicChoices.hxx"
#include "MoveTheme.hxx"
#include "PauseTell.hxx"

// What Ember plays in place of the game's music, on one of three outputs:
// a file of the own music folder (MusicFolder.hxx) on its own voice
// (sf4e__MusicVoice), a fighter's theme on the player taken for it
// (MoveTheme.hxx), or a track of the game's catalog on a player of Ember's
// own, changed in a battle no peer shares (LiveTrack.hxx). While one plays,
// the game's music players are paused where they are, and when it stops
// they go on. At the menus the menus' next track takes an own file's place,
// and a battle's track lasts the battle. Plain code: what the game side
// tells the outputs and the game's players each tick, on the game thread.
namespace sf4e { namespace music {
enum class Output : unsigned char { Voice, Theme, Live };
// The output a track plays on.
inline Output OutputOf(const TrackId& track) {
    return track == MoveTrack ? Output::Theme : Find(track) ? Output::Live : Output::Voice;
}
class OwnPlay {
public:
    // What one tick does: stop what played on `stopped`, start `track` on
    // `started`, and the game's players (their handles) to resume and to
    // pause, in that order.
    struct Calls {
        bool stop = false, start = false;
        Output stopped = Output::Voice, started = Output::Voice;
        TrackId track;
        std::vector<std::uint32_t> resume, pause;
    };
    // Asked to play `track`: it starts at the first tick where the game's
    // music players are there (at the main menu, or once a battle's music
    // is loaded), in place of any other. Asked again while it plays, it
    // plays on.
    void Start(const TrackId& track) { wanted_ = track; }
    // A battle starts or ends, the menus load their music again, or the
    // voice could not play the file: it stops at the next tick.
    void End() { wanted_ = TrackId(); }
    // The voice could not play: what plays ends where it plays on the voice
    // and is still the one asked for, and is returned (none otherwise). The
    // voice's failure says nothing of a theme or a live track.
    TrackId VoiceFailed() {
        if (!Playing() || OutputOf(playing_) != Output::Voice || wanted_ != playing_) return TrackId();
        End();
        return playing_;
    }
    // A place's players are gone for good (a battle ended): nothing held or
    // owed there is resumed.
    void Gone(Where where) {
        if (where_ == where) held_.clear();
        owed_.Forget(where);
    }
    // What plays or is asked to; none for neither.
    const TrackId& Track() const { return wanted_ != TrackId() ? wanted_ : playing_; }
    bool Asked() const { return Track() != TrackId(); }
    bool Playing() const { return playing_ != TrackId(); }
    // What plays now; none before its first tick.
    const TrackId& Now() const { return playing_; }
    // The game's music players here, or nullopt where they are not known
    // (between the menus and a battle): what is held stays paused there.
    Calls Tick(const std::optional<Players>& here) {
        Calls calls;
        // Another file, or none: the one playing stops first.
        if (Playing() && playing_ != wanted_) Finish(here, calls);
        if (!here) return calls;
        const auto& players = here->handles;
        // No player left: the game released its music, so this file is over
        // too, and there is nothing to resume.
        if (Playing() && players.empty() && !held_.empty()) {
            Finish(here, calls);
            wanted_ = TrackId();
            return calls;
        }
        if (!Playing() && wanted_ != TrackId() && !players.empty()) {
            playing_ = calls.track = wanted_;
            calls.started = OutputOf(playing_);
            calls.start = true;
        }
        // Players of this place held before another place's file stopped go on now, or stay held.
        const auto owed = owed_.Take(*here);
        if (!Playing()) {
            calls.resume.insert(calls.resume.end(), owed.begin(), owed.end());
            return calls;
        }
        // Every player each tick: the game starts its music again on its own
        // (a new round, a menu that plays it again, the Ultra's or the low
        // time's cue).
        where_ = here->where;
        for (const auto handle : players)
            if (std::find(held_.begin(), held_.end(), handle) == held_.end()) held_.push_back(handle);
        calls.pause = players;
        return calls;
    }
private:
    // The voice stops and every held player still the game's goes on; those
    // of another place (a menu file still playing as a battle loads) go on
    // the next time that place's players are seen.
    void Finish(const std::optional<Players>& here, Calls& calls) {
        calls.stop = true;
        calls.stopped = OutputOf(playing_);
        if (here && here->where == where_) {
            for (const auto handle : held_)
                if (std::find(here->handles.begin(), here->handles.end(), handle) != here->handles.end()) calls.resume.push_back(handle);
        } else {
            owed_.Add(where_, held_);
        }
        held_.clear();
        playing_ = TrackId();
    }
    TrackId wanted_, playing_;
    Where where_ = Where::Menu;
    std::vector<std::uint32_t> held_;
    Owed owed_;
};
} }
