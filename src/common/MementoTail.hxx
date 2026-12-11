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

constexpr std::uint64_t AlignUp(std::uint64_t offset, std::uint64_t alignment) {
    return (offset + alignment - 1) / alignment * alignment;
}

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

    // The arrays in the `room` bytes at `tail`. False, placing nothing, when
    // they do not fit, so nothing is ever read or written past the room.
    bool Place(std::uint8_t* tail, std::uint64_t room, Entries<First>& first, Entries<Second>& second) const {
        return PlaceIn(tail, room, first, second);
    }
    bool Place(const std::uint8_t* tail, std::uint64_t room,
        Entries<const First>& first, Entries<const Second>& second) const {
        return PlaceIn(tail, room, first, second);
    }

private:
    template <class Byte, class F, class S>
    bool PlaceIn(Byte* tail, std::uint64_t room, Entries<F>& first, Entries<S>& second) const {
        if (!tail || Bytes() > room) return false;
        first = { reinterpret_cast<F*>(tail), firstCount };
        second = { reinterpret_cast<S*>(tail + SecondOffset()), secondCount };
        return true;
    }
};

} }
