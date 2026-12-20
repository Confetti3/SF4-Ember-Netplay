#pragma once

// How a recording starts (Session, Action::RecordingStart). onFirstInput: the
// standby press arms it and the recording begins on the pad's first frame
// that is not neutral; off, the second press begins it, as before. countdown:
// seconds counted in simulated frames before it begins (After standby) or is
// armed (On first input), 0 for none.
namespace sf4e { namespace training {
struct RecordingStart { bool onFirstInput = false; int countdown = 0; };
constexpr int CountdownChoices[] = {0, 1, 3, 5};
constexpr int CountdownFramesPerSecond = 60;
inline bool ValidRecordingStart(const RecordingStart& start) {
    for (const int seconds : CountdownChoices) if (start.countdown == seconds) return true;
    return false;
}
} }
