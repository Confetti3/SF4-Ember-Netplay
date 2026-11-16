// Where a player's name line puts the supporter's heart (src/ui/NameLine.hxx): after the class emblem, or after the name
// when there is none, never over anything, never shortening the name, and the first part to give way on a tag.
#include "../ui/NameLine.hxx"
#include <cstdio>
#include <initializer_list>

int main() {
    using namespace sf4e::ui::name_line;
    int failures = 0;
    const auto check = [&](bool ok, const char* what) { if (!ok) { ++failures; std::printf("FAIL: %s\n", what); } };
    const float gap = 8, emblem = 22, heart = HeartSide(emblem), name = 100, room = 300;

    check(heart > 17.5f && heart < 17.7f, "the heart is not 0.8 of the emblem");

    // A card line with a class: name, emblem, heart, each after the last and none over another.
    auto span = LayCardLine(room, name, false, emblem, heart, gap);
    check(span.emblemAt == name + gap, "the emblem does not follow the name");
    check(span.heartAt == span.emblemAt + emblem + gap, "the heart does not follow the class emblem");
    check(span.heartAt + heart <= room, "the heart passes the line");
    // With the Developer mark, wider than a class emblem, it follows that mark just the same.
    span = LayCardLine(room, name, false, 2 * emblem, heart, gap);
    check(span.heartAt == name + gap + 2 * emblem + gap, "the heart does not follow the Developer mark");
    // No class: after the name.
    span = LayCardLine(room, name, false, 0, heart, gap);
    check(span.emblemAt < 0 && span.heartAt == name + gap, "with no class the heart does not follow the name");
    // No heart: the line is the one there was.
    span = LayCardLine(room, name, false, emblem, 0, gap);
    check(span.heartAt < 0 && span.emblemAt == name + gap, "a player who is no supporter has a heart");

    // The name's room is the same with and without the heart: it is never shortened for it.
    check(CardNameRoom(room, emblem, gap) == room - emblem - gap && CardNameRoom(room, 0, gap) == room && CardNameRoom(10, emblem, gap) == 0,
        "the name's room is not what the emblem leaves");
    // Too narrow for the heart: it gives way, the emblem and the whole name stay.
    const float narrow = name + gap + emblem + gap + heart - 1;
    span = LayCardLine(narrow, name, false, emblem, heart, gap);
    check(span.heartAt < 0 && span.emblemAt == name + gap, "the heart does not give way to a narrow line");
    span = LayCardLine(narrow + 1, name, false, emblem, heart, gap);
    check(span.heartAt >= 0, "the heart gives way on a line it fits");
    // A name that was cut leaves no room to speak of: no heart.
    span = LayCardLine(room, name, true, emblem, heart, gap);
    check(span.heartAt < 0, "the heart stands beside a cut name");

    // A tag: name, heart, title, status. titleWidth and statusWidth include their gaps, the heart's slot is its width and a gap.
    const float slot = heart + gap, title = 60 + gap, status = 40 + gap;
    auto tag = LayTagLine(name, 400, title, status, slot, true, true, false);
    check(tag.status && tag.title && tag.heart && tag.nameMax == 400 - title - status, "a roomy tag does not show all of it");
    // Nothing but the name: the heart takes what is left.
    tag = LayTagLine(name, name + slot, 0, 0, slot, false, false, false);
    check(tag.heart, "the heart does not fit exactly");
    tag = LayTagLine(name, name + slot - 1, 0, 0, slot, false, false, false);
    check(!tag.heart && tag.nameMax == name + slot - 1, "the heart shortens the name or stays when it does not fit");
    // The heart goes before the status and the title: short by the heart alone, the status stays.
    tag = LayTagLine(name, name + status + slot - 1, 0, status, slot, false, true, false);
    check(tag.status && !tag.heart, "the heart did not give way before the status");
    tag = LayTagLine(name, name + title + status + slot - 1, title, status, slot, true, true, false);
    check(tag.title && tag.status && !tag.heart, "the heart did not give way before the title");
    // Short of the status too: the status gives way and the heart does not stand over its gap.
    tag = LayTagLine(name, name + status - 1, 0, status, slot, false, true, false);
    check(!tag.status && !tag.heart && tag.nameMax == name + status - 1, "the heart stands where the status gave way");
    tag = LayTagLine(name, name + status - 1, 0, status, 0, false, true, false);
    check(!tag.status && tag.nameMax == name + status - 1, "no heart changed what the status does");
    // The name is the same with the heart and without it, whatever else gives way.
    for (const float width : {120.f, 150.f, 180.f, 220.f, 400.f}) {
        const auto with = LayTagLine(name, width, title, status, slot, true, true, false);
        const auto without = LayTagLine(name, width, title, status, 0, true, true, false);
        check(with.status == without.status && with.title == without.title && with.nameMax == without.nameMax, "the heart changed what else is shown or the name's room");
    }
    // A second line for the title and status takes none of the first: only the name and the heart share it.
    tag = LayTagLine(name, name + slot, title, status, slot, true, true, true);
    check(tag.status && tag.title && tag.heart && tag.nameMax == name + slot, "a two-line tag counts its second line on the first");

    std::printf(failures ? "%d failures\n" : "name line: all checks passed\n", failures);
    return failures != 0;
}
