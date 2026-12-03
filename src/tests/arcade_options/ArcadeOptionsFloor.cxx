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
constexpr float Gap = 8, Aisle = 14, Marquee = 14, Plate = 18, Panel = 13;
// A cabinet's frame round its glass: the marquee, the plate, the panel and their gaps, the bezel, the kick.
constexpr float FrameHeight = Marquee + Plate + 2 + Panel + 2 + 3 + 3 + 6;
// A cabinet's glass's sides round the faces: the body's inset, the bezel, the glass.
float FrameWidth(float w, float s) { return 2 * (std::max)(2 * s, w * .03f) + 4 * s + 6 * s + 4 * s; }

struct Floor { int perRow, rows; float w, h, face, need; };
// The arrangement whose faces are largest, more to a row on a tie: eight, six or four to a row.
Floor Lay(float width, float height, float s) {
    Floor best{};
    for (const int per : {8, 6, 4}) {
        Floor f{per, (16 + per - 1) / per, 0, 0, 0, 0};
        f.w = (width - (per - 1) * Gap * s) / per;
        const float rowH = (height - (f.rows - 1) * Aisle * s) / f.rows;
        const float byWidth = (f.w - FrameWidth(f.w, s) - table_card::FaceBetween * s) / 2;
        const float byHeight = rowH - FrameHeight * s;
        f.face = std::floor((std::min)(byWidth, byHeight));
        // A cabinet no taller than its faces need, so a row stands as a row of uprights, not of posts.
        f.h = (std::min)(rowH, f.face + FrameHeight * s + 30 * s);
        if (f.face < LeastFace * s) { f.face = LeastFace * s; f.h = f.face + FrameHeight * s; f.w = (std::max)(f.w, 2 * f.face + table_card::FaceBetween * s + FrameWidth(f.w, s)); }
        f.need = f.rows * f.h + (f.rows - 1) * Aisle * s;
        if (f.face > best.face + .5f || best.perRow == 0) best = f;
    }
    return best;
}
}

float FloorLeast(const ShellView& v, float) {
    const float s = Scale();
    const float banner = room::RulesOf(v.room).winnerStays ? (TopSlotBand + 8) * s : 0;
    // Three rows of six at the least face.
    return banner + 12 * s + 3 * (LeastFace + FrameHeight) * s + 2 * Aisle * s;
}

void DrawFloor(const OptionFrame& f) {
    const float s = Scale(); const auto& c = v2::Colors(); auto* d = ImGui::GetWindowDrawList();
    const ImU32 pending = ImGui::ColorConvertFloat4ToU32(ToneColor(Tone::Pending)), gold = v2::TierColor(v2::Tier::Gold).stripe;
    v2::Box area = f.area;
    DrawTopSlot(f, area);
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
        const Cabinet k = LayOutSlim(b, s, Marquee, Plate, Panel);
        const ImU32 edge = crowned ? gold : paired ? pair : waiting ? v2::color::Alpha(pending, .55f) : c.border;
        const ImU32 glass = paired && !t->deciding ? pair : seated ? pending : c.muted;
        DrawCabinet(d, b, k, s, crowned ? gold : paired ? pair : waiting ? c.hover : c.button, glass, !seated ? .45f : 1.f, edge, seated, paired ? v2::color::Alpha(pair, .25f) : 0, -1);
        // The marquee: the number; in King of the hill the streak by its crown.
        const float mh = k.marquee.H(), ms = (std::min)(13 * s, mh * .8f);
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
            tone = pair;
        }
        if (m) {
            const float face = (std::min)(std::floor((g.W() - 4 * s - table_card::FaceBetween * s) / 2), std::floor(g.H() - 4 * s));
            const float tw = table_card::FacesWidth(face, 2, s);
            const v2::Box faces{ImVec2(std::floor((g.min.x + g.max.x - tw) * .5f), g.min.y + 2 * s), ImVec2(std::floor((g.min.x + g.max.x - tw) * .5f) + tw, g.min.y + 2 * s + face)};
            DrawTeam(d, faces, look, f.art, glass, s, SeatFacing(paired, side));
            if (t && t->ready[side] && t->phase == room::TablePhase::Waiting) ReadyBand(d, faces, s);
            LastFit().face = (std::min)(LastFit().face, face / s);
            // The screen's words over a shade at its foot.
            const float ws = (std::min)(12 * s, g.H() * .22f);
            const float lines = second.empty() ? ws : 2 * ws + 1 * s;
            const v2::Box shade{ImVec2(g.min.x, g.max.y - lines - 5 * s), g.max};
            d->AddRectFilledMultiColor(ImVec2(shade.min.x, shade.min.y - 6 * s), shade.max, v2::color::Alpha(c.ink, 0), v2::color::Alpha(c.ink, 0), v2::color::Alpha(c.ink, .88f), v2::color::Alpha(c.ink, .88f));
            v2::Text(d, ImVec2(g.min.x + 2 * s, shade.min.y + 2 * s), g.W() - 4 * s, first, ws, tone, HeadingFont(), true, !paired);
            if (!second.empty()) v2::Text(d, ImVec2(g.min.x + 2 * s, shade.min.y + 3 * s + ws), g.W() - 4 * s, second, ws, pair, HeadingFont(), true);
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
