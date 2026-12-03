// PROTOTYPE, option B (ArcadeOptions.hxx): THE FLOOR, RE-PROPORTIONED. Today's model kept: sixteen one-player
// cabinets, a cabinet a player and a row, first come first paired, each pair in its own colour. The cabinets widen until
// their glass holds the player's team as two equal faces (LeastFace) side by side, so the floor stands in as many rows
// as that takes: two of eight on a wide board, three of six (the last row centred) on 1280x720's. The lines along the
// aisle cannot run between three rows without crossing cabinets, and the matchup strip has no room there: a pair is
// told by its colour and by "vs <name>" on both screens, and the focused cabinet lights its partner and steps the rest
// back, as a matchup chip does today. The matchups are reached from a cabinet's own Select (its table's options).
#include "ArcadeOptions.hxx"
#include "../../ui/Lineup.hxx"
#include "../../ui/RoomControls.hxx"
#include "../../ui/Theme.hxx"
#include "../../common/Localization.hxx"
#include <cfloat>
#include <algorithm>
#include <cmath>

namespace sf4e { namespace ui { namespace arcade_proto {
using namespace room_controls;
namespace {
constexpr float Gap = 8, Aisle = 10, Marquee = 12, Plate = 16, Panel = 10, Words = 13;
// The team's faces in a cabinet's glass, over the line of the screen's words.
float FaceIn(const v2::Box& glass, float s) {
    return std::floor((std::min)((glass.W() - 4 * s - table_card::FaceBetween * s) / 2, glass.H() - 4 * s - Words * s));
}
// A cabinet's frame: its marquee, plate and panel at their least on a small cabinet, growing with a tall one.
Cabinet LayOutFloor(const v2::Box& b, float s) {
    const float h = b.H() / s;
    return LayOutSlim(b, s, (std::max)(Marquee, std::floor(h * .08f)), (std::max)(Plate, std::floor(h * .1f)), (std::max)(Panel, std::floor(h * .07f)));
}
// A cabinet `w` wide and `h` tall's face.
float FaceAt(float w, float h, float s) { return FaceIn(LayOutFloor({ImVec2(0, 0), ImVec2(w, h)}, s).screen, s); }
// The height a cabinet `w` wide needs for faces of `face`.
float HeightFor(float w, float face, float s) {
    float h = face;
    while (FaceAt(w, h, s) < face && h < 2000 * s) h += 1;
    return h;
}

struct Floor { int perRow, rows; float w, h, face, need; };
// The most cabinets to a row (eight, six or four) whose faces are within 70 % of the largest any arrangement gives,
// so a wide board stays rows of uprights rather than a grid of screens; the cabinets as wide as the row allows and no
// taller than their faces need. A row whose cabinets cannot keep LeastFace across is not taken (four always is); one
// that cannot keep it down keeps it and the floor scrolls.
Floor Lay(float width, float height, float s) {
    Floor floors[3]{}; int count = 0; float largest = 0;
    for (const int per : {8, 6, 4}) {
        Floor f{per, (16 + per - 1) / per, 0, 0, 0, 0};
        f.w = std::floor((width - (per - 1) * Gap * s) / per);
        const float rowH = std::floor((height - (f.rows - 1) * Aisle * s) / f.rows);
        const float across = FaceAt(f.w, 4000 * s, s);
        if (across < LeastFace * s && per != 4) continue;
        f.face = (std::min)(across, FaceAt(f.w, rowH, s));
        if (f.face < LeastFace * s) f.face = (std::min)(across, LeastFace * s);
        // Upright: as tall as wide where the row has the room, else as tall as the faces need.
        f.h = (std::max)(HeightFor(f.w, f.face, s), (std::min)(rowH, f.w));
        f.need = f.rows * f.h + (f.rows - 1) * Aisle * s;
        floors[count++] = f; largest = (std::max)(largest, f.face);
    }
    for (int i = 0; i < count; ++i) if (floors[i].face >= largest * .65f) return floors[i];
    return floors[count - 1];
}
}

float FloorLeast(const ShellView& v, float) {
    const float s = Scale();
    const float banner = 0;
    (void)v;
    // Three rows of six at the least face.
    return banner + 12 * s + 3 * HeightFor(120 * s, LeastFace * s, s) + 2 * Aisle * s;
}

void DrawFloor(const OptionFrame& f) {
    const float s = Scale(); const auto& c = v2::Colors(); auto* d = ImGui::GetWindowDrawList();
    const ImU32 pending = ImGui::ColorConvertFloat4ToU32(ToneColor(Tone::Pending)), gold = v2::TierColor(v2::Tier::Gold).stripe;
    v2::Box area = f.area;
    const Floor whole = Lay(area.W() - 12 * s, area.H() - 12 * s, s);
    DrawTopSlot(f, area, whole.need + 12 * s);
    v2::Box board = v2::Inset(area, 6 * s, 6 * s);
    const Floor floor = Lay(board.W(), board.H(), s);
    FloorScroll scroll;
    board = scroll.Begin(board, floor.need, "Cabinet rows");
    if (scroll.on) d = ImGui::GetWindowDrawList();
    LastFit() = Fit{scroll.on, floor.face / s, board.W(), board.H()};
    const float top = board.min.y + (std::max)(0.f, (board.H() - floor.need) * .5f);
    // The focused cabinet's pair: lit, the rest stepped back.
    const auto focus = f.nav.Focus();
    const int lit = FocusedTable(f.v, focus);
    const bool king = room::RulesOf(f.type).winnerStays;
    for (int i = 0; i < static_cast<int>(room::CabinetCount); ++i) {
        const auto* e = RowOf(f, "cabinet-" + std::to_string(i));
        if (!e) continue;
        const int row = i / floor.perRow, col = i % floor.perRow;
        const int inRow = (std::min)(floor.perRow, 16 - row * floor.perRow);
        const float across = inRow * floor.w + (inRow - 1) * Gap * s;
        const float x = board.min.x + (board.W() - across) * .5f + col * (floor.w + Gap * s);
        const v2::Box b{ImVec2(std::floor(x), std::floor(top + row * (floor.h + Aisle * s))), ImVec2(std::floor(x + floor.w), std::floor(top + row * (floor.h + Aisle * s) + floor.h))};
        const bool hovered = PressBox(f, e, b), focused = e->id == focus;
        const auto* m = room::FindMember(f.v.room, f.v.room.cabinets[i]);
        const auto* t = m && m->table >= 0 ? &f.v.room.tables[m->table] : nullptr;
        const bool paired = t && t->p1 && t->p2, seated = m != nullptr, waiting = seated && !paired;
        const ImU32 pair = paired ? PairColor(t->id) : pending;
        const bool crowned = king && f.v.room.topSlot == i;
        const bool picked = lit >= 0 && paired && static_cast<int>(t->id) == lit;
        const int side = t && t->p2 == m->id ? 1 : 0;
        SeatLook look = m ? FaceOf(f.v, *m, FacePlace::Seat) : SeatLook{};
        if (m) look.random = m->id == f.v.room.localMember && f.v.selectedRandom;
        v2::Glow(d, b.min, b.max, paired ? pair : c.text, (picked ? .9f : paired ? .45f : waiting ? .3f : .08f) + (hovered ? .1f : 0), (picked ? 10 : 6) * s, 2 * s);
        const Cabinet k = LayOutFloor(b, s);
        const ImU32 edge = crowned ? gold : paired ? pair : waiting ? v2::color::Alpha(pending, .55f) : c.border;
        const ImU32 glass = paired && !t->deciding ? pair : seated ? pending : c.muted;
        DrawCabinet(d, b, k, s, crowned ? gold : paired ? pair : waiting ? c.hover : c.button, glass, !seated ? .45f : 1.f, edge, seated, paired ? v2::color::Alpha(pair, .25f) : 0, -1);
        // The marquee: the number; in King of the hill the streak by its crown.
        const float mh = k.marquee.H(), ms = (std::min)(16 * s, mh * .72f);
        const ImU32 ink = paired || crowned ? c.ink : waiting ? c.text : c.muted;
        v2::Text(d, ImVec2(k.marquee.min.x + 4 * s, k.marquee.min.y + (mh - ms) * .5f), k.marquee.W() * .45f, std::to_string(i + 1), ms, ink, HeadingFont());
        if (king && f.v.room.streaks[i]) {
            const std::string count = std::to_string(f.v.room.streaks[i]);
            const float cw = HeadingFont()->CalcTextSizeA(ms, FLT_MAX, 0, count.c_str()).x;
            v2::Text(d, ImVec2(k.marquee.max.x - 4 * s - cw, k.marquee.min.y + (mh - ms) * .5f), cw, count, ms, ink, HeadingFont());
            v2::Icon(d, v2::IconCount - 1, ImVec2(k.marquee.max.x - 7 * s - cw - ms, k.marquee.min.y + (mh - ms) * .5f), ms, ink);
        }
        // The glass: the team, the point at the player's outer side (a pair's second player mirrored), the screen's
        // words at its foot as today.
        const v2::Box& g = k.screen;
        std::string first = loc::T("room.cabinet_free"), second;
        ImU32 tone = c.muted;
        if (m && !paired) { first = loc::T("room.arcade_waiting"); tone = c.text; }
        else if (paired && t->deciding) { first = loc::T(ArcadeAnswerKey(*t, side)); tone = pending; }
        else if (paired) {
            const auto* other = room::FindMember(f.v.room, side ? t->p1 : t->p2);
            first = loc::Tf("room.arcade_versus", other ? other->name : std::string());
            second = SetScoreText(t->score);
            if (!t->score[0] && !t->score[1] && t->phase != room::TablePhase::Playing) second.clear();
            tone = pair;
        }
        if (m) {
            const float face = FaceIn(g, s);
            const float tw = table_card::FacesWidth(face, 2, s);
            const float fx = std::floor((g.min.x + g.max.x - tw) * .5f);
            const float fy = std::floor(g.min.y + (g.H() - face - Words * s) * .5f);
            const v2::Box faces{ImVec2(fx, fy), ImVec2(fx + tw, fy + face)};
            DrawTeam(d, faces, look, f.art, glass, s, SeatFacing(paired, side));
            if (t && t->ready[side] && t->phase != room::TablePhase::Playing) ReadyBand(d, faces, s, SeatFacing(paired, side));
            LastFit().face = (std::min)(LastFit().face, face / s);
            // The screen's words on a line of their own under the team: who they play and the score.
            const std::string line = second.empty() ? first : first + "  " + second;
            const float ws = (std::min)(12 * s, Words * s - 2 * s);
            v2::Text(d, ImVec2(g.min.x + 2 * s, faces.max.y + (Words * s - ws) * .5f), g.W() - 4 * s, line, ws, tone, HeadingFont(), true, !paired);
        } else {
            const float ws = (std::min)(13 * s, g.H() * .3f);
            v2::Text(d, ImVec2(g.min.x + 2 * s, (g.min.y + g.max.y - ws) * .5f), g.W() - 4 * s, first, ws, tone, HeadingFont(), true);
        }
        // The plate: the player's tag, its edge in the pair's colour.
        if (paired) d->AddRect(k.plate.min, k.plate.max, pair, 2 * s, 0, s);
        if (m) {
            Side who; who.m = m; who.cabinet = i;
            PlateTag(d, f.v, k.plate, who, false, s);
        }
        if (focused) v2::Focus(d, ImVec2(b.min.x - 4 * s, b.min.y - 4 * s), ImVec2(b.max.x + 4 * s, b.max.y + 4 * s), false);
        if (lit >= 0 && !picked) d->AddRectFilled(ImVec2(b.min.x - 2 * s, b.min.y - 2 * s), ImVec2(b.max.x + 2 * s, b.max.y + 2 * s), v2::color::Alpha(c.ink, .6f), 2 * s);
    }
    scroll.End(board);
}

} } }
