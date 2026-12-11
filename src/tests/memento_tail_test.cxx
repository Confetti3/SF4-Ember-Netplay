// The System memento keeps the live GFx actions and update tasks packed after
// its fixed part (memento::PackedPair): the counts alone place both arrays,
// so sizing, record and restore agree, and a slot too small for the counts is
// refused without handing out anything.
#include <cstdint>
#include <cstring>
#include <vector>

#include "../common/GfxActionPoolState.hxx"
#include "../common/MementoGuards.hxx"
#include "../common/MementoTail.hxx"
#include "test_support.hxx"

namespace mt = sf4e::memento;

// The sizes of the real entries, which the game build asserts against the
// real structs: an IEmSpriteAction and a task entry.
struct Action { char pad[sf4e::gfx::ActionBytes]; };
struct TaskEntry { char pad[mt::kTaskEntryBytes]; };
// A second array that needs alignment, to check where it is placed.
struct Aligned { std::uint32_t word; char tag; };

using Tail = mt::PackedPair<Action, TaskEntry>;

// The System memento's fixed part today: the engine's 0x700 bytes and
// Ember's 0x755c.
constexpr std::uint64_t kFixed = 0x700 + 0x755c;

static Tail Counts(std::uint32_t actions, std::uint32_t tasks) {
    Tail tail;
    tail.firstCount = actions;
    tail.secondCount = tasks;
    return tail;
}

static void TestLayout() {
    CHECK(sizeof(Action) == 0x260 && sizeof(TaskEntry) == 0xA2);
    CHECK(Counts(0, 0).Bytes() == 0);
    CHECK(Counts(1, 0).Bytes() == sizeof(Action));
    CHECK(Counts(0, 1).Bytes() == sizeof(TaskEntry));
    CHECK(Counts(3, 5).SecondOffset() == 3 * sizeof(Action));
    CHECK(Counts(3, 5).Bytes() == 3 * sizeof(Action) + 5 * sizeof(TaskEntry));
    CHECK(Counts(3, 5).SlotBytesFor(kFixed) == kFixed + Counts(3, 5).Bytes());
    // The engine maximums, as the fixed arrays held them.
    CHECK(Counts(0x44c, 0x400).Bytes() == 0x44cull * 0x260 + 0x400ull * 0xA2);
    // The second array starts at its own alignment.
    mt::PackedPair<char, Aligned> odd;
    odd.firstCount = 3;
    odd.secondCount = 2;
    CHECK(odd.SecondOffset() == mt::AlignUp(3, alignof(Aligned)));
    CHECK(odd.SecondOffset() % alignof(Aligned) == 0);
    CHECK(odd.Bytes() == odd.SecondOffset() + 2 * sizeof(Aligned));
}

// The slot's own boundaries, as the System memento meets them: a slot one
// byte short of the fixed part, exactly the fixed part with an empty or a
// non-empty tail, and a tail that fills the room exactly or misses by one.
static void TestSlotBoundaries() {
    const Tail empty = Counts(0, 0);
    const Tail some = Counts(2, 3);
    std::vector<std::uint8_t> buffer(static_cast<std::size_t>(some.SlotBytesFor(kFixed)));
    mt::Entries<Action> actions{};
    mt::Entries<TaskEntry> tasks{};

    const mt::TailSlot shortOfFixed{ kFixed - 1, kFixed };
    CHECK(!shortOfFixed.HoldsFixed() && !empty.FitsIn(shortOfFixed) && !some.FitsIn(shortOfFixed));
    CHECK(!empty.Place(buffer.data(), shortOfFixed, actions, tasks));
    CHECK(!some.Place(buffer.data(), shortOfFixed, actions, tasks));
    CHECK(!actions.data && !actions.count && !tasks.data && !tasks.count);

    const mt::TailSlot fixedOnly{ kFixed, kFixed };
    CHECK(fixedOnly.HoldsFixed() && empty.FitsIn(fixedOnly) && !some.FitsIn(fixedOnly));
    CHECK(!some.Place(buffer.data(), fixedOnly, actions, tasks));
    CHECK(!actions.data && !tasks.data);
    CHECK(empty.Place(buffer.data(), fixedOnly, actions, tasks) && !actions.count && !tasks.count);
    CHECK(empty.SlotBytesFor(kFixed) == fixedOnly.bytes);

    const mt::TailSlot exact{ some.SlotBytesFor(kFixed), kFixed };
    CHECK(some.FitsIn(exact) && some.SlotBytesFor(kFixed) == exact.bytes);
    actions = {};
    tasks = {};
    CHECK(some.Place(buffer.data(), exact, actions, tasks));
    CHECK(reinterpret_cast<std::uint8_t*>(actions.data) == buffer.data() + kFixed && actions.count == 2);
    CHECK(reinterpret_cast<std::uint8_t*>(tasks.data) == buffer.data() + kFixed + some.SecondOffset() && tasks.count == 3);
    CHECK(reinterpret_cast<std::uint8_t*>(tasks.data + tasks.count) == buffer.data() + buffer.size());

    const mt::TailSlot oneShort{ some.SlotBytesFor(kFixed) - 1, kFixed };
    mt::Entries<Action> untouchedActions{};
    mt::Entries<TaskEntry> untouchedTasks{};
    CHECK(oneShort.HoldsFixed() && !some.FitsIn(oneShort));
    CHECK(!some.Place(buffer.data(), oneShort, untouchedActions, untouchedTasks));
    // No slot at all (SlotBytes is zero for a pointer that does not start one),
    // or no buffer.
    CHECK(!empty.Place(buffer.data(), mt::TailSlot{ 0, kFixed }, untouchedActions, untouchedTasks));
    CHECK(!empty.Place(static_cast<std::uint8_t*>(nullptr), exact, untouchedActions, untouchedTasks));
    CHECK(!untouchedActions.data && !untouchedActions.count && !untouchedTasks.data && !untouchedTasks.count);

    // A tail that fits never ends past its slot, so the record's zeroing up to
    // SlotBytesFor stays inside the slot the placing checked.
    const std::uint64_t sizes[] = { 0, kFixed - 1, kFixed, kFixed + 1, exact.bytes - 1, exact.bytes, exact.bytes + 100 };
    const Tail tails[] = { empty, some, Counts(1, 0), Counts(0, 1) };
    for (std::uint64_t bytes : sizes)
        for (const Tail& tail : tails) {
            const mt::TailSlot slot{ bytes, kFixed };
            CHECK(tail.FitsIn(slot) == (bytes >= tail.SlotBytesFor(kFixed)));
            if (tail.FitsIn(slot)) CHECK(tail.SlotBytesFor(kFixed) <= slot.bytes);
        }
}

