#pragma once
#include <array>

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
} }
