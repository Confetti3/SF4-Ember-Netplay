#pragma once
// The message box over a fight (docs/design/FIGHT_CHAT.md), as its three
// threads share it. The drawing thread says every frame whether Enter opens
// the box now, and closes it (sent, Escape, or no longer offered). The
// window's thread opens it on Enter, and takes the offer back with the
// window's focus. The game thread's pad update reads whether it is open:
// while it is, Ember holds the window's keys and the game's input as it does
// for its menu (InputOwners.hxx), so no typed key moves the fighter.
#include "WindowKey.hxx"
#include <atomic>

namespace sf4e { namespace input {
class FightCompose {
public:
    // The drawing thread, every frame: Enter opens the box now, or it does
    // not and an open box closes.
    void Offer(bool offered) {
        offered_ = offered;
        if (!offered) open_ = false;
    }
    bool Open() const { return open_; }
    // The drawing thread, with what fight chat said of this frame: whether the
    // box is offered, and whether the open one closes (sent, or Escape).
    void Follow(bool offered, bool close) {
        Offer(offered);
        if (close) open_ = false;
    }
    // A window message that reached the game's window while nothing of
    // Ember's held its keys: true when it is the box's (Enter going down
    // where the box is offered), which the window's other readers then never
    // see. A fresh press opens the box; a repeat of an Enter still held, as
    // after the one that sent a message, only stays out of the game's window.
    bool TakeKey(unsigned message, unsigned long long key, long long lParam) {
        constexpr unsigned long long Enter = 0x0D; // VK_RETURN
        const auto press = KeyDownOf(message, key, lParam);
        if (!press.down || press.key != Enter || !offered_) return false;
        if (press.fresh) open_ = true;
        return true;
    }
private:
    std::atomic<bool> offered_{false}, open_{false};
};
} }
