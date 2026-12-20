#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>

#include "../common/ReplayTransport.hxx"
#include "../netplay/PlayerPreferences.hxx"
#include "MusicPanel.hxx"
#include "PanelViews.hxx"
#include "ReplaysView.hxx"

// The Video, Camera and Music panel: over Training and over a replay a small floating window, the
// camera with its hotkeys while it is open, which drives the same
// camera::Phone() the phone's Camera tab does (training/CameraControl.hxx);
// over a replay also the video editor; and in the same window the music
// section (MusicPanel.hxx: DrawMusicSection), all it shows at the menus and
// in rooms. Which views it offers is PanelViews.hxx's rule. Its key (Home by default, Settings changes it) opens and
// closes it, with Ember's menu shown or not: it takes the pointer and the
// keyboard; the pad only on the Replay tab, the replay's options, its first tab over a replay (CameraReplayTab.cxx).
// The replay controls' own pad stands down while the video editor or the Replay tab is open.
namespace sf4e { namespace ui {
class OverlayPresentation;
// During a replay the timeline is drawn under the picture: `replay` is the playback's controls (on: the replay is
// playing under Ember's controls, not exporting), `send` carries a pause or step to them. The video editor draws the
// rounds from `round` and `roundFrames`; the Replay tab shows the speed, the layers, the bar and the takeover's plan.
struct ReplayBar {
    bool on = false; bool paused = false; int divisor = 1; bool lanes = false, lanesKnown = false, meter = false, barHidden = false;
    takeover::Phase takeover = takeover::Phase::Off;
    takeover::Other other = takeover::Other::FollowReplay;
    std::function<void(replaytransport::Command)> send;
    int round = 0;
    int roundFrames[replaytransport::kRounds] = {};
};
// The panel this frame, decided once before anything reads the input: the views offered and the one shown, none
// while it is shut or the game window does not have the keyboard. The view shown going shuts it (the editor gives
// way to the camera). `training`: the Training lab runs, so Music settings is its F6 panel's Music tab.
// `shell` is Ember's menu, which Music settings hides.
struct PanelFrame {
    PanelViews offered;
    std::optional<PanelView> shown;
    // Music settings shows in its own window (away from Training): it holds
    // the pad, so the Training controls and the replay keys stay off.
    bool settings = false;
    // Its window's width: the player's Training controls width (PlayerPreferences).
    int labWidth = netplay::TrainingWidthAuto;
    bool MusicSettings() const { return settings; }
};
// The key that opens and closes the panel (PlayerPreferences::panelKey, Home by default); set before CameraPanelFrame.
void SetPanelKey(int key);
PanelFrame CameraPanelFrame(const PanelViews& offered, bool training, bool focused, OverlayPresentation& shell, int labWidth);
// Ember's menu (`shellVisible`) or Music settings' own window is shown: either one holds the pads and the keys
// (the overlay's capture and MenuPads), and the Training controls and the replay keys stay off.
inline bool MenuShown(bool shellVisible, const PanelFrame& panel) { return shellVisible || panel.MusicSettings(); }
// Music settings, from the panel's button: the F6 panel's Music tab in Training
// (AskTrainingMusic), else its own window. Ember's menu hides for it, and
// comes back as that own window closes.
void ShowMusicSettings(const char* why);
// Draws the view `frame` shows; the saved camera views are kept in `views` (read the first time).
void DrawCameraPanel(const PanelFrame& frame, const std::filesystem::path& views, const ReplayBar& replay, const PanelMusic& music = {});
// The same from what the overlay holds: `replayOn` is a replay playing under Ember's controls, `send` carries
// the timeline's pause or step to them; the saved views are kept in `directory`.
void DrawCameraPanel(const PanelFrame& frame, const std::filesystem::path& directory, bool replayOn, const ReplaysView& replays,
                     std::function<void(replaytransport::Command)> send, const PanelMusic& music = {});
bool CameraPanelOpen();
// The strip's hint for the Replay options was clicked: the panel opens on its Replay tab, as its key does over a replay.
void OpenReplayOptions();
// The video editor is showing over a replay (the panel is open on its Editor view): it carries the replay controls
// itself, so the replay controls' own strip stays hidden.
bool CameraEditorShown();
} }
