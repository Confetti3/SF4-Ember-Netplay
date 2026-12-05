// The units floor's drawing (ArcadeUnits.hxx, docs/design/ARCADE_TEAMS.md): each match a head-to-head unit seen from
// the front, two across and down each column in table order. A marquee across its top holds the table's number,
// each player's name over their own team and what the table is doing between them; one glass reads point, partner,
// the score or VS, partner, point, each player's point at their outer end and the right side mirrored, as the
// Classic card's seats; a thin control panel and kick under it. King of the hill puts its top slot over them where
// the units keep their least faces under it, else the gold unit carries the crown alone. The room's line under them.
#include "ArcadeUnits.hxx"
#include "ArcadeParts.hxx"
#include "GameMenu.hxx"
#include "LatencyMark.hxx"
#include "RoomPanelBoard.hxx"
#include "RoomPoints.hxx"
#include "Theme.hxx"
#include "../common/Localization.hxx"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <optional>

namespace sf4e { namespace ui { namespace arcade_units {
namespace {
namespace card = table_card;
// The measures, in logical pixels. The least face: a Members row's portrait is 38, the smallest pick picture the
// product shows, and at 40 the 128 px portrait keeps its eyes and outline. Under it the units scroll.
constexpr float LeastFace = 40;
// Round the units the focus ring's room, as round the table cards; between them the cards' own gap.
constexpr float Margin = 6, Gap = card::Between;
// A unit round its glass: the bezel's sides, the glass in the bezel, the faces' room in the glass, the score
// between the teams.
constexpr float BezelSide = 6, GlassEdge = 1.5f, FacePad = 2, Middle = 64;
// What a unit's height holds besides its face: the marquee (16, or a fifth of the face), the panel (10, or a tenth),
// and fixed: 2 under the marquee, 1 over the panel, the 2 px kick, the glass's edges and the faces' pad.
constexpr float LeastMarquee = 16, LeastPanel = 10, Fixed = 2 + 1 + 2 + 2 * GlassEdge + 2 * FacePad;
float MarqueeOf(float face, float s) { return (std::max)(LeastMarquee * s, .2f * face); }
float PanelOf(float face, float s) { return (std::max)(LeastPanel * s, .1f * face); }
float UnitHeight(float face, float s) { return face + MarqueeOf(face, s) + PanelOf(face, s) + Fixed * s; }
// The largest face a unit `height` tall holds: UnitHeight is the greatest of four lines (the marquee and panel each
// at their least or their share), so its inverse is the least of theirs.
float FaceForHeight(float height, float s) {
    return (std::min)({height - (LeastMarquee + LeastPanel + Fixed) * s, (height - (LeastPanel + Fixed) * s) / 1.2f,
                       (height - (LeastMarquee + Fixed) * s) / 1.1f, (height - Fixed * s) / 1.3f});
}
// The largest face a unit `width` wide holds: two teams of two, each FaceBetween apart, the score, the pad, the glass.
float FaceForWidth(float width, float s) {
    return (width - (2 * card::FaceBetween + Middle + 2 * FacePad + 2 * GlassEdge + 2 * BezelSide) * s) / 4;
}
constexpr float LeastUnitWidth = 4 * LeastFace + 2 * card::FaceBetween + Middle + 2 * FacePad + 2 * GlassEdge + 2 * BezelSide;
// The line's strip under the units, King of the hill's top slot banner over them.
constexpr float LineHeight = 30, TopSlotBand = 52, TopSlotGap = 8;
// The line's strip and the gap over it, when the floor has the line.
float LineStrip(bool line, float s) { return line ? (LineHeight + Gap) * s : 0; }

// The units in a board `width` by `height`: two across where two keep their least width, as many rows as the tables
// need, each unit as tall as its face, the face as large as the width and the height allow, never under LeastFace
// (then the units scroll).
struct Grid {
    int columns = 1, rows = 1;
    float width = 0, face = 0, unit = 0, height = 0;
    bool scrolls = false;
};
Grid LayOutGrid(std::size_t units, float width, float height, float s) {
    Grid g;
    g.columns = units > 1 && (width - Gap * s) / 2 >= LeastUnitWidth * s ? 2 : 1;
    g.rows = static_cast<int>((units + g.columns - 1) / g.columns);
    g.width = std::floor((width - (g.columns - 1) * Gap * s) / g.columns);
    const float tall = (height - (g.rows - 1) * Gap * s) / g.rows;
    g.face = std::floor((std::min)(FaceForWidth(g.width, s), FaceForHeight(tall, s)));
    g.scrolls = g.face < LeastFace * s;
    g.face = (std::max)(g.face, LeastFace * s);
    g.unit = std::floor(UnitHeight(g.face, s));
    g.height = g.rows * g.unit + (g.rows - 1) * Gap * s;
    return g;
}
// The floor's parts in `area`: the top slot banner where King of the hill has room for it, the units, and the line's
// strip under them. The one rule for the banner: it stands only where the units under it keep LeastFace without
// scrolling; else the top slot is the gold unit's alone (its crown and streak on the marquee).
struct Floor {
    std::optional<v2::Box> banner;
    v2::Box units;
    Grid grid;
};
Floor LayOutFloor(const v2::Box& area, std::size_t units, bool king, bool line, float s) {
    Floor f;
    const float strip = LineStrip(line, s);
    const v2::Box board = v2::Inset(area, Margin * s, Margin * s);
    const float bannerHeight = (TopSlotBand + TopSlotGap) * s;
    if (king && !LayOutGrid(units, board.W(), board.H() - strip - bannerHeight, s).scrolls) {
        f.banner = v2::Box{area.min, ImVec2(area.max.x, area.min.y + TopSlotBand * s)};
        f.units = v2::Box{ImVec2(board.min.x, board.min.y + bannerHeight), board.max};
    } else f.units = board;
    f.grid = LayOutGrid(units, f.units.W(), f.units.H() - strip, s);
    return f;
}

ImU32 Pending() { return ImGui::ColorConvertFloat4ToU32(ToneColor(Tone::Pending)); }
// The tone a unit lights its glass in: the accent while a game is on, the text's while a pair waits, pending for one
// waiting alone or a pair deciding, muted for nobody.
ImU32 ToneOf(const Unit& u) {
    const auto& c = v2::Colors();
    if (u.Empty()) return c.muted;
    if (!u.Paired() || u.t->deciding) return Pending();
    return u.InGame() ? c.accent : c.text;
}
// What the marquee says between the names: a table card's banner (a held start, the Ready timeout, a Training call),
// else the table's state, as short as a marquee holds.
std::string WordsOf(const ShellView& v, const Unit& u) {
    if (u.Empty()) return loc::T("room.phase.open");
    if (const auto banner = room_controls::DescribeTableBanner(v, *u.t); !banner.text.empty()) return banner.text;
    if (!u.Paired()) return loc::T("room.arcade_waiting");
    if (u.t->deciding) return loc::T("room.rematch_ask");
    if (u.t->phase == room::TablePhase::Waiting) return loc::T("room.arcade_waiting");
    return room_controls::PhaseName(*u.t);
}
// The score between a pair's teams, or VS before their set's first game.
std::string ScoreOf(const Unit& u) {
    if (!u.InGame() && !u.t->score[0] && !u.t->score[1]) return v2::Capitals(loc::T("match.versus_short"));
    return SetScoreText(u.t->score);
}

// A side's name tag on the marquee: XS, their flag where the unit is wide enough, this PC's own player marked as a
// table card marks them (" / YOU").
struct NameTag { v2::TagView tag; std::string name, you; float width; };
NameTag NameTagOf(const ShellView& v, const Side& side, bool flag) {
    NameTag n; n.tag.marks = {flag ? side.member->country : CountryCode(), {}};
    n.name = side.member->name; n.you = side.member->id == v.room.localMember ? loc::T("room.suffix_you") : "";
    n.tag.name = n.name + n.you; n.width = v2::TagWidth(n.tag, v2::TagSize::XS);
    return n;
}
// The tag in `band`, at its right end where `right`; a name longer than the band is cut with "..." before the YOU
// mark, which stays.
void DrawName(ImDrawList* d, const v2::Box& band, NameTag n, bool right, float s) {
    const float size = ImGui::GetFontSize() * .85f;
    if (n.width > band.W()) {
        n.tag.name = n.you;
        n.tag.name = v2::Fit(n.name, (std::max)(0.f, band.W() - v2::TagWidth(n.tag, v2::TagSize::XS)), size, ImGui::GetFont(), false) + n.you;
        n.width = (std::min)(band.W(), v2::TagWidth(n.tag, v2::TagSize::XS));
    }
    v2::Tag(d, ImVec2(right ? band.max.x - n.width : band.min.x, band.min.y + (band.H() - size) * .5f - 1.5f * s), n.width, n.tag, v2::TagSize::XS);
}
// A side's streak in King of the hill: a crown (gold on the top slot) and the count, at `x` (its right end where
// `right`). Its width; none without a streak.
float DrawStreak(ImDrawList* d, float x, float y, float size, const Side& side, bool right) {
    if (side.streak <= 0) return 0;
    const ImU32 tone = side.crowned ? v2::TierColor(v2::Tier::Gold).stripe : v2::Colors().muted;
    const std::string count = std::to_string(side.streak);
    const float cw = HeadingFont()->CalcTextSizeA(size, FLT_MAX, 0, count.c_str()).x, w = size + 2 + cw;
    const float at = right ? x - w : x;
    v2::Icon(d, v2::IconCount - 1, ImVec2(at, y), size, tone);
    v2::Text(d, ImVec2(at + size + 2, y), cw + 2, count, size, tone, HeadingFont());
    return w;
}
// The marquee: the number, each player's streak and name at their own end, the words centred between them over the
// score. The names come first: the words take what the names leave, whole or not at all (the glass says the state
// too), except a table card's banner (a held start, the Ready timeout), cut where it must, in the pending tone.
void DrawMarquee(ImDrawList* d, const ShellView& v, const v2::Box& m, const Unit& u, ImU32 lamp, float s) {
    const auto& c = v2::Colors();
    const bool lit = lamp != c.border;
    d->AddRectFilled(m.min, m.max, Mix(c.frame, lamp, lit ? .26f : .2f));
    d->AddRectFilled(m.min, ImVec2(m.max.x, m.min.y + 2 * s), lamp);
    d->AddRectFilled(ImVec2(m.min.x, m.max.y - 1 * s), m.max, c.ink);
    const v2::Box band{ImVec2(m.min.x + 6 * s, m.min.y + 2 * s), ImVec2(m.max.x - 6 * s, m.max.y - 1 * s)};
    const float size = std::floor((std::max)(11 * s, (std::min)(15 * s, band.H() * .78f))), y = band.min.y + (band.H() - size) * .5f;
    const bool crowned = u.side[0].crowned || u.side[1].crowned, inGame = u.InGame();
    const ImU32 gold = v2::TierColor(v2::Tier::Gold).stripe;
    float left = band.min.x + v2::Text(d, ImVec2(band.min.x, y), 30 * s, std::to_string(u.table + 1), size, crowned ? gold : inGame ? c.accentLight : c.text, HeadingFont()) + 8 * s;
    float right = band.max.x;
    const bool flags = m.W() >= 300 * s;
    std::optional<NameTag> names[2];
    for (int k = 0; k < 2; ++k) {
        const Side& side = u.side[k];
        if (!side.member) continue;
        const float streak = DrawStreak(d, k ? right : left, y, size, side, k == 1);
        if (k) right -= streak + (streak > 0 ? 4 * s : 0); else left += streak + (streak > 0 ? 4 * s : 0);
        names[k] = NameTagOf(v, side, flags);
    }
    // The words' half-width: as wide as they are, up to what the wider-reaching name leaves of either half.
    const float centre = (m.min.x + m.max.x) * .5f, wordsSize = size * .85f;
    const std::string words = v2::Capitals(WordsOf(v, u));
    const float leftEnd = left + (names[0] ? names[0]->width : 0), rightStart = right - (names[1] ? names[1]->width : 0);
    const bool banner = !room_controls::DescribeTableBanner(v, *u.t).text.empty();
    const float natural = HeadingFont()->CalcTextSizeA(wordsSize, FLT_MAX, 0, words.c_str()).x * .5f, room = (std::min)(centre - leftEnd, rightStart - centre) - 8 * s;
    const float half = natural <= room ? natural : banner && room >= 12 * s ? room : 0;
    if (half > 0) v2::Text(d, ImVec2(centre - half, y + (size - wordsSize) * .5f), 2 * half, words, wordsSize, banner ? Pending() : inGame ? c.accentLight : c.muted, HeadingFont(), true, false);
    const float gap = half > 0 ? 8 * s : 4 * s;
    if (names[0]) DrawName(d, v2::Box{ImVec2(left, band.min.y), ImVec2(centre - half - gap, band.max.y)}, *names[0], false, s);
    if (names[1]) DrawName(d, v2::Box{ImVec2(centre + half + gap, band.min.y), ImVec2(right, band.max.y)}, *names[1], true, s);
}
// The control panel under the glass, each player's stick and six buttons at their own end, lit where they sit; the
// kick under it, warm while a game is on.
void DrawPanel(ImDrawList* d, const v2::Box& b, const v2::Box& ledge, const Unit& u, float s) {
    const auto& c = v2::Colors();
    d->AddRectFilled(ImVec2(b.min.x + BezelSide * s, b.max.y - 2 * s), ImVec2(b.max.x - BezelSide * s, b.max.y), u.InGame() ? Mix(c.ink, c.accent, .3f) : c.ink);
    d->AddRectFilled(ledge.min, ledge.max, c.button, 2 * s);
    d->AddLine(ledge.min, ImVec2(ledge.max.x, ledge.min.y), v2::color::Alpha(c.text, .12f), s);
    const float cy = (ledge.min.y + ledge.max.y) * .5f, ball = (std::max)(3.2f * s, ledge.H() * .32f), button = (std::max)(1.9f * s, ledge.H() * .19f);
    for (int k = 0; k < 2; ++k) {
        const bool right = k == 1, sat = u.side[k].member != nullptr;
        const float stick = right ? ledge.max.x - b.W() * .12f : ledge.min.x + b.W() * .12f;
        d->AddCircleFilled(ImVec2(stick, cy), ball, sat ? c.live : v2::color::Alpha(c.live, .35f));
        const ImU32 cap = sat ? v2::color::Alpha(c.text, .85f) : v2::color::Alpha(c.muted, .55f);
        for (int row = 0; row < 2; ++row) for (int j = 0; j < 3; ++j) {
            const float off = ball * 3 + j * button * 2.9f + row * button * .8f;
            d->AddCircleFilled(ImVec2(right ? stick - off : stick + off, cy + (row ? 1.25f : -1.25f) * button), button, cap);
        }
    }
    const float mid = (b.min.x + b.max.x) * .5f;
    d->AddLine(ImVec2(mid, ledge.min.y + 3 * s), ImVec2(mid, ledge.max.y - 3 * s), c.border, s);
}
// A band of `text` across the foot of a face's `glass`: RANDOM on a rolled point, READY on the partner of a side
// that is ready (the point keeps its own marks).
void FootBand(ImDrawList* d, const v2::Box& glass, const std::string& text, ImU32 ground, ImU32 ink, float s) {
    const float band = (std::max)(11 * s, (std::min)(15 * s, glass.H() * .24f));
    const v2::Box foot{ImVec2(glass.min.x, glass.max.y - band), glass.max};
    d->AddRectFilled(foot.min, foot.max, ground, 2 * s);
    // At the size that fits the face's width, down to 7 px (a long word in some languages); past that it is cut.
    const std::string word = v2::Capitals(text);
    const float size = band * .74f, wide = HeadingFont()->CalcTextSizeA(size, FLT_MAX, 0, word.c_str()).x, room = foot.W() - 2 * s;
    const float fitted = wide > room ? (std::max)(7 * s, size * room / wide) : size;
    v2::Text(d, ImVec2(foot.min.x, foot.min.y + (band - fitted) * .5f - .5f * s), foot.W(), word, fitted, ink, HeadingFont(), true, false);
}
// A side's team in `faces` (FacesWidth of two faces wide, a face tall), facing `facing`: the two equal faces on
// screens of their own (DrawSeatScreen), the point outermost. A player who has shared no pick shows two bare screens
// with "?" on the point's; their points on the point's glass, as a cabinet shows them.
void DrawTeam(ImDrawList* d, const ShellView& v, const v2::Box& faces, const Side& side, bool inGame, ImU32 tone, FighterArt art, Facing facing, float s) {
    const auto& c = v2::Colors();
    const ember::Lineup bare{{{-1, 0, 0}, {-1, 0, 0}}, 2};
    const bool picked = side.look.picked && side.look.lineup.size > 1;
    const v2::Box point = DrawSeatScreen(d, faces, picked ? side.look.lineup : bare, art, tone, -1, s, facing).Lead();
    // The partner's glass, inset in its screen as the point's is.
    const float edge = point.min.y - faces.min.y;
    const v2::Box partner = v2::Inset(FaceSquare(faces, 1, 2, facing, s), edge, edge);
    if (!picked) {
        const float q = (std::min)(point.H() * .5f, 22 * s);
        v2::Text(d, ImVec2(point.min.x, (point.min.y + point.max.y - q) * .5f), point.W(), "?", q, v2::color::Alpha(c.muted, .8f), HeadingFont(), true, false);
    }
    if (side.look.random) FootBand(d, point, loc::T("selection.random"), v2::color::Alpha(c.ink, .82f), c.accentLight, s);
    if (side.ready && !inGame) FootBand(d, partner, loc::T("room.status.ready"), v2::color::Alpha(c.ready, .92f), c.ink, s);
    if (const auto points = PointsOf(v, *side.member, side.look.fighter)) {
        d->PushClipRect(point.min, point.max, true);
        v2::Level(d, ImVec2(point.min.x + 3 * s, point.min.y + 3 * s), (std::min)(10 * s, point.H() * .12f), points->points, "points.label");
        d->PopClipRect();
    }
}
// Words in the middle of `b`, as large as the glass allows (the score, VS, INSERT COIN).
void MiddleWords(ImDrawList* d, const v2::Box& b, const std::string& words, ImU32 tone, float s) {
    const float size = (std::min)(26 * s, (std::max)(15 * s, b.H() * .34f));
    const float w = HeadingFont()->CalcTextSizeA(size, FLT_MAX, 0, words.c_str()).x;
    const float fitted = w > b.W() - 2 * s ? std::floor(size * (b.W() - 2 * s) / w) : size;
    v2::Text(d, ImVec2(b.min.x, (b.min.y + b.max.y - fitted) * .5f), b.W(), words, fitted, tone, HeadingFont(), true, false);
}

// One unit in `b` with faces `face` big. `offered`: Sit down puts this PC's member here.
void DrawUnit(ImDrawList* d, const ShellView& v, const v2::Box& b, const Unit& u, float face, FighterArt art, bool offered, bool focused, bool hovered, float s) {
    const auto& c = v2::Colors();
    const ImU32 gold = v2::TierColor(v2::Tier::Gold).stripe, tone = ToneOf(u);
    const bool crowned = u.side[0].crowned || u.side[1].crowned, inGame = u.InGame();
    // The accent outline is the focus's alone: a game on lights the marquee's lamp, the score and the kick.
    v2::Glow(d, b.min, b.max, inGame ? Mix(c.accent, c.text, .45f) : c.text, (inGame ? .18f : u.Empty() ? .04f : .1f) + (hovered || focused ? .1f : 0), 6 * s, 2 * s);
    v2::Box body = b;
    const v2::Box marquee = v2::CutTop(body, std::floor(MarqueeOf(face, s)));
    // The body, darker at its ends, so it reads as a box rather than a card.
    const float mid = (b.min.x + b.max.x) * .5f;
    d->AddRectFilledMultiColor(ImVec2(b.min.x, body.min.y), ImVec2(mid, b.max.y), c.frame, c.panel, c.panel, c.frame);
    d->AddRectFilledMultiColor(ImVec2(mid, body.min.y), ImVec2(b.max.x, b.max.y), c.panel, c.frame, c.frame, c.panel);
    DrawMarquee(d, v, marquee, u, crowned ? gold : inGame ? c.accent : u.Empty() ? c.border : Mix(c.hover, c.text, .25f), s);
    v2::CutBottom(body, 2 * s);
    DrawPanel(d, b, v2::CutBottom(body, std::floor(PanelOf(face, s)), 1 * s), u, s);
    v2::CutTop(body, 2 * s);
    const v2::Box bezel = v2::Inset(body, BezelSide * s, 0), glass = v2::Inset(bezel, GlassEdge * s, GlassEdge * s);
    DrawGlass(d, bezel, glass, tone, u.Empty() ? .45f : 1.f, -1, s);
    const float teamWidth = card::FacesWidth(face, 2, s), top = std::floor((glass.min.y + glass.max.y - face) * .5f), pad = FacePad * s;
    const v2::Box teams[2] = {{ImVec2(glass.min.x + pad, top), ImVec2(glass.min.x + pad + teamWidth, top + face)},
                              {ImVec2(glass.max.x - pad - teamWidth, top), ImVec2(glass.max.x - pad, top + face)}};
    for (int k = 0; k < 2; ++k)
        if (u.side[k].member) DrawTeam(d, v, teams[k], u.side[k], inGame, tone, art, k ? Facing::Left : Facing::Right, s);
    // Between the teams the score; over an open side INSERT COIN, lit where Sit down puts this PC's member.
    const std::string coin = loc::T("room.cabinet_free");
    const ImU32 coinTone = offered ? c.text : c.muted;
    if (u.Paired()) MiddleWords(d, v2::Box{ImVec2(teams[0].max.x, glass.min.y), ImVec2(teams[1].min.x, glass.max.y)}, ScoreOf(u), inGame ? c.accent : c.text, s);
    else if (u.Empty()) MiddleWords(d, glass, coin, coinTone, s);
    else if (u.side[0].member) MiddleWords(d, v2::Box{ImVec2(teams[0].max.x + pad, glass.min.y), ImVec2(glass.max.x - pad, glass.max.y)}, coin, coinTone, s);
    else MiddleWords(d, v2::Box{ImVec2(glass.min.x + pad, glass.min.y), ImVec2(teams[1].min.x - pad, glass.max.y)}, coin, coinTone, s);
    if (focused) v2::Focus(d, ImVec2(b.min.x - 4 * s, b.min.y - 4 * s), ImVec2(b.max.x + 4 * s, b.max.y + 4 * s), false);
}

// King of the hill's top slot over the units: the crown, the holder's team, their tag with the team named, and the
// streak; or that nobody holds it yet.
void DrawTopSlot(ImDrawList* d, const ShellView& v, const v2::Box& banner, FighterArt art, float s) {
    const auto& c = v2::Colors();
    const ImU32 gold = v2::TierColor(v2::Tier::Gold).stripe;
    v2::CardGround(d, banner, false, false, true);
    v2::Icon(d, v2::IconCount - 1, ImVec2(banner.min.x + 14 * s, banner.min.y + (banner.H() - 26 * s) * .5f), 26 * s, gold);
    float x = banner.min.x + 52 * s;
    x += v2::SectionHeading(d, ImVec2(x, banner.min.y + (banner.H() - 15 * s) * .5f - 1 * s), loc::T("room.top_slot"), gold) + 14 * s;
    const int top = v.room.topSlot;
    const auto* holder = top >= 0 ? room::FindMember(v.room, v.room.cabinets[top]) : nullptr;
    if (!holder) {
        v2::Text(d, ImVec2(x, banner.min.y + (banner.H() - 15 * s) * .5f), banner.max.x - 14 * s - x, loc::T("room.top_slot_none"), 15 * s, c.muted);
        return;
    }
    const SeatLook look = FaceOf(v, *holder, FacePlace::Seat);
    const float face = banner.H() - 10 * s;
    const v2::Box faces{ImVec2(x, banner.min.y + 5 * s), ImVec2(x + card::FacesWidth(face, 2, s), banner.max.y - 5 * s)};
    const ember::Lineup bare{{{-1, 0, 0}, {-1, 0, 0}}, 2};
    DrawSeatScreen(d, faces, look.picked && look.lineup.size > 1 ? look.lineup : bare, art, gold, -1, s, Facing::Right);
    x = faces.max.x + 12 * s;
    const std::string streak = loc::Tf("room.streak", v.room.streaks[top]);
    const float sw = v2::ChipWidth(streak);
    auto g = MemberTag(v, *holder); g.status = SeatCaption(look);
    if (holder->id == v.room.localMember) g.name += loc::T("room.suffix_you");
    v2::Tag(d, ImVec2(x, banner.min.y + (banner.H() - 36 * s) * .5f), (std::max)(0.f, banner.max.x - 26 * s - sw - x), g, v2::TagSize::S);
    v2::Chip(d, ImVec2(banner.max.x - 14 * s - sw, banner.min.y + (banner.H() - 22 * s) * .5f), streak, gold);
}
// The line's strip: who waits for a table, front first, or INSERT COIN where sitting down puts this PC's member in it.
void DrawLine(ImDrawList* d, const MenuEntry& e, const v2::Box& b, bool focused, bool hovered, float s) {
    const auto& c = v2::Colors();
    v2::RowGround(d, b, focused, hovered);
    const float x = b.min.x + 12 * s + v2::SectionHeading(d, ImVec2(b.min.x + 12 * s, b.min.y + (b.H() - 15 * s) * .5f), v2::Capitals(e.label), c.muted) + 16 * s;
    const std::string waiting = e.value.empty() ? v2::Capitals(loc::T("room.cabinet_free")) : e.value;
    v2::Text(d, ImVec2(x, b.min.y + (b.H() - 14 * s) * .5f), b.max.x - 12 * s - x, waiting, 14 * s, e.enabled && !e.info ? c.text : c.muted, e.value.empty() ? HeadingFont() : nullptr, false, false);
    if (focused) v2::Focus(d, b.min, b.max, false);
}
}

float UnitLayout::LeastHeight(const ShellView& v, const std::vector<MenuEntry>& rows, float width) const {
    const float s = Scale();
    const bool line = std::any_of(rows.begin(), rows.end(), [](const MenuEntry& e) { return e.id == LineRow; });
    // At least: no banner, every unit at LeastFace.
    const Grid g = LayOutGrid(room::TablesInPlay(v.room), width - 2 * Margin * s, 0, s);
    return 2 * Margin * s + g.height + LineStrip(line, s);
}

void UnitLayout::Draw(const RoomBoardFrame& f, ImVec2 size, bool scrolled) const {
    const ShellView& v = f.v; const float s = Scale();
    auto* d = ImGui::GetWindowDrawList();
    const auto focus = f.nav.Focus();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const v2::Box area{origin, ImVec2(origin.x + size.x, origin.y + size.y)};
    const auto units = UnitsOf(v);
    const auto rowOf = [&](const std::string& id) -> const MenuEntry* {
        const auto found = std::find_if(f.rows.begin(), f.rows.end(), [&](const MenuEntry& e) { return e.id == id; });
        return found == f.rows.end() ? nullptr : &*found;
    };
    const MenuEntry* line = rowOf(LineRow);
    const Floor floor = LayOutFloor(area, units.size(), room::RulesOf(v.room).winnerStays, line != nullptr, s);
    if (floor.banner) DrawTopSlot(d, v, *floor.banner, f.art, s);
    v2::Box board = floor.units;
    const bool scrolls = floor.grid.scrolls;
    // Under their least faces the units keep them and scroll, the line after them, beside the scroll's bar.
    const Grid laid = scrolls ? LayOutGrid(units.size(), board.W() - ImGui::GetStyle().ScrollbarSize, 0, s) : floor.grid;
    if (scrolls) {
        ImGui::SetCursorScreenPos(board.min);
        ImGui::BeginChild("Arcade units", ImVec2(board.W(), board.H()), 0, ImGuiWindowFlags_NoNavInputs);
        d = ImGui::GetWindowDrawList();
        const ImVec2 inner = ImGui::GetCursorScreenPos();
        board = v2::Box{inner, ImVec2(inner.x + board.W() - ImGui::GetStyle().ScrollbarSize, inner.y + laid.height + LineStrip(line != nullptr, s))};
    }
    // Where the focus arrived this frame, for the scroll that holds the floor with the room's actions after it.
    std::optional<float> arrivedAt;
    const auto press = [&](const MenuEntry& e, const v2::Box& b) {
        ReportMenuCard(e.id.c_str(), b.min, b.max);
        const bool hovered = PressEntry(f.nav, f.rows, e, b, f.action, scrolls && f.focusChanged).hovered;
        if (f.focusChanged && e.id == focus) arrivedAt = (b.min.y + b.max.y) * .5f;
        if (e.id == focus && f.nav.Choosing()) f.choices = {b, area};
        return hovered;
    };
    const Seating seating = SeatingOf(v.room);
    // Down each column in table order, as the Classic floor reads.
    for (std::size_t i = 0; i < units.size(); ++i) {
        const auto* e = rowOf(UnitRow(units[i].table));
        if (!e) continue;
        const int column = static_cast<int>(i) / laid.rows, row = static_cast<int>(i) % laid.rows;
        const ImVec2 at(board.min.x + column * (laid.width + Gap * s), board.min.y + row * (laid.unit + Gap * s));
        const v2::Box b{at, ImVec2(at.x + laid.width, at.y + laid.unit)};
        const bool hovered = press(*e, b);
        const bool offered = seating.kind == Seating::Kind::Table && seating.table == units[i].table && e->enabled;
        DrawUnit(d, v, b, units[i], laid.face, f.art, offered, e->id == focus, hovered, s);
    }
    if (line) {
        const float y = board.min.y + laid.height + Gap * s;
        const v2::Box b{ImVec2(board.min.x, y), ImVec2(board.max.x, y + LineHeight * s)};
        DrawLine(d, *line, b, line->id == focus, press(*line, b), s);
    }
    if (scrolls) { ImGui::SetCursorScreenPos(board.min); ImGui::Dummy(ImVec2(board.W(), board.H())); ImGui::EndChild(); }
    // The scroll holding the floor brings the row the focus arrived on into view.
    if (scrolled && arrivedAt) ImGui::SetScrollFromPosY(*arrivedAt - ImGui::GetWindowPos().y, .5f);
    ImGui::SetCursorScreenPos(origin); ImGui::Dummy(size);
}

} } }
