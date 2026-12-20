#include "TrainingRowKit.hxx"
#include "../training/TrainingSession.hxx"

// Restore default (View on the pad, Delete on the keyboard): what each page
// goes back to. Only the page's own settings change; the slots, recordings
// and saved position are the player's work and stay.
namespace sf4e { namespace ui { namespace training_rows {
using training::Action;
using training::Command;
namespace {
// The game's Training menu as it starts: everything normal and off.
void SendGameDefaults(const RowContext& c, bool dummy) {
    Command command; command.action = Action::DummyState;
    if (dummy) { auto& d = command.dummy; d.action = d.guard = d.quickStand = d.counterHit = d.stun = 0; }
    else command.dummy.super = command.dummy.revenge = 0;
    Send(c, command);
}
}
bool HasDefaults(const std::string& page) {
    for (const char* one : {"basic", "dummy", "recording", "reply", "display", "check", "shortcuts"}) if (page == one) return true;
    return false;
}
void RestoreDefaults(const std::string& page, const RowContext& c) {
    auto& lab = training_lab::State();
    if (page == "basic") { SendGameDefaults(c, false); return; }
    if (page == "dummy") {
        SendGameDefaults(c, true);
        lab.plans[training::Reversal::OnBlock].blocks = 1; CommitPlans(c);
        return;
    }
    if (page == "recording") lab.recording = {};
    else if (page == "reply") {
        // The reversals' settings, not the moves typed into the slots.
        lab.plans = {}; CommitPlans(c);
        return;
    }
    else if (page == "display") lab.meter = {};
    else if (page == "check") lab.check = training_lab::Lab{}.check;
    else if (page == "shortcuts") { lab.keys = training_lab::Lab{}.keys; training_lab::SetPadBack(true); }
    else return;
    training_lab::Save();
}
} } }
