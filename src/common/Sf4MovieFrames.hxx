#pragma once

// SF4's menu backdrop pictures (common/MovieFrames.hxx): the game's painted
// `all_bg` still and the frames of its story movies chosen for it. The
// launcher serves its frames (launcher/Sf4Launch.cxx) and the overlay shows
// the whole catalog (ui/MenuBackdrop.hxx).

#include "MovieFrames.hxx"

namespace sf4e { namespace movie_frames {

const Catalog& Sf4Catalog();

} }
