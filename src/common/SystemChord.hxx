#pragma once
#include "PadKind.hxx"

namespace sf4e { namespace input {
// Select (Back) held, then Start pressed: the pause in fights on a pad whose
// Start carries an attack (StartFightCaches), and the Training gesture's own
// Start (TrainingPadGesture). Ordered: a Select that goes down while Start is
// held is no chord, so Start then Select are two attacks.
class SystemChord {
public:
    static constexpr unsigned Select = PhysicalBack, Start = PhysicalStart;
    // True on the sample Start goes down under a Select held first.
    bool Update(unsigned physical) {
        const bool select = (physical & Select) != 0, start = (physical & Start) != 0;
        if (select && !select_) first_ = !start;
        if (!select) first_ = false;
        const bool chord = first_ && start && !start_;
        select_ = select; start_ = start;
        return chord;
    }
    // Buttons held now count only once pressed again.
    void Reset() { select_ = start_ = true; first_ = false; }
private:
    bool select_ = false, start_ = false, first_ = false;
};
} }
