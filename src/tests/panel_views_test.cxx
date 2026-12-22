#include "../ui/PanelViews.hxx"

#include "test_support.hxx"

using namespace sf4e::ui;

int main() {
    using V = PanelView;
    // Training: the camera with the music section; a replay puts its options first and adds the editor; the menus or
    // a watched match: the music section alone.
    CHECK((OfferedViews(true, false, false) == PanelViews{V::Camera, V::Music}));
    CHECK((OfferedViews(false, true, false) == PanelViews{V::Replay, V::Camera, V::Editor, V::Music}));
    CHECK((OfferedViews(false, false, false) == PanelViews{V::Music}));
    // An online match this PC fights in has no music section.
    CHECK(OfferedViews(false, false, true).empty() && (OfferedViews(true, false, true) == PanelViews{V::Camera}));
    // A view no longer offered: the editor goes back to the camera, the rest to the first view.
    const auto training = OfferedViews(true, false, false), replay = OfferedViews(false, true, false);
    CHECK(Settled(V::Editor, training) == V::Camera && Settled(V::Editor, replay) == V::Editor && Settled(V::Camera, OfferedViews(false, false, false)) == V::Music);
    CHECK(Settled(V::Music, OfferedViews(true, false, true)) == V::Camera && Settled(V::Music, {}) == V::Music);
    // The replay's options outside a replay: Training's camera.
    CHECK(Settled(V::Replay, replay) == V::Replay && Settled(V::Replay, training) == V::Camera);
    return 0;
}
