#pragma once
// The match HUD's strip for a fight under way, as every game's overlay draws
// it (SF4's overlay, SFxT's adapter; SFV's adapter keeps its own copy until
// it moves to a library with this one): the netplay status the game thread
// published, through the player's HUD choices. One builder, so a setting or a
// field the strip gains reaches every game alike.
#include "sf4e__NetplayFacade.hxx"
#include "../ui/Theme.hxx"

namespace sf4e {
// Class emblems off hides each fighter's mark mid-match too.
ui::MatchStripView MatchStripOf(const NetplayStatus& status, const netplay::PlayerPreferences& preferences);
}
