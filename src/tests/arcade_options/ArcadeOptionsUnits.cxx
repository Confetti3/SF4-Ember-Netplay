// PROTOTYPE, option C (ArcadeOptions.hxx): HEAD-TO-HEAD UNITS. Each match is one two-player unit seen from the front:
// a lit marquee across its top with the table's number and what the table is doing, one wide glass showing the two
// teams facing each other across the score, the point of each at its own outer end, and under the glass the long
// control panel with each player's stick and buttons at their own end and their name on the plate beside them. The
// units stand two across (one across where a unit would be narrower than its least) in as many rows as the tables in
// play need: the Classic card's reading, left player, score, right player, in the arcade's parts.
#include "ArcadeOptions.hxx"
#include "../../ui/Lineup.hxx"
#include "../../ui/Theme.hxx"
#include "../../common/Localization.hxx"
#include <algorithm>
#include <cfloat>
#include <cmath>

namespace sf4e { namespace ui { namespace arcade_proto {
namespace {
constexpr float Gap = 6, Marquee = 16, Panel = 10;
// The middle of the glass: the score.
constexpr float Middle = 64;
// A unit's frame round its faces: the marquee, the gap under it, the bezel and glass, the panel and its gap, the kick.
constexpr float FrameHeight = Marquee + 2 + 2 * (2 + 1.5f + 2) + Panel + 1 + 2;
constexpr float LeastUnit = LeastFace + FrameHeight;
// The narrowest unit: four least faces, their gaps and the middle, in the bezel.
constexpr float LeastWidth = 4 * LeastFace + 2 * 6 + Middle + 2 * (6 + 2 + 2);

void DrawUnit(const OptionFrame& f, ImDrawList* d, const v2::Box& b, const Match& match, bool focused, bool hovered, float s) {
    const auto& c = v2::Colors();
    const ImU32 gold = v2::TierColor(v2::Tier::Gold).stripe;
    const bool crowned = match.side[0].crowned || match.side[1].crowned, seated = !match.Empty(), playing = match.Playing();
    const ImU32 tone = MatchTone(match);
    // The accent outline is the focus's alone: a game under way lights the marquee's lamp and the score.
    v2::Glow(d, b.min, b.max, playing ? Mix(c.accent, c.text, .45f) : c.text, (playing ? .18f : seated ? .1f : .04f) + (hovered || focused ? .1f : 0), 6 * s, 2 * s);
    // The body: darker at its ends, so it reads as a box rather than a card.
    v2::Box body = b;
    // The marquee and the panel grow with the unit; at their least they are Marquee and Panel.
    const v2::Box marquee = v2::CutTop(body, (std::max)(Marquee * s, std::floor(b.H() * .13f)));
    const float mid = (b.min.x + b.max.x) * .5f;
    d->AddRectFilledMultiColor(ImVec2(b.min.x, body.min.y), ImVec2(mid, b.max.y), c.frame, c.panel, c.panel, c.frame);
    d->AddRectFilledMultiColor(ImVec2(mid, body.min.y), ImVec2(b.max.x, b.max.y), c.panel, c.frame, c.frame, c.panel);
    // The marquee, lit along its top in the table's colour: the number, each player's name and streak at their own
    // end, what the table is doing between them.
    const ImU32 lamp = crowned ? gold : playing ? c.accent : seated ? Mix(c.hover, c.text, .25f) : c.border;
    d->AddRectFilled(marquee.min, marquee.max, Mix(c.frame, lamp, crowned || playing ? .32f : .2f));
    d->AddRectFilled(marquee.min, ImVec2(marquee.max.x, marquee.min.y + 2 * s), lamp);
    d->AddRectFilled(ImVec2(marquee.min.x, marquee.max.y - 1 * s), marquee.max, c.ink);
    const float ms = (std::max)(11 * s, std::floor(marquee.H() * .62f)), my = marquee.min.y + 2 * s + (marquee.H() - 3 * s - ms) * .5f;
    const ImU32 numberInk = crowned ? gold : playing ? c.accentLight : c.text;
    float left = marquee.min.x + 6 * s;
    left += v2::Text(d, ImVec2(left, my), 30 * s, std::to_string(match.table + 1), ms, numberInk, HeadingFont()) + 8 * s;
    float right = marquee.max.x - 4 * s;
    const v2::Box band{ImVec2(marquee.min.x, marquee.min.y + 2 * s), ImVec2(marquee.max.x, marquee.max.y - 1 * s)};
    const float quarter = b.W() * .34f;
    for (int k = 0; k < 2; ++k) {
        const Side& side = match.side[k];
        if (!side.m) continue;
        if (k == 0) {
            left += StreakMark(d, ImVec2(left, my), ms, side, c.muted, false);
            if (side.streak > 0) left += 4 * s;
            PlateTag(d, f.v, v2::Box{ImVec2(left - 3 * s, band.min.y), ImVec2(left + quarter, band.max.y)}, side, false, s);
            left += quarter;
        } else {
            right -= StreakMark(d, ImVec2(right, my), ms, side, c.muted, true);
            if (side.streak > 0) right -= 4 * s;
            PlateTag(d, f.v, v2::Box{ImVec2(right - quarter, band.min.y), ImVec2(right + 3 * s, band.max.y)}, side, true, s);
            right -= quarter;
        }
    }
    const std::string words = v2::Capitals(match.Empty() ? std::string(loc::T("room.phase.open")) : MatchWords(match));
    v2::Text(d, ImVec2(left, my + 1 * s), (std::max)(0.f, right - left), words, ms * .85f, playing ? c.accentLight : c.muted, nullptr, true);
    // The kick, then the panel: each player's stick and six buttons at their own end.
    d->AddRectFilled(ImVec2(b.min.x + 6 * s, b.max.y - 2 * s), ImVec2(b.max.x - 6 * s, b.max.y), playing ? Mix(c.ink, c.accent, .3f) : c.ink);
    v2::CutBottom(body, 2 * s);
    const v2::Box ledge = v2::CutBottom(body, (std::max)(Panel * s, std::floor(b.H() * .08f)), 1 * s);
    d->AddRectFilled(ledge.min, ledge.max, c.button, 2 * s);
    d->AddLine(ImVec2(ledge.min.x, ledge.min.y), ImVec2(ledge.max.x, ledge.min.y), v2::color::Alpha(c.text, .12f), s);
    const float cy = (ledge.min.y + ledge.max.y) * .5f, ball = (std::max)(3.2f * s, ledge.H() * .32f), button = (std::max)(1.9f * s, ledge.H() * .19f);
    for (int k = 0; k < 2; ++k) {
        const bool right2 = k == 1, sat = match.side[k].m != nullptr;
        const float sx = right2 ? ledge.max.x - b.W() * .12f : ledge.min.x + b.W() * .12f;
        d->AddCircleFilled(ImVec2(sx, cy), ball, sat ? c.live : v2::color::Alpha(c.live, .35f));
        const ImU32 cap = sat ? v2::color::Alpha(c.text, .85f) : v2::color::Alpha(c.muted, .55f);
        for (int row = 0; row < 2; ++row) for (int j = 0; j < 3; ++j) {
            const float off = ball * 3 + j * button * 2.9f + row * button * .8f;
            d->AddCircleFilled(ImVec2(right2 ? sx - off : sx + off, cy + (row ? 1.25f : -1.25f) * button), button, cap);
        }
    }
    d->AddLine(ImVec2(mid, ledge.min.y + 3 * s), ImVec2(mid, ledge.max.y - 3 * s), c.border, s);
    // The glass, in its bezel.
    v2::CutTop(body, 2 * s);
    const v2::Box bezel = v2::Inset(body, 6 * s, 0);
    const v2::Box g = v2::Inset(bezel, 1.5f * s, 1.5f * s);
    DrawGlass(d, bezel, g, tone, seated ? 1.f : .45f, -1, s);
    const float pad = 2 * s, between = table_card::FaceBetween * s;
    const float face = std::floor((std::min)(g.H() - 2 * pad, (g.W() - 2 * pad - 2 * between - Middle * s) / 4));
    LastFit().face = LastFit().face > 0 ? (std::min)(LastFit().face, face / s) : face / s;
    const float tw = table_card::FacesWidth(face, 2, s), top = std::floor((g.min.y + g.max.y - face) * .5f);
    const v2::Box teams[2] = {{ImVec2(g.min.x + pad, top), ImVec2(g.min.x + pad + tw, top + face)},
                              {ImVec2(g.max.x - pad - tw, top), ImVec2(g.max.x - pad, top + face)}};
    for (int k = 0; k < 2; ++k) {
        const Side& side = match.side[k];
        if (!side.m) continue;
        DrawTeam(d, teams[k], side.look, f.art, tone, s, k ? Facing::Left : Facing::Right);
        if (side.ready && !playing) ReadyBand(d, teams[k], s, k ? Facing::Left : Facing::Right);
    }
    const v2::Box middle{ImVec2(teams[0].max.x + 4 * s, g.min.y), ImVec2(teams[1].min.x - 4 * s, g.max.y)};
    if (match.Empty()) MiddleWords(d, g, loc::T("room.cabinet_free"), c.muted, "", 0, s);
    else if (!match.Paired()) {
        const bool openRight = !match.side[1].m;
        const v2::Box open = openRight ? v2::Box{middle.min, ImVec2(g.max.x - pad, g.max.y)} : v2::Box{ImVec2(g.min.x + pad, g.min.y), middle.max};
        MiddleWords(d, open, loc::T("room.cabinet_free"), c.muted, "", 0, s);
    } else MiddleWords(d, middle, ScoreOrVersus(match), playing ? c.accent : c.text, "", 0, s);
    if (focused) v2::Focus(d, ImVec2(b.min.x - 4 * s, b.min.y - 4 * s), ImVec2(b.max.x + 4 * s, b.max.y + 4 * s), false);
}

struct Grid { int columns, rows; float w, h, need; };
Grid Lay(std::size_t matches, float width, float height, float s) {
    Grid g{};
    g.columns = width >= 2 * LeastWidth * s + Gap * s ? 2 : 1;
    g.rows = static_cast<int>((matches + g.columns - 1) / g.columns);
    g.w = (width - (g.columns - 1) * Gap * s) / g.columns;
    // As tall as the faces the unit's width gives, no taller; at least LeastUnit.
    const float byWidth = (g.w - 2 * (6 + 2 + 2) * s - 2 * 6 * s - Middle * s) / 4 + FrameHeight * s;
    g.h = (std::min)((height - (g.rows - 1) * Gap * s) / g.rows, byWidth);
    g.h = (std::max)(g.h, LeastUnit * s);
    g.need = g.rows * g.h + (g.rows - 1) * Gap * s;
    return g;
}
}

float UnitsLeast(const ShellView& v, float width) {
    const float s = Scale();
    const float banner = 0;
    const int columns = width >= 2 * LeastWidth * s + Gap * s + 12 * s ? 2 : 1;
    const int rows = (static_cast<int>(room::TablesInPlay(v.room)) + columns - 1) / columns;
    return banner + 12 * s + rows * LeastUnit * s + (rows - 1) * Gap * s;
}

void DrawUnits(const OptionFrame& f) {
    const float s = Scale(); auto* d = ImGui::GetWindowDrawList();
    v2::Box area = f.area;
    const auto matches = Matches(f.v, f.type);
    {
        const Grid whole = Lay(matches.size(), area.W() - 12 * s, area.H() - 12 * s, s);
        DrawTopSlot(f, area, 12 * s + whole.rows * LeastUnit * s + (whole.rows - 1) * Gap * s);
    }
    v2::Box board = v2::Inset(area, 6 * s, 6 * s);
    const Grid grid = Lay(matches.size(), board.W(), board.H(), s);
    FloorScroll scroll;
    board = scroll.Begin(board, grid.need, "Head-to-head units");
    if (scroll.on) d = ImGui::GetWindowDrawList();
    LastFit().scrolls = scroll.on; LastFit().width = board.W(); LastFit().height = board.H();
    const float top = board.min.y + (std::max)(0.f, (board.H() - grid.need) * .5f);
    const int focusTable = FocusedTable(f.v, f.nav.Focus());
    // Down the first column, then the second: the tables read in order, as the Classic floor's.
    for (std::size_t i = 0; i < matches.size(); ++i) {
        const int col = static_cast<int>(i) / grid.rows, row = static_cast<int>(i) % grid.rows;
        const ImVec2 at(std::floor(board.min.x + col * (grid.w + Gap * s)), std::floor(top + row * (grid.h + Gap * s)));
        const v2::Box b{at, ImVec2(std::floor(at.x + grid.w), std::floor(at.y + grid.h))};
        const bool hovered = PressBox(f, MatchRow(f, matches[i]), b);
        DrawUnit(f, d, b, matches[i], matches[i].table == focusTable, hovered, s);
    }
    scroll.End(board);
}

} } }
