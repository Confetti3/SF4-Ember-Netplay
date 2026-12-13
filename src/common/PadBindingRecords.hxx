#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace sf4e { namespace gamepads {
// The native vector's bounds are validated before any record is addressed.
// Both tables hold 32 dwords indexed by physical bit, each the game functions
// that bit triggers: the fight table in fights, the menu table in the game's
// menus (0x511E70 reads one or the other by System+0x08).
class PadBindingRecords {
public:
    static constexpr unsigned Stride = 0x27C, FightOffset = 0x17C, MenuOffset = 0x1FC;
    PadBindingRecords(void* begin = nullptr, void* end = nullptr) : begin_(static_cast<unsigned char*>(begin)), end_(static_cast<unsigned char*>(end)) {}
    std::uint32_t* FightTable(unsigned device) const { return Table(device, FightOffset); }
    std::uint32_t* MenuTable(unsigned device) const { return Table(device, MenuOffset); }
private:
    std::uint32_t* Table(unsigned device, unsigned offset) const {
        const auto begin = reinterpret_cast<std::uintptr_t>(begin_), end = reinterpret_cast<std::uintptr_t>(end_);
        if (!begin || device >= 12 || end < begin || end - begin < (device + 1) * Stride) return nullptr;
        return reinterpret_cast<std::uint32_t*>(begin_ + device * Stride + offset);
    }
    unsigned char* begin_;
    unsigned char* end_;
};

// Which table the game's pad update (0x512180) maps a side's buttons through,
// Pad::System+0x08, read once per update. A row of the game's button screen
// that presses several buttons (Focus attack, Red Focus, 3P, 3K) is in the
// fight table alone: the menu table holds one function per button.
constexpr int FightMapping = 0, MenuMapping = 1;

// A fight Ember runs where the game maps for its menus (a replay taken over)
// borrows the fight tables for as long as it lasts, then puts back what it
// found. Held on every update of that fight, so a mapping the game changed
// meanwhile is the fight's again by the next one.
class FightMappingLoan {
public:
    void Hold(int& mapping) {
        if (!found_) { found_ = true; was_ = mapping; }
        mapping = FightMapping;
    }
    void Return(int& mapping) {
        if (!found_) return;
        mapping = was_;
        found_ = false;
    }
    bool Held() const { return found_; }
private:
    bool found_ = false;
    int was_ = FightMapping;
};
} }
