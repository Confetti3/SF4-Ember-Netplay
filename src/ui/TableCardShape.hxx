#pragma once
// How a Classic room's table cards lie on the room board (RoomTableCards.cxx
// draws them; docs/design/ROOM_TABLES.md). Pure layout arithmetic, in logical
// pixels scaled by `s`, so every box is unit-tested.
//
// The cards fill the column (PlaceTableCards): every card the same height,
// the column's height shared among its rows, between the least a card takes
// (Compact) and the tallest it grows (table_card::Cap). Only where even that
// least does not fit do the cards keep their own least heights, then a quiet
// table (nobody seated, queued or watching, nothing to offer but its seats)
// becomes one line (Line), and only then does the list scroll.
//
// A card is its head (the table's line: TABLE n, its state, what differs from
// the room and its buttons), its body (the two seats), an optional banner
// line under them, a strip of its buttons at its foot (your own card's Ready,
// Leave seat and Table options; another table's Join queue and Watch), and a
// foot. What the body shows steps with its height
// (TableCardStep): the pictures are as tall as the body allows, the words
// grow with them and the lines the compact card leaves out come back. A card
// wide enough is a versus line: a fighter's picture at each outer end, each
// player's lines beside it, and the score (or vs) in the middle; a narrower
// card stacks the two seats, each picture beside its player's lines.
#include "MenuNavigation.hxx"
#include "../common/RoomRules.hxx"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace sf4e { namespace ui {
namespace table_card {
// The card's inner margin at its sides.
constexpr float Pad = 12;
// The table's line, and how far its buttons stand inside it.
constexpr float Head = 28;
constexpr float HeadInset = 3;
// A Compact versus card's pictures, square, and the space between a picture and its player's lines.
constexpr float Face = 48;
constexpr float FaceGap = 8;
// Under the seats.
constexpr float Foot = 8;
// The banner line under the seats.
constexpr float Banner = 18;
// A card's strip: its buttons' height, standing a Between under the banner,
// and the least a button in it is wide (a wider label takes its own width).
constexpr float Strip = 32;
constexpr float StripButton = 148;
// A quiet card's one line, and the seat buttons in it.
constexpr float Quiet = 44;
constexpr float QuietButton = 32;
// The least a seat button takes, and the least a quiet card's head takes beside two.
constexpr float OfferLeast = 140;
constexpr float QuietHeadLeast = 160;
// The least a versus card leaves each player's lines (a name with its ping
// and link, and the fighter under it), and the score's place between them.
constexpr float SeatTextLeast = 200;
constexpr float Middle = 96;
// A Compact stacked seat's row, and the space between the two rows.
constexpr float SeatRow = 36;
constexpr float SeatRowGap = 4;
// Between cards, across and down, and between the buttons on a card.
constexpr float Between = 6;
// Between the words on a card's line and what stands beside them.
constexpr float Space = 8;
// Where the steps begin, by the height of one seat's place (a versus card's
// body, a stacked card's row): Medium at 84 (a versus card 120 tall), Roomy
// at 124 (160 tall).
constexpr float MediumSeat = 84;
constexpr float RoomySeat = 124;
// The tallest a card grows to fill the column: its pictures then 172 px.
constexpr float Cap = 208;
// Between the faces of a seat whose pick shows two fighters (a team: its
// point and partner, ember::Lineup), and the width of a seat's `faces` square
// pictures `side` tall side by side: one picture is its own side.
constexpr float FaceBetween = 6;
inline float FacesWidth(float side, int faces, float s) { return faces * side + (faces - 1) * FaceBetween * s; }
// The narrowest card that is a versus line, its seats showing `faces` faces each.
constexpr float VersusLeastFor(int faces) { return 2 * Pad + 2 * (faces * Face + (faces - 1) * FaceBetween + FaceGap + SeatTextLeast) + Middle; }
constexpr float VersusLeast = VersusLeastFor(1);
// The narrowest card whose quiet line holds its head and both seats.
constexpr float QuietLineLeast = 2 * Pad + QuietHeadLeast + 2 * (Between + OfferLeast);
}

