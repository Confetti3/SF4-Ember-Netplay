#pragma once

namespace sf4e {
// The game's pause state (SysMain_UpdatePauseState, 0x5DBAA0) suspends the
// update core's tasks (mask 0x37ff) as these flags turn on (CheckAny 0xd:
// pause or hold, native online wait, replay freeze) and resumes them as they
// turn off, keeping what it last did at System+0x145c (System::GetTasksHeld).
// A save keeps each task suspended or running (fTaskCore's memento), but the
// System memento does not keep +0x145c. A save made while held and loaded
// while playing kept its tasks suspended, with nothing left to resume them
// until the next pause: the fight was simulated but the fighters and the HUD
// were not drawn on, so a takeover's Retry showed the frame played last
// through its count-in (12-20). An offline load puts back the value saved
// with it (HeldTasks), so the pause state resumes what the save held.
constexpr unsigned NativeTaskHoldFlags = 0xd;
struct HeldTasks {
    unsigned long saved = 0;
    void Save(unsigned long live) { saved = live; }
    void Load(unsigned long& live) const { live = saved; }
};
}
