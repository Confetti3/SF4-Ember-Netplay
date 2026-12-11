// The Scaleform sprite-action pool must come back from a rollback with its
// free stack, not only its in-use flags. Restoring the flags alone left an
// action live that the stack would hand out again: two owners of one slot,
// and later two releases of it. The pool below follows SSFIV's allocate
// (0x6EE9A0) and release (0x6ED610) exactly.
#include "../common/GfxActionPoolState.hxx"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <vector>

#include "../common/MementoGuards.hxx"
#include "test_support.hxx"

using namespace sf4e::gfx;

struct Action { char pad[ActionBytes]; };

struct Pool {
    void* myData;
    Action* raw;
    Action** free;
    std::uint8_t* useIndex;
    std::uint32_t max, used, highWater, pad;
};

struct Storage {
    std::vector<Action> raw;
    std::vector<Action*> free;
    std::vector<std::uint8_t> useIndex;
    Pool pool{};
    explicit Storage(std::uint32_t max) : raw(max), free(max), useIndex(max) {
        pool.raw = raw.data(); pool.free = free.data(); pool.useIndex = useIndex.data(); pool.max = max;
        for (std::uint32_t i = 0; i < max; ++i) free[i] = &raw[max - 1 - i];
    }
    Action* Allocate() {
        if (pool.used >= pool.max) return nullptr;
        Action* slot = pool.free[pool.used++];
        pool.useIndex[slot - pool.raw] = 1;
        if (pool.highWater < pool.used) pool.highWater = pool.used;
        return slot;
    }
    void Release(Action* slot) {
        if (!slot || !pool.used) return;
        pool.free[--pool.used] = slot;
        pool.useIndex[slot - pool.raw] = 0;
    }
};

static void TestRollbackKeepsOneOwner() {
    Storage s(16);
    Action* a = s.Allocate(); Action* b = s.Allocate();
    auto saved = std::make_unique<PoolState>();
    CHECK(Capture(s.pool, *saved));
    // After the save: a is released and its slot reused, then more churn.
    s.Release(a);
    Action* c = s.Allocate(); CHECK(c == a);
    Action* d = s.Allocate(); s.Release(b); s.Release(d);

    // What the timeline after the save allocates next, from the saved state.
    Storage expected(16);
    expected.Allocate(); expected.Allocate();
    Action* expectedNext = expected.Allocate();

    CHECK(Fits(s.pool, *saved));
    Apply(s.pool, *saved);
    CHECK(s.pool.used == 2 && s.pool.useIndex[a - s.pool.raw] == 1 && s.pool.useIndex[b - s.pool.raw] == 1);
    Action* next = s.Allocate();
    CHECK(next != a && next != b);
    CHECK(next - s.pool.raw == expectedNext - expected.pool.raw);
    // Every live slot is off the free stack.
    for (std::uint32_t i = s.pool.used; i < s.pool.max; ++i) CHECK(!s.pool.useIndex[s.pool.free[i] - s.pool.raw]);
}

static void TestEdges() {
    for (std::uint32_t max : {1u, 5u, static_cast<std::uint32_t>(MaxActions)}) {
        Storage s(max);
        auto state = std::make_unique<PoolState>();
        CHECK(Capture(s.pool, *state) && Fits(s.pool, *state)); // empty
        while (s.Allocate()) {}
        CHECK(Capture(s.pool, *state) && Fits(s.pool, *state)); // full
        Apply(s.pool, *state);
        CHECK(s.pool.used == max && !s.Allocate());
    }
    Storage big(static_cast<std::uint32_t>(MaxActions) + 1);
    auto state = std::make_unique<PoolState>();
    CHECK(!Capture(big.pool, *state));
}

static void TestRejectsWithoutWriting() {
    Storage s(8);
    s.Allocate(); s.Allocate(); s.Allocate();
    auto good = std::make_unique<PoolState>();
    CHECK(Capture(s.pool, *good));
    const std::vector<Action*> freeBefore(s.free);
    const std::vector<std::uint8_t> flagsBefore(s.useIndex);
    const auto usedBefore = s.pool.used;
    auto bad = [&](void (*damage)(PoolState&)) {
        auto state = std::make_unique<PoolState>(*good);
        damage(*state);
        CHECK(!Fits(s.pool, *state));
    };
    bad([](PoolState& p) { p.raw = &p; });
    bad([](PoolState& p) { p.max = 7; });
    bad([](PoolState& p) { p.used = 9; });
    bad([](PoolState& p) { p.freeSlots[1] = p.freeSlots[0]; });  // a slot twice
    bad([](PoolState& p) { p.freeSlots[0] = 200; });               // outside the pool
    bad([](PoolState& p) { p.inUse[p.freeSlots[0]] = 1; });        // live and free
    bad([](PoolState& p) { p.inUse[p.freeSlots[0]] = 2; });
    bad([](PoolState& p) { p.used = 2; });                         // count and flags disagree
    Storage other(8);
    CHECK(!Fits(other.pool, *good));                               // different storage
    CHECK(s.free == freeBefore && s.useIndex == flagsBefore && s.pool.used == usedBefore);
}

