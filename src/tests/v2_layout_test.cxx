// The V2 layout rules (src/ui/V2.hxx): margins by width, the content cap,
// box cuts, and the colour helpers every part shares (v2::color).
#include "../ui/V2.hxx"
#include <cstdio>

int main() {
    using namespace sf4e::ui::v2;
    int failures = 0;
    const auto check = [&](bool ok, const char* what) { if (!ok) { ++failures; std::printf("FAIL: %s\n", what); } };
    check(Pad(800, 1) == 16 && Pad(1280, 1) == 24 && Pad(1920, 1) == 40, "pad is 16 / 24 / 40 by width");
    check(Pad(2560, 2) == 24 * 2, "pad reads logical width at scale 2");
    check(Narrow(899, 1) && !Narrow(900, 1), "narrow below 900");
    check(SideMargin(1920, 1) == 40, "1080p keeps its pad");
    check(SideMargin(5120, 1) == (5120 - 2000) / 2.f, "32:9 centres 2000 of content");
    Box screen{{0, 0}, {1280, 800}};
    const Box bar = CutBottom(screen, 56, 16);
    check(bar.min.y == 744 && screen.max.y == 728, "bottom cut leaves its gap");
    const Box side = CutRight(screen, 400, 24);
    check(side.min.x == 880 && screen.max.x == 856, "right cut leaves its gap");
    const Box head = CutTop(screen, 2000);
    check(head.H() == 728 && screen.H() == 0, "a cut takes no more than there is");
    // Fade scales a colour's own alpha, rounded; Mix goes channel by channel, alpha too.
    const ImU32 half = IM_COL32(200, 100, 50, 200);
    check(color::Fade(half, .5f) == IM_COL32(200, 100, 50, 100) && color::Fade(half, 0) == IM_COL32(200, 100, 50, 0) && color::Fade(half, 1) == half, "fade scales the alpha");
    check(color::Fade(IM_COL32(1, 2, 3, 255), .5f) == IM_COL32(1, 2, 3, 128), "fade rounds");
    check(color::Mix(IM_COL32(0, 0, 0, 0), IM_COL32(200, 100, 50, 255), .5f) == IM_COL32(100, 50, 25, 128), "mix is halfway at a half");
    check(color::Mix(half, IM_COL32_BLACK, 0) == half && color::Mix(half, IM_COL32_BLACK, 1) == IM_COL32_BLACK, "mix ends at its colours");
    std::printf(failures ? "%d failures\n" : "V2 layout: all checks passed\n", failures);
    return failures != 0;
}
