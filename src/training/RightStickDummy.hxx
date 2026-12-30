#pragma once
#include <cstdint>
#include "RecordingTypes.hxx"
#include "TrainingSession.hxx"

// SFV/SF6-style training mode dummy movement from Player 1's right analog stick.
// Pure logic: no game hooks or controller APIs.
namespace sf4e { namespace training {

// Independent per-axis deadzones in XInput thumbstick units (-32768..32767).
// Using axial thresholds (rather than a narrow radial angle) prevents a slight
// downward or upward thumb arc during fast horizontal double-tap dashes from
// triggering crouch or jump, while keeping full-rim diagonals (23170, 23170) crisp.
constexpr int RightStickHorizontalDeadzone = 14000;
constexpr int RightStickVerticalDeadzone = 18000;

// Simulated neutral frames kept on PC_PAD after releasing a horizontal right-stick
// tilt so double-tap forward/back dashes (6, 5, 6 / 4, 5, 4) register cleanly
// before control returns to the game's Training Dummy action/guard settings.
constexpr int RightStickDashTailFrames = 10;

// Direction bits matching SF4's raw and mapped fight words (MoveInputs.hxx).
constexpr unsigned RightStickUp = 1u, RightStickDown = 2u;

// Converts XInput-convention right stick axes (+x right, +y up, -32768..32767)
// into an 8-way SF4 direction bitmask (Up=1, Down=2, Left=4, Right=8), or 0 in
// the deadzone.
inline unsigned RightStickDirection(int rx, int ry) {
    unsigned dir = 0;
    if (rx <= -RightStickHorizontalDeadzone) dir |= LeftBit;
    else if (rx >= RightStickHorizontalDeadzone) dir |= RightBit;
    if (ry >= RightStickVerticalDeadzone) dir |= RightStickUp;
    else if (ry <= -RightStickVerticalDeadzone) dir |= RightStickDown;
    return dir;
}

// Whether right-stick dummy control may run on this update. Yields to active
// standby/recording/playback/reply, menus, native pause, Combo check, local 2P
// Human dummy control (action 4 with P2 assigned), and SF4's native pause-menu
// Record (5) / Playback (6) dummy actions.
inline bool RightStickAllowed(bool enabled, const View& view, bool menu, bool paused, bool comboRunning, int dummyAction, bool p2Assigned = false) {
    return enabled && view.available && view.ready && view.mode == Mode::Idle &&
        !menu && !paused && !comboRunning && dummyAction != 5 && dummyAction != 6 && !(dummyAction == 4 && p2Assigned);
}

// Tracks per-frame right-stick driving of Player 2, including the brief neutral
// tail after horizontal tilts that preserves double-tap dashes.
// Update() is repeatable per update; Simulated() advances the tail only when
// the battle actually simulates a frame.
class RightStickDriver {
public:
    struct Drive {
        bool active = false;
        unsigned bits = 0;
    };

    Drive Update(bool allowed, unsigned dir) {
        if (!allowed) {
            Reset();
            return {};
        }
        dir &= (RightStickUp | RightStickDown | LeftBit | RightBit);
        if (dir != 0) {
            const bool pureHorizontal = dir == LeftBit || dir == RightBit;
            tail_ = pureHorizontal ? RightStickDashTailFrames : 0;
            inTail_ = false;
            return {true, dir};
        }
        if (tail_ > 0) {
            inTail_ = true;
            return {true, 0};
        }
        inTail_ = false;
        return {};
    }

    // Call once after an update that simulated a battle frame.
    void Simulated() {
        if (inTail_ && tail_ > 0) --tail_;
        inTail_ = false;
    }

    // Ends any pending dash neutral tail immediately (e.g. when the dummy
    // enters hitstun, blockstun, or knockdown) so guard and replies resume at once.
    void CancelTail() {
        tail_ = 0;
        inTail_ = false;
    }

    void Reset() {
        tail_ = 0;
        inTail_ = false;
    }

private:
    int tail_ = 0;
    bool inTail_ = false;
};

} }
