#pragma once
#include <algorithm>

// The F12 panel's rows under the pad (CameraPanel.cxx): each thing on it that takes a press (a button, a slider, a
// section's header) is counted as it is drawn, and one of them is lit. Up and Down move the light along them, held at
// either end; the panel draws the light and lets A press the lit one and Left and Right move a lit slider. No ImGui,
// so ReplayBarInputTest covers it.
namespace sf4e { namespace ui {
class PanelPadFocus {
public:
    // A frame of the panel begins; `on`: the pad is on the panel's rows (replaybar::Focus::Panel).
    void Begin(bool on) { on_ = on; count_ = 0; }
    // The next item drawn: true when it is the lit one.
    bool Next() { const int item = count_++; return on_ && item == at_; }
    // The frame's items are all drawn: a light past the last (a section shut under it) comes back to the last.
    void End() { last_ = count_; if (last_ > 0 && at_ >= last_) at_ = last_ - 1; }
    // Up (-1) or Down (+1), over the items the last frame drew.
    void Move(int by) {
        if (last_ <= 0) return;
        at_ = (std::max)(0, (std::min)(last_ - 1, at_ + by));
        moved_ = true;
    }
    // The video editor opens: the light starts again on the panel's first item.
    void Reset() { at_ = 0; moved_ = false; }
    // The lit item moved since this was last asked: the panel scrolls it into view.
    bool TakeMoved() { const bool moved = moved_; moved_ = false; return moved; }
    int At() const { return at_; }
    bool On() const { return on_; }
private:
    bool on_ = false, moved_ = false;
    int count_ = 0, last_ = 0, at_ = 0;
};
} }
