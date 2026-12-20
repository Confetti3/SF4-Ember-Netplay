#pragma once
#include "RecordingBank.hxx"
#include "RecordingTypes.hxx"
#include <array>
#include <cstddef>
#include <vector>

// What the dummy replies with and when: one trigger's plan (DummyPlan), and
// the three reversals that are active at once (ReplyPlans), Wake-up, On block
// and On hit, each with its own plan. Shared by the session, the reply
// decision (DummyReply.hxx), training.json and the phone remote.
namespace sf4e { namespace training {
// One typed reply (a reply slot): made-up input, held as a slot holds it
// (for the dummy facing right) and played for the way it faces on each
// frame, with its schedule as synthesis gives it (Compiled): offset, the
// first move's own ("5MK@+3"), added to the plan's timing; anchor, the frame
// of moves its input takes effect on; hold, the frame of its leading hold,
// -1 for none. weight: its share of a random draw among the choices.
struct ReplyChoice { std::vector<Input> moves; int offset = 0, anchor = -1, hold = -1, weight = 1; };
// What the dummy does by itself once it is free again. when: 0 nothing, 1
// after being hit, 2 after blocking, 3 on getting up, 4 any of them, 5
// (BlockCountReply) after `blocks` hits blocked in a row, as soon as it can
// act, though the attack goes on.
// choices: the typed replies, one of which each stretch plays, drawn by
// weight or taken in order; with none it replies with a recording that is
// on, picked in the recording slots' order (DummyReply.hxx). chance: percent
// of the times it replies. timing: frames the reply's first attack button
// lands after the dummy's first free frame. varyStance: it stands or
// crouches at random each time.
struct DummyPlan {
    int when = 0, chance = 100, timing = 0, blocks = 2; bool varyStance = false;
    std::vector<ReplyChoice> choices; Order order = Order::Random;
};
constexpr int BlockCountReply = 5, ReplyTriggers = 6;
constexpr int MaxReplyBlocks = 10;
// Reply timing: up to five frames early, or a delayed reply up to a second late.
constexpr int MinReplyTiming = -5, MaxReplyTiming = 60;
constexpr int MaxReplyWeight = 9;
inline bool ValidChoice(const ReplyChoice& c) {
    const int frames = static_cast<int>(c.moves.size());
    return frames > 0 && frames <= MaxFrames && c.weight >= 1 && c.weight <= MaxReplyWeight && c.offset >= MinOffset && c.offset <= MaxOffset &&
        c.anchor >= 0 && c.anchor < frames && c.hold < c.anchor && (c.hold < 0 || c.moves[c.hold].wait == WaitReply);
}
// At most one choice per reply slot (SlotCount), so the choices draw as slots do.
inline bool ValidDummyPlan(const DummyPlan& plan) {
    bool choices = plan.choices.size() <= static_cast<std::size_t>(SlotCount);
    for (const auto& choice : plan.choices) choices = choices && ValidChoice(choice);
    return plan.when >= 0 && plan.when < ReplyTriggers && plan.blocks >= 1 && plan.blocks <= MaxReplyBlocks && plan.chance >= 0 && plan.chance <= 100 && plan.timing >= MinReplyTiming && plan.timing <= MaxReplyTiming && choices;
}
// The three reversals, in the order they are asked (ReplyDecision): Wake-up
// first, then On block, then On hit. Each answers the stun DummyPlan::when
// numbers as ReversalWhen gives it.
enum class Reversal { WakeUp = 0, OnBlock = 1, OnHit = 2 };
constexpr int ReversalCount = 3;
constexpr int ReversalWhen[ReversalCount] = {3, 2, 1};
// What a reversal replies with: any typed slot that is on, one typed slot,
// or recordings only.
constexpr int AnySlotSource = -1, RecordingsSource = SlotCount;
// One reversal: its plan, whose when is ReversalWhen for it when it is on and
// 0 when it is off, and what it replies with (source), from which the
// plan's choices are built (PracticeSettings.hxx, BuildReplyPlans). On block
// waits for plan.blocks blocks in a row; the others leave blocks alone.
struct ReversalPlan {
    DummyPlan plan; int source = AnySlotSource;
    ReversalPlan() { plan.blocks = 1; }
};
struct ReplyPlans {
    std::array<ReversalPlan, ReversalCount> by;
    DummyPlan& operator[](Reversal reversal) { return by[static_cast<int>(reversal)].plan; }
    const DummyPlan& operator[](Reversal reversal) const { return by[static_cast<int>(reversal)].plan; }
};
inline bool ReversalOn(const ReplyPlans& plans, int reversal) { return plans.by[reversal].plan.when != 0; }
inline bool ValidReplyPlans(const ReplyPlans& plans) {
    for (int i = 0; i < ReversalCount; ++i) {
        const ReversalPlan& reversal = plans.by[i];
        if (!ValidDummyPlan(reversal.plan) || (reversal.plan.when != 0 && reversal.plan.when != ReversalWhen[i]) ||
            reversal.source < AnySlotSource || reversal.source > RecordingsSource)
            return false;
    }
    return true;
}
// The stun a reversal's plan answers, as StunTriggers takes it: On block with
// a count over one waits for that many blocks in a row.
inline int TriggerWhen(const DummyPlan& plan) { return plan.when == 2 && plan.blocks > 1 ? BlockCountReply : plan.when; }
// The three reversals an old single plan stands for: its trigger on with its
// values, the other two off with the same values, so turning one on later
// keeps the numbers; only On block keeps the count. "Any of them" turns all three on; "after blocking" is On
// block after one block, "after a number of blocks" On block after that many.
inline ReplyPlans MigratePlan(const DummyPlan& old, int source = AnySlotSource) {
    ReplyPlans plans;
    for (auto& reversal : plans.by) { reversal.plan = old; reversal.plan.when = 0; reversal.plan.blocks = 1; reversal.source = source; }
    DummyPlan& block = plans[Reversal::OnBlock];
    block.blocks = old.blocks;
    switch (old.when) {
    case 1: plans[Reversal::OnHit].when = 1; break;
    case 2: block.when = 2; block.blocks = 1; break;
    case 3: plans[Reversal::WakeUp].when = 3; break;
    case 4:
        for (int i = 0; i < ReversalCount; ++i) plans.by[i].plan.when = ReversalWhen[i];
        block.blocks = 1; break;
    case BlockCountReply: block.when = 2; break;
    default: break;
    }
    return plans;
}
// The old single trigger the three stand for, numbered as DummyPlan::when:
// 0 all off, 4 all three on with the same values, BlockCountReply On block
// alone after more than one block, else the first that is on in the order
// they are asked. What the phone remote's old Reply option and the legacy
// fields of training.json show.
inline int LegacyWhen(const ReplyPlans& plans) {
    const DummyPlan& wake = plans[Reversal::WakeUp], & block = plans[Reversal::OnBlock], & hit = plans[Reversal::OnHit];
    const auto same = [](const DummyPlan& a, const DummyPlan& b) {
        return a.chance == b.chance && a.timing == b.timing && a.varyStance == b.varyStance;
    };
    if (wake.when && block.when && hit.when && block.blocks == 1 && same(wake, block) && same(wake, hit)) return 4;
    if (!wake.when && block.when && !hit.when && block.blocks > 1) return BlockCountReply;
    for (int i = 0; i < ReversalCount; ++i) if (ReversalOn(plans, i)) return ReversalWhen[i];
    return 0;
}
// That old single plan: LegacyWhen, with the values of the first reversal
// that is on (Wake-up when none is) and On block's count.
inline DummyPlan LegacyPlan(const ReplyPlans& plans) {
    int first = 0;
    while (first < ReversalCount && !ReversalOn(plans, first)) ++first;
    DummyPlan plan = plans.by[first < ReversalCount ? first : 0].plan;
    plan.when = LegacyWhen(plans); plan.blocks = plans[Reversal::OnBlock].blocks;
    return plan;
}
// A value set for all three reversals at once (the old menu's rows, the
// phone's options without a reversal in their name).
template <class Value, class Field>
void SetReplyValue(ReplyPlans& plans, Field DummyPlan::* field, Value value) {
    for (auto& reversal : plans.by) reversal.plan.*field = static_cast<Field>(value);
}
// The old single trigger chosen again (the phone's Reply option, the old
// menu's row): the plans it migrates to over the current values, keeping
// what each reversal replies with. A block count asks for two blocks at least.
inline ReplyPlans WithLegacyWhen(const ReplyPlans& plans, int when) {
    DummyPlan old = LegacyPlan(plans); old.when = when;
    if (when == BlockCountReply && old.blocks < 2) old.blocks = 2;
    ReplyPlans result = MigratePlan(old);
    for (int i = 0; i < ReversalCount; ++i) result.by[i].source = plans.by[i].source;
    return result;
}
} }
