#pragma once
#include "ComboCheck.hxx"
#include "TrainingSession.hxx"
#include <algorithm>
#include <array>
#include <cmath>

// Where the runtime moves the fighters in the game for a Place, apart from
// the practice model so only the runtime and its test write native memory.
namespace sf4e { namespace training {
// The fighters' root positions as the game holds them ([0] is x), null
// where a fighter is not there.
using FighterRoots = std::array<float*, 2>;
// A Place: both fighters to their x, or neither when either is not there,
// and the session told where they stand at once, so the input of the update
// the Place came in already turns for them.
inline bool MoveFighters(Session& session, const FighterRoots& roots, const float (&x)[2]) {
    if (!roots[0] || !roots[1]) return false;
    roots[0][0] = x[0]; roots[1][0] = x[1];
    session.SetPositions(x[0], x[1]);
    return true;
}
// A Corner: both fighters at the wall (1 the right, -1 the left), the
// cornered side with its back to it and the other in front at the gap they
// stood apart, as Combo check's corner start puts them
// (combo_check::StartAt). The gap is at most the stage's width.
inline void CornerPlace(int wall, int cornered, float gap, float (&x)[2]) {
    const float at = wall > 0 ? combo_check::StageWall : -combo_check::StageWall;
    gap = (std::min)(std::fabs(gap), 2 * combo_check::StageWall);
    x[cornered] = at; x[1 - cornered] = wall > 0 ? at - gap : at + gap;
}
// The runtime's Corner, after it has put the saved position back: both moved
// to the wall at the gap they stand apart now, or neither.
inline bool PlaceInCorner(Session& session, const FighterRoots& roots, int wall, int cornered) {
    if (!roots[0] || !roots[1]) return false;
    float x[2];
    CornerPlace(wall, cornered, roots[1][0] - roots[0][0], x);
    return MoveFighters(session, roots, x);
}
} }
