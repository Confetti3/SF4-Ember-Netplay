#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

// The game's music players a pause is told to, by where they are: the main
// menu's two, a battle's cue players, the player of a fighter's theme
// (MoveTheme.hxx) and the player a battle's track changes on (LiveTrack.hxx). Plain code: the game side (sf4e__Music.cxx) tells it what
// it sees each tick and makes the calls it answers, on the game thread.
namespace sf4e { namespace music {
enum class Where : unsigned char { Menu, Battle, Theme, Live };
constexpr int Places = 4;
// The players of one place, as the game holds them now.
struct Players {
    Where where = Where::Menu;
    std::vector<std::uint32_t> handles;
};
// Handles of one place that still owe a call. Kept until that place's
// players are seen again; a handle the game no longer holds there is dropped.
class Owed {
public:
    void Add(Where where, const std::vector<std::uint32_t>& handles) {
        auto& list = owed_[static_cast<int>(where)];
        for (const auto handle : handles)
            if (std::find(list.begin(), list.end(), handle) == list.end()) list.push_back(handle);
    }
    // Those of `here` still the game's, taken out.
    std::vector<std::uint32_t> Take(const Players& here) {
        std::vector<std::uint32_t> taken;
        auto& list = owed_[static_cast<int>(here.where)];
        for (const auto handle : list)
            if (std::find(here.handles.begin(), here.handles.end(), handle) != here.handles.end()) taken.push_back(handle);
        list.clear();
        return taken;
    }
    bool Empty(Where where) const { return owed_[static_cast<int>(where)].empty(); }
    void Forget(Where where) { owed_[static_cast<int>(where)].clear(); }
private:
    std::vector<std::uint32_t> owed_[Places];
};

// The player's own Pause. While it holds, every player of the place is paused
// each tick, as the game starts its music again on its own (a new round, a
// menu that plays it again). On Resume every player it paused goes on, the
// next time its place's players are seen: a Resume pressed away from the
// main menu reaches the menu's players once the menu is back.
class PauseTell {
public:
    struct Calls { std::vector<std::uint32_t> pause, resume; };
    void Pause(bool paused) { paused_ = paused; }
    bool Paused() const { return paused_; }
    // Something else's music plays instead (System media as the source): every
    // player is paused as for Pause until the hold ends, whatever Pause, Resume
    // and a battle's end say.
    void Hold(bool held) { held_ = held; }
    bool Holding() const { return paused_ || held_; }
    // What to tell the players here this tick; nullopt where none are known.
    // `deferred`: Ember's voice holds them, or the menus load their music
    // again, so they are not told now and what is owed waits.
    Calls Tick(const std::optional<Players>& here, bool deferred) {
        Calls calls;
        if (!here || deferred) return calls;
        if (Holding()) {
            calls.pause = here->handles;
            told_.Add(here->where, here->handles);
        } else {
            calls.resume = told_.Take(*here);
        }
        return calls;
    }
    // A place's players are gone for good (a battle ended): nothing is owed there.
    void Forget(Where where) { told_.Forget(where); }
private:
    bool paused_ = false, held_ = false;
    Owed told_;
};
} }
