#pragma once
// What leads a member's name in the room: their country's flag, then, in a
// public room, their class as USF4's own emblem (faint while it is
// unsettled), or "?" while their rating places and Ember's flame "DEV" mark
// for its developers. A player without a badge shows nothing. A product with
// ranks of its own (Branding::rankingClasses) shows its game's rank instead.
// A supporter's heart is not among the marks that lead the name: it follows
// the name or the class emblem (DrawSupporter).
#include "../common/Country.hxx"
#include "../common/SkillBadge.hxx"
#include <imgui.h>
#include <string>

namespace sf4e { namespace ui {
struct NameMarks {
    CountryCode country;
    SkillBadge badge;
    // Holds Ember's supporter role; drawn by whoever lays the line out, never by DrawNameMarks.
    bool supporter = false;
};
struct DrawnMarks {
    // The room the marks took, gaps included; 0 for none.
    float width = 0;
    // The country's or the class's name while the pointer is on its mark.
    std::string tip;
};
// A class by its band, 1 to SkillBadge::Classes: the game's letters (D to A+)
// or the crown's name in the catalog, or the product's own rank
// (Branding::rankingClasses); empty for none.
std::string ClassName(std::uint8_t band);
// The same as a chart's column label, as the site's: the letters, M and GM.
std::string ClassShort(std::uint8_t band);
// The room the marks take beside text of `fontSize`: only the marks whose art
// has loaded, so a name centred with them is centred as drawn.
float NameMarksWidth(const NameMarks& marks, float fontSize);
// The marks on a line of text of `fontSize` whose top is `textTop`, from `x`.
DrawnMarks DrawNameMarks(ImDrawList* drawList, float x, float textTop, float fontSize, const NameMarks& marks);
// The side of the class emblem beside text of `fontSize`.
float EmblemSide(float fontSize);
// The supporter's heart for a class emblem `emblem` tall: its width (0.8 of the emblem, square), and drawn with
// the emblem's top left at `at`, centred on the emblem's height, in the light accent (the "Main" chip's), with
// "Ember supporter" as its tooltip while the pointer is on it. Returns its width.
float SupporterWidth(float emblem);
float DrawSupporter(ImDrawList* drawList, ImVec2 at, float emblem);
// A badge alone, as the match HUD draws it on its own scale: `side` tall, a
// pill's word in `font`, no gap and no tooltip. Its width, 0 when nothing
// draws (no badge, or a class whose emblem has not loaded).
float BadgeWidth(const SkillBadge& badge, float side, ImFont* font);
// Draws it with its top left at `at`; returns its width.
float DrawBadge(ImDrawList* drawList, ImVec2 at, float side, ImFont* font, const SkillBadge& badge);
} }