// What the record writes through the placed arrays, the restore reads back
// byte for byte from the counts the record kept in the fixed part, at several
// live counts.
static void TestRoundTrip() {
    const std::uint32_t counts[][2] = { {0, 0}, {1, 1}, {0, 7}, {5, 0}, {37, 21}, {0x44c, 0x400} };
    constexpr std::uint64_t fixed = 16; // the counts, then padding
    for (const auto& count : counts) {
        const Tail recorded = Counts(count[0], count[1]);
        const mt::TailSlot slot{ recorded.SlotBytesFor(fixed), fixed };
        std::vector<std::uint8_t> memento(static_cast<std::size_t>(slot.bytes) + 64, 0xCD);
        std::memcpy(memento.data(), &recorded, sizeof(recorded));
        mt::Entries<Action> actions{};
        mt::Entries<TaskEntry> tasks{};
        CHECK(recorded.Place(memento.data(), slot, actions, tasks));
        for (std::uint32_t i = 0; i < actions.count; ++i)
            for (std::size_t b = 0; b < sizeof(Action); ++b) actions.data[i].pad[b] = static_cast<char>(i * 13 + b);
        for (std::uint32_t i = 0; i < tasks.count; ++i)
            for (std::size_t b = 0; b < sizeof(TaskEntry); ++b) tasks.data[i].pad[b] = static_cast<char>(i * 17 + b + 1);

        // The restore has only the memento and its slot.
        const std::vector<std::uint8_t> saved(memento);
        Tail header;
        std::memcpy(&header, saved.data(), sizeof(header));
        mt::Entries<const Action> readActions{};
        mt::Entries<const TaskEntry> readTasks{};
        CHECK(header.Place(static_cast<const std::uint8_t*>(saved.data()), slot, readActions, readTasks));
        CHECK(readActions.count == count[0] && readTasks.count == count[1]);
        for (std::uint32_t i = 0; i < readActions.count; ++i)
            CHECK(std::memcmp(&readActions.data[i], &actions.data[i], sizeof(Action)) == 0);
        for (std::uint32_t i = 0; i < readTasks.count; ++i)
            CHECK(std::memcmp(&readTasks.data[i], &tasks.data[i], sizeof(TaskEntry)) == 0);
        // Nothing was written past the slot.
        for (std::size_t b = static_cast<std::size_t>(slot.bytes); b < memento.size(); ++b) CHECK(memento[b] == 0xCD);

        // A header claiming more than the slot holds is refused.
        Tail damaged = header;
        damaged.secondCount += 1;
        CHECK(!damaged.Place(static_cast<const std::uint8_t*>(saved.data()), slot, readActions, readTasks));
    }
}

int main() {
    TestLayout();
    TestSlotBoundaries();
    TestRoundTrip();
    return 0;
}
