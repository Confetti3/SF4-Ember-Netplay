#pragma once
#include <limits>

namespace sf4e { namespace input {
// The steps a held direction gives, the one rule for every reader of the
// directions (a list or board, a choice, a question, a notice, the on-screen
// keyboard, and a replay's frame steps on the pad, ReplayTransport.hxx): one at once, then again after RepeatDelay and every
// RepeatInterval while it stays held. Up and Down win over Left and Right, so
// a diagonal moves vertically, never adjusting a value by accident. Give it
// the directions that count (through the reader's PressGate) every frame the
// reader reads them; Reset when the reader opens.
class DirectionRepeat {
public:
    static constexpr double RepeatDelay=.35, RepeatInterval=.085;
    // The direction bits (Up 1, Down 2, Left 4, Right 8: the menus' and the pad's physical ones) to step on this frame.
    unsigned Step(unsigned held, double time) {
        const unsigned direction=Dominant(held);
        bool step=direction && direction!=direction_;
        if(step) next_=time+RepeatDelay;
        else if(direction && time>=next_) { step=true; next_=time+RepeatInterval; }
        direction_=direction;
        return step?direction:0;
    }
    void Reset() { direction_=0; next_=0; }
    // Counts the directions held now as stepped and never repeats them: they
    // step again only once let go or changed. For a reader whose directions
    // changed meaning under a held one, or that opens on one held.
    void Hold(unsigned held) { direction_=Dominant(held); next_=std::numeric_limits<double>::infinity(); }
private:
    static unsigned Dominant(unsigned held) { return (held&3) ? (held&3) : (held&12); }
    unsigned direction_=0;
    double next_=0;
};
} }
