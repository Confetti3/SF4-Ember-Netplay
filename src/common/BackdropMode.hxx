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
#include "ChoiceTable.hxx"

namespace sf4e { namespace backdrop {

enum class Mode { Static, StaticThenGallery, Gallery };
// Each choice and its words, in Mode's order (common/ChoiceTable.hxx), the order Right steps through them: the row
// shows the words and Select offers them (ApplicationShell__Values). The saved file keeps a choice's index.
struct ModeRow { Mode value; const char* key; };
constexpr ModeRow Modes[] = {
    {Mode::Static, "settings.menu_artwork_static"},
    {Mode::StaticThenGallery, "settings.menu_artwork_static_gallery"},
    {Mode::Gallery, "settings.menu_artwork_gallery"},
};
static_assert(choices::InOrder(Modes), "the table is in Mode's order");

} }
