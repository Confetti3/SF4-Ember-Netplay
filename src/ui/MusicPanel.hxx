#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "../common/MusicPlan.hxx"
#include "../common/MusicRequest.hxx"
#include "../common/MusicVolume.hxx"
#include "MenuNavigation.hxx"
#include "../netplay/PlayerPreferences.hxx"

// The music player (docs/design/MUSIC_PLAYER.md). Its controls are a
// section of the F12 panel everywhere (CameraPanel.hxx): what plays, the
// buttons, the volume and Music settings. Music settings opens the Music tab
// of the Training lab's F6 panel in Training (TrainingPanel.hxx), or the
// same pages in a window of their own elsewhere: the controls again for the
// pad, the Library and My mix, and the choices (menu and battle music, the
// own folder). It only shows the game side's music::Status and sends
// music::Requests.
namespace sf4e { namespace ui {
struct MusicView {
    music::Status status;
    // The saved choices (PlayerPreferences::music).
    music::Choices choices;
};
// Sends one request to the game side; false when it was not taken.
using MusicSend = std::function<bool(const music::Request&)>;
// What the music player shows and where its requests go.
struct PanelMusic { MusicView view; MusicSend send; };
// The music settings' pages: every track this PC has, and My mix's.
const char* const MusicLibraryScreen = "music-library";
const char* const MusicMixScreen = "music-mix-list";
// The page Music settings opens on (the F6 panel's Music tab).
const char* const MusicScreen = "music";
// What plays, the buttons and the game's music volume.
std::vector<MenuEntry> MusicControlRows(const MusicView& view);
// The Music tab: the controls, the rows that open the Library and My mix,
// then the choices.
std::vector<MenuEntry> MusicPageRows(const MusicView& view);
// A page of tracks to play next, add to My mix or take out: every track, or
// with `mixOnly` My mix's, in its order, with its files the folder lost.
std::vector<MenuEntry> MusicTrackRows(const MusicView& view, bool mixOnly);
// The choices' rows (ids start "music-").
std::vector<MenuEntry> MusicSettingRows(const MusicView& view);
// The rows of a music page by its screen (MusicScreen, MusicLibraryScreen,
// MusicMixScreen); none for another.
bool IsMusicScreen(const std::string& screen);
std::vector<MenuEntry> MusicRowsOf(const MusicView& view, const std::string& screen);
// Carries out an action on any of them: a button, a choice, a track's, or
// Select on the Library or My mix, which pushes its page on `nav`. False for
// an action that is not the music player's.
bool MusicAct(const MusicView& view, const MusicSend& send, const MenuAction& action, MenuNavigation& nav);
// The F12 panel's music section, in the panel's window: the track on one line, Previous, Pause or Resume and Next, the volume and
// Music settings, with the description of the control under the pointer on
// its last line. The pointer and the keyboard drive it; it never takes the
// pad, which plays the game. True when Music settings was pressed.
bool DrawMusicSection(const PanelMusic& music);
// The music settings in a window of their own, away from Training, which
// the pad drives (the F6 panel's look). True when Back on its first page
// closes it.
bool DrawMusicSettings(const PanelMusic& music, int width = netplay::TrainingWidthAuto);
MenuNavigation& MusicNavigation();
// A track's name as the panel and the phone show it.
std::string MusicTrackName(const music::Status& status, const music::TrackId& track);
} }