// What the System memento keeps per in-use slot (IEmSpriteAction's memento).
struct Saved { Action action; };

static void Fill(Action& action, std::uint32_t seed) {
    for (std::size_t i = 0; i < sizeof(action.pad); ++i) action.pad[i] = static_cast<char>(seed * 31 + i * 7);
}

// The whole live pool, bytes and allocator state, to compare two restores.
struct Image {
    std::vector<Action> raw;
    std::vector<Action*> free;
    std::vector<std::uint8_t> useIndex;
    std::uint32_t used;
    explicit Image(const Storage& s) : raw(s.raw), free(s.free), useIndex(s.useIndex), used(s.pool.used) {}
    // Copies in place: the pool points into the storage's vectors.
    void Into(Storage& s) const {
        std::copy(raw.begin(), raw.end(), s.raw.begin());
        std::copy(free.begin(), free.end(), s.free.begin());
        std::copy(useIndex.begin(), useIndex.end(), s.useIndex.begin());
        s.pool.used = used;
    }
    bool operator==(const Image& o) const {
        return used == o.used && free == o.free && useIndex == o.useIndex &&
            std::memcmp(raw.data(), o.raw.data(), raw.size() * sizeof(Action)) == 0;
    }
};

// The memento before packing: one action per slot, written and read only for
// the slots the state marks in use.
struct SparseMemento {
    PoolState pool;
    Action actions[MaxActions];
};

// Packing keeps one action per in-use slot instead of one per slot. Restoring
// from it must leave the live pool byte-identical to the sparse restore,
// free slots included (neither writes them), at every live count.
static void TestPackedMatchesSparse() {
    for (std::uint32_t max : {16u, static_cast<std::uint32_t>(MaxActions)}) {
        for (std::uint32_t live : {0u, 1u, 3u, max}) {
            Storage s(max);
            for (std::uint32_t i = 0; i < max; ++i) Fill(s.raw[i], i + 1);
            for (std::uint32_t i = 0; i < live + 2 && i < max; ++i) s.Allocate();
            // Release two from the middle so the in-use slots are not a prefix.
            if (live + 2 <= max) { s.Release(&s.raw[max - 2]); s.Release(&s.raw[max - 1]); }
            CHECK(s.pool.used == live);
            CHECK(InUseSlots(s.pool) == live);

            auto sparse = std::make_unique<SparseMemento>();
            CHECK(Capture(s.pool, sparse->pool));
            for (std::uint32_t i = 0; i < sparse->pool.max; ++i)
                if (sparse->pool.inUse[i]) sparse->actions[i] = s.raw[i];

            auto state = std::make_unique<PoolState>();
            CHECK(Capture(s.pool, *state));
            std::vector<Saved> packed(live);
            const auto store = [](Action& action, Saved& saved) { saved.action = action; };
            CHECK(PackInUse(*state, s.pool.raw, sf4e::memento::Entries<Saved>{packed.data(), live}, store));

            // The timeline after the save: churn the pool and every byte.
            for (std::uint32_t i = 0; i < max; ++i) Fill(s.raw[i], 1000 + i);
            for (std::uint32_t i = 0; i < max; ++i) if (s.useIndex[i]) s.Release(&s.raw[i]);
            for (std::uint32_t i = 0; i < max / 2; ++i) s.Allocate();
            const Image mutated(s);

            CHECK(Fits(s.pool, sparse->pool));
            Apply(s.pool, sparse->pool);
            for (std::uint32_t i = 0; i < sparse->pool.max; ++i)
                if (sparse->pool.inUse[i]) s.raw[i] = sparse->actions[i];
            const Image sparseRestored(s);

            mutated.Into(s);
            CHECK(Fits(s.pool, *state) && state->used == live);
            Apply(s.pool, *state);
            const auto load = [](const Saved& saved, Action& action) { action = saved.action; };
            UnpackInUse(*state, s.pool.raw, sf4e::memento::Entries<const Saved>{packed.data(), live}, load);
            CHECK(Image(s) == sparseRestored);
        }
    }
}

