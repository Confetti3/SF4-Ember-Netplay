// The three reversals at once (DummyReply.hxx, ReplyDecision on ReplyPlans):
// which one answers a stretch, the one roll per stretch, what drops a reply
// waiting, Vary stance by cause, and an old single plan deciding as it did
// before the reversals (a copy of the old decision is the reference).
#include "../training/DummyReply.hxx"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <initializer_list>
#include <stdexcept>
#include <utility>
#include <vector>
using namespace sf4e::training;
void Require(bool pass, const char* why) { if (!pass) throw std::runtime_error(why); }
std::vector<Input> Frames(std::initializer_list<unsigned> raws) {
    std::vector<Input> frames;
    for (const unsigned raw : raws) frames.push_back({raw, raw, 0, 0});
    return frames;
}
const std::vector<Input> Jab = Frames({0x40, 0});
const int Wake = 0, Block = 1, Hit = 2;
// held: 1 hit, 2 block, 3 knockdown; until -1 when not timed.
DummySeen Held(int held, unsigned stretch, int until, int blocks = 0) {
    DummySeen seen; seen.held = held; seen.stretch = stretch; seen.until = until; seen.blocks = held == 2 ? (blocks ? blocks : 1) : 0; return seen;
}
DummySeen Free(int out, unsigned stretch, int free) {
    DummySeen seen; seen.stretch = stretch; seen.free = free; seen.out = out; seen.freed = free ? 0 : out; return seen;
}
ReplyPlans On(std::initializer_list<int> reversals) {
    ReplyPlans plans;
    for (const int i : reversals) plans.by[i].on = true;
    return plans;
}
struct Bench {
    Session session; ReplyDecision replies;
    explicit Bench(std::initializer_list<std::vector<Input>> slots = {Jab}) {
        RecordingBank bank; int slot = 0;
        for (const auto& frames : slots) bank.Replace(slot++, frames);
        bank.SetOrder(Order::InOrder);
        session.Enter(std::move(bank)); session.SetReady(true);
    }
    ReplyStep Step(const ReplyPlans& plans, const DummySeen& seen, unsigned roll = 0) { return replies.Observe(plans, seen, session, roll); }
};
// The decision as it was before the three reversals, with its own RepliesTo
// and its own reply waiting, made with the old single plan.
inline bool SamePlan(const DummyPlan& a, const DummyPlan& b) {
    const auto same = [](const ReplyChoice& x, const ReplyChoice& y) {
        return x.offset == y.offset && x.anchor == y.anchor && x.hold == y.hold && x.weight == y.weight &&
            x.moves.size() == y.moves.size() && std::equal(x.moves.begin(), x.moves.end(), y.moves.begin(), SameInput);
    };
    return a.when == b.when && a.blocks == b.blocks && a.chance == b.chance && a.timing == b.timing && a.order == b.order &&
        a.choices.size() == b.choices.size() && std::equal(a.choices.begin(), a.choices.end(), b.choices.begin(), same);
}
struct OldPending {
    unsigned stretch = 0; int slot = -1;
    std::vector<Input> frames; ReplySchedule schedule; DummyPlan plan;
    std::uint64_t revision = 0, epoch = 0;
};
class OldDecision {
public:
    ReplyStep Observe(const DummyPlan& plan, const DummySeen& seen, Session& session, unsigned roll) {
        ReplyStep step;
        const bool recordingsHold = plan.choices.empty() && plan.when == 3 && seen.held == 1 && RecordingsHold(session.Bank());
        const bool hold = plan.choices.empty() ? recordingsHold :
            std::all_of(plan.choices.begin(), plan.choices.end(), [](const ReplyChoice& choice) { return choice.hold >= 0; });
        const bool repliesTo = StunTriggers(plan.when, plan.blocks, seen) || (plan.when == 3 && seen.held == 1 && hold);
        if (session.Replying()) {
            if (seen.held && seen.stretch != decided_) step.stopped = ReplyDrop::HitAgain;
            else if (seen.stretch == decided_ && !repliesTo) step.stopped = ReplyDrop::NotRepliedTo;
            if (step.stopped != ReplyDrop::None) session.StopReply();
        }
        if (pending_) {
            step.dropped = seen.stretch != reply_.stretch ? ReplyDrop::NewStretch : !repliesTo ? ReplyDrop::NotRepliedTo :
                !SamePlan(plan, reply_.plan) ? ReplyDrop::PlanChanged : session.Bank().Revision() != reply_.revision ? ReplyDrop::SlotsChanged :
                session.Epoch() != reply_.epoch ? ReplyDrop::PlayChanged : ReplyDrop::None;
            if (step.dropped != ReplyDrop::None) { pending_ = false; reply_ = OldPending{}; }
        }
        if (!pending_ && repliesTo && seen.stretch != decided_ && (seen.held || !seen.free)) {
            decided_ = seen.stretch;
            if (roll % 100 < static_cast<unsigned>(plan.chance)) { step.made = Make(plan, seen.stretch, session); step.none = !step.made; }
            else step.declined = true;
        }
        if (pending_ && ReplyBegins(reply_.schedule, seen)) {
            pending_ = false;
            step.started = session.Reply(std::move(reply_.frames), reply_.schedule, reply_.slot);
        }
        return step;
    }
private:
    unsigned decided_ = 0;
    bool pending_ = false;
    OldPending reply_;
    bool Make(const DummyPlan& plan, unsigned stretch, Session& session) {
        OldPending reply;
        reply.stretch = stretch; reply.plan = plan; reply.revision = session.Bank().Revision(); reply.epoch = session.Epoch();
        reply.slot = session.PeekReply();
        if (reply.slot < 0) return false;
        reply.frames = session.Bank().Slot(reply.slot);
        reply.schedule = RecordingSchedule(reply.frames, plan.timing); reply.schedule.when = plan.when; reply.schedule.blocks = plan.blocks;
        if (reply.schedule.hold >= 0) reply.frames[reply.schedule.hold].wait = WaitReply;
        reply_ = std::move(reply); pending_ = true;
        return true;
    }
};
bool SameStep(const ReplyStep& a, const ReplyStep& b) {
    return a.stopped == b.stopped && a.dropped == b.dropped && a.made == b.made && a.started == b.started && a.none == b.none && a.declined == b.declined;
}
int main() {
    try {
        {
            // (a) Wake-up and On block both on: a block replies for On block,
            // a knockdown for Wake-up.
            Bench bench; const ReplyPlans plans = On({Wake, Block});
            const ReplyStep block = bench.Step(plans, Held(2, 1, 10));
            Require(block.made && block.trigger == Block && bench.replies.Pending()->trigger == Block, "A block was not replied to by On block");
            const ReplyStep down = bench.Step(plans, Held(3, 2, 30));
            Require(down.dropped == ReplyDrop::NewStretch && down.made && down.trigger == Wake, "A knockdown was not replied to by Wake-up");
            Require(!bench.Step(plans, Held(1, 3, 10)).made, "A hit was replied to with On hit off");
        }
        {
            // (b) On hit and Wake-up on, a hit that ends in a knockdown. A
            // begun On hit reply is not replaced and plays on.
            Bench bench; ReplyPlans plans = On({Wake, Hit}); plans[Reversal::WakeUp].timing = 5;
            bool began = false;
            for (int until = 10; until > 0 && !began; --until) began = bench.Step(plans, Held(1, 1, until)).started;
            Require(began && bench.session.Replying(), "The On hit reply did not begin in a timed hit");
            for (int until = 30; until > 0; --until) {
                const ReplyStep step = bench.Step(plans, Held(3, 1, until));
                Require(!step.made && step.stopped == ReplyDrop::None, "A begun On hit reply was replaced or stopped at the knockdown");
            }
            // None begun: Wake-up decides at the knockdown with its own values.
            Bench late;
            Require(late.Step(plans, Held(1, 1, -1)).trigger == Hit && late.replies.Pending(), "On hit did not decide the hit");
            for (int frame = 0; frame < 4; ++frame) late.Step(plans, Held(1, 1, -1));
            const ReplyStep down = late.Step(plans, Held(3, 1, 30));
            Require(down.dropped == ReplyDrop::NotRepliedTo && down.made && down.trigger == Wake && late.replies.Pending()->trigger == Wake,
                "Wake-up did not take over a knockdown with no On hit reply begun");
            // Replying alike, the waiting reply carries over to Wake-up.
            Bench same; plans[Reversal::WakeUp].timing = 0;
            same.Step(plans, Held(1, 1, -1));
            const ReplyStep carried = same.Step(plans, Held(3, 1, 30));
            Require(carried.dropped == ReplyDrop::None && !carried.made && same.replies.Pending()->trigger == Wake, "A reply alike did not carry over to Wake-up");
        }
        {
            // (c) One roll per stretch: On hit declines, so Wake-up does not
            // reply to the knockdown it ends in.
            Bench bench; ReplyPlans plans = On({Wake, Hit}); plans[Reversal::OnHit].chance = 0;
            Require(bench.Step(plans, Held(1, 1, -1)).declined, "On hit did not roll");
            for (int until = 30; until >= 0; --until) Require(!bench.Step(plans, Held(3, 1, until)).made, "A second roll was made for the stretch");
            for (int free = 0; free < 10; ++free) Require(!bench.Step(plans, Free(3, 1, free)).started, "A declined stretch replied");
        }
        {
            // (d) Editing another reversal while an On block reply waits keeps
            // it; editing On block's own drops it. (e) Turning it off drops it.
            Bench bench; ReplyPlans plans = On({Block, Hit});
            Require(bench.Step(plans, Held(2, 1, -1)).made, "On block made no reply");
            plans[Reversal::OnHit].chance = 50; plans[Reversal::WakeUp].timing = 9;
            Require(bench.Step(plans, Held(2, 1, -1)).dropped == ReplyDrop::None && bench.replies.Pending(), "Editing On hit dropped On block's reply");
            plans[Reversal::OnBlock].chance = 75;
            Require(bench.Step(plans, Held(2, 1, -1)).dropped == ReplyDrop::PlanChanged, "Editing On block kept its reply");
            Bench off; ReplyPlans two = On({Block, Hit});
            off.Step(two, Held(2, 1, -1));
            two[Reversal::OnBlock].on = false;
            Require(off.Step(two, Held(2, 1, -1)).dropped == ReplyDrop::NotRepliedTo, "Turning On block off kept its reply");
            // On block's count is On block's own: changed, it drops On block's
            // reply, and leaves a Wake-up reply waiting alone.
            Bench counted; ReplyPlans three = On({Block});
            Require(counted.Step(three, Held(2, 1, -1)).made, "On block made no reply");
            three.blocks = 2; three[Reversal::OnBlock].on = true;
            DummySeen second = Held(2, 1, -1, 2);
            Require(counted.Step(three, second).dropped == ReplyDrop::PlanChanged, "A new block count kept On block's reply");
            Bench rising; ReplyPlans wake = On({Wake});
            Require(rising.Step(wake, Held(3, 1, 30)).made, "Wake-up made no reply");
            wake.blocks = 4;
            Require(rising.Step(wake, Held(3, 1, 29)).dropped == ReplyDrop::None && rising.replies.Pending(), "On block's count dropped a Wake-up reply");
        }
        {
            // (f) On block after three blocks replies only on the third.
            Bench bench; ReplyPlans plans = On({Block}); plans.blocks = 3;
            Require(!bench.Step(plans, Held(2, 1, 5, 1)).made && !bench.Step(plans, Held(2, 2, 5, 2)).made, "On block replied before the third block");
            Require(bench.Step(plans, Held(2, 3, 5, 3)).made, "On block did not reply on the third block");
        }
        {
            // (g) Wake-up's hold from the hit (a charge) only while On hit is
            // off: with it on, On hit owns the hit.
            Bench bench; ReplyChoice charge; charge.moves = Frames({4, 0x48, 0}); charge.moves[0].wait = WaitReply; charge.hold = 0; charge.anchor = 1;
            ReplyPlans plans = On({Wake}); plans[Reversal::WakeUp].choices = {charge};
            Require(ValidReplyPlans(plans), "The charge plan was not valid");
            const ReplyStep alone = bench.Step(plans, Held(1, 1, -1));
            Require(alone.made && alone.trigger == Wake && alone.started, "Wake-up did not hold its charge from the hit");
            Bench both; plans.by[Hit].on = true;
            const ReplyStep hit = both.Step(plans, Held(1, 1, -1));
            Require(hit.made && hit.trigger == Hit && !hit.started, "Wake-up held its charge from a hit On hit answers");
        }
        {
            // (h) Vary stance by what the dummy came out of, and only when that reversal is on.
            ReplyPlans plans = On({Block}); plans[Reversal::OnBlock].varyStance = true; plans[Reversal::OnHit].varyStance = true;
            Require(VaryStance(plans, Free(2, 1, 0)), "A block's end did not vary the stance");
            Require(!VaryStance(plans, Free(1, 1, 0)) && !VaryStance(plans, Free(3, 1, 0)), "The stance varied for a reversal that is off or does not vary");
            Require(!VaryStance(plans, Free(2, 1, 1)), "The stance varied after the free frame");
        }
        {
            // (i) An old single plan decides frame by frame as it did, for
            // every trigger: blocks, a block count, a hit into a knockdown,
            // a timed hit and a knockdown alone, at half chance.
            std::vector<DummySeen> script;
            unsigned stretch = 0;
            const auto stun = [&](int held, int frames, bool timed, int free, int blocks = 0) {
                ++stretch;
                for (int i = frames; i > 0; --i) script.push_back(Held(held, stretch, timed ? i : -1, blocks));
                for (int i = 0; i < free; ++i) script.push_back(Free(held, stretch, i));
            };
            stun(2, 12, true, 8);
            for (int blocks = 1; blocks <= 3; ++blocks) stun(2, 4, true, blocks == 3 ? 8 : 0, blocks);
            ++stretch;
            for (int i = 0; i < 5; ++i) script.push_back(Held(1, stretch, -1));
            for (int i = 30; i > 0; --i) script.push_back(Held(3, stretch, i));
            for (int i = 0; i < 20; ++i) script.push_back(Free(3, stretch, i));
            stun(1, 10, true, 10);
            stun(3, 30, true, 20);
            stun(2, 8, false, 12);
            for (int when = 0; when < ReplyTriggers; ++when) {
                DummyPlan plan; plan.when = when; plan.chance = 50; plan.blocks = 2;
                Bench now; Bench before; OldDecision old;
                for (std::size_t frame = 0; frame < script.size(); ++frame) {
                    const unsigned roll = static_cast<unsigned>(frame * 37 + when * 11);
                    const ReplyStep a = now.replies.Observe(MigratePlan(plan), script[frame], now.session, roll), b = old.Observe(plan, script[frame], before.session, roll);
                    if (!SameStep(a, b)) {
                        std::fprintf(stderr, "when %d frame %zu\n", when, frame);
                        Require(false, "An old plan decided differently through the reversals");
                    }
                }
            }
        }
        std::puts("Training reversal checks passed.");
        return 0;
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
}
