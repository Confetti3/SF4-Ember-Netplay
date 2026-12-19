#pragma once
#include <imgui.h>
#include <string>
#include <vector>

#include "MusicPanel.hxx"

// The music player's System media rows (docs/design/MUSIC_PLAYER.md): the
// source choice, and with System media the other app's card and its buttons,
// each enabled only while that app takes it. They read MusicView::media alone.
namespace sf4e { namespace ui {
// Where the music comes from: the game and your tracks, or another app.
MenuEntry MusicSourceRow(const MusicView& view);
// The card ("now") and Previous, Play or Pause, and Next, with the ids the
// game's own buttons have, so one handler sends them, and the F12 section's
// line: the title, and the artist, album, the app and its state under it.
void AddSystemMediaControls(const MusicView& view, MusicControls& controls);
// The card's own drawing: the cover beside the title, the artist and album,
// and the app, while a track shows. False otherwise: the menu draws the row.
bool DrawSystemMediaCard(const MusicView& view, const MenuEntry& row, ImVec2 min, ImVec2 max);
} }
