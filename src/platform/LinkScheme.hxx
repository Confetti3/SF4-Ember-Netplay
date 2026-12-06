#pragma once

namespace sf4e { namespace platform {

// Lets the product's room page on embernetplay.link (SF4 Ember's /j, SFV
// Ember's /v, SFxT Ember's /x) hand a room link to the launcher that calls
// this through <urlScheme>://join/<code> (ProductIdentity::urlScheme): the
// scheme's command is this executable with --join-link "%1". Per user
// (HKCU), no elevation; written only when the command does not already name
// this executable. A wrong or missing entry costs nothing: the page always
// offers the link to copy and paste instead.
void RegisterJoinScheme();

} }
