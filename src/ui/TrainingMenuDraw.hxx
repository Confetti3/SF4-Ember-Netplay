#pragma once
#include "GameMenu.hxx"
#include "V2.hxx"
#include "../training/FrameMeter.hxx"
#include <functional>
#include <string>
#include <utility>
#include <vector>

// The Training menu's look (SF6's Training pages in Ember's colours, the
// training overhaul spec section 4): the fight darkened, the tab strip with
// the current tab large and centred, a wide panel with a thin glowing border
// and its rows, the description line and the hints under it. Drawn as a
// full-window GameMenu body (GameMenu::fullWindow); the menu keeps the
// navigation, the value panel and the dialogs.
namespace sf4e { namespace ui { namespace training_look {
// Design units (the boards' 1280 x 800 screen) to pixels on a viewport
// `width` x `height` at the player's Interface size `scale`. The smallest
// words (16 design units) never draw under 12 pixels: below that the layout
// stops shrinking and the rows scroll.
float Unit(float width, float height, float scale);
// Where the look's parts stand on a viewport, in pixels.
struct Layout {
    float u = 1;
    // The tab strip across the top, the panel, the description line and the hint line under it.
    v2::Box strip, panel, description, hints;
    // A page under a tab (Shortcut Settings): its title over a narrower panel.
    v2::Box title;
    // Under about 900 design units of width the strip shows only the current tab and the dots.
    bool narrow = false;
};
Layout LayOut(v2::Box viewport, float scale, bool subpage);
// The tab strip's names: the current one and its neighbours, each with the
// box it is drawn and clicked in (narrow: the current one alone).
struct TabSpot { int tab; v2::Box box; bool current; };
std::vector<TabSpot> TabSpots(const Layout& layout, int count, int current);
// The x of a row's two value arrows (left, right) in a row drawn in `row`.
std::pair<float, float> ArrowCentres(v2::Box row, float u);
// What a page shows besides its rows.
struct Page {
    // The six tabs (screen id, label) and the one shown; on a page under a tab,
    // the tab it is under, the strip then dimmed and `title` over the panel.
    std::vector<std::pair<std::string, std::string>> tabs;
    int tab = 0;
    bool subpage = false;
    std::string title;
    // The status at the hint line's right end, and its tone.
    std::string status;
    Tone tone = Tone::Neutral;
    // The buttons and keys a Shortcut Settings row names, by row id; empty for none.
    std::function<std::string(const std::string&)> keys;
    // Hold LT (Tab on the keyboard) for Live view: offered on Screen Display;
    // while held the whole menu hides so the fight and its HUD show.
    bool liveOffered = false, liveView = false;
    // Screen Display's options: set, they sit beside the rows in the preview tile (not on a narrow window).
    const training::MeterOptions* meter = nullptr;
    // The button that holds Live view ("LT" or "Tab").
    std::string liveKey;
};
// The body that draws a page of the menu `menu` (whose hints it presses and
// whose value panel it places). A click outside the panel, the strip and the
// hints closes the menu (MenuAction::Close).
GameMenu::Body Body(GameMenu& menu, Page page);
} } }