// What a card holds: nobody at the table (`quiet`), a banner line, a strip of
// buttons (your own place's card, and a table that offers more than its seats). `Under` is what the last two take under the seats.
struct TableCardContent {
    bool quiet = false, banner = false, strip = false;
    // The table's typed layout (common/RoomRules.hxx): its seat count, sides
    // and walk order. Shape, fill and LayOutTableCard all read this one value.
    room::TableLayout layout = room::LayoutOf(room::Teams::Singles, room::PairPlay::Scramble);
    float Under() const {
        namespace c = table_card;
        return (banner ? c::Banner : 0) + (strip ? c::Between + c::Strip : 0);
    }
};

// What a card shows at its height, least first. Line: a quiet table's one
// line (its head and two seat buttons). Compact: pictures 48 px and more, the
// player's name and fighter, a win streak (else the idle time) beside the name
// where it fits.
// Medium: the streak (else the idle time or record) on a line of its own.
// Roomy: the name in the heading size, and both lines under the fighter.
enum class TableCardStep { Line, Compact, Medium, Roomy };
// The sizes of a step's words, in logical pixels: the score (or vs) in the
// heading font, the fighter's line, a seat button's label, the lines under
// the fighter (a streak, then the idle time or record), and whether the name
// is the heading-size tag (v2::TagSize::M).
struct TableCardType {
    float score, fighter, offer;
    int notes;
    bool largeName;
};
inline TableCardType TypeOf(TableCardStep step) {
    switch (step) {
    case TableCardStep::Line: return {0, 13, 15, 0, false};
    case TableCardStep::Compact: return {18, 13, 15, 0, false};
    case TableCardStep::Medium: return {20, 14, 15, 1, false};
    case TableCardStep::Roomy: break;
    }
    return {22, 15, 17, 2, true};
}

// `columns` across, each card a versus line or not, a quiet line one line or
// two; each seat's picture `faces` square faces side by side (a team's two).
// The rows a card needs come from its TableCardContent::layout.
struct TableCardShape {
    int columns;
    bool versus, quietLine;
    float s;
    int faces = 1;
    // The rows a card's seats stand in: a side's players on a versus card,
    // every player down a stacked one; both humans of Co-op are two stacked rows.
    int Rows(const TableCardContent& card) const {
        const auto& layout = card.layout;
        if (layout.SameSide() || !versus) return (std::max)(1, layout.Seats());
        int sides[2] = {0, 0};
        for (int seat = 0; seat < layout.Seats(); ++seat) {
            const int side = layout.Side(seat);
            if (side >= 0 && side < 2) ++sides[side];
        }
        return (std::max)(1, (std::max)(sides[0], sides[1]));
    }
    // The seats' height for rows `row` tall each, with the gaps between them.
    float SeatsFor(const TableCardContent& card, float row) const {
        const int rows = Rows(card);
        return rows * row + (rows - 1) * table_card::SeatRowGap * s;
    }
    // The seats at their least, and at the cap's pictures. A table of pairs is
    // two singles cards tall whichever layout it plays; Co-op has only its two rows.
    float LeastSeats(const TableCardContent& card) const {
        return SeatsFor(card, versus ? table_card::Face * s : table_card::SeatRow * s);
    }
    float CapSeats(const TableCardContent& card) const {
        const auto& layout = card.layout;
        const float body = (table_card::Cap - table_card::Head - table_card::Foot) * s;
        const bool singles = layout.IsSingles();
        return singles ? body : 2 * body + table_card::SeatRowGap * s;
    }
    // The least a card takes as a whole card (Compact): its head, its seats at
    // their least, its banner and strip and its foot.
    float Least(const TableCardContent& card) const {
        namespace c = table_card;
        return LeastSeats(card) + (c::Head + card.Under() + c::Foot) * s;
    }
    // A quiet card's line: one line, or its head over its seats where the card is too narrow.
    float Line() const {
        namespace c = table_card;
        return (quietLine ? c::Quiet : c::Head + c::QuietButton + c::Foot) * s;
    }
    // The height of one seat's place in a card `height` tall: a versus card's body (a row of it in a room of pairs), a
    // stacked card's row.
    float SeatHeight(const TableCardContent& card, float height) const {
        namespace c = table_card;
        const float body = height - (c::Head + c::Foot + card.Under()) * s;
        const int rows = Rows(card);
        return (body - (rows - 1) * c::SeatRowGap * s) / rows;
    }
    // The step of a card `height` tall: a quiet card shorter than a whole card is its line.
    TableCardStep StepOf(const TableCardContent& card, float height) const {
        namespace c = table_card;
        if (card.quiet && height < Least(card) - .01f) return TableCardStep::Line;
        const float seat = SeatHeight(card, height) / s;
        return seat >= c::RoomySeat - .01f ? TableCardStep::Roomy : seat >= c::MediumSeat - .01f ? TableCardStep::Medium : TableCardStep::Compact;
    }
};

