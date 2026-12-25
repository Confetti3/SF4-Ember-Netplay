#pragma once
#include "TrainingSession.hxx"
#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <utility>
#include <vector>

// When the dummy replies and with what: the one decision the runtime makes
// each observed frame (TrainingRuntime.cxx, AfterUpdate), which the tests call too.
namespace sf4e { namespace training {
inline bool SameInput(const Input& a, const Input& b) { return a.mapped == b.mapped && a.raw == b.raw && a.wait == b.wait && a.offset == b.offset; }
// Whether two reversals reply the same way, whatever stun they answer: the
// same chance, timing and choices.
inline bool SameReply(const ReversalPlan& a, const ReversalPlan& b) {
    const auto same = [](const ReplyChoice& x, const ReplyChoice& y) {
        return x.offset == y.offset && x.anchor == y.anchor && x.hold == y.hold && x.weight == y.weight &&
            x.moves.size() == y.moves.size() && std::equal(x.moves.begin(), x.moves.end(), y.moves.begin(), SameInput);
    };
    return a.chance == b.chance && a.timing == b.timing && a.choices.size() == b.choices.size() && std::equal(a.choices.begin(), a.choices.end(), b.choices.begin(), same);
}
// The reply made for one stretch of stun, from the frame the stretch is first
// seen until the reply begins: the slot it plays (ReplySlot for typed moves,
// choice saying which of the plan's), its own copy of the frames and the
// schedule made from that copy, so it waits for the frames it will play
// whatever the slots do meanwhile. It is
// dropped if the plan, the slots (their revision) or what the session plays
// (its epoch) change before it begins, and when its stretch ends. trigger:
// the reversal it replies for (Reversal), whose plan and the order of the
// choices it was made with; the stun it answers is the schedule's.
struct PendingReply {
    unsigned stretch = 0;
    int slot = -1, choice = -1, trigger = -1;
    std::vector<Input> frames;
    ReplySchedule schedule;
    ReversalPlan plan; Order order = Order::Random;
    std::uint64_t revision = 0, epoch = 0;
};
// Why a reply went before it played out, for the log: HitAgain, the dummy was
// hit again; NotRepliedTo, the stretch turned out to be none the plan replies to;
// NewStretch, a new stretch began while the reply waited; PlanChanged and
// SlotsChanged, the plan or the slots were edited meanwhile; PlayChanged, what the
// session plays changed (its epoch).
enum class ReplyDrop { None, HitAgain, NotRepliedTo, NewStretch, PlanChanged, SlotsChanged, PlayChanged };
inline const char* ReplyDropName(ReplyDrop why) {
    switch (why) {
    case ReplyDrop::HitAgain: return "hit again";
    case ReplyDrop::NotRepliedTo: return "stretch is not one the plan replies to";
    case ReplyDrop::NewStretch: return "new stretch";
    case ReplyDrop::PlanChanged: return "plan changed";
    case ReplyDrop::SlotsChanged: return "slots changed";
    case ReplyDrop::PlayChanged: return "session play changed";
    default: return "none";
    }
}
// What one frame's decision did. stopped: why a new stun ended the reply that
// played; dropped: why the pending reply went before it began; none: the
// stretch was to reply with a recording and no slot that is on can be one;
// declined: the stretch's chance roll said no reply. trigger: the reversal
// that decided, when one did this frame.
struct ReplyStep { ReplyDrop stopped = ReplyDrop::None, dropped = ReplyDrop::None; bool made = false, started = false, none = false, declined = false; int trigger = -1; };
inline const char* ReversalName(int reversal) {
    return reversal == static_cast<int>(Reversal::WakeUp) ? "wake-up" : reversal == static_cast<int>(Reversal::OnBlock) ? "on block" : "on hit";
}
// Whether a reversal replies to the stretch: to what holds the dummy, else
// to what it came out of. Typed replies that all begin with a hold (a charge)
// and reply on getting up begin with a hit, which may knock the dummy down,
// so the hold goes in from the hit; its move waits for the knockdown
// (ReplyFirstMoveDue), and it is let go if the hit ends standing.
// One choice without a hold would be made on the hit and played as it ends.
inline bool RepliesTo(const ReplyPlans& plans, int reversal, const DummySeen& seen, bool recordingsHold = false) {
    const ReversalPlan& plan = plans.by[reversal];
    const bool hold = plan.choices.empty() ? recordingsHold :
        std::all_of(plan.choices.begin(), plan.choices.end(), [](const ReplyChoice& choice) { return choice.hold >= 0; });
    const bool wake = reversal == static_cast<int>(Reversal::WakeUp);
    return StunTriggers(ReversalTrigger(plans, reversal), plans.blocks, seen) || (wake && seen.held == 1 && hold);
}
// Whether every recording that can be a reply begins with a hold (RecordingHold).
inline bool RecordingsHold(const RecordingBank& bank) {
    const SlotSet slots = bank.Replyable();
    for (int slot = 0; slot < SlotCount; ++slot) if (InSet(slots, slot) && RecordingHold(bank.Slot(slot)) < 0) return false;
    return slots != 0;
}
// One frame of the reply trace (the log, SF4E_TRAINING_TRACE): what the game
// says of the dummy (status raw and as classified, action, posture, combo
// damage), what the stun watch makes of it (stretch, held, until, free, out)
// and what the reply did, with the reason when one went. Nothing for a frame
// where the dummy is free (past its first few) and no reply waits or plays; a
// status that holds it in nothing known, as a throw's sequence, is traced.
inline std::string ReplyFrameTrace(int frame, const FighterSample& dummy, const DummySeen& seen, const ReplyStep& step, bool pending, bool replying) {
    const bool free = DummyHold(dummy) == 0 && (seen.free < 0 || seen.free > 3);
    if (!pending && !replying && free && step.stopped == ReplyDrop::None) return {};
    std::string line = "frame " + std::to_string(frame) + " dummy status " + std::to_string(dummy.status) + " (" + PhaseName(ClassifyStatus(dummy.status)) +
        ") action " + std::to_string(dummy.action) + " posture " + std::to_string(dummy.posture) + " combo damage " + std::to_string(dummy.comboDamage) +
        " | stretch " + std::to_string(seen.stretch) + " held " + std::to_string(seen.held) + " until " + std::to_string(seen.until) +
        " free " + std::to_string(seen.free) + " out " + std::to_string(seen.out) + " blocks " + std::to_string(seen.blocks) + " | pending " + (pending ? "yes" : "no") + ", replying " + (replying ? "yes" : "no");
    if (step.made) line += std::string(", reply decided (") + ReversalName(step.trigger) + ")";
    if (step.declined) line += ", chance said no reply";
    if (step.none) line += ", no recording to reply with";
    if (step.started) line += ", reply began";
    if (step.dropped != ReplyDrop::None) line += std::string(", pending reply dropped: ") + ReplyDropName(step.dropped);
    if (step.stopped != ReplyDrop::None) line += std::string(", playing reply stopped: ") + ReplyDropName(step.stopped);
    return line;
}
// Whether a reversal answers the stretch now (RepliesTo). Wake-up's hold from
// the hit is taken only while On hit is off, so a charge is never let go for
// a hit On hit then answers.
inline bool ReversalAnswers(const ReplyPlans& plans, int reversal, const DummySeen& seen, const Session& session) {
    const ReversalPlan& plan = plans.by[reversal];
    if (!plan.on) return false;
    const bool wake = reversal == static_cast<int>(Reversal::WakeUp);
    if (wake && plans[Reversal::OnHit].on) return StunTriggers(ReversalTrigger(plans, reversal), plans.blocks, seen);
    return RepliesTo(plans, reversal, seen, plan.choices.empty() && wake && seen.held == 1 && RecordingsHold(session.Bank()));
}
// Vary stance as the dummy is freed: by what it came out of, when that
// cause's reversal is on and varies its stance.
inline bool VaryStance(const ReplyPlans& plans, const DummySeen& seen) {
    for (int i = 0; i < ReversalCount; ++i)
        if (seen.freed && seen.freed == ReversalWhen[i]) return plans.by[i].on && plans.by[i].varyStance;
    return false;
}
class ReplyDecision {
public:
    // Each observed frame, once the session has committed it. roll: any
    // random number. The reversals are asked in their order (Wake-up, On
    // block, On hit) and the first that answers owns the stretch; it rolls
    // its chance once, and a stretch it declines has no reply. A hit that
    // ends in a knockdown is one stretch: Wake-up takes it over at the
    // knockdown only while no On hit reply has begun, and a reply waiting
    // that would play the same for Wake-up carries over.
    ReplyStep Observe(const ReplyPlans& plans, const DummySeen& seen, Session& session, unsigned roll) {
        ReplyStep step;
        bool answers[ReversalCount];
        int first = -1;
        for (int i = 0; i < ReversalCount; ++i) {
            answers[i] = ReversalAnswers(plans, i, seen, session);
            if (answers[i] && first < 0) first = i;
        }
        // Hit again, or the stretch turned out to be none a reversal replies
        // to (or its own was turned off): a reply already begun is dropped,
        // and a new stretch decides anew.
        if (session.Replying()) {
            if (seen.held && seen.stretch != decided_) step.stopped = ReplyDrop::HitAgain;
            else if (seen.stretch == decided_ && (first < 0 || (owner_ >= 0 && !plans.by[owner_].on))) step.stopped = ReplyDrop::NotRepliedTo;
            if (step.stopped != ReplyDrop::None) session.StopReply();
        }
        if (pending_) {
            const int own = reply_.trigger;
            if (seen.stretch == reply_.stretch && !answers[own] && first >= 0 && first != own && SameReply(plans.by[first], reply_.plan)) {
                reply_.trigger = owner_ = first; reply_.plan = plans.by[first];
                reply_.schedule.when = ReversalTrigger(plans, first); reply_.schedule.blocks = plans.blocks;
            }
            const int trigger = reply_.trigger;
            // The same reply, for the same stun (On block's count included), drawn in the same order.
            const bool same = SameReply(plans.by[trigger], reply_.plan) && plans.order == reply_.order &&
                ReversalTrigger(plans, trigger) == reply_.schedule.when && (reply_.schedule.when != BlockCountReply || plans.blocks == reply_.schedule.blocks);
            step.dropped = seen.stretch != reply_.stretch ? ReplyDrop::NewStretch : !answers[trigger] ? ReplyDrop::NotRepliedTo :
                !same ? ReplyDrop::PlanChanged : session.Bank().Revision() != reply_.revision ? ReplyDrop::SlotsChanged :
                session.Epoch() != reply_.epoch ? ReplyDrop::PlayChanged : ReplyDrop::None;
            if (step.dropped != ReplyDrop::None) Reset();
        }
        // Only from the stun or its free frame: a plan changed while the dummy
        // stands free long after a stun (a block count lowered) makes no reply for it.
        const bool fresh = seen.stretch != decided_, takeOver = !fresh && !begun_ && !declined_ && first != owner_;
        if (!pending_ && first >= 0 && (fresh || takeOver) && (seen.held || !seen.free)) {
            if (fresh) begun_ = declined_ = false;
            decided_ = seen.stretch; owner_ = step.trigger = first;
            if (roll % 100 < static_cast<unsigned>(plans.by[first].chance)) { step.made = Make(plans, first, seen.stretch, session); step.none = !step.made; }
            else step.declined = declined_ = true;
        }
        if (pending_ && ReplyBegins(reply_.schedule, seen)) {
            pending_ = false;
            // Ember plays the reply from the next update, and the dummy from the pad.
            step.started = session.Reply(std::move(reply_.frames), reply_.schedule, reply_.slot);
            if (step.started) { choices_.Commit(reply_.choice); begun_ = true; }
        }
        return step;
    }
    // A reset, a gap in the frames or the battle closing: the reply waiting goes.
    void Reset() { pending_ = false; reply_ = PendingReply{}; }
    // The random draw among the choices, seeded with the session's (Session::Seed).
    void Seed(unsigned seed) { choices_.Seed(seed); }
    const PendingReply* Pending() const { return pending_ ? &reply_ : nullptr; }
private:
    // The stretch of stun a reply was last decided for, the reversal that
    // owns it, and whether its reply began or its roll said no.
    unsigned decided_ = 0;
    int owner_ = -1;
    bool begun_ = false, declined_ = false;
    bool pending_ = false;
    PendingReply reply_;
    // Which of the plan's choices plays, as the session picks a recording:
    // proposed when the reply is made, moved on once it starts.
    SlotPicker choices_{3};
    bool Make(const ReplyPlans& plans, int trigger, unsigned stretch, Session& session) {
        const ReversalPlan& plan = plans.by[trigger];
        PendingReply reply;
        reply.stretch = stretch; reply.trigger = trigger; reply.plan = plan; reply.order = plans.order; reply.revision = session.Bank().Revision(); reply.epoch = session.Epoch();
        if (!plan.choices.empty()) {
            int weights[SlotCount] = {};
            for (std::size_t i = 0; i < plan.choices.size(); ++i) weights[i] = plan.choices[i].weight;
            reply.choice = choices_.Peek((1u << plan.choices.size()) - 1u, plans.order, weights);
            const ReplyChoice& choice = plan.choices[reply.choice];
            reply.slot = ReplySlot; reply.frames = choice.moves; reply.schedule = ChoiceSchedule(choice, plan.timing);
        } else {
            reply.slot = session.PeekReply();
            if (reply.slot < 0) return false;
            reply.frames = session.Bank().Slot(reply.slot);
            reply.schedule = RecordingSchedule(reply.frames, plan.timing);
            // Its own copy's leading hold repeats until the first move is due.
            if (reply.schedule.hold >= 0) reply.frames[reply.schedule.hold].wait = WaitReply;
        }
        reply.schedule.when = ReversalTrigger(plans, trigger); reply.schedule.blocks = plans.blocks;
        reply_ = std::move(reply); pending_ = true;
        return true;
    }
};
// The dummy's Quick stand while its reply plays. The game rises quickly for
// its own dummy by the recovery option (read at SSFIV.exe 0x598a00 only for a
// dummy the game controls), but a reply plays the dummy from the pad, from
// the hit for a charge. A dummy played from the pad is checked once, on its
// first frame on the ground (Bound), for a new press of Down (the stick moved
// into 1, 2 or 3) or of a button among its last six frames of input
// (0x5492a0, 0x597cc0): a tap after it lands comes too late, and Down held
// all along is no new press. So while the dummy falls to the ground
// (DamageBlow) the reply's input moves into Down and out again every other
// frame, which leaves a new press in any six frames before it lands, under a
// held charge too (the runtime keeps it full while the reply holds). Only for
// Quick, or Random when its roll, drawn once as the fall begins, says so.
// Delayed is left out.
class QuickStand {
public:
    // Each observed frame, the dummy as the update left it and the game's option.
    void Observe(const FighterSample& dummy, QuickStandOption option, std::minstd_rand& random) {
        if (!dummy.valid || dummy.status != ActorStatus::DamageBlow) step_ = Step::None;
        else if (step_ == Step::None)
            step_ = option == QuickStandOption::Quick || (option == QuickStandOption::Random && random() % 2) ? Step::Release : Step::Skip;
        else if (step_ != Step::Skip) step_ = step_ == Step::Release ? Step::Press : Step::Release;
    }
    // The reply's input for the next update, with the tap.
    Input Apply(Input input) const {
        constexpr unsigned Down = 2;
        if (step_ == Step::Release) { input.mapped &= ~Down; input.raw &= ~Down; }
        if (step_ == Step::Press) { input.mapped |= Down; input.raw |= Down; }
        return input;
    }
private:
    enum class Step { None, Skip, Release, Press };
    Step step_ = Step::None;
};
// The frames stopped being consecutive (a gap or a reset): what the stun
// watch saw goes, and with it a reply that waits or is timed on it.
inline void ForgetStun(DummyWatch& watch, Session& session, ReplyDecision& replies) { ForgetStun(watch, session); replies.Reset(); }
} }
