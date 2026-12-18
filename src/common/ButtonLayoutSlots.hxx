#pragma once
#include "ButtonLayout.hxx"
#include "PadBindingRecords.hxx"

namespace sf4e { namespace gamepads {
// What Ember keeps in a slot's fight table: the ten layout buttons and the
// system buttons (View) whose function is set; an unset one is the game's.
struct SlotTable {
    ButtonLayout buttons{};
    SystemFights system{};
    bool operator==(const SlotTable& other) const { return buttons == other.buttons && system == other.system; }
    bool operator!=(const SlotTable& other) const { return !(*this == other); }
};
// Reads every entry, so each system button reads as set: what the slot holds.
inline bool ReadSlot(const PadBindingRecords& records, unsigned slot, SlotTable& layout) {
    const auto* table = records.FightTable(slot);
    if (!table) return false;
    for (unsigned i = 0; i < layout.buttons.size(); ++i) layout.buttons[i] = table[LayoutBits[i]];
    for (unsigned i = 0; i < SystemButtonCount; ++i) layout.system[i] = table[SystemButtons[i].bit];
    return true;
}
// The slot's ten buttons as Ember edits them (a layout's start). The game copy a restore needs is ReadSlot's, with every bit.
inline bool ReadFightSlot(const PadBindingRecords& records, unsigned slot, ButtonLayout& layout) {
    SlotTable read;
    if (!ReadSlot(records, slot, read)) return false;
    layout = FightFunctions(read.buttons);
    return true;
}
// Writes the ten buttons and only the set system buttons.
inline bool WriteSlot(const PadBindingRecords& records, unsigned slot, const SlotTable& layout) {
    auto* table = records.FightTable(slot);
    if (!table || slot >= 4) return false;
    for (unsigned i = 0; i < layout.buttons.size(); ++i) table[LayoutBits[i]] = layout.buttons[i];
    for (unsigned i = 0; i < SystemButtonCount; ++i) if (layout.system[i]) table[SystemButtons[i].bit] = *layout.system[i];
    return true;
}
// A layout as written over the game's table: a system button it leaves unset gets the game's function back.
inline SlotTable Over(SlotTable layout, const SlotTable& game) {
    for (unsigned i = 0; i < SystemButtonCount; ++i) if (!layout.system[i]) layout.system[i] = game.system[i];
    return layout;
}
struct LayoutPlacement { Identity identity; SlotTable table; std::uint32_t instance = 0; };
struct LayoutOwner { Identity identity; SlotTable table, gameCopy; std::uint32_t instance = 0; };
using LayoutOwners = std::array<std::optional<LayoutOwner>, 4>;
using LayoutPlacements = std::array<std::optional<LayoutPlacement>, 4>;
// The game's own table for a slot: the copy kept while a layout owns the slot, else the slot as it stands; empty when unread.
inline SlotTable GameTable(const LayoutOwners& owners, const PadBindingRecords& records, unsigned slot) {
    SlotTable game;
    if (slot < owners.size() && owners[slot]) game = owners[slot]->gameCopy;
    else ReadSlot(records, slot, game);
    return game;
}
// The table a stored layout puts in a slot over the game's own: a button it gives no attack keeps the game's other
// functions (WithGameFunctions). In offline Training the Training actions' buttons leave the fight (TrainingTable).
inline SlotTable PlacedTable(const StoredLayout& layout, const SlotTable& game, bool training) {
    const auto buttons = WithGameFunctions(layout.buttons, game.buttons);
    return {training ? TrainingTable(buttons, layout.bound) : buttons, layout.system};
}
enum class LayoutSource { Layout, GameCopy };
struct SlotWrite { unsigned slot; LayoutSource source; bool copyFirst; };
inline std::vector<SlotWrite> SlotWritePlan(const LayoutOwners& owners, const LayoutPlacements& placements,
    const std::array<bool, 4>& occupied) {
    std::vector<SlotWrite> writes;
    for (unsigned slot = 0; slot < 4; ++slot) {
        if (!occupied[slot]) continue;
        const auto& owner = owners[slot]; const auto& next = placements[slot];
        if (next && (!owner || !Same(owner->identity, next->identity) || owner->table != next->table || owner->instance != next->instance))
            writes.push_back({slot, LayoutSource::Layout, !owner});
        else if (!next && owner) writes.push_back({slot, LayoutSource::GameCopy, false});
    }
    return writes;
}
// Transactional bounds check: a bad vector cannot partially apply a plan.
inline bool ApplySlotWrites(LayoutOwners& owners, const LayoutPlacements& placements,
    const std::vector<SlotWrite>& writes, const PadBindingRecords& records) {
    for (const auto& write : writes) if (write.slot >= 4 || !records.FightTable(write.slot)) return false;
    for (const auto& write : writes) {
        auto& owner = owners[write.slot];
        if (write.source == LayoutSource::GameCopy) { WriteSlot(records, write.slot, owner->gameCopy); owner.reset(); }
        else {
            const auto copy = GameTable(owners, records, write.slot);
            const auto& next = *placements[write.slot];
            WriteSlot(records, write.slot, Over(next.table, copy));
            owner = LayoutOwner{next.identity, next.table, copy, next.instance};
        }
    }
    return true;
}
inline bool RestoreGameLayouts(LayoutOwners& owners, const PadBindingRecords& records) {
    std::vector<SlotWrite> writes;
    for (unsigned slot = 0; slot < owners.size(); ++slot)
        if (owners[slot]) writes.push_back({slot, LayoutSource::GameCopy, false});
    return ApplySlotWrites(owners, {}, writes, records);
}
// The two game paths that rewrite the binding records' tables after startup:
// its button screen (OptionUIController) and its .ctrlsav loader (0x51BC30,
// run on each visit to the title screen).
enum class GameTableUse { ButtonScreen, ConfigLoad };
// While one of those paths runs, the game works on its own tables: Open writes
// every owned slot's gameCopy back, and Close takes what the game left there
// as the new gameCopy, whatever it is, then writes the layouts again. This is
// the only way an owned slot's gameCopy changes after it is first saved.
class GameTableSwap {
public:
    // Refused while another use holds the tables; that use's Close reclaims them.
    bool Open(GameTableUse use, const LayoutOwners& owners, const PadBindingRecords& records) {
        if (use_ || !Owned(owners, records)) return false;
        for (unsigned slot = 0; slot < 4; ++slot) if (owners[slot]) WriteSlot(records, slot, owners[slot]->gameCopy);
        use_ = use;
        return true;
    }
    bool Close(LayoutOwners& owners, const PadBindingRecords& records) {
        if (!use_ || !Owned(owners, records)) return false;
        for (unsigned slot = 0; slot < 4; ++slot) if (auto& owner = owners[slot]) {
            ReadSlot(records, slot, owner->gameCopy);
            WriteSlot(records, slot, Over(owner->table, owner->gameCopy));
        }
        use_.reset();
        return true;
    }
    std::optional<GameTableUse> Use() const { return use_; }
private:
    // Transactional bounds check, as in ApplySlotWrites.
    static bool Owned(const LayoutOwners& owners, const PadBindingRecords& records) {
        for (unsigned slot = 0; slot < 4; ++slot) if (owners[slot] && !records.FightTable(slot)) return false;
        return true;
    }
    std::optional<GameTableUse> use_;
};
} }