// The cards of a floor `width` wide, as drawn (less the scroll's bar when it
// shows one): one per line (Settings › Room layout › Tables), or
// `gridColumns` across with `grid`; each seat shows `faces` faces (a pick's
// lineup: one, or a team's two), which widens the least versus card.
inline TableCardShape ShapeTableCards(float width, int gridColumns, bool grid, float s, int faces = 1) {
    // Qualified: sf4e::ui has a Header of its own (Theme.hxx).
    namespace card = table_card;
    const int columns = grid ? (std::max)(1, gridColumns) : 1;
    const float cardWidth = (width - (columns - 1) * card::Between * s) / columns;
    return {columns, cardWidth >= card::VersusLeastFor(faces) * s, cardWidth >= card::QuietLineLeast * s, s, faces};
}

// Where the cards stand down a floor `area` tall, in their order: each one's
// top (from the floor's) and height, the floor's height and whether it is
// taller than `area` (the list scrolls); and, whatever `area`, the cards at
// their least: the tallest row (the least the board keeps for one row) and
// the whole floor.
struct TableCardPlaces {
    std::vector<float> tops, heights;
    float height = 0, leastRow = 0, leastHeight = 0;
    bool scrolls = false;
    // The strips stand aside: with them the list would scroll and without them it does not,
    // so every card's buttons stand on its line and its height is a whole card's again.
    bool stripAside = false;
};
// The fill rule. The rows (a grid's cards in rows of `columns`) share the
// column by their seats' height, the part of a card that grows: every row
// keeps its head, its foot and what stands under its seats (a banner, a
// strip), and what the column has left goes to the seats, a busy table's (one
// with anybody at it, or more to offer than its seats) twice a quiet table's
// while any table is busy, in whole pixels, at most the cap's (Cap less its
// head and foot: the tallest picture); once the busy tables are at the cap
// the quiet ones take what is left, up to the same cap; with no busy table
// every card is the same. So two busy
// tables' pictures are one size whether or not one has a strip, a strip adds
// to its card instead of taking from its seats, and the tables in play get
// the room. What the caps leave over stays below the last row. Where a quiet
// table's share would be under a whole card's seats, the quiet tables keep
// that least and the busy ones share the rest; where a busy table's would be
// too, each card takes its own least (a row its tallest's); where that does
// not fit either, a quiet card is its Line; and then the list scrolls.
inline TableCardPlaces FillTableCards(const TableCardShape& shape, const std::vector<TableCardContent>& cards, float area) {
    namespace card = table_card;
    TableCardPlaces places;
    if (cards.empty()) return places;
    const std::size_t across = static_cast<std::size_t>((std::max)(1, shape.columns)), rows = (cards.size() + across - 1) / across;
    const float gap = card::Between * shape.s, gaps = (rows - 1) * gap;
    // The rows' heights for each card's own height, and their sum with the gaps.
    const auto stand = [&](const auto& height) {
        std::vector<float> row(rows, 0.f);
        for (std::size_t i = 0; i < cards.size(); ++i) row[i / across] = (std::max)(row[i / across], height(cards[i]));
        float total = gaps;
        for (const float h : row) total += h;
        return std::make_pair(row, total);
    };
    const auto least = stand([&](const TableCardContent& c) { return shape.Least(c); });
    const auto lines = stand([&](const TableCardContent& c) { return c.quiet ? shape.Line() : shape.Least(c); });
    places.leastHeight = lines.second;
    places.leastRow = *std::max_element(lines.first.begin(), lines.first.end());
    // What each row keeps whatever its height, whether it is a busy table's,
    // and the most and least seats its own layout(s) ask for.
    const float s = shape.s;
    std::vector<float> fixed(rows, 0.f), leastSeatsAt(rows, 0.f), capSeatsAt(rows, 0.f);
    std::vector<bool> busy(rows, false);
    for (std::size_t i = 0; i < cards.size(); ++i) {
        fixed[i / across] = (std::max)(fixed[i / across], (card::Head + card::Foot + cards[i].Under()) * s);
        if (!cards[i].quiet) busy[i / across] = true;
    }
    for (std::size_t i = 0; i < cards.size(); ++i) {
        const std::size_t r = i / across;
        const float cardFixed = (card::Head + card::Foot + cards[i].Under()) * s;
        leastSeatsAt[r] = (std::max)(leastSeatsAt[r], shape.Least(cards[i]) - fixed[r]);
        capSeatsAt[r] = (std::max)(capSeatsAt[r], cardFixed + shape.CapSeats(cards[i]) - fixed[r]);
    }
    const float leastSeats = *std::max_element(leastSeatsAt.begin(), leastSeatsAt.end());
    const float capSeats = *std::max_element(capSeatsAt.begin(), capSeatsAt.end());
    const std::size_t busyRows = static_cast<std::size_t>(std::count(busy.begin(), busy.end(), true)), quietRows = rows - busyRows;
    float kept = gaps;
    for (const float f : fixed) kept += f;
    const float left = area - kept;
    std::vector<float> row;
    // A busy row's seats and a quiet row's: twice and once the share, or all the same with no busy row.
    const float shares = busyRows ? 2.f * busyRows + quietRows : static_cast<float>(rows), share = left / shares;
    float busySeats = 0, quietSeats = 0;
    if (!busyRows) quietSeats = (std::min)(share, capSeats);
    else if (share >= leastSeats) {
        // A busy row at its cap leaves the rest to the quiet rows, up to the same cap.
        busySeats = (std::min)(2 * share, capSeats);
        quietSeats = quietRows ? (std::min)((left - busyRows * busySeats) / quietRows, capSeats) : 0.f;
    }
    else if ((left - quietRows * leastSeats) / busyRows >= leastSeats) { quietSeats = leastSeats; busySeats = (std::min)((left - quietRows * leastSeats) / busyRows, capSeats); }
    if ((busyRows && busySeats >= leastSeats) || (!busyRows && quietSeats >= leastSeats)) {
        // Whole pixels, but never under the row's own least, which a scaled card's is not.
        for (std::size_t r = 0; r < rows; ++r) {
            const float wanted = (std::max)(std::floor(fixed[r] + (busy[r] ? busySeats : quietSeats)), least.first[r]);
            row.push_back((std::min)(wanted, fixed[r] + capSeatsAt[r]));
        }
    } else row = least.second <= area ? least.first : lines.first;
    float y = 0;
    for (std::size_t r = 0; r < rows; ++r) {
        for (std::size_t i = r * across; i < (std::min)(cards.size(), (r + 1) * across); ++i) { places.tops.push_back(y); places.heights.push_back(row[r]); }
        places.height = y + row[r];
        y += row[r] + gap;
    }
    places.scrolls = places.height > area + .5f;
    return places;
}
// The cards stood in the column (FillTableCards), their strips included.
// Where that would scroll, and the list does not without the strips (four busy
// tables at 1280x720), the strips stand aside: the same fill with no strip,
// each card's buttons on its line (`stripAside`).
inline TableCardPlaces PlaceTableCards(const TableCardShape& shape, const std::vector<TableCardContent>& cards, float area) {
    auto places = FillTableCards(shape, cards, area);
    if (!places.scrolls || std::none_of(cards.begin(), cards.end(), [](const TableCardContent& c) { return c.strip; })) return places;
    auto bare = cards;
    for (auto& c : bare) c.strip = false;
    auto aside = FillTableCards(shape, bare, area);
    if (aside.scrolls) return places;
    aside.stripAside = true;
    return aside;
}

