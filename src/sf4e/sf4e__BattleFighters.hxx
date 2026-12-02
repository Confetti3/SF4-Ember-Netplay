#pragma once
// The battle's two fighters, read from the battle's characters: Training
// moves them and turns its recordings by where they stand, and replay
// takeover's dummy blocks away from the player's fighter.
#include <array>

#include "../training/FighterPlacement.hxx"
#include "../training/HitBoxes.hxx"

namespace Dimps { namespace Game { namespace Battle { struct System; namespace Chara { struct Actor; } } } }

namespace sf4e { namespace battle {
// Each fighter's actor, null for one not in the battle.
std::array<Dimps::Game::Battle::Chara::Actor*, 2> ReadActors(Dimps::Game::Battle::System* system);
// Each fighter's root position (x, y, z) as the engine keeps it, null for one
// not in the battle.
training::FighterRoots ReadRoots(Dimps::Game::Battle::System* system);
// The boxes the game tests this frame, the bones between body parts, and the
// camera they are drawn with. Game thread, in a fight.
training::BoxView ReadBoxes(Dimps::Game::Battle::System* system);
// Puts both fighters at x and the camera between them, as a round start
// does; neither moves when either is not in the battle. Writing the root x
// alone is undone by the next frame's push and screen clamp.
bool PlaceFighters(Dimps::Game::Battle::System* system, const float (&x)[2]);
} }
