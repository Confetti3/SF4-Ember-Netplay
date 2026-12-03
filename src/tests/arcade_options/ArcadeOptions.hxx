#pragma once
// PROTOTYPE, for the maintainer's choice of the Arcade board for team games (notes: ARCADE_TEAMS.md beside the
// renders). Built into UiRenderArcadeOptionsTest only: ArcadeOptionsBase.cxx is a copy of src/ui/RoomPanelArcade.cxx
// that links ahead of sf4e_ui there and hands the Arcade board to the option chosen (Choose). Nothing in the product,
// SF4 Ember or SFV Ember reads any of this.
#include "../../ui/ApplicationShell.hxx"
#include "../../ui/FighterArt.hxx"
#include "../../ui/RoomPanelBoard.hxx"
#include "../../ui/V2.hxx"
#include <string>
#include <vector>

namespace sf4e { namespace ui { namespace arcade_proto {

// Base: the board as it is today. Versus (A): one wide cabinet per match. Floor (B): the sixteen one-player cabinets,
// re-proportioned. Units (C): each match a two-player unit, one wide screen over two control panels.
enum class Option { Base, Versus, Floor, Units };
Option Chosen();
void Choose(Option option);

// What the board drew last frame: whether its floor scrolls and the least face it gave a fighter (0: none drawn).
struct Fit { bool scrolls = false; float face = 0; float width = 0, height = 0; };
Fit& LastFit();

// One frame of the board, as ApplicationShell::DrawArcadeBoard is given it.
struct OptionFrame {
    const ShellView& v;
    const std::vector<MenuEntry>& rows;
    MenuNavigation& nav;
    MenuAction& action;
    v2::Box area;
    room::RoomType type;
    FighterArt art;
    bool reveal;
};
void DrawOption(Option option, const OptionFrame& f);
// The least height the option's floor needs in `width` (ArcadeBoardHeight).
float OptionLeastHeight(Option option, const ShellView& v, float width);

// The least side a fighter's face keeps on these boards: a Members row's portrait is 38 px, the smallest pick picture
// the product already shows; 40 keeps the 128 px HUD portrait's eyes and outline.
constexpr float LeastFace = 40;

// ---- The cabinet's parts: the base's own (ArcadeOptionsBase.cxx), unchanged but for DrawCabinet's `players`.
ImU32 PairColor(std::size_t table);
ImU32 Mix(ImU32 a, ImU32 b, float t);
struct Cabinet {
    v2::Box marquee, bezel, screen, plate, panel, lower;
    float inset;
    bool detail;
};
Cabinet LayOutCabinet(v2::Box b, float s);
void GlassScanlines(ImDrawList* d, const v2::Box& lines, float alpha, float s);
SelectionImage GlassPicture(const v2::Box& glass, const FighterPicture& picture, float s);
void DrawCabinetFighter(ImDrawList* d, const v2::Box& glass, const SelectionImage& image, ImU32 tone, int ultra, float s, Facing facing, bool words = true);
void DrawGlass(ImDrawList* d, const v2::Box& bezel, const v2::Box& g, ImU32 glow, float glowStrength, int ultra, float s);
// `players` 2 draws a two-player control panel: a stick and six buttons on each half.
void DrawCabinet(ImDrawList* d, v2::Box b, const Cabinet& k, float s, ImU32 marqueeGround, ImU32 glow, float glowStrength, ImU32 edge,
                 bool seated, ImU32 kickGlow, int ultra, int players = 1);

// ---- What the options share (ArcadeOptionsCommon.cxx).
// One player's side of a match.
struct Side {
    const room::Member* m = nullptr;
    int cabinet = -1;
    SeatLook look;
    bool ready = false, crowned = false;
    int streak = 0;
};
// A table in play as the room has it: a pair, a player waiting alone, or nobody.
struct Match {
    int table = 0;
    const room::Table* t = nullptr;
    Side side[2];
    bool Paired() const { return side[0].m && side[1].m; }
    bool Empty() const { return !side[0].m && !side[1].m; }
    bool Playing() const;
    bool Deciding() const { return Paired() && t->deciding; }
};
std::vector<Match> Matches(const ShellView& v, room::RoomType type);
// The table the focused row names: a matchup's, or the table of the player at a cabinet; -1 for none.
int FocusedTable(const ShellView& v, const std::string& focus);
// The words a match's screen says between its sides: the phase, the Rematch question, or Insert coin.
std::string MatchWords(const Match& match);
// The tone a match lights its glass in: the accent while a game is under way, the text's while a pair waits, pending
// for one waiting alone, muted for nobody.
ImU32 MatchTone(const Match& match);
// A side's team as two equal faces in `faces` (table_card::FacesWidth wide, a face tall), each its own framed window on
// the glass, the point at the side's outer end (FaceSquare); `stacked` puts the point over the partner instead.
// A side that shared no pick shows two bare windows; a Random point a RANDOM band at its foot. Returns the face side.
float DrawTeam(ImDrawList* d, const v2::Box& faces, const SeatLook& look, FighterArt art, ImU32 tone, float s, Facing facing, bool stacked = false);
// The band a READY side shows at the foot of its partner's face (DrawTeam's arrangement of `team`).
void ReadyBand(ImDrawList* d, const v2::Box& team, float s, Facing facing, bool stacked = false);
// A player's tag on a plate, `right` aligned to its right end; XS, their flag where it fits.
void PlateTag(ImDrawList* d, const ShellView& v, const v2::Box& plate, const Side& side, bool right, float s);
// King of the hill's top slot over the floor: the crown, the holder's team, their tag and streak. Drawn only where the
// floor still has `need` under it; else the top slot is the gold cabinet alone. Returns the height it took.
float DrawTopSlot(const OptionFrame& f, v2::Box& area, float need);
// A side's streak, a crown (gold on the top slot) and the count, at `at` (its right end where `right`). Its width.
float StreakMark(ImDrawList* d, ImVec2 at, float size, const Side& side, ImU32 ink, bool right, bool gold = true);
// The score between a pair's sides, or VS before their first set.
std::string ScoreOrVersus(const Match& match);
constexpr float TopSlotBand = 52;
// A box's row: registers it with the navigation and the pointer (PressEntry). True while hovered.
bool PressBox(const OptionFrame& f, const MenuEntry* e, const v2::Box& b);
const MenuEntry* RowOf(const OptionFrame& f, const std::string& id);
// The row that stands for a match: its matchup, else its lone player's cabinet, else its first free cabinet.
const MenuEntry* MatchRow(const OptionFrame& f, const Match& match);
// The lines of words in a box's middle: `big` (the score) over `below`, centred.
void MiddleWords(ImDrawList* d, const v2::Box& b, const std::string& big, ImU32 bigTone, const std::string& below, ImU32 belowTone, float s);
// The cabinet's frame for a box too squat for LayOutCabinet: a thin marquee, the bezel, a plate `plate` tall and the
// panel, at fixed sizes.
Cabinet LayOutSlim(v2::Box b, float s, float marquee, float plate, float panel);
// A floor taller than its place scrolls: Begin returns the box to draw in (`need` tall), End closes the scroll.
struct FloorScroll {
    bool on = false;
    v2::Box Begin(const v2::Box& area, float need, const char* id);
    void End(const v2::Box& drawn);
};

// ---- The options (one file each).
void DrawVersus(const OptionFrame& f);
float VersusLeast(const ShellView& v, float width);
void DrawFloor(const OptionFrame& f);
float FloorLeast(const ShellView& v, float width);
void DrawUnits(const OptionFrame& f);
float UnitsLeast(const ShellView& v, float width);

} } }
