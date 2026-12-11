// The System memento keeps the live GFx actions and update tasks packed after
// its fixed part (memento::PackedPair): the counts alone place both arrays,
// so sizing, record and restore agree, and a slot too small for the counts is
// refused without handing out anything.
#include <cstdint>
#include <cstring>
#include <vector>

#include "../common/MementoTail.hxx"
#include "test_support.hxx"

namespace mt = sf4e::memento;

// The sizes of the real entries: an IEmSpriteAction (0x260) and a task entry
// (a 0x82-byte task memento plus 0x20 bytes of task data).
struct Action { char pad[0x260]; };
struct TaskEntry { char pad[0xA2]; };
// A second array that needs alignment, to check where it is placed.
struct Aligned { std::uint32_t word; char tag; };

using Tail = mt::PackedPair<Action, TaskEntry>;

static Tail Counts(std::uint32_t actions, std::uint32_t tasks) {
    Tail tail;
    tail.firstCount = actions;
    tail.secondCount = tasks;
    return tail;
}

static void TestLayout() {
    CHECK(Counts(0, 0).Bytes() == 0);
    CHECK(Counts(1, 0).Bytes() == sizeof(Action));
    CHECK(Counts(0, 1).Bytes() == sizeof(TaskEntry));
    CHECK(Counts(3, 5).SecondOffset() == 3 * sizeof(Action));
    CHECK(Counts(3, 5).Bytes() == 3 * sizeof(Action) + 5 * sizeof(TaskEntry));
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

static void TestPlace() {
    const Tail tail = Counts(2, 3);
    std::vector<std::uint8_t> slot(static_cast<std::size_t>(tail.Bytes()));
    mt::Entries<Action> actions{};
    mt::Entries<TaskEntry> tasks{};
    CHECK(tail.Place(slot.data(), slot.size(), actions, tasks));
    CHECK(reinterpret_cast<std::uint8_t*>(actions.data) == slot.data() && actions.count == 2);
    CHECK(reinterpret_cast<std::uint8_t*>(tasks.data) == slot.data() + tail.SecondOffset() && tasks.count == 3);

    // One byte short, or no tail at all: refused, and nothing handed out.
    mt::Entries<Action> untouchedActions{};
    mt::Entries<TaskEntry> untouchedTasks{};
    CHECK(!tail.Place(slot.data(), slot.size() - 1, untouchedActions, untouchedTasks));
    CHECK(!tail.Place(static_cast<std::uint8_t*>(nullptr), slot.size(), untouchedActions, untouchedTasks));
    CHECK(!untouchedActions.data && !untouchedActions.count && !untouchedTasks.data && !untouchedTasks.count);

    // Empty arrays fit in no room.
    mt::Entries<Action> noActions{};
    mt::Entries<TaskEntry> noTasks{};
    CHECK(Counts(0, 0).Place(slot.data(), 0, noActions, noTasks) && !noActions.count && !noTasks.count);
}

// What the record writes through the placed arrays, the restore reads back
// byte for byte from the same counts, at several live counts.
static void TestRoundTrip() {
    const std::uint32_t counts[][2] = { {0, 0}, {1, 1}, {0, 7}, {5, 0}, {37, 21}, {0x44c, 0x400} };
    for (const auto& count : counts) {
        const Tail recorded = Counts(count[0], count[1]);
        std::vector<std::uint8_t> slot(static_cast<std::size_t>(recorded.Bytes()) + 64, 0xCD);
        mt::Entries<Action> actions{};
        mt::Entries<TaskEntry> tasks{};
        CHECK(recorded.Place(slot.data(), slot.size(), actions, tasks));
        for (std::uint32_t i = 0; i < actions.count; ++i)
            for (std::size_t b = 0; b < sizeof(Action); ++b) actions.data[i].pad[b] = static_cast<char>(i * 13 + b);
        for (std::uint32_t i = 0; i < tasks.count; ++i)
            for (std::size_t b = 0; b < sizeof(TaskEntry); ++b) tasks.data[i].pad[b] = static_cast<char>(i * 17 + b + 1);

        // The restore has only the counts the record kept, and the slot.
        const std::vector<std::uint8_t> saved(slot);
        Tail header;
        std::memcpy(&header, &recorded, sizeof(header));
        mt::Entries<const Action> readActions{};
        mt::Entries<const TaskEntry> readTasks{};
        CHECK(header.Place(static_cast<const std::uint8_t*>(saved.data()), saved.size(), readActions, readTasks));
        CHECK(readActions.count == count[0] && readTasks.count == count[1]);
        for (std::uint32_t i = 0; i < readActions.count; ++i)
            CHECK(std::memcmp(&readActions.data[i], &actions.data[i], sizeof(Action)) == 0);
        for (std::uint32_t i = 0; i < readTasks.count; ++i)
            CHECK(std::memcmp(&readTasks.data[i], &tasks.data[i], sizeof(TaskEntry)) == 0);
        // Nothing was written past the tail.
        for (std::size_t b = static_cast<std::size_t>(recorded.Bytes()); b < slot.size(); ++b) CHECK(slot[b] == 0xCD);

        // A header claiming more than the slot holds is refused.
        Tail damaged = header;
        damaged.secondCount += 1;
        CHECK(!damaged.Place(static_cast<const std::uint8_t*>(saved.data()),
            static_cast<std::uint64_t>(recorded.Bytes()), readActions, readTasks));
    }
}

int main() {
    TestLayout();
    TestPlace();
    TestRoundTrip();
    return 0;
}
