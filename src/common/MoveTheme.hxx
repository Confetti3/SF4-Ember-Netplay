#pragma once
#include <cstdint>
#include <vector>

#include "MusicCatalog.hxx"

// A fighter's theme that takes over a battle's music from a move: the first
// time in a game launch that the fighter reaches a frame of an action, on a
// frame every input of which is confirmed, its theme plays until the battle
// ends. Its sheet is loaded and its player taken from the game's pool as the
// battle loads, where the game takes its own, never in the battle. Plain
// code: the game side (sf4e__Music.cxx) feeds it and carries out its answers
// on the game thread. C++11.
namespace sf4e { namespace music {
// What OwnPlay plays while the theme does: no catalog track, so no list has it.
const TrackId MoveTrack(998);

struct MoveCue {
    int fighter;
    int action;
    float frame;
    // The game's music id of the fighter's theme (its _2CH bank).
    int bank;
};
const MoveCue ThemeCue = {6, 400, 29.f, 0x24};

class MoveTheme {
public:
    static const std::uint32_t NoHandle = 0xffffffffu;
    explicit MoveTheme(const MoveCue& cue = ThemeCue) : cue_(cue) {}

    // A battle loads with these fighters: whether its sheet is wanted, once
    // per launch until it has played.
    bool Wanted(int fighter0, int fighter1) const { return !used_ && (fighter0 == cue_.fighter || fighter1 == cue_.fighter); }
    // The battle's own music is the fighter's theme already: its sheet is
    // the game's, so none is loaded and none released.
    void Borrow() { state_ = State::Borrowed; }
    // Ember made the sheet (a resource the battle end releases), which
    // Loaded makes ready with its handle, or Failed leaves unready.
    void Loading() { state_ = State::Loading; ours_ = true; }
    void Loaded(std::uint32_t sheet) { if (state_ == State::Loading) { state_ = sheet == NoHandle ? State::Failed : State::Ready; sheet_ = sheet; } }
    void Failed() { if (state_ == State::Loading) state_ = State::Failed; }
    bool IsLoading() const { return state_ == State::Loading; }
    bool Borrowed() const { return state_ == State::Borrowed; }
    // A confirmed frame of a fighter: true the one time the cue is met while
    // the sheet can play. Not ready, nothing happens and it stays unused.
    bool Confirmed(int fighter, int action, float frame) {
        if (used_ || (state_ != State::Ready && state_ != State::Borrowed)) return false;
        if (fighter != cue_.fighter || action != cue_.action || frame < cue_.frame) return false;
        used_ = true;
        return true;
    }
    bool Used() const { return used_; }
    std::uint32_t Sheet() const { return state_ == State::Ready ? sheet_ : NoHandle; }
    const MoveCue& Cue() const { return cue_; }
    // The player taken for it as the battle loads (NoHandle when none was free).
    void Reserved(std::uint32_t player) { player_ = player; }
    std::uint32_t Reserve() const { return player_; }
    // It plays on that player.
    void Playing() { playing_ = player_ != NoHandle; }
    bool HasPlayer() const { return playing_; }
    std::uint32_t Player() const { return playing_ ? player_ : NoHandle; }

    // What the battle's end (or any stop) gives back: the player to stop and
    // free, and whether Ember's resource is to be released.
    struct Release { std::uint32_t player = NoHandle; bool resource = false; };
    // The theme stopped: its player goes; the sheet stays for the battle.
    std::uint32_t StopPlayer() {
        if (!playing_) return NoHandle;
        playing_ = false;
        const std::uint32_t player = player_;
        player_ = NoHandle;
        return player;
    }
    // The battle ended: the player and Ember's sheet go, played or not.
    Release End() {
        Release release;
        release.player = player_;
        player_ = NoHandle;
        playing_ = false;
        release.resource = ours_;
        ours_ = false;
        state_ = State::None;
        sheet_ = NoHandle;
        return release;
    }
private:
    enum class State { None, Loading, Ready, Failed, Borrowed };
    MoveCue cue_;
    State state_ = State::None;
    bool ours_ = false, used_ = false, playing_ = false;
    std::uint32_t sheet_ = NoHandle, player_ = NoHandle;
};

// Sheets Ember made and gave up (a battle ended, or a changed track's sheet
// played before), destroyed only once they no longer load (the game's file
// thread reads the file, and Update parses it once read): a battle can end
// while its theme still loads. The game side takes them each tick, polls
// each outside its lock, destroys those done and keeps the rest for the next
// tick. A sheet is taken no sooner than the second tick after it was given
// up, so a player stopped for it in the tick between no longer reads it.
template <class Sheet>
class Retired {
public:
    void Add(Sheet* sheet) { if (sheet) given_.push_back(sheet); }
    // The sheets given up before the last Take; those given up since wait for the next.
    std::vector<Sheet*> Take() {
        std::vector<Sheet*> taken;
        taken.swap(due_);
        due_.swap(given_);
        return taken;
    }
    // Polled and still loading: taken again at the next tick.
    void StillLoading(Sheet* sheet) { if (sheet) due_.push_back(sheet); }
    bool Empty() const { return given_.empty() && due_.empty(); }
private:
    std::vector<Sheet*> given_, due_;
};
} }
