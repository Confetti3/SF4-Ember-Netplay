#pragma once
#include "../ui/MusicPanel.hxx"

// What the music player shows (ui::MusicView): the game side's status and
// the saved choices, and System media with its cover made a texture on the
// drawing thread each time a new cover comes. Another app's music is read,
// which starts its service, and a new cover made a texture only while the F12
// section, Music settings or the F6 panel's Music tab was shown the frame
// before; otherwise the screens get what it read last. The texture goes with
// the overlay.
namespace sf4e { namespace overlay {
ui::MusicView MusicPanelView(const music::Status& status, const music::Choices& choices);
void ReleaseMusicPanelView();
} }
