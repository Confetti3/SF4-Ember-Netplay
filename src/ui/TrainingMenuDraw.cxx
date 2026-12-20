#include "TrainingMenuDraw.hxx"
#include "TrainingPanel.hxx"
#include "TrainingPreview.hxx"
#include "MenuGlyphs.hxx"
#include "MenuPresentation.hxx"
#include "MenuProbes.hxx"
#include "Theme.hxx"
#include "../common/Localization.hxx"
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <map>

// The Training menu as the approved mockups draw it (lab mockups D1 to D5):
// every measure here is in design units of a 1280 x 800 screen, times u.
namespace sf4e { namespace ui { namespace training_look {
namespace {
// The colours the mockups name beside the theme's: the value colour of a
// changed or focused value, a greyed row's, the scroll bar's track and the
// small captions'.
constexpr ImU32 ValueColor = IM_COL32(255, 177, 92, 255), DimColor = IM_COL32(110, 101, 91, 255);
constexpr ImU32 TrackColor = IM_COL32(58, 51, 44, 255), CaptionColor = IM_COL32(138, 128, 116, 255);
constexpr ImU32 PanelColor = IM_COL32(33, 30, 27, 230);
// `a` over `b` by `t` (0 to 1), opaque.
ImU32 Mix(ImU32 a, ImU32 b, float t) {
    const auto channel = [&](int shift) {
        const float x = static_cast<float>((a >> shift) & 0xFF), y = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<ImU32>(x * t + y * (1 - t) + .5f) << shift;
    };
    return channel(IM_COL32_R_SHIFT) | channel(IM_COL32_G_SHIFT) | channel(IM_COL32_B_SHIFT) | IM_COL32_A_MASK;
}
ImU32 Fade(ImU32 color, float alpha) {
    const float a = static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) * alpha;
    return (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a + .5f) << IM_COL32_A_SHIFT);
}
bool Inside(const v2::Box& b, ImVec2 p) { return b.W() > 0 && p.x >= b.min.x && p.x <= b.max.x && p.y >= b.min.y && p.y <= b.max.y; }
bool PointerMoved() { const auto mouse = ImGui::GetIO().MouseDelta; return mouse.x != 0 || mouse.y != 0; }
bool StartsWith(const std::string& text, const char* start) { return text.compare(0, std::strlen(start), start) == 0; }
bool EndsWith(const std::string& text, const char* end) {
    const std::size_t n = std::strlen(end);
    return text.size() >= n && text.compare(text.size() - n, n, end) == 0;
}
float Width(ImFont* font, float size, const std::string& text) { return font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x; }
// `text` in `width` from `at` (its line `size` tall), aligned by `align` (0
// left, .5 centred, 1 right): a text that does not fit gives way to 82% of
// its size, never under 12 px, and is cut with "..." only beyond that. Every
// word is also in the description or spoken, so the probe is not told.
float Words(ImDrawList* d, ImVec2 at, float width, const std::string& text, float size, ImU32 color, ImFont* font = nullptr, float align = 0) {
    if (text.empty() || width <= 0) return 0;
    font = font ? font : ImGui::GetFont();
    float drawn = size, wide = Width(font, size, text);
    const float least = (std::min)(size, (std::max)(size * .82f, 12.f));
    if (wide > width) { drawn = (std::max)(least, size * width / wide); wide = Width(font, drawn, text); }
    std::string shown = text;
    if (wide > width) { shown = v2::Fit(text, width, drawn, font, false); wide = Width(font, drawn, shown); }
    d->AddText(font, drawn, ImVec2(at.x + (width - wide) * align, at.y + (size - drawn) * .5f), color, shown.c_str());
    return wide;
}
// A filled or outlined triangle 12 x 18 design units pointing left or right, centred on `c`.
void Arrow(ImDrawList* d, ImVec2 c, float u, bool left, bool solid, ImU32 color) {
    const float w = 7 * u, h = 7 * u, x = left ? -1.f : 1.f;
    const ImVec2 tip(c.x + x * w * .5f, c.y), top(c.x - x * w * .5f, c.y - h), bottom(c.x - x * w * .5f, c.y + h);
    if (solid) d->AddTriangleFilled(tip, top, bottom, color);
    else d->AddTriangle(tip, top, bottom, color, 1.6f * u);
}
// The strip's double chevron, `size` tall, centred on `c`.
void DoubleChevron(ImDrawList* d, ImVec2 c, float size, bool left, ImU32 color) {
    const float k = size / 30, x = left ? -1.f : 1.f;
    for (const float off : {-5.f, 5.f}) {
        const std::array<ImVec2, 3> points{ImVec2(c.x + (off - 4 * x) * k, c.y - 11 * k), ImVec2(c.x + (off + 4 * x) * k, c.y), ImVec2(c.x + (off - 4 * x) * k, c.y + 11 * k)};
        d->AddPolyline(points.data(), 3, color, 0, 3.2f * k);
    }
}
// A greyed row's sign: a circle with a slash, 20 design units.
void NoEntry(ImDrawList* d, ImVec2 c, float u) {
    d->AddCircle(c, 7.5f * u, DimColor, 0, 2 * u);
    d->AddLine(ImVec2(c.x - 5.2f * u, c.y - 5.2f * u), ImVec2(c.x + 5.2f * u, c.y + 5.2f * u), DimColor, 2 * u);
}
// The pointer under the current tab or a page's title.
void Pointer(ImDrawList* d, ImVec2 tip, float u) {
    const ImVec2 left(tip.x - 14 * u, tip.y - 13 * u), right(tip.x + 14 * u, tip.y - 13 * u);
    d->AddTriangleFilled(left, tip, right, PanelColor);
    const std::array<ImVec2, 3> edge{left, tip, right};
    d->AddPolyline(edge.data(), 3, v2::Colors().accent, 0, 2.2f * u);
}
// A line in the accent fading at both ends.
void Rule(ImDrawList* d, ImVec2 from, float width, float u, ImU32 color) {
    const ImU32 clear = Fade(color, 0);
    const float third = width * .3f;
    d->AddRectFilledMultiColor(from, ImVec2(from.x + third, from.y + 2 * u), clear, color, color, clear);
    d->AddRectFilled(ImVec2(from.x + third, from.y), ImVec2(from.x + width - third, from.y + 2 * u), color);
    d->AddRectFilledMultiColor(ImVec2(from.x + width - third, from.y), ImVec2(from.x + width, from.y + 2 * u), color, clear, clear, color);
}
// The focused row: a bar of the accent bright at its ends, its border and a glow.
void FocusBar(ImDrawList* d, v2::Box b, float u) {
    const ImU32 accent = v2::Colors().accent;
    const ImU32 edge = Mix(accent, IM_COL32(20, 8, 4, 255), .78f), middle = Mix(accent, IM_COL32(28, 12, 5, 255), .26f), end = Mix(accent, IM_COL32(20, 8, 4, 255), .68f);
    const float a = b.min.x + b.W() * .2f, c = b.min.x + b.W() * .7f;
    v2::Glow(d, b.min, b.max, accent, .3f, 14 * u);
    d->AddRectFilledMultiColor(b.min, ImVec2(a, b.max.y), edge, middle, middle, edge);
    d->AddRectFilled(ImVec2(a, b.min.y), ImVec2(c, b.max.y), middle);
    d->AddRectFilledMultiColor(ImVec2(c, b.min.y), b.max, middle, end, end, middle);
    d->AddRect(b.min, b.max, accent, 0, 0, 2 * u);
}
// The glyphs the prompt art has; anything else (Q, E, Tab) is drawn as a key chip with its name.
bool HasArt(const char* glyph) {
    static const char* art[] = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS", "View", "Start", "dpad", "horizontal", "up", "down", "left", "right",
        "Enter", "Esc", "arrows", "keys-horizontal", "Ctrl+Enter"};
    for (const char* one : art) if (!std::strcmp(one, glyph)) return true;
    return KeyCapGlyph(glyph);
}
float ChipWidth(const std::string& name, float u) { return (std::max)(26 * u, Width(ImGui::GetFont(), 12 * u, name) + 12 * u); }
// A key chip: its name in a thin rounded frame (or on FUNC's own ground).
float KeyChip(ImDrawList* d, ImVec2 at, float h, const std::string& name, float u, bool func = false) {
    const float w = func ? Width(ImGui::GetFont(), 11 * u, name) + 12 * u : ChipWidth(name, u);
    if (func) d->AddRectFilled(at, ImVec2(at.x + w, at.y + h), IM_COL32(58, 51, 44, 255), 3 * u);
    d->AddRect(at, ImVec2(at.x + w, at.y + h), func ? palette::Ivory : palette::Muted, func ? 3 * u : 4 * u, 0, 1.5f * u);
    Words(d, ImVec2(at.x, at.y + (h - 12 * u) * .5f), w, name, (func ? 11 : 12) * u, func ? palette::Ivory : palette::Muted, nullptr, .5f);
    return w;
}
float GlyphWidth(const char* glyph, float size, float u) { return HasArt(glyph) ? size : ChipWidth(glyph, u); }
float Glyph(ImDrawList* d, const char* glyph, ImVec2 at, float size, float u) {
    if (HasArt(glyph)) { DrawPromptGlyph(d, glyph, at, size, MenuArt(), u); return size; }
    return KeyChip(d, ImVec2(at.x, at.y + 2 * u), size - 4 * u, glyph, u);
}
// What a row is drawn as.
enum class Shape { Row, Carousel, Slot, Shortcut };
struct Item { const MenuEntry* e; Shape shape; float y, h; bool divider = false; bool caption = false; };
// The page's rows placed down the panel, in design units from its top (the mockups' panel y).
std::vector<Item> Place(const std::vector<MenuEntry>& rows, bool shortcuts, float& end) {
    std::vector<Item> items;
    float y = 22;
    bool slots = false;
    for (const auto& e : rows) {
        if (e.id == "restore.defaults" || e.footer) continue;
        Item item{&e, Shape::Row, y, 44};
        if (EndsWith(e.id, ".carousel")) { item.shape = Shape::Carousel; item.y = 14; item.h = 78; y = 92; items.push_back(item); continue; }
        if (StartsWith(e.id, "rec.slot-")) {
            item.shape = Shape::Slot; item.h = 34; slots = true;
            items.push_back(item); y += 38; continue;
        }
        if (slots) { y += 8; item.divider = true; slots = false; }
        if (e.id == "rev.slots") { item.divider = item.caption = true; y += 40; }
        if (shortcuts) item.shape = Shape::Shortcut;
        item.y = y;
        items.push_back(item);
        y += 48;
    }
    end = y + 18;
    return items;
}
// Where a click in a row's value column lands: -1 or 1 on an arrow, 0 elsewhere.
struct Columns { float iconX, labelX, labelW, leftArrow, valueX, valueW, rightArrow; };
Columns RowColumns(v2::Box row, float u) {
    const float w = row.W() / u, margin = w >= 1000 ? 100 : (std::max)(8.f, w * .06f);
    const float value = (std::min)(340.f, (std::max)(110.f, (w - 2 * margin - 36 - 48) * .42f));
    Columns c;
    c.iconX = row.min.x + margin * u;
    c.labelX = c.iconX + 36 * u;
    c.rightArrow = row.max.x - margin * u - 24 * u;
    c.valueX = c.rightArrow - value * u; c.valueW = value * u;
    c.leftArrow = c.valueX - 24 * u;
    c.labelW = c.leftArrow - 8 * u - c.labelX;
    return c;
}
// The press a click on a row is: its arrows step it, a switch's value flips it, the rest is Select.
MenuAction Click(const MenuEntry& e, const MenuRowLayout& value, MenuNavigation& nav, const std::vector<MenuEntry>& rows, float u) {
    nav.Point(e.id, rows);
    const ImVec2 mouse = ImGui::GetMousePos();
    if (e.enabled && e.segments.empty() && MenuSteps(e) && value.value.Contains(mouse.x, mouse.y)) {
        if (MenuValueIsToggle(e)) return {MenuAction::Adjust, e.id, {}, e.toggle == MenuSwitch::On ? -1 : 1};
        if (mouse.x < value.value.x0 + 24 * u) return {MenuAction::Adjust, e.id, {}, -1};
        if (mouse.x > value.value.x1 - 24 * u) return {MenuAction::Adjust, e.id, {}, 1};
    }
    return nav.Choose(rows);
}
struct Hit { bool pressed = false, hovered = false; };
Hit Press(const std::string& id, v2::Box b, bool live) {
    if (b.W() < 1 || b.H() < 1) return {};
    ImGui::SetCursorScreenPos(b.min);
    ImGui::PushID(id.c_str());
    Hit hit;
    hit.pressed = ImGui::InvisibleButton("##look", ImVec2(b.W(), b.H())) && live;
    hit.hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    return hit;
}
// The keys a Shortcut Settings row names, right-aligned ending at `right`:
// groups apart by ", ", buttons in a group joined by " + ", the function
// button (the pad's View) as FUNC. Returns the width taken.
float DrawKeys(ImDrawList* d, const std::string& keys, float right, float mid, float u, bool measure) {
    std::vector<std::vector<std::string>> groups(1);
    std::size_t at = 0;
    const std::string view = TrainingPadNames().view;
    while (at <= keys.size()) {
        const std::size_t comma = keys.find(", ", at), plus = keys.find(" + ", at);
        const std::size_t next = (std::min)(comma, plus);
        groups.back().push_back(keys.substr(at, next == std::string::npos ? std::string::npos : next - at));
        if (next == std::string::npos) break;
        if (next == comma) groups.emplace_back();
        at = next + 3 - (next == comma ? 1 : 0);
    }
    const float size = 24 * u, plusW = Width(ImGui::GetFont(), 15 * u, "+") + 6 * u;
    float total = 0;
    for (std::size_t g = 0; g < groups.size(); ++g) {
        if (g) total += 17 * u;
        for (std::size_t t = 0; t < groups[g].size(); ++t) {
            const auto& token = groups[g][t];
            if (t) total += plusW;
            total += token == view ? Width(ImGui::GetFont(), 11 * u, "FUNC") + 12 * u : GlyphWidth(token.c_str(), size, u);
        }
    }
    if (measure) return total;
    float x = right - total;
    for (std::size_t g = 0; g < groups.size(); ++g) {
        if (g) { d->AddLine(ImVec2(x + 8 * u, mid - 10 * u), ImVec2(x + 8 * u, mid + 10 * u), v2::Colors().border, u); x += 17 * u; }
        for (std::size_t t = 0; t < groups[g].size(); ++t) {
            const auto& token = groups[g][t];
            if (t) { d->AddText(ImGui::GetFont(), 15 * u, ImVec2(x + 3 * u, mid - 8 * u), palette::Muted, "+"); x += plusW; }
            if (token == view) x += KeyChip(d, ImVec2(x, mid - 11 * u), 22 * u, "FUNC", u, true);
            else x += Glyph(d, token.c_str(), ImVec2(x, mid - size * .5f), size, u);
        }
    }
    return total;
}
// The value between its arrows, or alone, in the value column.
void DrawValue(ImDrawList* d, const MenuEntry& e, const Columns& c, v2::Box row, float u, bool focused) {
    const float mid = (row.min.y + row.max.y) * .5f, size = 19 * u;
    const bool on = e.enabled;
    const ImU32 color = !on ? DimColor : focused || e.valueHighlighted ? ValueColor : palette::Ivory;
    const v2::Box value{ImVec2(c.valueX, row.min.y), ImVec2(c.valueX + c.valueW, row.max.y)};
    if (!e.segments.empty()) { DrawMenuValue(d, e, value, on, color); return; }
    const bool arrows = MenuSteps(e);
    if (arrows) {
        const ImU32 arrow = !on ? DimColor : focused ? palette::Ivory : palette::Muted;
        Arrow(d, ImVec2(c.leftArrow + 12 * u, mid), u, true, focused && on, arrow);
        Arrow(d, ImVec2(c.rightArrow + 12 * u, mid), u, false, focused && on, arrow);
    } else if (e.opens && !e.info) v2::Chevron(d, ImVec2(c.rightArrow + 12 * u, mid), 6 * u, on ? palette::Muted : DimColor);
    Words(d, ImVec2(c.valueX, mid - size * .5f), c.valueW, e.value, size, color, nullptr, .5f);
}
std::map<std::string, float>& Scrolls() { static std::map<std::string, float> scrolls; return scrolls; }
}

