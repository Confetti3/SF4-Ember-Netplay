#pragma once
// A pick's lineup on screen (docs/design/TEAM_SEAT.md): the fighters a pick
// shows (ember::Lineup), as one picture and one name. A team of two is two
// equal faces side by side, the point first from the seat's own side, and is
// named lead first, "Ryu & Ken". A lineup of one (SF4, SFV) draws and says
// exactly what a single fighter always did.
#include "FighterArt.hxx"
#include "TableCardShape.hxx"
#include "V2.hxx"
#include "../common/GameCatalog.hxx"
#include <imgui.h>
#include <string>

namespace sf4e { namespace room { struct Member; } }
namespace sf4e { namespace ui {

// A member's fighter as the room shows it, with the costume, colour and Ultra
// they shared (-1 where not), and the fighters that pick shows (`lineup`).
// This PC's own member shows this PC's own pick, so it is right as it changes.
// random: the local player's own Random pick, named "Random · Ryu" at their seat.
struct SeatLook {
    int fighter=-1, costume=-1, color=-1, ultra=-1;
    bool picked=false, random=false;
    ember::Lineup lineup=ember::OneFighter(-1,0,0);
};
// A member's pick as the room shares it (room::Member's fighter and the
// fields after it): picked once they shared a fighter. Its lineup reads a
// costume or colour not shared as the original, and a partner named by an
// Ultra not shared as none (-1). Not picked, it is nobody.
SeatLook SharedLook(const room::Member& member);
// A pick this PC holds whole (its own): its lineup has every field of it.
SeatLook HeldLook(const selection::Pick& pick);
// The one fighter that stands for a player who has shared no pick: their
// main, or nobody (-1).
SeatLook StandIn(int fighter);
// Whether a pick's words name an Ultra beside its fighters: only in a game
// whose fighters have more than one, and never for a team, whose second
// fighter is its partner and named with it.
bool NamesUltra(const ember::Lineup& lineup);

// The square of a lineup's `index`th fighter (lead first) in `faces`, the
// lineup's picture (table_card::FacesWidth wide, as tall as a face): its
// fighters side by side FaceBetween apart, the lead where the seat starts.
// Facing right (a seat on the left, a stacked seat, a row) they run left to
// right, [point][partner]; facing left (a versus card's second seat) right to
// left, so each player's point is outermost and the partners meet the score.
// A lineup of one (`count` 1) is `faces` itself.
v2::Box FaceSquare(const v2::Box& faces,int index,int count,Facing facing,float s);
// Each of the lineup's fighters as a flat portrait in its square of `faces`
// (a Members row's, a post-match row's) on `backing`, facing right as every
// portrait does; a partner not shared is the backing alone. One fighter fills
// `faces`, as ever.
void DrawLineupPortraits(const v2::Box& faces,const ember::Lineup& lineup,FighterArt art,ImU32 backing,float s);
// The lineup's fighters by name, lead first: "Ryu" for one, "Ryu & Ken"
// (room.lineup_names) for a team, the lead alone while its partner is not
// shared. For a lineup whose lead the catalog has.
std::string LineupName(const ember::Lineup& lineup);

} }
