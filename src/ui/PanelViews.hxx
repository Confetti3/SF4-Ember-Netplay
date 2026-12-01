#pragma once
#include <algorithm>
#include <vector>

// The F12 panel's views (CameraPanel.hxx) and the rules that offer them.
namespace sf4e { namespace ui {
// Music is the panel's music section: inside the camera's window where that
// is offered, and alone where it is not.
enum class PanelView { Camera, Editor, Music };
using PanelViews = std::vector<PanelView>;
// The views on offer: the camera in Training or over a replay Ember plays to
// watch, the video editor over that replay only, and the music section
// everywhere but an online match this PC fights in: at the menus and in
// rooms too, where it is all the panel shows.
inline PanelViews OfferedViews(bool training, bool replayOn, bool fightingOnline) {
    PanelViews views;
    if (training || replayOn) views.push_back(PanelView::Camera);
    if (replayOn) views.push_back(PanelView::Editor);
    if (!fightingOnline) views.push_back(PanelView::Music);
    return views;
}
inline bool Offers(const PanelViews& views, PanelView view) { return std::find(views.begin(), views.end(), view) != views.end(); }
// The view the panel shows: `wanted` while it is offered; the editor falls
// back to the camera, anything else to the first view offered.
inline PanelView Settled(PanelView wanted, const PanelViews& offered) {
    if (offered.empty() || Offers(offered, wanted)) return wanted;
    if (wanted == PanelView::Editor && Offers(offered, PanelView::Camera)) return PanelView::Camera;
    return offered.front();
}
} }
