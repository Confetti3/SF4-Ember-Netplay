#pragma once
// Who holds the game's input for Ember. There are three owners and no other:
// Ember's menu, the training controls and a fight's message box.
#include "FightCompose.hxx"
#include "TrainingPad.hxx"

namespace sf4e { namespace input {
// Whether Ember takes the game's input: while its menu is shown with the
// focus (shellShown, the drawing thread's), the training controls are open,
// as their controller says now, or a fight's message box is, as it says now.
// Nothing about the controls or the box is latched beside it, so a chord or a
// key that opens one between a frame's read and its publication is never
// undone by that frame.
inline bool CapturesInput(bool shellShown, const TrainingControls& controls, const FightCompose& box) {
    return shellShown || controls.Open() || box.Open();
}
} }