// A seat's face, square: as tall as the seat's place (`height`) allows,
// leaving the player's lines (a seat `width` wide, less the picture, its
// `faces` faces FaceBetween apart, and its gap) SeatTextLeast, but never under
// a Compact picture. A versus card's seat and a stacked card's row share this
// one rule.
inline float FaceSize(float width, float height, float s, int faces = 1) {
    namespace card = table_card;
    return (std::min)(height, (std::max)((std::min)(card::Face * s, height), (width - (card::FaceGap + card::SeatTextLeast) * s - (faces - 1) * card::FaceBetween * s) / faces));
}

// Where the x of a Compact seat's tag line puts its name's tag and the note
// beside it (a streak chip, else the idle time): both when they fit the seat's
// lines `room` wide from `left` with a space between, else the tag alone. The
// pair starts beside the picture: at `left`, or on a versus card's second
// seat, whose picture is at its end, ending at the lines' end, its note on the
// tag's inner side (towards the score).
struct SeatTag {
    float tag = 0, note = 0;
    bool noted = false;
};
inline SeatTag PlaceSeatTag(float left, float room, float tagWidth, float noteWidth, bool versus, bool mirrored, float s) {
    const float beside = noteWidth > 0 ? noteWidth + table_card::Space * s : 0;
    SeatTag at;
    at.noted = beside > 0 && tagWidth + beside <= room;
    const float total = tagWidth + (at.noted ? beside : 0), start = versus && mirrored ? left + (std::max)(0.f, room - total) : left;
    at.tag = mirrored && at.noted ? start + beside : start;
    at.note = mirrored ? start : start + tagWidth + table_card::Space * s;
    return at;
}

