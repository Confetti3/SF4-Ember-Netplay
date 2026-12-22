#pragma once
#include "RecordingBank.hxx"
#include "RecordingTypes.hxx"
#include <array>
#include <cstddef>
#include <vector>

// What the dummy replies with and when: the three reversals that are active
// at once (ReplyPlans), Wake-up, On block and On hit, each with its own
// values, and the single plan an older training.json holds (DummyPlan).
// Shared by the session, the reply decision (DummyReply.hxx), training.json
// and the phone remote.
namespace sf4e { namespace training {
// One typed reply (a reply slot): made-up input, held as a slot holds it
// (for the dummy facing right) and played for the way it faces on each
// frame, with its schedule as synthesis gives it (Compiled): offset, the
// first move's own ("5MK@+3"), added to the plan's timing; anchor, the frame
// of moves its input takes effect on; hold, the frame of its leading hold,
// -1 for none. weight: its share of a random draw among the choices.
struct ReplyChoice { std::vector<Input> moves; int offset = 0, anchor = -1, hold = -1, weight = 1; };
// The single plan an older training.json holds (read by MigratePlan only).
// when: 0 nothing, 1 after being hit, 2 after blocking, 3 on getting up, 4
// any of them, 5 (BlockCountReply) after `blocks` hits blocked in a row.
// The rest are as one reversal's (ReversalPlan) and the order the three share.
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
// The three reversals, in the order they are asked (ReplyDecision): Wake-up
// first, then On block, then On hit. ReversalWhen: the stun each answers,
// numbered as the stun watch numbers it (DummySeen::held, freed).
enum class Reversal { WakeUp = 0, OnBlock = 1, OnHit = 2 };
constexpr int ReversalCount = 3;
constexpr int ReversalWhen[ReversalCount] = {3, 2, 1};
// What a reversal replies with: any typed slot that is on, one typed slot,
// or recordings only.
constexpr int AnySlotSource = -1, RecordingsSource = SlotCount;
// One reversal: whether it is on, what it replies with (source), from which
// its choices are built (PracticeSettings.hxx, BuildReplyPlans), and its own
// values. choices: the typed replies, one of which each stretch plays, drawn
// by weight or taken in order (ReplyPlans::order); with none it replies with
// a recording that is on, picked in the recording slots' order. chance:
// percent of the times it replies. timing: frames the reply's first attack
// button lands after the dummy's first free frame. varyStance: it stands or
// crouches at random each time it is freed by this reversal's stun.
struct ReversalPlan {
    bool on = false; int source = AnySlotSource;
    int chance = 100, timing = 0; bool varyStance = false;
    std::vector<ReplyChoice> choices;
};
// The three reversals, and what they share: On block waits for `blocks`
// blocks in a row, and the choices of each are drawn in `order`.
struct ReplyPlans {
    std::array<ReversalPlan, ReversalCount> by;
    int blocks = 1; Order order = Order::Random;
    ReversalPlan& operator[](Reversal reversal) { return by[static_cast<int>(reversal)]; }
    const ReversalPlan& operator[](Reversal reversal) const { return by[static_cast<int>(reversal)]; }
};
// One reversal's setting as a number: the one accessor pair the Training
// menu's rows (TrainingPageReversal.cxx) and the phone remote's options
// (RemoteOptions.hxx) both use, so a setting is written once. On and Stance
// are 0 or 1, Source a slot or AnySlotSource or RecordingsSource, Timing
// frames, Chance percent.
enum class ReversalSetting { On, Source, Timing, Chance, Stance };
inline int ReversalGet(const ReversalPlan& plan, ReversalSetting setting) {
    switch (setting) {
    case ReversalSetting::On: return plan.on ? 1 : 0;
    case ReversalSetting::Source: return plan.source;
    case ReversalSetting::Timing: return plan.timing;
    case ReversalSetting::Chance: return plan.chance;
    case ReversalSetting::Stance: return plan.varyStance ? 1 : 0;
    }
    return 0;
}
inline void ReversalSet(ReversalPlan& plan, ReversalSetting setting, int value) {
    switch (setting) {
    case ReversalSetting::On: plan.on = value != 0; break;
    case ReversalSetting::Source: plan.source = value; break;
    case ReversalSetting::Timing: plan.timing = value; break;
    case ReversalSetting::Chance: plan.chance = value; break;
    case ReversalSetting::Stance: plan.varyStance = value != 0; break;
    }
}
// The stun a reversal answers, as StunTriggers takes it: its own, and for On
// block with a count over one that many blocks in a row (BlockCountReply).
inline int ReversalTrigger(const ReplyPlans& plans, int reversal) {
    return reversal == static_cast<int>(Reversal::OnBlock) && plans.blocks > 1 ? BlockCountReply : ReversalWhen[reversal];
}
// At most one choice per reply slot (SlotCount), so the choices draw as slots do.
inline bool ValidReplyPlans(const ReplyPlans& plans) {
    if (plans.blocks < 1 || plans.blocks > MaxReplyBlocks || (plans.order != Order::Random && plans.order != Order::InOrder)) return false;
    for (const ReversalPlan& reversal : plans.by) {
        bool choices = reversal.choices.size() <= static_cast<std::size_t>(SlotCount);
        for (const auto& choice : reversal.choices) choices = choices && ValidChoice(choice);
        if (!choices || reversal.chance < 0 || reversal.chance > 100 || reversal.timing < MinReplyTiming || reversal.timing > MaxReplyTiming ||
            reversal.source < AnySlotSource || reversal.source > RecordingsSource)
            return false;
    }
    return true;
}
// The three reversals an old training.json's single plan stands for: its
// trigger on, with its values on all three, so turning one on later keeps
// the numbers. "Any of them" turns all three on; "after blocking" is On
// block after one block, "after a number of blocks" On block after that
// many; otherwise the old count is kept for later.
inline ReplyPlans MigratePlan(const DummyPlan& old, int source = AnySlotSource) {
    ReplyPlans plans;
    for (auto& reversal : plans.by) {
        reversal.source = source; reversal.chance = old.chance; reversal.timing = old.timing; reversal.varyStance = old.varyStance; reversal.choices = old.choices;
    }
    plans.blocks = old.blocks; plans.order = old.order;
    switch (old.when) {
    case 1: plans[Reversal::OnHit].on = true; break;
    case 2: plans[Reversal::OnBlock].on = true; plans.blocks = 1; break;
    case 3: plans[Reversal::WakeUp].on = true; break;
    case 4: for (auto& reversal : plans.by) reversal.on = true; plans.blocks = 1; break;
    case BlockCountReply: plans[Reversal::OnBlock].on = true; break;
    default: break;
    }
    return plans;
}
} }
