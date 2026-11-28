#pragma once
#include <cstdint>

namespace sf4e { namespace music {

// The main menu's music bank loaded again after its track changed: asked,
// under way, and the game's own track once a load takes ten seconds. The
// game side (sf4e__Music.cxx) makes the calls each Tick answers.
class MenuReload {
public:
    // What the tick tells the menu's player: nothing; release and load the
    // bank (Reload, or FallBack to the game's own track); play it once ready
    // (Play); or stop waiting (GiveUp: the game's own did not load either).
    enum class Call { None, Reload, Play, FallBack, GiveUp };
    static constexpr std::uint64_t PatienceMs = 10000;

    // The menu's track changed: its bank loads at the main menu.
    void Ask() { asked_ = true; }
    // One tick. `known`: the game's menu music calls are bound; `now` in ms.
    Call Tick(bool known, bool atMainMenu, std::uint64_t now) {
        if (!known) { asked_ = loading_ = false; return Call::None; }
        if (atMainMenu && asked_ && !loading_) {
            asked_ = false;
            loading_ = true;
            fellBack_ = false;
            since_ = now;
            return Call::Reload;
        }
        if (loading_ && !atMainMenu) { loading_ = false; return Call::None; }
        if (loading_ && now - since_ >= PatienceMs) {
            if (fellBack_) { loading_ = false; return Call::GiveUp; }
            fellBack_ = true;
            since_ = now;
            return Call::FallBack;
        }
        return loading_ ? Call::Play : Call::None;
    }
    // The bank was ready and played.
    void Played() { loading_ = false; }
    bool Loading() const { return loading_; }
    // A load is asked or under way: an own menu track waits for it.
    bool Busy() const { return asked_ || loading_; }

private:
    bool asked_ = false, loading_ = false, fellBack_ = false;
    std::uint64_t since_ = 0;
};

} }
