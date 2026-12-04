#pragma once
// The arcade cabinet's parts that every room floor draws with (ARCADE_CABINET_MODE.md): a screen's bezel and glass,
// its scanlines, a fighter standing on the glass, the player's Ultra in its corner, and the seat screen a table card
// shows (DrawSeatScreen, RoomPanelBoard.hxx). The one-player cabinets (RoomPanelArcade.cxx) and the head-to-head units
// (RoomPanelArcadeUnits.cxx) are built from these.
#include "FighterArt.hxx"
#include "SelectionArt.hxx"
#include "V2.hxx"
#include <imgui.h>

namespace sf4e { namespace ui {

// `a` toward `b` by `t` (0 to 1): the shades of a part between two of the palette's roles.
ImU32 Mix(ImU32 a, ImU32 b, float t);
// The image of `picture` for a cabinet's glass; none while the art has no image for it, or on a glass too small for one.
SelectionImage GlassPicture(const v2::Box& glass, const FighterPicture& picture, float s);
// `image` on the cabinet's glass, as big as the glass holds, standing on its foot, in front of the screen's own colour
// (`tone`), then the player's Ultra (`ultra`, below the catalog's ultraChoices, else none), the scanlines over both
// where the product's screens have them (ember::ScreenTreatment) and, with `words`, a shade at its foot for the
// screen's words. `facing` Left mirrors the fighter (the art faces right).
void DrawCabinetFighter(ImDrawList* d, const v2::Box& glass, const SelectionImage& image, ImU32 tone, int ultra, float s, Facing facing, bool words = true);
// A screen: its `bezel` and in it the glass `g`, glowing from the top in `glow` at `glowStrength`, with scanlines over
// it where it is tall enough for them to read as such (and the product's screens have them, ember::ScreenTreatment);
// on bare glass the player's Ultra (`ultra`) under them.
void DrawGlass(ImDrawList* d, const v2::Box& bezel, const v2::Box& g, ImU32 glow, float glowStrength, int ultra, float s);

} }
