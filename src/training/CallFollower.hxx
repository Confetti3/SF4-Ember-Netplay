#pragma once
#include <cstdint>
#include "TrainingSession.hxx"

// A game's own Training battle as its Training host follows it for the room's
// call back (TRAINING_IN_ROOMS.md), for a game whose Training is the game's
// mode rather than SF4's runtime (TrainingRuntime.cxx does the same inside
// SF4's): which battle runs, the call's countdown on it (LeaveCountdown), the
// battle told to leave once the count ends, and the player's own way back to
// the room (F10). The host reads the battle each frame and knows how to leave
// it; this decides when. Game thread; pure.
namespace sf4e { namespace training {

class CallFollower {
public:
    // SF4 Ember's count (TrainingRuntime.cxx): two seconds of the call's band
    // before the battle leaves, at the 60 frames a second the games run.
    static constexpr int LeaveFrames = 120;
    // The battle as the host reads it this frame: a Training battle runs (not
    // loading, not gone), which one, and whether it stepped since the last
    // frame (false under the game's pause menu, or while an intro holds it:
    // the count's last frame waits for a step).
    struct Battle { bool running = false; std::uint64_t generation = 0; bool stepped = false; };
    // What the overlay and the runtime read: a battle runs and is not leaving,
    // which one, whether it is paused, and the call's count (frames left, 0
    // when none counts, and the call it counts for).
    struct View {
        bool available = false, paused = false;
        std::uint64_t generation = 0;
        int leavingIn = 0;
        std::uint64_t leavingCall = 0;
    };
    // What a frame did, for the host's log: the followed battle closed or a
    // new one opened (battle: which), a call's count started (call: which),
    // the battle was told to leave or the game refused it.
    struct Events {
        bool closed = false, opened = false, counting = false, told = false, refused = false;
        std::uint64_t battle = 0, call = 0;
        // The followed battle was told to leave before it closed.
        bool closedLeaving = false;
    };

    // Once a frame, after the room's call was set. leave(): the game's way out
    // of the battle to its main menu, asked once when the count ends; true when
    // the game took it.
    template <class Leave>
    Events Frame(const Battle& battle, const CallControl& call, Leave&& leave) {
        Events events;
        if (!battle.running) {
            events.closed = battle_ != 0;
            events.battle = battle_;
            events.closedLeaving = leaving_;
            battle_ = 0; leaving_ = false; countdown_.Reset();
            view_ = View{};
            return events;
        }
        if (battle.generation != battle_) {
            battle_ = battle.generation; leaving_ = false; countdown_.Reset();
            events.opened = true;
        }
        events.battle = battle_;
        if (!leaving_) {
            if (countdown_.Follow(call, battle_, LeaveFrames)) { events.counting = true; events.call = call.call; }
            if (countdown_.Tick(battle.stepped)) {
                leaving_ = leave();
                events.told = leaving_;
                events.refused = !leaving_;
            }
        }
        view_.available = !leaving_;
        view_.generation = battle_;
        view_.paused = !battle.stepped;
        view_.leavingIn = countdown_.Left();
        view_.leavingCall = countdown_.Call();
        return events;
    }
    // The player's own return to their room: the battle leaves at the next
    // frame that may, as a call's count ends it. False with no battle, while a
    // call's count runs or after the player asked.
    bool ReturnToRoom() { return battle_ != 0 && !leaving_ && countdown_.LeaveNow(); }
    const View& Now() const { return view_; }

private:
    std::uint64_t battle_ = 0;
    // Told to leave for the main menu.
    bool leaving_ = false;
    LeaveCountdown countdown_;
    View view_;
};

} }
