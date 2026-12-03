// PROTOTYPE, option A (ArcadeOptions.hxx): VERSUS CABINETS. One wide upright cabinet per match, the tables in play in
// rows of four: marquee with the table's number, one wide glass showing both teams facing each other with the score
// between them, both names on the plate, a two-player control panel. The cabinet is the pair, so the pair colours and
// the lines between cabinets go. A glass wide enough for four faces in a line shows them in a line (each team
// [point][partner], the point outermost); a narrower one stands each team in a column, point over partner.
#include "ArcadeOptions.hxx"
#include "../../ui/Lineup.hxx"
#include "../../ui/Theme.hxx"
#include "../../common/Localization.hxx"
#include <algorithm>
#include <cmath>

namespace sf4e { namespace ui { namespace arcade_proto {
namespace {
constexpr float Gap = 12, Columns = 4;
// The least cabinet: its glass keeps two 40 px faces in a column (LeastFace).
constexpr float LeastUnit = 166;
// The middle of the glass: the score and the words under it.
constexpr float MiddleLeast = 50;

Cabinet LayOutVersus(v2::Box b, float s) {
    Cabinet k; const float h = b.H(), w = b.W();
    k.detail = h >= 230 * s; k.inset = (std::max)(3 * s, w * .03f);
    v2::Box body = b;
    k.marquee = v2::CutTop(body, (std::max)(16 * s, h * .1f));
    body = v2::Box{ImVec2(b.min.x + k.inset, body.min.y), ImVec2(b.max.x - k.inset, body.max.y)};
    k.lower = v2::CutBottom(body, k.detail ? h * .1f : (std::max)(4 * s, h * .04f));
    const v2::Box panel = v2::CutBottom(body, (std::max)(14 * s, h * (k.detail ? .12f : .1f)), 2 * s);
    k.panel = v2::Box{ImVec2(b.min.x, panel.min.y), ImVec2(b.max.x, panel.max.y)};
    k.plate = v2::Inset(v2::CutBottom(body, 20 * s, 3 * s), 3 * s, 0);
    v2::CutTop(body, (std::max)(3 * s, h * .02f));
    k.bezel = v2::Inset(body, 3 * s, 0);
    k.screen = v2::Inset(k.bezel, 4 * s, 4 * s);
    return k;
}

struct Arrangement { bool inLine; float face; };
Arrangement Arrange(const v2::Box& glass, float s) {
    const float pad = 3 * s, between = table_card::FaceBetween * s, middle = MiddleLeast * s;
    const float line = (std::min)((glass.W() - 2 * pad - 2 * between - middle - 4 * s) / 4, glass.H() - 2 * pad);
    const float column = (std::min)((glass.H() - 2 * pad - between) / 2, (glass.W() - 2 * pad - middle - 4 * s) / 2);
    return line >= column * .85f ? Arrangement{true, std::floor(line)} : Arrangement{false, std::floor(column)};
}

void DrawVersusCabinet(const OptionFrame& f, ImDrawList* d, const v2::Box& b, const Match& match, bool focused, bool hovered, float s) {
    const auto& c = v2::Colors();
    const ImU32 gold = v2::TierColor(v2::Tier::Gold).stripe;
    const bool crowned = match.side[0].crowned || match.side[1].crowned, seated = !match.Empty(), playing = match.Playing();
    const ImU32 tone = MatchTone(match);
    // The accent outline is the focus's alone: a game under way lights the marquee and the score, the body glows warm.
    v2::Glow(d, b.min, b.max, playing ? Mix(c.accent, c.text, .45f) : c.text, (playing ? .2f : seated ? .12f : .05f) + (hovered || focused ? .1f : 0), 6 * s, 2 * s);
    const Cabinet k = LayOutVersus(b, s);
    const ImU32 marquee = crowned ? gold : playing ? c.accent : seated ? c.hover : c.button;
    const ImU32 edge = crowned ? gold : playing ? Mix(c.accent, c.text, .45f) : seated ? v2::color::Alpha(c.text, .35f) : c.border;
    DrawCabinet(d, b, k, s, marquee, tone, seated ? 1.f : .45f, edge, seated, playing ? v2::color::Alpha(c.accent, .25f) : 0, -1, 2);
    // The marquee: the table's number, each player's streak at their own end, what the table is doing between.
    const float mh = k.marquee.H(), ms = (std::min)(18 * s, mh * .6f), my = k.marquee.min.y + (mh - ms) * .5f;
    const ImU32 ink = playing || crowned ? c.ink : seated ? c.text : c.muted;
    float left = k.marquee.min.x + 6 * s + v2::Text(d, ImVec2(k.marquee.min.x + 6 * s, my), 40 * s, std::to_string(match.table + 1), ms, ink, HeadingFont()) + 6 * s;
    left += StreakMark(d, ImVec2(left, my), ms, match.side[0], ink, false, !crowned);
    const float right = k.marquee.max.x - 6 * s - StreakMark(d, ImVec2(k.marquee.max.x - 6 * s, my), ms, match.side[1], ink, true, !crowned);
    const std::string words = v2::Capitals(match.Empty() ? std::string(loc::T("room.phase.open")) : MatchWords(match));
    const float wsz = ms * .82f;
    v2::Text(d, ImVec2(left + 4 * s, k.marquee.min.y + (mh - wsz) * .5f), (std::max)(0.f, right - left - 8 * s), words, wsz, ink, nullptr, true);
    // The glass: both teams and the score between them.
    const v2::Box& g = k.screen;
    const Arrangement a = Arrange(g, s);
    const float pad = 3 * s, face = a.face;
    LastFit().face = LastFit().face > 0 ? (std::min)(LastFit().face, face / s) : face / s;
    const float teamW = a.inLine ? table_card::FacesWidth(face, 2, s) : face, teamH = a.inLine ? face : table_card::FacesWidth(face, 2, s);
    const float top = std::floor((g.min.y + g.max.y - teamH) * .5f);
    const v2::Box teams[2] = {{ImVec2(g.min.x + pad, top), ImVec2(g.min.x + pad + teamW, top + teamH)},
                              {ImVec2(g.max.x - pad - teamW, top), ImVec2(g.max.x - pad, top + teamH)}};
    const v2::Box middle{ImVec2(teams[0].max.x + 2 * s, g.min.y), ImVec2(teams[1].min.x - 2 * s, g.max.y)};
    for (int k2 = 0; k2 < 2; ++k2) {
        const Side& side = match.side[k2];
        if (!side.m) continue;
        DrawTeam(d, teams[k2], side.look, f.art, tone, s, k2 ? Facing::Left : Facing::Right, !a.inLine);
        if (side.ready && !playing) ReadyBand(d, teams[k2], s, k2 ? Facing::Left : Facing::Right, !a.inLine);
    }
    if (match.Empty()) MiddleWords(d, g, "", 0, loc::T("room.cabinet_free"), c.muted, s);
    else if (!match.Paired()) {
        // The open side of a player waiting alone: whoever sits down next plays them.
        const bool openRight = !match.side[1].m;
        const v2::Box open = openRight ? v2::Box{middle.min, ImVec2(g.max.x - pad, g.max.y)} : v2::Box{ImVec2(g.min.x + pad, g.min.y), middle.max};
        MiddleWords(d, v2::Inset(open, 2 * s, 0), "", 0, loc::T("room.cabinet_free"), c.muted, s);
    } else MiddleWords(d, middle, ScoreOrVersus(match), playing ? c.accent : c.text, "", 0, s);
    // The plate: each player's tag on their own side.
    const v2::Box& plate = k.plate;
    const float half = plate.W() * .5f;
    d->AddLine(ImVec2(plate.min.x + half, plate.min.y + 4 * s), ImVec2(plate.min.x + half, plate.max.y - 4 * s), c.border, s);
    for (int k2 = 0; k2 < 2; ++k2) {
        const v2::Box part = k2 ? v2::Box{ImVec2(plate.min.x + half, plate.min.y), plate.max} : v2::Box{plate.min, ImVec2(plate.min.x + half, plate.max.y)};
        if (match.side[k2].m) PlateTag(d, f.v, part, match.side[k2], k2 == 1, s);
    }
    if (focused) v2::Focus(d, ImVec2(b.min.x - 4 * s, b.min.y - 4 * s), ImVec2(b.max.x + 4 * s, b.max.y + 4 * s), false);
}

struct Grid { int columns, rows; float w, h, need; };
Grid Lay(std::size_t matches, float width, float height, float s) {
    Grid g{};
    g.columns = static_cast<int>((std::min)(static_cast<float>(matches), Columns));
    g.rows = static_cast<int>((matches + g.columns - 1) / g.columns);
    g.w = (width - (g.columns - 1) * Gap * s) / g.columns;
    g.h = (std::min)((height - (g.rows - 1) * Gap * s) / g.rows, g.w * 1.25f);
    g.h = (std::max)(g.h, LeastUnit * s);
    g.need = g.rows * g.h + (g.rows - 1) * Gap * s;
    return g;
}
}

float VersusLeast(const ShellView& v, float) {
    const float s = Scale();
    const int rows = (static_cast<int>(room::TablesInPlay(v.room)) + 3) / 4;
    return 12 * s + rows * LeastUnit * s + (rows - 1) * Gap * s;
}

void DrawVersus(const OptionFrame& f) {
    const float s = Scale(); auto* d = ImGui::GetWindowDrawList();
    v2::Box area = f.area;
    const auto matches = Matches(f.v, f.type);
    const int rows = (static_cast<int>(matches.size()) + 3) / 4;
    DrawTopSlot(f, area, 12 * s + rows * LeastUnit * s + (rows - 1) * Gap * s);
    v2::Box board = v2::Inset(area, 6 * s, 6 * s);
    const Grid grid = Lay(matches.size(), board.W(), board.H(), s);
    FloorScroll scroll;
    board = scroll.Begin(board, grid.need, "Versus cabinets");
    if (scroll.on) { d = ImGui::GetWindowDrawList(); }
    LastFit().scrolls = scroll.on; LastFit().width = board.W(); LastFit().height = board.H();
    const float top = board.min.y + (std::max)(0.f, (board.H() - grid.need) * .5f);
    const float across = grid.columns * grid.w + (grid.columns - 1) * Gap * s, left = board.min.x + (board.W() - across) * .5f;
    const int focusTable = FocusedTable(f.v, f.nav.Focus());
    for (std::size_t i = 0; i < matches.size(); ++i) {
        const int col = static_cast<int>(i) % grid.columns, row = static_cast<int>(i) / grid.columns;
        const ImVec2 at(std::floor(left + col * (grid.w + Gap * s)), std::floor(top + row * (grid.h + Gap * s)));
        const v2::Box b{at, ImVec2(std::floor(at.x + grid.w), std::floor(at.y + grid.h))};
        const bool hovered = PressBox(f, MatchRow(f, matches[i]), b);
        DrawVersusCabinet(f, d, b, matches[i], matches[i].table == focusTable, hovered, s);
    }
    scroll.End(board);
}

} } }