// What a card's boxes are laid out from, in screen pixels: its box (whose
// height decides its step), what it holds, the width its head's lead takes
// (TABLE n, its state and their spaces), the words that follow want (its
// name, rules and counts), its score's width (0 for none) and its buttons'
// wanted widths, left to right: on its line, on a card with a strip its strip's
// buttons (equal, as wide as the widest wants), or on a quiet card, which has
// none there, a question's answers.
struct TableCardInput {
    MenuRect card;
    TableCardContent content;
    float lead = 0, words = 0, score = 0;
    std::vector<float> buttons;
    // The table's typed layout is content.layout (common/RoomRules.hxx).
};
// The card's boxes: its step; its line; its two seats (a player's picture and
// lines, a seat to take, or "Open seat"); each seat's picture at its outer
// end, its faces square and as tall as the seat's place allows, the shape's
// `faces` of them side by side; its score's place (empty for
// none); its buttons' press boxes, left to right: on its line between its
// words and its line's end, never over its lead, the line's whole height
// (drawn HeadInset inside it), as wide as they want or sharing what is left;
// on a card with a strip its buttons instead, side by side, centred in the card,
// equal (the widest label's width, at least StripButton; the card's inner
// width shared where that does not fit), a Between apart (its line then holds none);
// on a quiet card a question's answers across its seats' place, the seats
// then standing aside; its words' place; its banner's and its strip's (empty
// for none).
struct TableCardLayout {
    TableCardStep step = TableCardStep::Compact;
    MenuRect head;
    std::array<MenuRect, 2> seats, faces;
    // In a room of pairs, each player's row by table seat (room::TableSeats: the leads, then the partners): on a versus
    // card a side's two players one over the other in its seat's place, on a stacked card every player down the card.
    std::array<MenuRect, 4> players;
    MenuRect score, words, banner, strip;
    std::vector<MenuRect> buttons;
};
inline TableCardLayout LayOutTableCard(const TableCardShape& shape, const TableCardInput& in) {
    namespace card = table_card;
    const float s = shape.s;
    const MenuRect& b = in.card;
    const float left = b.x0 + card::Pad * s, right = b.x1 - card::Pad * s, inner = right - left;
    TableCardLayout at;
    at.step = shape.StepOf(in.content, b.y1 - b.y0);
    // A question's answers across the span x to `right`, from `top`, `height` tall; the seats stand aside.
    const auto answers = [&](float x, float top, float height) {
        const std::size_t count = in.buttons.size();
        if (!count) return;
        const float gap = card::Between * s, each = (std::max)(0.f, (right - x - (count - 1) * gap) / count);
        at.buttons.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            const float x0 = x + i * (each + gap);
            at.buttons[i] = {x0, top, x0 + each, top + height};
        }
        at.seats[0] = at.seats[1] = {right, top, right, top + height};
    };
    if (at.step == TableCardStep::Line) {
        // One line: the lead and its words, then the two seats sharing the rest,
        // each at least a seat's least. Narrower, the seats go under the head.
        const bool line = shape.quietLine;
        const float wanted = (std::max)(card::QuietHeadLeast * s, in.lead + (in.words > 0 ? in.words + card::Space * s : 0));
        // The lead gives way before either seat goes under its least: two seats, a space between and one before them.
        const float lead = line ? (std::max)(0.f, (std::min)(wanted, inner - 2 * card::OfferLeast * s - 2 * card::Between * s)) : 0;
        const float height = line ? b.y1 - b.y0 : card::Head * s, top = line ? b.y0 + (height - card::QuietButton * s) * .5f : b.y0 + height;
        const float x = left + lead + (line ? card::Between * s : 0), half = (right - x - card::Between * s) * .5f;
        at.seats[0] = {x, top, x + half, top + card::QuietButton * s};
        at.seats[1] = {x + half + card::Between * s, top, right, top + card::QuietButton * s};
        at.head = {left, b.y0, line ? x - card::Space * s : right, b.y0 + height};
        at.words = {(std::min)(left + in.lead, at.head.x1), at.head.y0, at.head.x1, at.head.y1};
        // A question on a quiet card (a watcher's seat that would end the view): its answers take the seats' span.
        answers(x, top, card::QuietButton * s);
        return at;
    }
    at.head = {left, b.y0, right, b.y0 + card::Head * s};
    const float top = at.head.y1, bottom = b.y1 - (card::Foot + in.content.Under()) * s, body = (std::max)(0.f, bottom - top);
    if (in.content.quiet) {
        // Nobody at the table: its two seats share the body, side by side, each a half.
        const float half = (inner - card::Between * s) * .5f;
        at.seats[0] = {left, top, left + half, top + body};
        at.seats[1] = {right - half, top, right, top + body};
        at.words = {(std::min)(left + in.lead, right), at.head.y0, right, at.head.y1};
        // A question's answers where the seats' buttons are, across the card.
        answers(left, top, body);
        return at;
    }
    const auto& layout = in.content.layout;
    const bool pairs = layout.IsTeam();
    if (pairs && shape.versus && !layout.SameSide()) {
        // A table of pairs: each side's players stack in its half; a solo owns
        // the whole right half and no other seat is placed there.
        const float middle = (std::max)(card::Middle * s, in.score + 4 * card::Space * s), half = (inner - middle) * .5f;
        const float gap = card::SeatRowGap * s;
        int rowsOnSide[2] = {0, 0}, placed[2] = {0, 0};
        for (int atRow = 0; atRow < layout.Seats(); ++atRow) {
            const int seat = layout.Walk(atRow);
            const int side = seat < 0 ? -1 : layout.Side(seat);
            if (side >= 0 && side < 2) ++rowsOnSide[side];
        }
        for (int atRow = 0; atRow < layout.Seats(); ++atRow) {
            const int seat = layout.Walk(atRow);
            const int side = seat < 0 ? -1 : layout.Side(seat);
            if (side < 0 || side >= 2) continue;
            const float row = (std::max)(0.f, (body - (rowsOnSide[side] - 1) * gap) / rowsOnSide[side]);
            const float x0 = side ? right - half : left;
            const float y = top + placed[side] * (row + gap);
            at.players[static_cast<std::size_t>(seat)] = {x0, y, x0 + half, y + row};
            ++placed[side];
        }
        at.seats[0] = {left, top, left + half, top + body};
        at.seats[1] = {right - half, top, right, top + body};
        if (in.score > 0) at.score = {left + half, top, right - half, top + body};
    } else if (pairs) {
        // Every player a row of their own, in the layout's walk order. Co-op's
        // both humans stand on side 0; no right side.
        const int rows = layout.Seats();
        const float gap = card::SeatRowGap * s;
        const float row = (std::max)(0.f, (body - (rows - 1) * gap) / rows);
        for (int atRow = 0; atRow < rows; ++atRow) {
            const int seat = layout.Walk(atRow);
            if (seat < 0) continue;
            const float y = top + atRow * (row + gap);
            at.players[static_cast<std::size_t>(seat)] = {left, y, right, y + row};
        }
        at.seats[0] = {left, top, right, top + body};
        at.seats[1] = at.seats[0];
        if (layout.Scored() && in.score > 0) at.score = {right - in.score, at.head.y0, right, at.head.y1};
    } else if (shape.versus) {
        const float middle = (std::max)(card::Middle * s, in.score + 4 * card::Space * s), half = (inner - middle) * .5f;
        at.seats[0] = {left, top, left + half, top + body};
        at.seats[1] = {right - half, top, right, top + body};
        if (in.score > 0) at.score = {at.seats[0].x1, top, at.seats[1].x0, top + body};
        // As tall as the body, leaving each player's lines their least; never under a Compact picture. The faces take at
        // most half the seat, as a stacked seat's do the card's: one face never reaches it (it is at most the cap's
        // 172 where the lines leave it more), a team's pair would, and leave its words only their least.
        const float face = (std::min)(FaceSize(half, body, s, shape.faces), (half * .5f - (shape.faces - 1) * card::FaceBetween * s) / shape.faces);
        const float wide = card::FacesWidth(face, shape.faces, s);
        const float faceTop = top + (body - face) * .5f;
        at.faces[0] = {left, faceTop, left + wide, faceTop + face};
        at.faces[1] = {right - wide, faceTop, right, faceTop + face};
    } else {
        // Its picture beside the lines, at most half the card, leaving them their least as a versus card does.
        const float row = (std::max)(0.f, (body - card::SeatRowGap * s) * .5f);
        const float face = (std::min)(FaceSize(inner, row, s, shape.faces), (inner * .5f - (shape.faces - 1) * card::FaceBetween * s) / shape.faces);
        const float wide = card::FacesWidth(face, shape.faces, s);
        for (std::size_t side = 0; side < 2; ++side) {
            const float y = top + side * (row + card::SeatRowGap * s);
            at.seats[side] = {left, y, right, y + row};
            at.faces[side] = {left, y + (row - face) * .5f, left + wide, y + (row + face) * .5f};
        }
        if (in.score > 0) at.score = {right - in.score, at.head.y0, right, at.head.y1};
    }
    // The head's buttons from its end leftwards, never over its lead: where
    // they do not all fit at their width they share the room, their labels cut.
    const bool headerScore = !shape.versus && at.score.x1 > at.score.x0;
    const float end = headerScore ? at.score.x0 - card::Space * s : right, start = (std::min)(left + in.lead, end);
    // A card with a strip holds its buttons there, none on its line.
    const std::size_t count = in.content.strip ? 0 : in.buttons.size();
    float wanted = count ? (count - 1) * card::Between * s : 0;
    for (std::size_t i = 0; i < count; ++i) wanted += in.buttons[i];
    const float room = end - start, share = count ? (std::max)(0.f, (room - (count - 1) * card::Between * s) / count) : 0;
    float x = end;
    at.buttons.resize(count);
    for (std::size_t i = count; i-- > 0;) {
        const float w = wanted <= room ? in.buttons[i] : share;
        at.buttons[i] = {x - w, at.head.y0, x, at.head.y1};
        x -= w + card::Between * s;
    }
    const float wordsEnd = count ? (std::max)(start, at.buttons.front().x0 - card::Space * s) : end;
    at.words = {start, at.head.y0, wordsEnd, at.head.y1};
    if (in.content.banner) at.banner = {left, bottom, right, bottom + card::Banner * s};
    if (in.content.strip) {
        at.strip = {left, b.y1 - (card::Foot + card::Strip) * s, right, b.y1 - card::Foot * s};
        // Equal buttons, as wide as the widest label wants and at least
        // StripButton, centred in the card; where the card is too narrow for
        // that they share its whole width.
        const std::size_t n = in.buttons.size();
        const float gap = card::Between * s, share = n ? (std::max)(0.f, (inner - (n - 1) * gap) / n) : 0.f;
        float each = card::StripButton * s;
        for (const float want : in.buttons) each = (std::max)(each, want);
        each = (std::min)(each, share);
        const float start = left + (inner - (n ? n * each + (n - 1) * gap : 0.f)) * .5f;
        at.buttons.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            const float x0 = start + i * (each + gap);
            at.buttons[i] = {x0, at.strip.y0, x0 + each, at.strip.y1};
        }
    }
    return at;
}
} }
