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
constexpr float Gap = 10, Marquee = 16, Ledge = 22;
// The middle of the glass: the score, the words under it.
constexpr float Middle = 64;
// A unit's frame round its faces: marquee, the bezel and glass round the faces, the ledge, the kick.
constexpr float FrameHeight = Marquee + 2 + 4 + 2 * 3 + 2 * 3 + Ledge + 3;
constexpr float LeastUnit = LeastFace + FrameHeight;
// The narrowest unit: four least faces, their gaps and the middle, in the bezel.
constexpr float LeastWidth = 4 * LeastFace + 2 * 6 + Middle + 2 * (3 + 4 + 3 + 3);

void DrawUnit(const OptionFrame& f, ImDrawList* d, const v2::Box& b, const Match& match, bool focused, bool hovered, float s) {
    const auto& c = v2::Colors();
    const ImU32 gold = v2::TierColor(v2::Tier::Gold).stripe;
    const bool crowned = match.side[0].crowned || match.side[1].crowned, seated = !match.Empty(), playing = match.Playing();
    const ImU32 tone = MatchTone(match);
    v2::Glow(d, b.min, b.max, playing ? c.accent : c.text, (playing ? .35f : seated ? .12f : .04f) + (hovered || focused ? .12f : 0), 6 * s, 2 * s);
    // The body: darker at its ends, so it reads as a box rather than a card.
    v2::Box body = b;
    const v2::Box marquee = v2::CutTop(body, Marquee * s);
    const float mid = (b.min.x + b.max.x) * .5f;
    d->AddRectFilledMultiColor(ImVec2(b.min.x, body.min.y), ImVec2(mid, b.max.y), c.frame, c.panel, c.panel, c.frame);
    d->AddRectFilledMultiColor(ImVec2(mid, body.min.y), ImVec2(b.max.x, b.max.y), c.panel, c.frame, c.frame, c.panel);
    // The marquee, lit from behind: the number at its left, the table's words at its right.
    const ImU32 lamp = crowned ? gold : playing ? c.accent : seated ? c.hover : c.button;
    d->AddRectFilledMultiColor(marquee.min, marquee.max, Mix(lamp, c.text, .22f), Mix(lamp, c.text, .22f), lamp, lamp);
    d->AddRectFilled(ImVec2(marquee.min.x, marquee.max.y - 1.5f * s), marquee.max, c.ink);
    const float ms = (std::min)(13 * s, marquee.H() * .78f);
    const ImU32 ink = playing || crowned ? c.ink : seated ? c.text : c.muted;
    const float numberW = v2::Text(d, ImVec2(marquee.min.x + 8 * s, marquee.min.y + (marquee.H() - ms) * .5f - .5f * s), 40 * s, std::to_string(match.table + 1), ms, ink, HeadingFont());
    if (crowned) v2::Icon(d, v2::IconCount - 1, ImVec2(marquee.min.x + 14 * s + numberW, marquee.min.y + (marquee.H() - ms) * .5f), ms, ink);
    const std::string words = v2::Capitals(MatchWords(match));
    const float ww = ImGui::GetFont()->CalcTextSizeA(ms * .9f, FLT_MAX, 0, words.c_str()).x;
    v2::Text(d, ImVec2(marquee.max.x - 8 * s - ww, marquee.min.y + (marquee.H() - ms * .9f) * .5f), ww + 2 * s, words, ms * .9f, ink);
    // The ledge: the control panel's top, a player's stick and buttons at each end, their plate inside them.
    const v2::Box ledge = v2::CutBottom(body, Ledge * s, 2 * s);
    d->AddRectFilled(ledge.min, ledge.max, c.button, 2 * s);
    d->AddLine(ImVec2(ledge.min.x, ledge.min.y), ImVec2(ledge.max.x, ledge.min.y), v2::color::Alpha(c.text, .12f), s);
    const float cy = (ledge.min.y + ledge.max.y) * .5f, ball = 4.5f * s, button = 2.6f * s;
    const float stickReach = 54 * s;
    for (int k = 0; k < 2; ++k) {
        const Side& side = match.side[k];
        const bool right = k == 1;
        const float x0 = right ? ledge.max.x - stickReach : ledge.min.x;
        // The stick and six buttons, two rows of three, toward the middle.
        const ImVec2 stick(x0 + (right ? stickReach - 12 * s : 12 * s), cy);
        d->AddEllipseFilled(ImVec2(stick.x, cy + 3 * s), ImVec2(ball * 1.3f, ball * .55f), c.ink);
        d->AddCircleFilled(stick, ball, side.m ? c.live : v2::color::Alpha(c.live, .35f));
        const ImU32 cap = side.m ? v2::color::Alpha(c.text, .85f) : v2::color::Alpha(c.muted, .55f);
        for (int row = 0; row < 2; ++row) for (int j = 0; j < 3; ++j) {
            const float bx = right ? stick.x - 13 * s - j * 7 * s - row * 2 * s : stick.x + 13 * s + j * 7 * s + row * 2 * s;
            d->AddCircleFilled(ImVec2(bx, cy + (row ? 3.5f : -3.5f) * s), button, cap);
        }
        // The plate beside them.
        const float plateL = right ? mid + 4 * s : ledge.min.x + stickReach + 4 * s;
        const float plateR = right ? ledge.max.x - stickReach - 4 * s : mid - 4 * s;
        const v2::Box plate{ImVec2(plateL, ledge.min.y + 2 * s), ImVec2(plateR, ledge.max.y - 2 * s)};
        if (side.m) PlateTag(d, f.v, plate, side, right, s);
        else if (!match.Empty()) {
            const float ws = 11 * s;
            const std::string sit = loc::T("room.arcade_sit");
            const float tw = ImGui::GetFont()->CalcTextSizeA(ws, FLT_MAX, 0, sit.c_str()).x;
            v2::Text(d, ImVec2(right ? plate.max.x - 3 * s - tw : plate.min.x + 3 * s, (plate.min.y + plate.max.y - ws) * .5f), tw + 2 * s, sit, ws, c.muted);
        }
    }
    d->AddLine(ImVec2(mid, ledge.min.y + 5 * s), ImVec2(mid, ledge.max.y - 5 * s), c.border, s);
    d->AddRectFilled(ImVec2(b.min.x + 6 * s, b.max.y - 3 * s), ImVec2(b.max.x - 6 * s, b.max.y), c.ink);
    if (playing) d->AddRectFilled(ImVec2(b.min.x + 6 * s, b.max.y - 3 * s), ImVec2(b.max.x - 6 * s, b.max.y), v2::color::Alpha(c.accent, .25f));
    // The glass, in its bezel.
    v2::CutTop(body, 4 * s);
    const v2::Box bezel = v2::Inset(body, 6 * s, 0);
    const v2::Box g = v2::Inset(bezel, 3 * s, 3 * s);
    DrawGlass(d, bezel, g, tone, seated ? 1.f : .45f, -1, s);
    const float pad = 3 * s, between = table_card::FaceBetween * s;
    const float face = std::floor((std::min)(g.H() - 2 * pad, (g.W() - 2 * pad - 2 * between - Middle * s) / 4));
    LastFit().face = LastFit().face > 0 ? (std::min)(LastFit().face, face / s) : face / s;
    const float tw = table_card::FacesWidth(face, 2, s), top = std::floor((g.min.y + g.max.y - face) * .5f);
    const v2::Box teams[2] = {{ImVec2(g.min.x + pad, top), ImVec2(g.min.x + pad + tw, top + face)},
                              {ImVec2(g.max.x - pad - tw, top), ImVec2(g.max.x - pad, top + face)}};
    for (int k = 0; k < 2; ++k) {
        const Side& side = match.side[k];
        if (side.m) {
            DrawTeam(d, teams[k], side.look, f.art, tone, s, k ? Facing::Left : Facing::Right);
            if (side.ready && !playing) ReadyBand(d, teams[k], s);
        } else if (!match.Empty()) {
            d->AddRect(teams[k].min, teams[k].max, v2::color::Alpha(c.muted, .35f), 3 * s, 0, s);
            const float ws = (std::min)(13 * s, face * .3f);
            v2::Text(d, ImVec2(teams[k].min.x, (teams[k].min.y + teams[k].max.y - ws) * .5f), teams[k].W(), loc::T("room.cabinet_free"), ws, c.muted, HeadingFont(), true);
        }
    }
    const v2::Box middle{ImVec2(teams[0].max.x + 4 * s, g.min.y), ImVec2(teams[1].min.x - 4 * s, g.max.y)};
    if (match.Empty()) MiddleWords(d, g, loc::T("room.cabinet_free"), c.muted, "", 0, s);
    else if (match.Paired()) {
        const std::string score = SetScoreText(match.t->score);
        MiddleWords(d, middle, score.empty() ? "VS" : score, playing ? c.accent : c.text, "", 0, s);
    }
    if (focused) v2::Focus(d, ImVec2(b.min.x - 4 * s, b.min.y - 4 * s), ImVec2(b.max.x + 4 * s, b.max.y + 4 * s), false);
}

