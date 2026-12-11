#pragma once

#include <cstdint>

namespace sf4e { namespace memento {

// Entries of an engine array kept in a memento: only the live ones, packed,
// in place of a fixed array sized for the engine's maximum.
template <class T>
struct Entries {
    T* data;
    std::uint32_t count;
};

// The System memento's tail entries besides the GFx actions (one is
// gfx::ActionBytes, the pool's stride): one task as the memento keeps it is
// the task's own memento, 0x82 bytes (the 0x60-byte task, two 0x10-byte
// functor buffers and their two flags, all byte-aligned), then 0x20 bytes of
// its private data (0x5DA300). The game build asserts every tail entry size
// against the real structs (sf4e__Game__Battle__System__Memento.cxx).
constexpr std::uint64_t kTaskMementoBytes = 0x82;
constexpr std::uint64_t kTaskEntryBytes = kTaskMementoBytes + 0x20;

constexpr std::uint64_t AlignUp(std::uint64_t offset, std::uint64_t alignment) {
    return (offset + alignment - 1) / alignment * alignment;
}

// A memento slot of `bytes` (memento::SlotBytes, zero for a pointer that does
// not start a slot) whose first `fixedBytes` are the memento's fixed part,
// followed by a packed tail.
struct TailSlot {
    std::uint64_t bytes;
    std::uint64_t fixedBytes;

    // The fixed part lies in the slot, and with it the counts a record keeps
    // there; a restore reads them only once this holds.
    constexpr bool HoldsFixed() const { return bytes >= fixedBytes; }
};

// Two packed arrays after a memento's fixed part: the first, then the second
// at its own alignment. The counts are the only layout. Sizing, record and
// restore all place the arrays from them, so the record writes its counts
// into the fixed part and the restore reads them back from there.
template <class First, class Second>
struct PackedPair {
    std::uint32_t firstCount;
    std::uint32_t secondCount;

    constexpr std::uint64_t SecondOffset() const {
        return AlignUp(std::uint64_t(firstCount) * sizeof(First), alignof(Second));
    }
    constexpr std::uint64_t Bytes() const {
        return SecondOffset() + std::uint64_t(secondCount) * sizeof(Second);
    }
    // The bytes of a slot that holds a fixed part of `fixedBytes` and these
    // arrays: what to size a memento with, and the end of what a record lays
    // out in a slot they fit in.
    constexpr std::uint64_t SlotBytesFor(std::uint64_t fixedBytes) const {
        return fixedBytes + Bytes();
    }
    // The slot holds its fixed part and these arrays after it. A key whose
    // slot does not is initialized again before a record.
    constexpr bool FitsIn(TailSlot slot) const {
        return slot.HoldsFixed() && Bytes() <= slot.bytes - slot.fixedBytes;
    }

    // The arrays after the fixed part of the slot at `base`. False, placing
    // nothing, unless they fit in it, so nothing is read or written past it.
    bool Place(std::uint8_t* base, TailSlot slot, Entries<First>& first, Entries<Second>& second) const {
        return PlaceIn(base, slot, first, second);
    }
    bool Place(const std::uint8_t* base, TailSlot slot,
        Entries<const First>& first, Entries<const Second>& second) const {
        return PlaceIn(base, slot, first, second);
    }

private:
    template <class Byte, class F, class S>
    bool PlaceIn(Byte* base, TailSlot slot, Entries<F>& first, Entries<S>& second) const {
        if (!base || !FitsIn(slot)) return false;
        Byte* tail = base + slot.fixedBytes;
        first = { reinterpret_cast<F*>(tail), firstCount };
        second = { reinterpret_cast<S*>(tail + SecondOffset()), secondCount };
        return true;
    }
};

} }
