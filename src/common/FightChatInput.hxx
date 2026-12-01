#pragma once
// Fight chat's input between the game's three threads (docs/design/FIGHT_CHAT.md):
// the quick lines asked for, and the message box over a fight.
#include "FightCompose.hxx"
#include "QuickChatPad.hxx"
#include <atomic>

namespace sf4e { namespace input {
class FightChatInput {
public:
    // Whether quick lines can be sent now: a fight this PC fights in, with the
    // player's quick lines on. The pad's update decides it each frame, on the
    // game thread, as it decides the chord; the window's keys follow that
    // decision (TakeKey), and the shell applies only the room's rules.
    void SetQuickLinesLive(bool live) { live_ = live; }
    // One update of the gameplay pad, on the game thread, as every game's pad
    // read makes it: whether quick lines are live (`live`, which the window's
    // keys then follow), the chord on the pad's `physical` buttons
    // (PadKind.hxx) unless Ember holds the game's input (`captured`, read
    // once for the update, so a message box opening meanwhile is the next
    // update's), and the lines it chose posted. Returns the chord's sample,
    // whose `native` the game withholds from the fight in its own way.
    QuickChatSample SamplePad(bool live, bool captured, std::uint32_t physical) {
        SetQuickLinesLive(live);
        const QuickChatSample sample = chord_.Update(live && !captured, physical);
        for (int slot = 0; slot < quickchat::Slots; ++slot) if (sample.slots & (1u << slot)) PostQuickLine(slot);
        return sample;
    }
    // The quick lines a fighter asked for, as one bit per slot (QuickChat.hxx;
    // bit n is slot n), from the pad's chord on the game thread and F1 to F4
    // on the window's thread, for the overlay's frame to send. A line is for
    // its moment: the frame takes what was asked since the last one, and drops
    // it while Ember is shown over the game rather than sending it late.
    void PostQuickLine(int slot) { pending_.fetch_or(1u << slot); }
    // Everything posted since the last call, and none of it again.
    unsigned TakeQuickLines() { return pending_.exchange(0); }
    // The message box: whether it is offered and open.
    FightCompose& Box() { return box_; }
    const FightCompose& Box() const { return box_; }
    // A window message. While nothing of Ember's holds the window's keys
    // (`free`: the focus, and no menu, training controls or message box open)
    // F1 to F4 post their quick line and the message key opens the box; what
    // the press that opened it still sends while held is the box's whoever
    // holds the keys by then (FightCompose::TakeOpening). True when the
    // message was fight chat's, which the game's window and Ember's menu then
    // never see.
    bool TakeKey(unsigned message, unsigned long long key, long long lParam, bool free) {
        if (box_.TakeOpening(message, lParam)) return true;
        if (!free) return false;
        const QuickKey quick = QuickLineKey(message, key, lParam, live_);
        if (quick.slot >= 0) PostQuickLine(quick.slot);
        return quick.keep || box_.TakeKey(message, key, lParam);
    }
private:
    std::atomic<unsigned> pending_{0};
    std::atomic<bool> live_{false};
    FightCompose box_;
    // The pad's chord, the game thread's alone (SamplePad).
    QuickChatChord chord_;
};
} }