struct Grid { int columns, rows; float w, h, need; };
Grid Lay(std::size_t matches, float width, float height, float s) {
    Grid g{};
    g.columns = width >= 2 * LeastWidth * s + Gap * s ? 2 : 1;
    g.rows = static_cast<int>((matches + g.columns - 1) / g.columns);
    g.w = (width - (g.columns - 1) * Gap * s) / g.columns;
    // As tall as the faces the unit's width gives, no taller; at least LeastUnit.
    const float byWidth = (g.w - 2 * (3 + 3 + 6) * s - 2 * 6 * s - Middle * s) / 4 + FrameHeight * s;
    g.h = (std::min)((height - (g.rows - 1) * Gap * s) / g.rows, byWidth);
    g.h = (std::max)(g.h, LeastUnit * s);
    g.need = g.rows * g.h + (g.rows - 1) * Gap * s;
    return g;
}
}

float UnitsLeast(const ShellView& v, float width) {
    const float s = Scale();
    const float banner = room::RulesOf(v.room).winnerStays ? (TopSlotBand + 8) * s : 0;
    const int columns = width >= 2 * LeastWidth * s + Gap * s + 12 * s ? 2 : 1;
    const int rows = (static_cast<int>(room::TablesInPlay(v.room)) + columns - 1) / columns;
    return banner + 12 * s + rows * LeastUnit * s + (rows - 1) * Gap * s;
}

void DrawUnits(const OptionFrame& f) {
    const float s = Scale(); auto* d = ImGui::GetWindowDrawList();
    v2::Box area = f.area;
    DrawTopSlot(f, area);
    const auto matches = Matches(f.v, f.type);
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
