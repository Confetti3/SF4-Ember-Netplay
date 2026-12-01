#pragma once
// Where the parts of a player's name line lie, from their widths alone (no font,
// so a test lays one out): the supporter's heart (the mark of a player who holds
// Ember's supporter role) is the part that gives way first. It is drawn only when the name stands whole
// and everything else on the line, the heart too, fits; the name is never cut
// for it, and nothing else gives way for it.
namespace sf4e { namespace ui { namespace name_line {

// The heart is this much of the class emblem's size.
constexpr float HeartScale = .8f;
inline float HeartSide(float emblem) { return emblem * HeartScale; }

// A card's player line: the name, the class emblem after it, the heart after the
// emblem (after the name when there is no emblem). The room the name may take.
inline float CardNameRoom(float room, float emblem, float gap) {
    const float left = room - (emblem > 0 ? emblem + gap : 0);
    return left > 0 ? left : 0;
}
// Offsets from the name's left edge; -1 for a part that is not drawn. `nameWidth` is the name as drawn,
// `nameCut` that it was shortened to fit; `emblem` and `heart` are widths, 0 for none.
struct CardSpan { float emblemAt = -1, heartAt = -1; };
inline CardSpan LayCardLine(float room, float nameWidth, bool nameCut, float emblem, float heart, float gap) {
    CardSpan span;
    float end = nameWidth;
    if (emblem > 0) { span.emblemAt = end + gap; end = span.emblemAt + emblem; }
    if (heart > 0 && !nameCut && end + gap + heart <= room) span.heartAt = end + gap;
    return span;
}

// A tag's line (v2::Tag): flag and class lead, then the name, the heart, the title and the status. Status goes first
// when the line is short, then the title; the heart goes before either, so it stands only when the title and status
// that exist stand too. The name is cut only to what the rest leave, the heart never among them. `titleWidth` and `statusWidth` each include their gap; `heartWidth` is the heart and its gap, 0
// for none; `twoLines` puts the title and status on a second line, where they take no room here.
struct TagSpan {
    bool status = false, title = false, heart = false;
    float nameMax = 0;
};
inline TagSpan LayTagLine(float nameWidth, float nameRoom, float titleWidth, float statusWidth, float heartWidth, bool hasTitle, bool hasStatus, bool twoLines) {
    TagSpan span;
    span.status = hasStatus && (twoLines || nameWidth + titleWidth + statusWidth <= nameRoom);
    span.title = hasTitle && (twoLines || nameWidth + titleWidth + (span.status ? statusWidth : 0) <= nameRoom);
    const float beside = (!twoLines && span.title ? titleWidth : 0) + (!twoLines && span.status ? statusWidth : 0);
    span.nameMax = nameRoom - beside;
    // The heart stands only beside a whole line: the title and the status that exist both shown, and room left for it.
    span.heart = heartWidth > 0 && (!hasTitle || span.title) && (!hasStatus || span.status) && nameWidth + beside + heartWidth <= nameRoom;
    return span;
}

} } }
