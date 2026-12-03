#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "RandomPool.hxx"

namespace sf4e { namespace selection {
constexpr int VersusStageCount = 28;
struct Stage { int id; const char* code; const char* name; };
// IDs are native table offsets, not grid positions. 22/23 are bonus rounds.
const std::array<Stage, VersusStageCount>& StageList();
// A stock versus stage, or nullptr (a custom stage has no catalog entry: see StageCode).
const Stage* FindStage(std::int64_t nativeId);
// A stock versus stage or a well-formed custom stage id: the check for values from the network and the room host.
// It allocates nothing and does not need the stage installed.
bool ValidStage(std::int64_t id);
// A valid stage id stays; anything else becomes 0.
int NormalizeStage(std::int64_t nativeId);
// Custom stages, added by a separate setup program (Ember never downloads anything): any three-character code of
// capital letters and digits that isn't one of the game's (C12, D05, XYZ ...), its files battle\stage\STG_<code>.emz.
// The code is the stage's id, its characters packed ('C' << 16 | '1' << 8 | '2'), so a custom stage travels as one
// number like any other. A PC without it shows its fallback, a stock stage chosen by rule. Random can land on one P1
// has installed (P1 resolves Random), and the other side then sees it or its fallback, as if it had been picked.
int CustomStageId(const char* code);   // -1 for anything but a custom code
bool IsCustomStage(std::int64_t id);
int CustomStageFallback(std::int64_t id);
// A valid stage's three-letter code (TRN, C12 ...), or "" for anything else.
std::string StageCode(std::int64_t id);
// A local choice only, like the 255 sentinel used for personal action and win
// quote. P1 resolves it to a catalog stage before the stage is sent, so it is
// never valid on the wire and FindStage, NormalizeStage and ReadStage reject it.
constexpr int RandomStageId = 255;
bool IsRandomStage(std::int64_t id);
// A valid stage id or RandomStageId stays; anything else becomes 0.
int NormalizeStageChoice(std::int64_t id);
// Random becomes the stage picked by roll among the pool's stages (the custom ones installed here among them); any
// other choice is normalized.
int ResolveStage(int choice, std::uint32_t roll, const RandomPool& pool = RandomPool(), const std::vector<int>& installedCustoms = std::vector<int>());
} }
