// PROTOTYPE (ArcadeOptions.hxx): what the Arcade options for team games share: the matches as the room has them, a
// team's two faces on a glass, the plate's tag, the top slot.
#include "ArcadeOptions.hxx"
#include "../../ui/GameMenu.hxx"
#include "../../ui/LatencyMark.hxx"
#include "../../ui/Lineup.hxx"
#include "../../ui/RoomControls.hxx"
#include "../../ui/RowId.hxx"
#include "../../ui/Theme.hxx"
#include "../../common/Localization.hxx"
#include "../../ui/MenuProbes.hxx"
#include <algorithm>
#include <cfloat>

namespace sf4e { namespace ui { namespace arcade_proto {
using namespace room_controls;
namespace {
Option chosen = Option::Base;
Fit fit;
ImU32 Pending() { return ImGui::ColorConvertFloat4ToU32(ToneColor(Tone::Pending)); }
}
Option Chosen() { return chosen; }
void Choose(Option option) { chosen = option; }
Fit& LastFit() { return fit; }

bool Match::Playing() const {
    return Paired() && (t->phase == room::TablePhase::Playing || t->phase == room::TablePhase::Ready || t->phase == room::TablePhase::Paused);
}

std::vector<Match> Matches(const ShellView& v, room::RoomType type) {
    std::vector<Match> out;
    const bool king = room::RulesOf(type).winnerStays;
    for (std::size_t i = 0; i < room::TablesInPlay(v.room) && i < v.room.tables.size(); ++i) {
        Match match; match.table = static_cast<int>(i); match.t = &v.room.tables[i];
        const room::MemberId ids[2] = {match.t->p1, match.t->p2};
        for (int k = 0; k < 2; ++k) {
            Side& side = match.side[k];
            side.m = ids[k] ? room::FindMember(v.room, ids[k]) : nullptr;
            if (!side.m) continue;
            side.cabinet = room::CabinetOf(v.room, side.m->id);
            side.look = FaceOf(v, *side.m, FacePlace::Seat);
            side.look.random = side.m->id == v.room.localMember && v.selectedRandom;
            side.ready = match.t->ready[k];
            if (king && side.cabinet >= 0) {
                side.streak = v.room.streaks[side.cabinet];
                side.crowned = v.room.topSlot == side.cabinet;
            }
        }
        out.push_back(match);
    }
    return out;
}

int FocusedTable(const ShellView& v, const std::string& focus) {
    if (const auto table = RowKey<int>(focus, "matchup-")) return *table;
    if (const auto cabinet = RowKey<int>(focus, "cabinet-")) {
        if (*cabinet < 0 || *cabinet >= static_cast<int>(room::CabinetCount)) return -1;
        const auto* m = room::FindMember(v.room, v.room.cabinets[*cabinet]);
        return m ? m->table : -1;
    }
    return -1;
}

std::string MatchWords(const Match& match) {
    if (match.Empty()) return loc::T("room.cabinet_free");
    if (!match.Paired()) return loc::T("room.arcade_waiting");
    if (match.Deciding()) return loc::T("room.rematch_ask");
    return PhaseName(*match.t);
}

ImU32 MatchTone(const Match& match) {
    const auto& c = v2::Colors();
    if (match.Empty()) return c.muted;
    if (!match.Paired()) return Pending();
    if (match.Deciding()) return Pending();
    return match.Playing() ? c.accent : c.text;
}

float DrawTeam(ImDrawList* d, const v2::Box& faces, const SeatLook& look, FighterArt art, ImU32 tone, float s, Facing facing, bool stacked) {
    const auto& c = v2::Colors();
    const float side = stacked ? faces.W() : faces.H();
    for (int i = 0; i < 2; ++i) {
        v2::Box sq;
        if (stacked) {
            const float y = faces.min.y + i * (side + table_card::FaceBetween * s);
            sq = {ImVec2(faces.min.x, y), ImVec2(faces.max.x, y + side)};
        } else sq = FaceSquare(faces, i, 2, facing, s);
        // Each face a window of its own on the glass: an ink frame, the tone behind the fighter.
        d->AddRectFilled(sq.min, sq.max, c.ink, 3 * s);
        const v2::Box inner = v2::Inset(sq, 1.5f * s, 1.5f * s);
        const int fighter = i < look.lineup.size ? look.lineup.fighters[i].fighter : -1;
        const SelectionImage image = fighter >= 0 ? GlassPicture(inner, PictureOf(look.lineup.fighters[i], art), s) : SelectionImage{};
        if (image.texture) DrawCabinetFighter(d, inner, image, tone, -1, s, facing, false);
        else {
            // Not shared: the bare window, a little of the tone in it.
            d->AddRectFilled(inner.min, inner.max, Mix(c.ink, tone, .08f), 2 * s);
            d->AddRect(inner.min, inner.max, v2::color::Alpha(tone, .25f), 2 * s, 0, s);
            if (i == 0 && !look.picked) {
                const float q = (std::min)(inner.H() * .5f, 22 * s);
                v2::Text(d, ImVec2(inner.min.x, (inner.min.y + inner.max.y - q) * .5f), inner.W(), "?", q, v2::color::Alpha(c.muted, .8f), HeadingFont(), true);
            }
        }
        if (i == 0 && look.random) {
            // The rolled point: a band at its foot, as the level band sits on a seat.
            const float band = (std::max)(11 * s, (std::min)(14 * s, inner.H() * .22f));
            const v2::Box foot{ImVec2(inner.min.x, inner.max.y - band), inner.max};
            d->AddRectFilled(foot.min, foot.max, v2::color::Alpha(c.ink, .82f));
            v2::Text(d, ImVec2(foot.min.x, foot.min.y + (band - band * .72f) * .5f - .5f * s), foot.W(), loc::T("selection.random"), band * .72f, c.accentLight, HeadingFont(), true);
        }
    }
    return side;
}

void ReadyBand(ImDrawList* d, const v2::Box& faces, float s) {
    const auto& c = v2::Colors();
    const float band = (std::max)(12 * s, (std::min)(15 * s, faces.H() * .24f));
    const v2::Box foot{ImVec2(faces.min.x, faces.max.y - band), faces.max};
    d->AddRectFilled(foot.min, foot.max, v2::color::Alpha(c.ready, .92f), 2 * s);
    v2::Text(d, ImVec2(foot.min.x, foot.min.y + (band - band * .74f) * .5f - .5f * s), foot.W(), v2::Capitals(loc::T("room.status.ready")), band * .74f, c.ink, HeadingFont(), true);
}

void PlateTag(ImDrawList* d, const ShellView& v, const v2::Box& plate, const Side& side, bool right, float s) {
    if (!side.m) return;
    const auto& c = v2::Colors();
    v2::TagView g; g.name = side.m->name;
    if (side.m->id == v.room.localMember) g.name += loc::T("room.suffix_you");
    g.marks = {plate.W() >= 120 * s ? side.m->country : CountryCode(), {}};
    float room = plate.W() - 6 * s;
    std::string streak;
    float streakWidth = 0;
    const float font = ImGui::GetFontSize() * .85f;
    if (side.streak > 0) {
        streak = std::to_string(side.streak);
        streakWidth = font + 2 * s + HeadingFont()->CalcTextSizeA(font, FLT_MAX, 0, streak.c_str()).x + 6 * s;
        room -= streakWidth;
    }
    const float width = (std::min)(room, v2::TagWidth(g, v2::TagSize::XS));
    const float y = plate.min.y + (plate.H() - ImGui::GetFontSize()) * .5f - 2 * s;
    const float x = right ? plate.max.x - 3 * s - width : plate.min.x + 3 * s;
    v2::Tag(d, ImVec2(x, y), width, g, v2::TagSize::XS);
    if (streakWidth > 0) {
        const ImU32 tone = side.crowned ? v2::TierColor(v2::Tier::Gold).stripe : c.muted;
        const float sx = right ? x - streakWidth : x + width + 6 * s;
        const float ty = plate.min.y + (plate.H() - font) * .5f;
        v2::Icon(d, v2::IconCount - 1, ImVec2(sx, ty), font, tone);
        v2::Text(d, ImVec2(sx + font + 2 * s, ty), streakWidth, streak, font, tone, HeadingFont());
    }
}

float DrawTopSlot(const OptionFrame& f, v2::Box& area) {
    if (!room::RulesOf(f.type).winnerStays) return 0;
    const float s = Scale(); const auto& c = v2::Colors(); auto* d = ImGui::GetWindowDrawList();
    const ImU32 gold = v2::TierColor(v2::Tier::Gold).stripe;
    const v2::Box banner = v2::CutTop(area, TopSlotBand * s, 8 * s);
    v2::CardGround(d, banner, false, false, true);
    v2::Icon(d, v2::IconCount - 1, ImVec2(banner.min.x + 14 * s, banner.min.y + (banner.H() - 26 * s) * .5f), 26 * s, gold);
    float x = banner.min.x + 52 * s;
    x += v2::SectionHeading(d, ImVec2(x, banner.min.y + (banner.H() - 15 * s) * .5f - 1 * s), loc::T("room.top_slot"), gold) + 14 * s;
    const int top = f.v.room.topSlot;
    const auto* holder = top >= 0 ? room::FindMember(f.v.room, f.v.room.cabinets[top]) : nullptr;
    if (!holder) {
        v2::Text(d, ImVec2(x, banner.min.y + (banner.H() - 15 * s) * .5f), banner.max.x - 14 * s - x, loc::T("room.top_slot_none"), 15 * s, c.muted);
        return banner.H() + 8 * s;
    }
    // The holder's team, as their seat shows it, then their tag and the streak.
    SeatLook look = FaceOf(f.v, *holder, FacePlace::Seat);
    look.random = holder->id == f.v.room.localMember && f.v.selectedRandom;
    const float face = banner.H() - 10 * s;
    const v2::Box faces{ImVec2(x, banner.min.y + 5 * s), ImVec2(x + table_card::FacesWidth(face, 2, s), banner.max.y - 5 * s)};
    DrawTeam(d, faces, look, f.art, gold, s, Facing::Right);
    x = faces.max.x + 12 * s;
    const std::string streak = loc::Tf("room.streak", f.v.room.streaks[top]);
    const float sw = v2::ChipWidth(streak);
    auto g = MemberTag(f.v, *holder); g.status = SeatCaption(look);
    if (holder->id == f.v.room.localMember) g.name += loc::T("room.suffix_you");
    v2::Tag(d, ImVec2(x, banner.min.y + (banner.H() - 36 * s) * .5f), (std::max)(0.f, banner.max.x - 26 * s - sw - x), g, v2::TagSize::S);
    v2::Chip(d, ImVec2(banner.max.x - 14 * s - sw, banner.min.y + (banner.H() - 22 * s) * .5f), streak, gold);
    return banner.H() + 8 * s;
}

const MenuEntry* RowOf(const OptionFrame& f, const std::string& id) {
    const auto found = std::find_if(f.rows.begin(), f.rows.end(), [&](const MenuEntry& e) { return e.id == id; });
    return found == f.rows.end() ? nullptr : &*found;
}

const MenuEntry* MatchRow(const OptionFrame& f, const Match& match) {
    if (match.Paired()) if (const auto* e = RowOf(f, "matchup-" + std::to_string(match.table))) return e;
    for (const auto& side : match.side) if (side.cabinet >= 0) return RowOf(f, "cabinet-" + std::to_string(side.cabinet));
    for (std::size_t c = 0; c < room::CabinetCount; ++c) if (!f.v.room.cabinets[c]) return RowOf(f, "cabinet-" + std::to_string(c));
    return nullptr;
}

bool PressBox(const OptionFrame& f, const MenuEntry* e, const v2::Box& b) {
    if (!e) return false;
    ReportMenuCard(e->id.c_str(), b.min, b.max);
    return PressEntry(f.nav, f.rows, *e, b, f.action, f.reveal).hovered;
}

void MiddleWords(ImDrawList* d, const v2::Box& b, const std::string& big, ImU32 bigTone, const std::string& small, ImU32 smallTone, float s) {
    const float bs = big.empty() ? 0 : (std::min)(26 * s, (std::max)(15 * s, b.H() * .34f));
    const float ss = small.empty() ? 0 : (std::min)(13 * s, (std::max)(10 * s, b.H() * .16f));
    const float gap = !big.empty() && !small.empty() ? 3 * s : 0;
    float y = (b.min.y + b.max.y - bs - gap - ss) * .5f;
    if (!big.empty()) {
        const float w = HeadingFont()->CalcTextSizeA(bs, FLT_MAX, 0, big.c_str()).x;
        const float size = w > b.W() ? bs * b.W() / w : bs;
        v2::Text(d, ImVec2(b.min.x, y + (bs - size) * .5f), b.W(), big, size, bigTone, HeadingFont(), true);
        y += bs + gap;
    }
    if (!small.empty()) v2::Text(d, ImVec2(b.min.x, y), b.W(), small, ss, smallTone, nullptr, true);
}

Cabinet LayOutSlim(v2::Box b, float s, float marquee, float plate, float panel) {
    Cabinet k; const float w = b.W();
    k.detail = false; k.inset = (std::max)(2 * s, w * .03f);
    v2::Box body = b;
    k.marquee = v2::CutTop(body, marquee * s);
    body = v2::Box{ImVec2(b.min.x + k.inset, body.min.y), ImVec2(b.max.x - k.inset, body.max.y)};
    k.lower = v2::CutBottom(body, 3 * s);
    const v2::Box p = v2::CutBottom(body, panel * s, 2 * s);
    k.panel = v2::Box{ImVec2(b.min.x, p.min.y), ImVec2(b.max.x, p.max.y)};
    k.plate = v2::Inset(v2::CutBottom(body, plate * s, 2 * s), 2 * s, 0);
    v2::CutTop(body, 3 * s);
    k.bezel = v2::Inset(body, 2 * s, 0);
    k.screen = v2::Inset(k.bezel, 3 * s, 3 * s);
    return k;
}

v2::Box FloorScroll::Begin(const v2::Box& area, float need, const char* id) {
    on = need > area.H() + .5f;
    if (!on) return area;
    ImGui::SetCursorScreenPos(area.min);
    ImGui::BeginChild(id, ImVec2(area.W(), area.H()), 0, ImGuiWindowFlags_NoNavInputs);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    return {at, ImVec2(at.x + area.W() - ImGui::GetStyle().ScrollbarSize, at.y + need)};
}
void FloorScroll::End(const v2::Box& drawn) {
    if (!on) return;
    ImGui::SetCursorScreenPos(drawn.min); ImGui::Dummy(ImVec2(drawn.W(), drawn.H()));
    ImGui::EndChild();
}

void DrawOption(Option option, const OptionFrame& f) {
    fit = Fit{};
    switch (option) {
    case Option::Versus: DrawVersus(f); break;
    case Option::Floor: DrawFloor(f); break;
    case Option::Units: DrawUnits(f); break;
    case Option::Base: break;
    }
}
float OptionLeastHeight(Option option, const ShellView& v, float width) {
    switch (option) {
    case Option::Versus: return VersusLeast(v, width);
    case Option::Floor: return FloorLeast(v, width);
    case Option::Units: return UnitsLeast(v, width);
    case Option::Base: break;
    }
    return 0;
}

} } }
