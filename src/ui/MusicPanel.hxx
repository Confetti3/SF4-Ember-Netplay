#pragma once
#include <imgui.h>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../common/MusicPlan.hxx"
#include "../common/MusicRequest.hxx"
#include "../common/MusicVolume.hxx"
#include "../common/SystemMediaModel.hxx"
#include "MenuNavigation.hxx"

// The music player (docs/design/MUSIC_PLAYER.md). Its controls are a
// section of the panel everywhere (CameraPanel.hxx): what plays, the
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
    // System media (platform/SystemMedia.hxx): what another app plays, none
    // before it is read, and its cover as a texture, none to draw without it.
    std::shared_ptr<const media::Snapshot> media;
    ImTextureID art{};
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
// What plays ("now"), the buttons and the game's music volume; with System
// media as the source the other app's card and its buttons
// (SystemMediaRows.hxx). Every screen reads them alone, whatever the source.
struct MusicControls {
    std::vector<MenuEntry> rows;
    // The F12 section's line: what plays (the other app's own words with
    // System media), the one line under it, and that line with the pointer on it.
    std::string playing, line, pointed;
    bool playingUserText = false;
    // What the Pause row asks now (music::PauseAsk), which also names it.
    music::Button pause = music::Button::Pause;
    const MenuEntry* Row(const std::string& id) const;
};
MusicControls MusicControlsOf(const MusicView& view);
std::vector<MenuEntry> MusicControlRows(const MusicView& view);
// The Music tab: where the music comes from, the controls, the rows that
// open the Library and My mix, then the choices; with System media only its
// rows, as the game's are not heard meanwhile.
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
// The panel's music section, in the panel's window: the track on one line, Previous, Pause or Resume and Next, the volume and
// Music settings, with the description of the control under the pointer on
// its last line. The pointer and the keyboard drive it; it never takes the
// pad, which plays the game. True when Music settings was pressed.
bool DrawMusicSection(const PanelMusic& music);
// The music settings in a window of their own, away from Training, which
// the pad drives (the F6 panel's look). True when Back on its first page
// closes it.
bool DrawMusicSettings(const PanelMusic& music, int width);
MenuNavigation& MusicNavigation();
// Any of the music player's screens was drawn this frame (the section,
// Music settings, the F6 Music tab); shown lately, also the frame before,
// so System media is read only while one shows.
void NoteMusicShown();
bool MusicShownLately();
// A track's name as the panel and the phone show it.
std::string MusicTrackName(const music::Status& status, const music::TrackId& track);
} }
