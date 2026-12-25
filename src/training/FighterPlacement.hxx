#pragma once
#include <algorithm>
#include <array>
#include <cmath>

// The fighters' roots and where a placement puts the camera, kept pure so the
// facing test can check them (the placement itself: battle::PlaceFighters).
namespace sf4e { namespace training {
// The fighters' root positions as the game holds them ([0] is x), null
// where a fighter is not there.
using FighterRoots = std::array<float*, 2>;
// How far the camera follows from the stage's middle (g_scrollHalfRange, 0xaa71f0).
constexpr float CameraRange = 5.0f;
// Where the camera goes for fighters placed at x: between them, as far as it follows.
inline float CameraFor(const float (&x)[2]) {
    const float middle = (x[0] + x[1]) / 2;
    return middle < -CameraRange ? -CameraRange : middle > CameraRange ? CameraRange : middle;
}
// What a placement to x does when the fighters stand at `now`: a fighter that
// has not moved since is left alone (motion and boxes kept), and the camera
// and screen edges are touched only if some fighter is placed. A pad's bound
// Save places both where they stand, so it changes nothing. View's Save
// places at the press-down x after a hold, so a fighter that moved during the
// hold is placed in full, with its motion zeroed and the camera snapped.
struct Placement {
    bool move[2];
    bool camera;
};
inline Placement PlanPlacement(const float (&now)[2], const float (&x)[2]) {
    Placement plan{{now[0] != x[0], now[1] != x[1]}, false};
    plan.camera = plan.move[0] || plan.move[1];
    return plan;
}
// The point the camera follows for a fighter (Actor::GetFollowPoint, x y z w)
// set where the fighter's TRS bone now is. The game eases that point 30% a
// frame toward the bone (0x554FF0), and the camera scrolls up to 1/16 a frame
// toward points that leave the middle of the screen (0x5E1460) before the
// screen clamp (0x5436E0) keeps every fighter within 2.5 of the camera. A
// placement that left the point where the fighter stood before would make the
// camera scroll after it and drag a fighter placed in the corner off the wall.
// w 1: the point is live, as the game leaves it after its first frame.
inline void FollowAt(float* point, const float* bone) {
    point[0] = bone[0]; point[1] = bone[1]; point[2] = bone[2]; point[3] = 1;
}
// Where the stage's walls stop a fighter: the scroll limit (5, at 0xaa720c)
// plus the screen's half width (2.5, at 0xaa7210), each side of x 0, as
// clampToStageWalls (0x5436e0) holds them. The same on every stage: only
// 0x5DB2F0 and its initializers write them, from those two constants.
constexpr float StageWall = 7.5f;
// A Corner: both fighters at the wall (1 the right, -1 the left), the
// cornered side with its back to it and the other in front at the gap they
// stood apart. The gap is at most the stage's width.
inline void CornerPlace(int wall, int cornered, float gap, float (&x)[2]) {
    const float at = wall > 0 ? StageWall : -StageWall;
    gap = (std::min)(std::fabs(gap), 2 * StageWall);
    x[cornered] = at; x[1 - cornered] = wall > 0 ? at - gap : at + gap;
}
// The runtime's Corner, after it has put the saved position back: where
// both go for the gap they stand apart now, or false when either is not there.
inline bool CornerFor(const FighterRoots& roots, int wall, int cornered, float (&x)[2]) {
    if (!roots[0] || !roots[1]) return false;
    CornerPlace(wall, cornered, roots[1][0] - roots[0][0], x);
    return true;
}
} }
