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
// Whether a fighter whose root is at `now` is already where a placement asks
// for it. Such a fighter is left alone, so a pad Save (it places both where
// they stand) does not zero a jump, a dash or a juggle in progress.
inline bool AlreadyAt(float now, float x) { return now == x; }
} }