float Unit(float width, float height, float scale) {
    const float f = scale > 0 ? scale : 1;
    return (std::max)((std::min)(width / 1280.f, height / 800.f) * f, .75f);
}

Layout LayOut(v2::Box vp, float scale, bool subpage) {
    Layout l;
    const float u = l.u = Unit(vp.W(), vp.H(), scale), cw = vp.W() / u, ch = vp.H() / u;
    const auto at = [&](float x, float y) { return ImVec2(vp.min.x + x * u, vp.min.y + y * u); };
    l.narrow = cw < 900;
    const float side = l.narrow ? 16.f : 40.f;
    const float width = subpage ? (std::min)(900.f, cw - 2 * side) : (std::min)(1600.f, cw - 2 * side), left = (cw - width) * .5f;
    const float top = subpage ? 140.f : 80.f, bottom = ch - 100;
    l.strip = {at(0, 0), at(cw, 80)};
    l.panel = {at(left, top), at(left + width, bottom)};
    if (subpage) l.title = {at(0, 80), at(cw, 140)};
    l.description = {at(side, ch - 88), at(cw - side, ch - 64)};
    l.hints = {at(side, ch - 56), at(cw - side, ch - 20)};
    return l;
}

std::pair<float, float> ArrowCentres(v2::Box row, float u) {
    const Columns c = RowColumns(row, u);
    return {c.leftArrow + 12 * u, c.rightArrow + 12 * u};
}

