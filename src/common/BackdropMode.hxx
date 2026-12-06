#pragma once

// Background artwork's choices (Settings > Interface > Look,
// PlayerPreferences::backdropMode), as the menu's backdrop follows them
// (MenuBackdropRules' GalleryGate):
// - Static: the product's own art (ProductIdentity's menuBackdrop) alone;
// - Static, then gallery: the product's own art on the page the menu opens
//   on, and the game's pictures once the player opens another page;
// - Gallery: the game's pictures from the start.
// Kept apart from MenuBackdropRules.hxx, which needs C++17: the preferences
// include this.

namespace sf4e { namespace backdrop {

constexpr int ModeStatic = 0, ModeStaticThenGallery = 1, ModeGallery = 2;
// The words for each choice, in its order: the row shows them and Select
// offers them (ApplicationShell__Values).
constexpr const char* ModeKeys[] = {"settings.menu_artwork_static", "settings.menu_artwork_static_gallery", "settings.menu_artwork_gallery"};
static_assert(sizeof(ModeKeys) / sizeof(ModeKeys[0]) == ModeGallery + 1, "one word per choice");

} }
