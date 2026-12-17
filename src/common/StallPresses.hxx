#pragma once
#include <cstdint>

namespace sf4e {

// An attack press made while GGPO refuses the local input.
//
// When GGPO refuses a frame's local input (most often PREDICTION_THRESHOLD,
// the remote side too far behind), the frame does not advance and the sample
// read for it is never queued. The next accepted frame sends whatever is held
// then, so a tap that starts and ends inside the refusal reached neither PC.
// This latch keeps such a tap and adds it to the next accepted sample, for
// that one frame, so the game sees the press it missed.
//
// It carries a press only when doing so cannot make a move the player did not
// input:
// - one attack button only. Two taps inside one stall would land on the same
//   frame, which the game reads as a chord, another move the player never
//   input, so then nothing is carried;
// - the stick where it was when the button went down. A press kept for a
//   later direction is another move (crouching MK becomes forward MK), so a
//   moved stick drops it;
// - never a direction: a latched direction could complete a motion.
// A button held in the last sample sent makes no new press, so it is not kept.
//
// Only what this PC sends changes, and GGPO delivers it to both sides, so the
// two simulations still agree.
template<std::uint32_t Buttons>
class StallPressesFor {
public:
    static constexpr std::uint32_t AttackBits = Buttons;
    static constexpr std::uint32_t DirectionBits = 0xf;
    static_assert((AttackBits & DirectionBits) == 0, "a direction cannot be carried");

    struct Word { std::uint32_t mapped = 0, raw = 0; };

    // The sample to hand GGPO this frame.
    Word Send(Word sampled) const {
        if (!Carries(sampled)) return sampled;
        return {sampled.mapped | pending_.mapped, sampled.raw | pending_.raw};
    }

    // Single-word games (SFxT's pad is the mapped word alone) use the same
    // latch without a raw-word wrapper.
    std::uint32_t Send(std::uint32_t sampled) const { return Send(Word{sampled, 0}).mapped; }

    // GGPO refused the frame whose sample this was.
    void Refused(Word sampled) {
        if (dropped_) return;
        const Word pressed{sampled.mapped & AttackBits & ~sent_.mapped, sampled.raw & AttackBits & ~sent_.raw};
        const std::uint32_t added = pressed.mapped & ~pending_.mapped;
        if (!added) return;
        if (pending_.mapped || (added & (added - 1))) {
            // A second button: carrying both would be a chord.
            pending_ = {};
            dropped_ = true;
            return;
        }
        pending_ = pressed;
        stick_ = sampled.mapped & DirectionBits;
    }

    void Refused(std::uint32_t sampled) { Refused(Word{sampled, 0}); }

    // GGPO accepted `sent` (what Send returned for `sampled`). Returns 1 when
    // the latch carried a press made and let go inside the refusal, else 0.
    unsigned Accepted(Word sampled, Word sent) {
        const unsigned carried = Carries(sampled) && (pending_.mapped & ~sampled.mapped) ? 1u : 0u;
        pending_ = {};
        dropped_ = false;
        sent_ = sent;
        return carried;
    }

    unsigned Accepted(std::uint32_t sampled, std::uint32_t sent) {
        return Accepted(Word{sampled, 0}, Word{sent, 0});
    }

    void Reset() { *this = {}; }

private:
    // The latched press goes out with the stick where it was and with no other
    // button newly down in the sample: joined to one it would be a chord the
    // player never made (LP inside the stall and LK after it is a throw).
    bool Carries(Word sampled) const {
        return pending_.mapped && (sampled.mapped & DirectionBits) == stick_ &&
            !(sampled.mapped & AttackBits & ~sent_.mapped & ~pending_.mapped);
    }

    Word pending_, sent_;
    std::uint32_t stick_ = 0;
    // Two presses inside this refusal: carry none until a frame is accepted.
    bool dropped_ = false;
};

// SF4: LP MP LK MK = 0x10-0x80, HP HK = 0x400 and 0x800 (training::AttackButtons).
using StallPresses = StallPressesFor<0xcf0>;

} // namespace sf4e