std::vector<TabSpot> TabSpots(const Layout& l, int count, int current) {
    std::vector<TabSpot> spots;
    if (count <= 0) return spots;
    const float u = l.u, cw = l.strip.W() / u, mid = l.strip.min.x + l.strip.W() * .5f, k = (std::min)(1.f, cw / 1280);
    const int reach = l.narrow ? 0 : (std::min)(2, (count - 1) / 2);
    for (int step = -reach; step <= reach; ++step) {
        const int tab = ((current + step) % count + count) % count;
        const float offset = (step == 0 ? 0.f : step < 0 ? (step == -1 ? -250.f : -450.f) : (step == 1 ? 250.f : 450.f)) * k;
        const float w = (step == 0 ? (l.narrow ? (std::min)(300.f, cw - 220) : 300.f) : 200.f) * k;
        const float x = mid + (offset - w * .5f) * u;
        spots.push_back({tab, {ImVec2(x, l.strip.min.y + 12 * u), ImVec2(x + w * u, l.strip.min.y + 62 * u)}, step == 0});
    }
    return spots;
}

GameMenu::Body Body(GameMenu& menu, Page page) {
    return [&menu, page](const std::vector<MenuEntry>& rows, MenuNavigation& nav, MenuAction& action, float, const MenuVisualFeedback& feedback) {
        if (page.liveView) return;
        auto* d = ImGui::GetWindowDrawList();
        const ImVec2 pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        const v2::Box vp{pos, ImVec2(pos.x + size.x, pos.y + size.y)};
        const Layout l = LayOut(vp, InterfaceScale(), page.subpage);
        const float u = l.u;
        const ImU32 accent = v2::Colors().accent, ink = v2::Colors().ink;
        // Clicks act only while nothing is asked over the menu (a choice's own panel takes its clicks).
        const bool live = !nav.Asking() && !nav.Editing() && !menu.NoticeOpen();
        const MenuEntry* focused = nullptr;
        for (const auto& e : rows) if (e.id == nav.Focus()) focused = &e;

        // The fight darkened, the top and the foot darker still for the strip and the hints.
        d->AddRectFilled(vp.min, vp.max, IM_COL32(10, 9, 8, 158));
        const float fadeTop = vp.min.y + 63 * u, fadeFoot = vp.max.y - 88 * u;
        d->AddRectFilled(vp.min, ImVec2(vp.max.x, fadeTop), Fade(ink, .97f));
        d->AddRectFilledMultiColor(ImVec2(vp.min.x, fadeTop), ImVec2(vp.max.x, fadeTop + 21 * u), Fade(ink, .97f), Fade(ink, .97f), Fade(ink, 0), Fade(ink, 0));
        d->AddRectFilledMultiColor(ImVec2(vp.min.x, fadeFoot - 22 * u), ImVec2(vp.max.x, fadeFoot), Fade(ink, 0), Fade(ink, 0), Fade(ink, .97f), Fade(ink, .97f));
        d->AddRectFilled(ImVec2(vp.min.x, fadeFoot), vp.max, Fade(ink, .97f));

        // The tab strip: dimmed on a page under a tab, whose title then stands over the panel.
        const int count = static_cast<int>(page.tabs.size());
        const float alpha = page.subpage ? .22f : 1.f;
        const float mid = vp.min.x + vp.W() * .5f;
        if (count > 0) {
            if (MenuProbesActive()) ReportMenuCard("tabs", l.strip.min, l.strip.max);
            for (int i = 0; i < count; ++i) {
                const ImVec2 dot(mid + (i - (count - 1) * .5f) * 16 * u, l.strip.min.y + 8 * u);
                d->AddCircleFilled(dot, 3.5f * u, Fade(i == page.tab ? accent : DimColor, alpha));
            }
            for (const auto& spot : TabSpots(l, count, page.tab)) {
                const auto& label = page.tabs[static_cast<std::size_t>(spot.tab)].second;
                if (spot.current) {
                    const float big = 27 * u;
                    for (const float off : {-1.5f, 1.5f}) Words(d, ImVec2(spot.box.min.x + off * u, spot.box.min.y + 6 * u), spot.box.W(), label, big, Fade(accent, .3f * alpha), HeadingFont(), .5f);
                    Words(d, ImVec2(spot.box.min.x, spot.box.min.y + 6 * u), spot.box.W(), label, big, Fade(palette::Ivory, alpha), HeadingFont(), .5f);
                } else Words(d, ImVec2(spot.box.min.x, spot.box.min.y + 12 * u), spot.box.W(), label, 17 * u, Fade(palette::Muted, alpha), nullptr, .5f);
                if (MenuProbesActive()) ReportMenuCard(("tab-" + page.tabs[static_cast<std::size_t>(spot.tab)].first).c_str(), spot.box.min, spot.box.max);
                if (!spot.current && Press("tab-" + page.tabs[static_cast<std::size_t>(spot.tab)].first, spot.box, live).pressed)
                    action = {MenuAction::Shortcut, page.tabs[static_cast<std::size_t>(spot.tab)].first};
            }
            // The ends step the tabs as LB and RB (Q and E) do.
            const bool keys = KeyboardPrompts();
            for (const int way : {-1, 1}) {
                const float y = l.strip.min.y + 34 * u;
                const v2::Box end = way < 0 ? v2::Box{l.strip.min, ImVec2(l.strip.min.x + 100 * u, l.strip.max.y)} : v2::Box{ImVec2(l.strip.max.x - 100 * u, l.strip.min.y), l.strip.max};
                const char* pad = MenuShortcutGlyph(way < 0 ? MenuInput::PrevTab : MenuInput::NextTab);
                const char* glyph = keys ? (way < 0 ? "Q" : "E") : pad;
                const float chevron = way < 0 ? end.min.x + 23 * u : end.max.x - 23 * u;
                DoubleChevron(d, ImVec2(chevron, y), 30 * u, way < 0, Fade(accent, alpha));
                if (glyph) {
                    const float gw = GlyphWidth(glyph, 26 * u, u);
                    Glyph(d, glyph, ImVec2(way < 0 ? chevron + 19 * u : chevron - 19 * u - gw, y - 13 * u), 26 * u, u);
                }
                if (!page.subpage && Press(way < 0 ? "tab-previous" : "tab-next", end, live).pressed)
                    action = {MenuAction::Shortcut, page.tabs[static_cast<std::size_t>(((page.tab + way) % count + count) % count)].first};
            }
            if (!page.subpage) {
                const float line = (std::min)(800 * u, l.strip.W() - 240 * u);
                Rule(d, ImVec2(mid - line * .5f, l.strip.min.y + 66 * u), line, u, accent);
                Pointer(d, ImVec2(mid, l.strip.min.y + 80 * u), u);
            }
        }
        if (page.subpage && l.title.W() > 0) {
            for (const float off : {-1.5f, 1.5f}) Words(d, ImVec2(l.title.min.x + off * u, l.title.min.y + 6 * u), l.title.W(), page.title, 30 * u, Fade(accent, .3f), HeadingFont(), .5f);
            Words(d, ImVec2(l.title.min.x, l.title.min.y + 6 * u), l.title.W(), page.title, 30 * u, palette::Ivory, HeadingFont(), .5f);
            const float line = (std::min)(700 * u, l.title.W() - 80 * u);
            Rule(d, ImVec2(mid - line * .5f, l.title.min.y + 48 * u), line, u, accent);
            Pointer(d, ImVec2(mid, l.title.max.y + 2 * u), u);
        }

        // The panel, its thin bright edge in a soft glow.
        const v2::Box panel = l.panel;
        if (MenuProbesActive()) ReportMenuCard("training-panel", panel.min, panel.max);
        v2::Glow(d, panel.min, panel.max, accent, .35f, 28 * u, 3 * u);
        d->AddRect(ImVec2(panel.min.x - 2 * u, panel.min.y - 2 * u), ImVec2(panel.max.x + 2 * u, panel.max.y + 2 * u), Fade(accent, .1f), 3 * u, 0, 4 * u);
        d->AddRectFilled(panel.min, panel.max, PanelColor, 3 * u);
        for (int ring = 1; ring <= 4; ++ring) {
            const float in = ring * 10 * u;
            d->AddRect(ImVec2(panel.min.x + in - 10 * u, panel.min.y + in - 10 * u), ImVec2(panel.max.x - in + 10 * u, panel.max.y - in + 10 * u), Fade(accent, .025f * (5 - ring)), 3 * u, 0, 10 * u);
        }
        d->AddRect(panel.min, panel.max, accent, 3 * u, 0, 1.5f * u);

        // The rows, scrolled to keep the focused one in view.
        const bool shortcuts = nav.Screen() == "shortcuts";
        float end = 0;
        const auto items = Place(rows, shortcuts, end);
        const float view = panel.H();
        auto& scroll = Scrolls()[nav.Screen()];
        static std::string lastFocus, lastScreen;
        const float most = (std::max)(0.f, end * u - view);
        const bool moved = nav.Focus() != lastFocus || nav.Screen() != lastScreen;
        lastFocus = nav.Focus(); lastScreen = nav.Screen();
        for (const auto& item : items) if (moved && item.e->id == nav.Focus() && !nav.Pointed()) {
            const float top = item.y * u, bottom = (item.y + item.h) * u;
            if (top - 8 * u < scroll) scroll = top - (item.y <= 22 ? 22 * u : 8 * u);
            if (bottom + 8 * u > scroll + view) scroll = bottom + 22 * u - view;
        }
        if (Inside(panel, ImGui::GetMousePos()) && ImGui::GetIO().MouseWheel != 0 && live) scroll -= ImGui::GetIO().MouseWheel * 96 * u;
        scroll = (std::max)(0.f, (std::min)(scroll, most));
        // Screen Display keeps its rows in a column of 780 and the preview tile on the right.
        const bool tile = page.meter && !l.narrow;
        const float inset = l.narrow ? 12 * u : tile ? 20 * u : 40 * u, bar = most > 0 ? 24 * u : 0;
        const float rowsRight = tile ? panel.min.x + 800 * u : panel.max.x - inset - bar;
        d->PushClipRect(panel.min, panel.max, true);
        for (const auto& item : items) {
            const MenuEntry& e = *item.e;
            const float top = panel.min.y + item.y * u - scroll;
            if (item.divider) {
                const float dy = top - (item.caption ? 34 : 6) * u, w = (std::min)(1000 * u, panel.W() - 2 * inset);
                d->AddRectFilledMultiColor(ImVec2(mid - w * .5f, dy), ImVec2(mid, dy + u), Fade(IM_COL32(90, 78, 66, 255), 0), IM_COL32(90, 78, 66, 255), IM_COL32(90, 78, 66, 255), Fade(IM_COL32(90, 78, 66, 255), 0));
                d->AddRectFilledMultiColor(ImVec2(mid, dy), ImVec2(mid + w * .5f, dy + u), IM_COL32(90, 78, 66, 255), Fade(IM_COL32(90, 78, 66, 255), 0), Fade(IM_COL32(90, 78, 66, 255), 0), IM_COL32(90, 78, 66, 255));
                if (item.caption) Words(d, ImVec2(panel.min.x, dy + 10 * u), panel.W(), loc::T("training.menu.rev.shared"), (std::max)(12 * u, 12.f), CaptionColor, HeadingFont(), .5f);
            }
            v2::Box row{ImVec2(panel.min.x + inset, top), ImVec2(rowsRight, top + item.h * u)};
            if (item.shape == Shape::Slot) {
                const float w = (std::min)(860 * u, row.W());
                row = {ImVec2(mid - w * .5f, top), ImVec2(mid + w * .5f, top + item.h * u)};
            }
            if (row.max.y < panel.min.y || row.min.y > panel.max.y) continue;
            const v2::Box shown{ImVec2(row.min.x, (std::max)(row.min.y, panel.min.y)), ImVec2(row.max.x, (std::min)(row.max.y, panel.max.y))};
            const bool isFocus = &e == focused, enabled = feedback.Enabled(e);
            MenuEntry drawn = e; drawn.enabled = enabled;
            const float rowMid = (row.min.y + row.max.y) * .5f;
            if (MenuProbesActive()) ReportMenuCard(e.id.c_str(), row.min, row.max);
            // The value column as the pointer reads it (Click).
            MenuRowLayout pointer{};
            Columns c = RowColumns(row, u);
            if (item.shape == Shape::Carousel) {
                const v2::Box band{ImVec2(row.min.x, top), ImVec2(row.max.x, top + 44 * u)};
                const float gap = (std::min)(200 * u, band.W() * .3f);
                if (isFocus) FocusBar(d, band, u);
                DoubleChevron(d, ImVec2(mid - gap, band.min.y + 22 * u), 28 * u, true, enabled ? accent : DimColor);
                DoubleChevron(d, ImVec2(mid + gap, band.min.y + 22 * u), 28 * u, false, enabled ? accent : DimColor);
                Words(d, ImVec2(mid - gap + 24 * u, band.min.y + 11 * u), 2 * gap - 48 * u, e.value, 22 * u, palette::Ivory, HeadingFont(), .5f);
                const float small = (std::max)(13 * u, 12.f);
                float total = -18 * u;
                for (const auto& mode : e.choices) total += Width(ImGui::GetFont(), small, mode.label) + 18 * u;
                float x = mid - total * .5f;
                for (const auto& mode : e.choices) {
                    const float w = Width(ImGui::GetFont(), small, mode.label);
                    d->AddText(ImGui::GetFont(), small, ImVec2(x, band.max.y + 6 * u), mode.label == e.value ? palette::Ivory : CaptionColor, mode.label.c_str());
                    x += w + 18 * u;
                }
                pointer.value = {mid - gap - 24 * u, band.min.y, mid + gap + 24 * u, band.max.y};
                const Hit hit = Press(e.id, {ImVec2(band.min.x, (std::max)(band.min.y, panel.min.y)), ImVec2(band.max.x, (std::min)(band.max.y, panel.max.y))}, live);
                if (hit.pressed) {
                    const float mx = ImGui::GetMousePos().x;
                    nav.Point(e.id, rows);
                    action = mx < mid - gap + 24 * u ? MenuAction{MenuAction::Adjust, e.id, {}, -1} : mx > mid + gap - 24 * u ? MenuAction{MenuAction::Adjust, e.id, {}, 1} : nav.Choose(rows);
                } else if (hit.hovered && PointerMoved() && !nav.Choosing()) nav.Point(e.id, rows);
                if (isFocus && !e.choices.empty()) menu.bodyChoices = {band, panel};
                continue;
            }
            const Hit hit = Press(e.id, shown, live);
            if (isFocus) FocusBar(d, row, u);
            else if (item.shape == Shape::Slot || item.shape == Shape::Shortcut) {
                d->AddRectFilled(row.min, row.max, Fade(palette::Ivory, item.shape == Shape::Slot ? .05f : .04f));
                if (item.shape == Shape::Shortcut) d->AddRect(row.min, row.max, Fade(palette::Ivory, .07f), 0, 0, u);
            } else if (hit.hovered) d->AddRectFilled(row.min, row.max, Fade(palette::Ivory, .05f));
            const ImU32 label = enabled ? palette::Ivory : DimColor;
            if (item.shape == Shape::Slot) {
                const float k = row.W() / (860 * u);
                if (!enabled) NoEntry(d, ImVec2(row.min.x + 18 * u, rowMid), u);
                Words(d, ImVec2(row.min.x, rowMid - 9 * u), 300 * u * k, e.label, 18 * u, label, nullptr, .5f);
                const bool target = StartsWith(e.value, loc::T("training.menu.rec.slot.target"));
                const ImU32 value = !enabled ? DimColor : target || isFocus ? ValueColor : e.value == loc::T("training.slot.empty") ? palette::Muted : palette::Ivory;
                const float vx = row.min.x + 300 * u * k, vw = row.W() - 300 * u * k - 20 * u;
                if (target && enabled) d->AddCircleFilled(ImVec2(vx - 6 * u, rowMid), 4 * u, ValueColor);
                Words(d, ImVec2(vx, rowMid - 9 * u), vw, e.value, 18 * u, value, nullptr, .5f);
                pointer.value = {vx, row.min.y, vx + vw, row.max.y};
            } else if (item.shape == Shape::Shortcut) {
                // Its On/Off pill, its name, and the buttons and keys that do it.
                const bool toggle = MenuValueIsToggle(e), func = e.id == "sc.func";
                const float pillX = row.min.x + 56 * u, pillY = rowMid - 15 * u;
                if (isFocus && toggle) if (const char* x = MenuShortcutGlyph(MenuInput::Fighter)) Glyph(d, x, ImVec2(row.min.x + 15 * u, rowMid - 13 * u), 26 * u, u);
                if (toggle) {
                    const bool on = e.toggle == MenuSwitch::On;
                    const ImVec2 a(pillX, pillY), b(pillX + 64 * u, pillY + 30 * u);
                    if (on) d->AddRectFilled(a, b, enabled ? accent : DimColor);
                    else { d->AddRectFilled(a, b, IM_COL32(42, 38, 34, 255)); d->AddRect(a, b, v2::Colors().border, 0, 0, u); }
                    Words(d, ImVec2(a.x, rowMid - 7.5f * u), 64 * u, e.value, 15 * u, on ? ink : palette::Muted, HeadingFont(), .5f);
                    pointer.value = {a.x, row.min.y, b.x, row.max.y};
                } else if (func) KeyChip(d, ImVec2(pillX + 8 * u, rowMid - 13 * u), 26 * u, "FUNC", u, true);
                if (!enabled) NoEntry(d, ImVec2(pillX - 22 * u, rowMid), u);
                const std::string keys = page.keys ? page.keys(e.id) : std::string();
                const bool stepped = !toggle && MenuSteps(e);
                const std::string named = !keys.empty() ? keys : func ? std::string() : e.value;
                float right = row.max.x - 20 * u;
                if (stepped) {
                    // A key that is chosen (Reset, Save): the key between its arrows.
                    const float w = (std::min)(160 * u, row.W() * .3f);
                    c.valueX = right - 24 * u - w; c.valueW = w; c.rightArrow = right - 24 * u; c.leftArrow = c.valueX - 24 * u;
                    DrawValue(d, drawn, c, row, u, isFocus);
                    pointer.value = {c.leftArrow, row.min.y, right, row.max.y};
                    right = c.leftArrow - 8 * u;
                } else if (!named.empty()) right -= DrawKeys(d, named, right, rowMid, u, false) + 12 * u;
                const float labelX = row.min.x + 146 * u;
                Words(d, ImVec2(labelX, rowMid - 9.5f * u), right - labelX, e.label, 19 * u, label);
            } else {
                if (!enabled) NoEntry(d, ImVec2(c.iconX + 18 * u, rowMid), u);
                Words(d, ImVec2(c.labelX, rowMid - 9.5f * u), c.labelW, e.label, 19 * u, label);
                if (!e.value.empty() || MenuSteps(e) || !e.segments.empty()) DrawValue(d, drawn, c, row, u, isFocus);
                pointer.value = {c.leftArrow, row.min.y, c.rightArrow + 24 * u, row.max.y};
            }
            if (hit.pressed) action = Click(drawn, pointer, nav, rows, u);
            else if (hit.hovered && PointerMoved() && !nav.Choosing()) nav.Point(e.id, rows);
            if (isFocus && !e.choices.empty()) menu.bodyChoices = {row, panel};
        }
        d->PopClipRect();
        // The scroll bar, its thumb in the accent.
        if (most > 0) {
            const float x = tile ? panel.min.x + 806 * u : panel.max.x - inset - 6 * u, top = panel.min.y + 24 * u, h = panel.H() - 48 * u;
            d->AddRectFilled(ImVec2(x, top), ImVec2(x + 4 * u, top + h), TrackColor, 2 * u);
            const float thumb = (std::max)(24 * u, h * view / (end * u)), at = top + (h - thumb) * scroll / most;
            d->AddRectFilled(ImVec2(x, at), ImVec2(x + 4 * u, at + thumb), accent, 2 * u);
        }

        if (tile) {
            d->PushClipRect(panel.min, panel.max, true);
            DrawPreviewTile(d, {ImVec2(panel.min.x + 836 * u, panel.min.y + 22 * u), ImVec2(panel.min.x + 1176 * u, panel.max.y - 14 * u)}, u, nav.Focus(), *page.meter, page.liveKey);
            d->PopClipRect();
        }

        // The focused row's description, then what the buttons do.
        if (focused && !focused->detail.empty()) {
            const std::string line = focused->detail.substr(0, focused->detail.find('\n'));
            if (MenuProbesActive()) ReportMenuCardText("detail-line", line);
            Words(d, l.description.min, l.description.W(), line, 17 * u, palette::Ivory);
        }
        struct HintItem { const char* glyph; std::string label; unsigned press; bool close; };
        std::vector<HintItem> hints;
        const bool asking = nav.Asking() || nav.Editing();
        const bool keys = KeyboardPrompts();
        if (asking) {
            hints.push_back({MenuSelectGlyph(), loc::T("common.confirm"), MenuInput::Select, false});
            hints.push_back({MenuBackGlyph(), loc::T("common.back"), MenuInput::Back, false});
        } else {
            MenuEntry shown;
            if (focused) { shown = *focused; shown.enabled = feedback.Enabled(*focused); }
            const bool toggle = focused && shown.enabled && MenuValueIsToggle(shown);
            const char* primary = toggle ? loc::T("training.menu.hint.flip") : MenuPrimaryHint(focused ? &shown : nullptr);
            if (MenuProbesActive()) ReportMenuCardText("hint-select", primary ? primary : "");
            if (primary) hints.push_back({MenuSelectGlyph(), primary, MenuInput::Select, false});
            hints.push_back({MenuBackGlyph(), menu.backHint.empty() ? std::string(loc::T("common.back")) : menu.backHint, MenuInput::Back, false});
            const bool flips = focused && shown.enabled && (toggle || StartsWith(shown.id, "rec.slot-") || StartsWith(shown.id, "slots."));
            if (flips) if (const char* x = MenuShortcutGlyph(MenuInput::Fighter)) hints.push_back({x, loc::T("training.menu.hint.flip"), MenuInput::Fighter, false});
            for (const auto& h : menu.shortcutHints) hints.push_back({h.glyph, h.label, h.press, false});
            hints.push_back({keys ? "F6" : "Start", keys ? std::string(loc::T("common.close")) : std::string(loc::T("common.close")) + "  \xC2\xB7  " + loc::T("training.menu.hint.game_menu"), 0, true});
            if (page.liveOffered) hints.push_back({keys ? "Tab" : "LT", loc::T("training.menu.live"), 0, false});
        }
        float x = l.hints.min.x;
        const float glyph = 26 * u, font = 16 * u, line = (l.hints.min.y + l.hints.max.y) * .5f;
        float room = l.hints.W();
        if (!page.status.empty()) room -= (std::min)(l.hints.W() * .3f, Width(ImGui::GetFont(), 15 * u, page.status) + 24 * u);
        for (const auto& h : hints) {
            const float gw = GlyphWidth(h.glyph, glyph, u), tw = Width(ImGui::GetFont(), font, h.label), w = gw + 7 * u + tw;
            if (x + w > l.hints.min.x + room) break;
            Glyph(d, h.glyph, ImVec2(x, line - glyph * .5f), glyph, u);
            d->AddText(ImGui::GetFont(), font, ImVec2(x + gw + 7 * u, line - font * .5f), palette::Ivory, h.label.c_str());
            const v2::Box box{ImVec2(x, l.hints.min.y), ImVec2(x + w, l.hints.max.y)};
            if ((h.press || h.close) && Press(std::string("hint-") + h.label, box, true).pressed) {
                if (h.close) action = {MenuAction::Close};
                else menu.PressHint(h.press);
            }
            x += w + 22 * u;
        }
        if (!page.status.empty()) {
            const float w = l.hints.max.x - (l.hints.min.x + room) - 8 * u;
            Words(d, ImVec2(l.hints.max.x - w, line - 7.5f * u), w, page.status, 15 * u, ImGui::ColorConvertFloat4ToU32(ToneColor(page.tone)), nullptr, 1);
        }

        // A click outside the panel, the strip and the hints closes the menu, as B on a tab does.
        if (live && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered()) {
            const ImVec2 mouse = ImGui::GetMousePos();
            if (!Inside(panel, mouse) && !Inside(l.strip, mouse) && !Inside(l.hints, mouse) && !Inside(l.title, mouse) && !Inside(l.description, mouse))
                action = {MenuAction::Close};
        }
        ImGui::SetCursorScreenPos(vp.min);
        ImGui::Dummy(ImVec2(0, 0));
    };
}
} } }