// A packed array sized for another count stores nothing.
static void TestPackRefusesOtherCounts() {
    Storage s(8);
    for (std::uint32_t i = 0; i < 8; ++i) Fill(s.raw[i], i);
    s.Allocate(); s.Allocate(); s.Allocate();
    auto state = std::make_unique<PoolState>();
    CHECK(Capture(s.pool, *state));
    std::vector<Saved> packed(4);
    for (auto& saved : packed) Fill(saved.action, 99);
    const std::vector<Saved> before(packed);
    std::uint32_t stores = 0;
    const auto store = [&](Action& action, Saved& saved) { saved.action = action; ++stores; };
    CHECK(!PackInUse(*state, s.pool.raw, sf4e::memento::Entries<Saved>{packed.data(), 2}, store));
    CHECK(!PackInUse(*state, s.pool.raw, sf4e::memento::Entries<Saved>{packed.data(), 4}, store));
    CHECK(stores == 0 && std::memcmp(packed.data(), before.data(), packed.size() * sizeof(Saved)) == 0);
    CHECK(PackInUse(*state, s.pool.raw, sf4e::memento::Entries<Saved>{packed.data(), 3}, store) && stores == 3);
    // A pool Capture refuses sizes nothing.
    Pool broken = s.pool;
    broken.useIndex = nullptr;
    CHECK(InUseSlots(broken) == 0);
}

// The System memento's record and restore through one buffer, as the game
// runs them: the live pool is counted (InUseSlots), the counts and the pool
// state kept in the fixed part, the tail placed after it (PackedPair) and the
// in-use actions packed into it. The restore has only the buffer: it reads
// the counts back from it, places the same tail and unpacks into a churned
// pool.
struct TaskEntry { char pad[sf4e::memento::kTaskEntryBytes]; };
using Tail = sf4e::memento::PackedPair<Saved, TaskEntry>;
struct Fixed {
    Tail tail;
    PoolState pool;
};

static void TestOneMementoBuffer() {
    const std::uint32_t max = 32;
    const std::uint32_t taskCount = 5;
    Storage s(max);
    for (std::uint32_t i = 0; i < max; ++i) Fill(s.raw[i], i + 1);
    // Allocation hands out raw[max-1] downward; freeing raw[max-2] leaves the
    // in-use slots split.
    for (int i = 0; i < 9; ++i) s.Allocate();
    s.Release(&s.raw[max - 2]);

    Tail counts;
    counts.firstCount = InUseSlots(s.pool);
    counts.secondCount = taskCount;
    CHECK(counts.firstCount == 8);
    const sf4e::memento::TailSlot slot{ counts.SlotBytesFor(sizeof(Fixed)), sizeof(Fixed) };
    std::vector<std::uint8_t> memento(static_cast<std::size_t>(slot.bytes), 0);

    Fixed* fixed = reinterpret_cast<Fixed*>(memento.data());
    fixed->tail = counts;
    CHECK(Capture(s.pool, fixed->pool));
    sf4e::memento::Entries<Saved> actions{};
    sf4e::memento::Entries<TaskEntry> tasks{};
    CHECK(counts.Place(memento.data(), slot, actions, tasks));
    const auto store = [](Action& action, Saved& saved) { saved.action = action; };
    CHECK(PackInUse(fixed->pool, s.pool.raw, actions, store));
    for (std::uint32_t i = 0; i < tasks.count; ++i) std::memset(tasks.data[i].pad, static_cast<int>(0x40 + i), sizeof(TaskEntry));
    const Image atSave(s);

    // The timeline after the save: churn the pool and every byte.
    for (std::uint32_t i = 0; i < max; ++i) Fill(s.raw[i], 500 + i);
    for (std::uint32_t i = 0; i < max; ++i) if (s.useIndex[i]) s.Release(&s.raw[i]);
    for (int i = 0; i < 20; ++i) s.Allocate();

    const Fixed* kept = reinterpret_cast<const Fixed*>(memento.data());
    sf4e::memento::Entries<const Saved> readActions{};
    sf4e::memento::Entries<const TaskEntry> readTasks{};
    CHECK(kept->tail.Place(static_cast<const std::uint8_t*>(memento.data()), slot, readActions, readTasks));
    CHECK(readActions.count == 8 && readTasks.count == taskCount);
    CHECK(Fits(s.pool, kept->pool) && kept->pool.used == readActions.count);
    Apply(s.pool, kept->pool);
    const auto load = [](const Saved& saved, Action& action) { action = saved.action; };
    UnpackInUse(kept->pool, s.pool.raw, readActions, load);

    // The allocator state as saved, and every in-use slot byte for byte.
    CHECK(s.pool.used == atSave.used && s.useIndex == atSave.useIndex);
    for (std::uint32_t i = s.pool.used; i < max; ++i) CHECK(s.free[i] == atSave.free[i]);
    for (std::uint32_t i = 0; i < max; ++i)
        if (s.useIndex[i]) CHECK(std::memcmp(&s.raw[i], &atSave.raw[i], sizeof(Action)) == 0);
    for (std::uint32_t i = 0; i < readTasks.count; ++i)
        for (std::size_t b = 0; b < sizeof(TaskEntry); ++b) CHECK(readTasks.data[i].pad[b] == static_cast<char>(0x40 + i));
}

int main() {
    TestRollbackKeepsOneOwner();
    TestEdges();
    TestRejectsWithoutWriting();
    TestPackedMatchesSparse();
    TestPackRefusesOtherCounts();
    TestOneMementoBuffer();
    std::cout << "GFx action pool passed\n";
    return 0;
}
