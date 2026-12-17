#pragma once
// The message box over a fight (docs/design/FIGHT_CHAT.md), as its three
// threads share it. The drawing thread says every frame which key opens the
// box now, if any, and closes it (sent, Escape, or no longer offered). The
// window's thread opens it on that key, and takes the offer back with the
// window's focus. The game thread's pad update reads whether it is open:
// while it is, Ember holds the window's keys and the game's input as it does
// for its menu (InputOwners.hxx), so no typed key moves the fighter.
#include "WindowKey.hxx"
#include <atomic>

namespace sf4e { namespace input {
class FightCompose {
public:
    // The drawing thread, every frame: `key` (a virtual key) opens the box
    // now, or none does (0) and an open box closes.
    void Offer(unsigned key) {
        key_ = key;
        if (!key) { open_ = false; opener_ = -1; }
    }
    bool Open() const { return open_; }
    // The drawing thread, with what fight chat said of this frame: the key
    // the box is offered on, and whether the open one closes (sent, or Escape).
    void Follow(unsigned key, bool close) {
        Offer(key);
        if (close) open_ = false;
    }
    // A window message that reached the game's window while nothing of
    // Ember's held its keys: true when it is the box's (its key going down
    // where the box is offered), which the window's other readers then never
    // see. A fresh press opens the box; a repeat of the key still held, as
    // after an Enter that sent a message where Enter is the key, only stays
    // out of the game's window. (With another key the sending Enter's repeats
    // reach the window, which reads nothing from them: the game's keys are
    // Raw Input's.) A press with no scan code, as some tools send, opens the
    // box too but has no opening to follow: nothing told its messages apart.
    bool TakeKey(unsigned message, unsigned long long key, long long lParam) {
        const auto press = KeyDownOf(message, key, lParam);
        const unsigned offered = key_;
        if (!press.down || !offered || press.key != offered) return false;
        if (press.fresh) { open_ = true; opener_ = ScanOf(lParam) ? ScanOf(lParam) : -1; }
        return true;
    }
    // Any window message, whoever holds the window's keys: true for what the
    // press that opened the box still sends while its key is held, the
    // character it types and its repeats, which are the opening and not the
    // message's first letter. The key's release ends that and goes on to the
    // window's other readers, and so does a fresh press of it, which means
    // the release was never seen.
    bool TakeOpening(unsigned message, long long lParam) {
        const int opener = opener_;
        if (opener < 0 || ScanOf(lParam) != opener) return false;
        const bool repeat = KeyDownOf(message, 0, lParam).down && !KeyDownOf(message, 0, lParam).fresh;
        if (message == WindowChar || repeat) return true;
        if (message == WindowKeyUp || message == WindowKeyDown) opener_ = -1;
        return false;
    }
    // A window message as the overlay's window function hands it over: the
    // opening's whoever holds the window's keys (TakeOpening), and the message
    // key only while nothing of Ember's holds them (`free`: the focus, and no
    // menu, training controls or open box). True when it was the box's, which
    // the game's window and Ember's menu then never see.
    bool TakeMessage(unsigned message, unsigned long long key, long long lParam, bool free) {
        if (TakeOpening(message, lParam)) return true;
        return free && TakeKey(message, key, lParam);
    }
private:
    // The key's scan code with its extended bit, which a key's down, character and up messages share.
    static int ScanOf(long long lParam) { return static_cast<int>((lParam >> 16) & 0x1FF); }
    std::atomic<unsigned> key_{0};
    std::atomic<bool> open_{false};
    // The scan code of the key that opened the box, while it is still held; -1 otherwise.
    std::atomic<int> opener_{-1};
};
} }
