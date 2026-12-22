#pragma once
#include <algorithm>
#include <vector>

// The video editor's replay bar (CameraTimeline.cxx) takes the mouse and the keyboard: go to the start (Home), the
// previous mark ([), a frame back (comma or Left), play or pause (Space), a frame on (Right or F2), the next mark (])
// and go to the end (End); H hides the editor. The marks a jump lands on and what Delete does are here, with no
// ImGui, so ReplayBarInputTest covers them.
namespace sf4e { namespace ui { namespace replaybar {
// The marks a jump lands on in a round of `total` frames: `floor`, the first frame a jump back reaches (the video
// editor's first snapshot), each shot key, and the round's last frame. A jump lands a frame or so from where it was
// asked, so the mark the playhead is on (within a frame) does not count. Keys before the floor cannot be reached.
inline int PrevMark(int frame, const std::vector<int>& keys, int floor, int total) {
    int best = floor;
    for (int k : keys) if (k >= floor && k < frame - 1 && k > best) best = k;
    return (std::min)(best, (std::max)(total - 1, 0));
}
inline int NextMark(int frame, const std::vector<int>& keys, int floor, int total) {
    const int last = (std::max)(total - 1, 0);
    int best = last;
    for (int k : keys) if (k >= floor && k > frame + 1 && k < best) best = k;
    return best;
}
// The shot key at a frame, or -1.
inline int KeyAt(int frame, const std::vector<int>& keys) {
    for (std::size_t i = 0; i < keys.size(); ++i) if (keys[i] == frame) return static_cast<int>(i);
    return -1;
}
// What Delete does: delete the picked key; with none picked, bring the last deleted one back.
enum class Removal { Delete, Undo, Nothing };
inline Removal DeleteOrUndo(int selected, int keyCount, bool undoable) {
    if (selected >= 0 && selected < keyCount) return Removal::Delete;
    return undoable ? Removal::Undo : Removal::Nothing;
}
} } }
