#pragma once
#include "../common/GameCatalog.hxx"
namespace sf4e { namespace ui {
// The picture a room shows for a fighter (Settings › Room layout › Pictures):
// the fighter's whole figure in the costume and colour the player wears (the
// default), or the game's own select-screen portrait.
enum class FighterArt { Portrait, Character };
// A fighter as a room draws them. Characters shows the costume and colour; a
// look not known (-1) is drawn in the original outfit.
struct FighterPicture {
    int fighter = -1;
    FighterArt art = FighterArt::Portrait;
    int costume = 0, color = 0;
};
// One of a pick's fighters (ember::Lineup) as a room draws them.
inline FighterPicture PictureOf(const ember::LineupFighter& fighter, FighterArt art) {
    return {fighter.fighter, art, fighter.costume, fighter.color};
}
// The way a seat's fighter faces: the art faces right, so player 1 keeps it and
// a pair's player 2 (`side` 1) is mirrored to face them, as the game sides them.
enum class Facing { Right, Left };
inline Facing SeatFacing(bool paired,int side){return paired&&side==1?Facing::Left:Facing::Right;}
} }
