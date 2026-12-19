#pragma once

namespace sf4e { namespace netplay {

// The key that opens and closes the Video, Camera and Music panel (CameraPanel.hxx). Home is the
// default, because F12 is Steam's screenshot key; F12 stays a choice for a player used to it.
// A profile stores the index, and one outside the list is Home. A profile saved before the choice
// (settings, but no panelKey) keeps F12, the key it opened the panel with; a new profile starts on Home.
constexpr int PanelKeyCount = 4;
constexpr int DefaultPanelKey = 0;
constexpr int EarlierPanelKey = 3;
inline const char* PanelKeyName(int key) {
    static const char* const names[PanelKeyCount] = {"Home", "End", "Pause", "F12"};
    return names[key >= 0 && key < PanelKeyCount ? key : DefaultPanelKey];
}

constexpr bool ValidPanelKey(int key) { return key >= 0 && key < PanelKeyCount; }
constexpr int StepPanelKey(int key, int delta) {
    return ((key + delta) % PanelKeyCount + PanelKeyCount) % PanelKeyCount;
}

} }
