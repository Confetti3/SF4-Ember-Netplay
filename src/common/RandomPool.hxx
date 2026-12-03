#pragma once
// The Random stage pool as a value: what a player's Random may land on, kept as the stages
// taken out. Neutral code (the runtime's Ready command, the catalog's resolveStage) holds,
// copies and compares it; it needs no stage table, so this header makes none of SF4's
// stage catalog visible. The members that apply a stage rule (the constructor's check of
// ids, Contains, CanToggle, Toggle, Stages) are defined with the stage rules they use, in
// StageCatalog.cxx, which is SF4's: a game that calls them supplies its own definitions.
#include <cstdint>
#include <vector>

namespace sf4e { namespace selection {
// The Random stage pool: the stages Random may land on, the game's and the custom stages installed here alike, kept
// as the stages taken out (any number of them, by id, saved as one list). A local choice like Random itself: P1
// applies it when resolving. At least one of the game's stages always stays in: taking out the last is refused, and
// a saved list that takes them all out puts them all back. A custom stage taken out stays out while it isn't
// installed, so installing it again keeps the choice.
class RandomPool {
public:
    RandomPool() {}
    // From a saved list of the stages taken out: anything that isn't a valid stage id is dropped.
    explicit RandomPool(const std::vector<std::int64_t>& excluded);
    // A valid stage not taken out (whether a custom one is installed is the caller's to say).
    bool Contains(int id) const;
    // Whether Toggle would change the stage: false for an invalid id, and for the last game stage left in.
    bool CanToggle(int id) const;
    // Takes a stage out, or puts it back. False (nothing changed) where CanToggle is false.
    bool Toggle(int id);
    // The stages Random may land on: the game's not taken out, then the installed custom stages not taken out.
    std::vector<int> Stages(const std::vector<int>& installedCustoms) const;
    int Count(const std::vector<int>& installedCustoms) const { return static_cast<int>(Stages(installedCustoms).size()); }
    // The stages taken out, ascending: what is saved.
    const std::vector<int>& Excluded() const { return excluded_; }
    bool operator==(const RandomPool& other) const { return excluded_ == other.excluded_; }
    bool operator!=(const RandomPool& other) const { return !(*this == other); }
private:
    int StockIn() const;
    std::vector<int> excluded_;
};
} }
