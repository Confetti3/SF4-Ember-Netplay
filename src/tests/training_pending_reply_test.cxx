// The dummy's recorded reply as the runtime decides it each observed frame
// (DummyReply.hxx): the slot and frames pinned when its stun is first seen,
// what drops it before it begins, and the picker moving on only once it starts.
#include "../training/DummyReply.hxx"
#include <cstdio>
#include <functional>
#include <initializer_list>
#include <random>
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
// Blockstun with until frames left (-1: not timed), and the frames after it.
DummySeen Held(unsigned stretch, int until) { DummySeen seen; seen.held = 2; seen.stretch = stretch; seen.until = until; return seen; }
DummySeen Free(unsigned stretch, int free) {
    DummySeen seen; seen.stretch = stretch; seen.free = free; seen.out = 2;
    if (!free) seen.freed = 2;
    return seen;
}
// A press on its first frame (lead 0), and a 623 motion before its button (lead 9).
const std::vector<Input> Jab = Frames({0x40, 0});
const std::vector<Input> Dragon = Frames({8, 8, 8, 2, 2, 2, 10, 10, 10, 0x40a, 10, 0});
struct Bench {
    Session session; ReplyDecision replies; ReplyPlans plans;
    explicit Bench(std::initializer_list<std::vector<Input>> slots, Order order = Order::InOrder) {
        RecordingBank bank; int slot = 0;
        for (const auto& frames : slots) bank.Replace(slot++, frames);
        bank.SetOrder(order);
        session.Enter(std::move(bank)); session.SetReady(true); session.SetCheckpoint(true);
        for (auto& reversal : plans.by) reversal.on = true;
    }
    ReplyStep Step(const DummySeen& seen) { return replies.Observe(plans, seen, session, 0); }
    // One reversal alone, as a new set has it but on.
    ReversalPlan& Only(Reversal reversal) { plans = {}; plans[reversal].on = true; return plans[reversal]; }
    void Choices(const std::vector<ReplyChoice>& choices) { for (auto& reversal : plans.by) reversal.choices = choices; }
    bool Send(Action action, std::function<void(Command&)> fill = {}) {
        Command command; command.action = action; command.generation = session.GetView().generation;
        if (fill) fill(command);
        return session.Apply(command);
    }
    // A timed stun of 20 frames, then 10 free ones. Where the reply began,
    // in frames left of the stun, or -(frames after it) - 100; 1000 when not.
    // between: called on the stun's second frame, after the reply was made.
    int Stretch(unsigned stretch, const std::function<void()>& between = {}) {
        for (int until = 20; until >= 0; --until) {
            if (until == 19 && between) between();
            if (Step(Held(stretch, until)).started) return until;
        }
        for (int free = 0; free < 10; ++free) if (Step(Free(stretch, free)).started) return -free - 100;
        return 1000;
    }
};
int main() {
    try {
        {
            // Two recordings with different leads, in order: each stretch
            // waits for the one pinned for it, the jab until its button meets
            // the free frame, the dragon nine frames earlier.
            Bench bench({Jab, Dragon});
            Require(bench.Stretch(1) == 2 && bench.session.GetView().active == 0 && bench.session.Replying(), "The first reply did not wait for its own lead");
            bench.session.StopReply();
            bool pinned = false;
            const int began = bench.Stretch(2, [&] { pinned = bench.replies.Pending() && bench.replies.Pending()->slot == 1 && ReplyLead(bench.replies.Pending()->schedule) == 9; });
            Require(pinned && began == 11 && bench.session.GetView().active == 1, "The second reply did not wait for the slot pinned for it");
            // Played from its own copy, from its first press, for the dummy
            // on the right facing left.
            Require(bench.session.Prepare(Frame{})[1].raw == LeftBit && bench.session.GetView().activeLength == static_cast<int>(Dragon.size()), "The reply did not play its pinned frames");
        }
        {
            // Clear, Load or Mirror before the reply begins changes the slots:
            // the reply waiting is dropped and the stretch has none.
            const std::vector<std::function<bool(Bench&)>> changes{
                [](Bench& bench) { return bench.Send(Action::Clear); },
                [](Bench& bench) { return bench.Send(Action::Load, [](Command& command) { command.frames = Frames({0x80}); }); },
                [](Bench& bench) { return bench.Send(Action::Mirror); }};
            for (const auto& change : changes) {
                Bench bench({Dragon});
                bool changed = false;
                Require(bench.Stretch(1, [&] { changed = bench.replies.Pending() && change(bench); }) == 1000 && changed && !bench.replies.Pending(),
                    "A change to the slots before the reply began did not drop it");
            }
            // The plan going from a recording to typed moves drops it too.
            Bench bench({Dragon});
            ReplyChoice jab; jab.moves = Jab; jab.anchor = 0;
            const ReplyPlans recorded = bench.plans;
            bench.Choices({jab});
            const ReplyPlans typed = bench.plans; bench.plans = recorded;
            Require(ValidReplyPlans(typed), "The typed plan was not valid");
            Require(bench.Stretch(1, [&] { bench.plans = typed; }) == 1000, "A plan changed to typed moves kept the recorded reply");
            // The next stretch replies with the typed moves.
            Require(bench.Stretch(2) == 2 && bench.session.GetView().active == ReplySlot, "The typed plan did not reply after the change");
        }
        {
            // A reply to three blocks in a row, the stun the game reports fed
            // through DummyWatch: it begins in the third block's stun, as its
            // button meets the free frame, though the attack goes on, and not
            // in the first two. A free frame between blocks counts anew.
            const auto block = [](float frame, int action = 501) {
                FighterSample dummy; dummy.valid = true; dummy.status = ActorStatus::DamageGuard; dummy.action = action; dummy.actionFrame = frame; return dummy;
            };
            FighterSample idle; idle.valid = true; idle.status = ActorStatus::Stand; idle.action = 0;
            const auto run = [&](int blocks, bool gap) {
                Bench bench({Jab}); bench.Only(Reversal::OnBlock); bench.plans.blocks = blocks;
                DummyWatch watch;
                // One block seen to its end first, so its blockstun is timed.
                for (int frame = 0; frame < 10; ++frame) bench.Step(watch.Observe(block(static_cast<float>(frame)), 100));
                bench.Step(watch.Observe(idle, 100));
                int began = 0;
                for (int hit = 1; hit <= 3 && !began; ++hit) {
                    if (gap && hit == 3) bench.Step(watch.Observe(idle, 100));
                    // The first two are cut short by the next block; the third runs out.
                    for (int frame = 0; frame < (hit < 3 ? 4 : 10) && !began; ++frame) {
                        const auto seen = watch.Observe(block(static_cast<float>(frame)), 100);
                        if (bench.Step(seen).started) began = seen.held == 2 && seen.until >= 0 ? hit : -hit;
                    }
                }
                return began;
            };
            Require(run(3, false) == 3, "A reply to three blocks did not begin in the third block's stun");
            Require(run(4, false) == 0, "A reply to four blocks began after three");
            Require(run(3, true) == 0, "A free frame between blocks did not begin the count again");
            Require(run(2, false) == 3, "A reply to two blocks did not begin in the first stun after them long enough to answer");
            // The count lowered while the dummy stands free after two blocks:
            // no reply for those, and the next block that makes two is replied to.
            Bench lowered({Jab}); lowered.Only(Reversal::OnBlock); lowered.plans.blocks = 3;
            DummySeen two = Held(1, 5); two.blocks = 2;
            lowered.Step(two);
            for (int free = 0; free < 5; ++free) { DummySeen out = Free(1, free); out.blocks = 2; Require(!lowered.Step(out).made, "Two blocks were replied to with three asked"); }
            lowered.plans.blocks = 2;
            DummySeen later = Free(1, 5); later.blocks = 2;
            const auto stale = lowered.Step(later);
            Require(!stale.made && !stale.started && !lowered.session.Replying(), "A reply was made for blocks long over when the count was lowered");
            DummySeen next = Held(2, 5); next.blocks = 2;
            Require(lowered.Step(next).made, "The next two blocks were not replied to");
        }
        {
            // A timing that waits past the free frame: the reply made in the
            // stun still begins, on the free frame plus timing less its lead
            // and the input lag, here two frames after it.
            Bench bench({Jab});
            for (auto& reversal : bench.plans.by) reversal.timing = MaxReplyTiming;
            for (int i = 0; i < 5; ++i) Require(!bench.Step(Held(1, -1)).started, "A reply to a stun not timed began in it");
            int began = -1;
            for (int free = 0; free <= MaxReplyTiming && began < 0; ++free) if (bench.Step(Free(1, free)).started) began = free;
            Require(began == MaxReplyTiming - 1 - DummyInputLag && bench.session.Replying(), "A reply timed after the free frame did not begin");
        }
        {
            // A recording that begins holding back, as a charge is recorded
            // ("[4]40f > 6LP"), replies on getting up as a typed charge does:
            // the hold from the hit that knocks the dummy down, kept charged
            // while it holds, and its button on the frame a jab's would be,
            // a reversal; the recorded hold's 40 frames are not played after
            // the knockdown. Timing moves both the same.
            std::vector<Input> charge(40, Input{LeftBit, LeftBit, 0, 0});
            charge.push_back({RightBit | 0x40, RightBit | 0x40, 0, 0}); charge.push_back({});
            const auto recorded = RecordingSchedule(charge, 0);
            Require(recorded.hold == 39 && recorded.anchor == 40 && ReplyLead(recorded) == 0, "A recording's leading hold was not found");
            std::vector<Input> walk(charge), motion(charge);
            for (int i = 0; i < 40; ++i) walk[i].raw = RightBit;
            motion.erase(motion.begin(), motion.begin() + 37);
            Require(RecordingHold(walk) == -1 && RecordingHold(motion) == -1 && RecordingHold(Dragon) == -1 && RecordingHold(Jab) == -1,
                "A walk forward, a motion's few frames or a press was taken for a hold");
            // Five frames of the hit, a timed knockdown of 30 (until 1 on its
            // last frame, as DummyWatch counts), then 60 free.
            // The frame Player 2's first attack button is given in, and whether
            // the reply held, played back, from the first frame after the hit.
            const auto wake = [](const std::vector<Input>& slot, int timing, bool& heldFromHit, bool& charged) {
                Bench bench({slot});
                bench.Only(Reversal::WakeUp).timing = timing;
                heldFromHit = charged = false;
                for (int frame = 0; frame < 95; ++frame) {
                    DummySeen seen; seen.stretch = 1;
                    if (frame < 5) seen.held = 1;
                    else if (frame < 35) { seen.held = 3; seen.until = 35 - frame; }
                    else { seen.free = frame - 35; seen.out = 3; seen.freed = frame == 35 ? 3 : 0; }
                    const Frame given = bench.session.Prepare(Frame{});
                    if (given[1].raw & AttackButtons) return frame;
                    if (frame == 1) heldFromHit = given[1].raw == RightBit;
                    if (frame == 20) charged = bench.session.Holding();
                    bench.session.Observe(false, false, -1, bench.session.Replying() && ReplyFirstMoveDue(bench.session.Schedule(), seen));
                    bench.session.Commit(given);
                    bench.Step(seen);
                }
                return -1;
            };
            bool held = false, charged = false, jabHeld = false, jabCharged = false;
            const int jab = wake(Jab, 0, jabHeld, jabCharged);
            Require(jab + DummyInputLag == 35, "A jab recording did not reply as a reversal");
            Require(wake(charge, 0, held, charged) == jab && held && charged, "A recorded charge did not hold from the hit and reply as a reversal");
            for (const int timing : {-5, 10, 30})
                Require(wake(charge, timing, held, charged) == jab + timing && wake(Jab, timing, jabHeld, jabCharged) == jab + timing,
                    "A recorded reply did not move by its timing");
        }
        {
            // A reset and an interruption before it begins drop it.
            for (const Action action : {Action::Restore, Action::Interrupt, Action::Play, Action::Stop, Action::AdvanceRecording}) {
                Bench bench({Dragon});
                Require(bench.Stretch(1, [&] { bench.Send(action); }) == 1000 && !bench.replies.Pending(), "A reset, interruption or command before the reply kept it");
            }
            Bench bench({Dragon});
            Require(bench.Stretch(1, [&] { bench.replies.Reset(); }) == 1000, "A gap in the frames kept the reply");
        }
        {
            // The order moves on only when a reply starts: one dropped leaves
            // the same slot for the next stretch.
            Bench bench({Jab, Frames({0x80, 0})});
            Require(bench.Stretch(1, [&] { bench.Send(Action::Interrupt); }) == 1000, "The interrupted reply began");
            Require(bench.Stretch(2) == 2 && bench.session.GetView().active == 0, "A reply that never started moved the order on");
            bench.session.StopReply();
            Require(bench.Stretch(3) == 2 && bench.session.GetView().active == 1, "A reply that started did not move the order on");
            // A recording that only stands is never pinned: with it alone on, there is no reply.
            Bench standing({Frames({0, 0, 0})});
            bool none = false;
            for (int until = 20; until >= 0; --until) none = standing.Step(Held(1, until)).none || none;
            Require(none && !standing.session.Replying(), "A recording that only stands was played as a reply");
        }
        {
            // Choices: drawn by weight, else in order, which as with recordings
            // moves on only once a reply starts.
            const auto choice = [](const std::vector<Input>& moves, int weight) { ReplyChoice c; c.moves = moves; c.anchor = 0; c.weight = weight; return c; };
            // Whether the dragon was pinned for the stretch, which then starts, or is dropped.
            const auto played = [&](Bench& bench, unsigned stretch, bool start) {
                bench.replies.Observe(bench.plans, Held(stretch, 19), bench.session, 0);
                const auto* pending = bench.replies.Pending();
                const bool second = pending && pending->frames.size() == Dragon.size();
                if (start) { Require(bench.Stretch(stretch) != 1000, "A choice did not start"); bench.session.StopReply(); }
                else bench.replies.Reset();
                return second;
            };
            Bench bench({});
            bench.Choices({choice(Jab, 1), choice(Dragon, 3)});
            Require(ValidReplyPlans(bench.plans), "A plan with two choices was refused");
            int dragons = 0;
            for (unsigned stretch = 1; stretch <= 100; ++stretch) dragons += played(bench, stretch, false);
            Require(dragons > 60 && dragons < 90, "The random draw did not follow the weights");
            bench.plans.order = Order::InOrder;
            const bool a = played(bench, 101, false), b = played(bench, 102, true), c = played(bench, 103, true), d = played(bench, 104, false);
            Require(a == b && b != c && c != d, "The choices did not follow one another as replies started");
            bench.plans.by[0].choices[0].weight = 0;
            Require(!ValidReplyPlans(bench.plans), "A choice without a weight was accepted");
        }
        // Quick stand while a reply plays the dummy from the pad: the game
        // checks once, on the first frame on the ground, for a new press of
        // Down among the last six frames of input, so the tap is made while
        // the dummy falls, under a held down or back charge too; only for
        // Quick, or Random when it rolls so, and Random draws once, as the
        // fall begins. On the ground the reply's own input plays.
        {
            FighterSample stand, fall, bound; stand.valid = fall.valid = bound.valid = true;
            stand.status = ActorStatus::Stand; fall.status = ActorStatus::DamageBlow; bound.status = ActorStatus::Bound;
            // minstd_rand's first draw is odd from seed 1, even from seed 2.
            const auto inputs = [&](QuickStandOption option, std::minstd_rand& random, const Input& charge) {
                QuickStand quick; std::vector<unsigned> downs;
                for (const auto& dummy : {stand, fall, fall, fall, fall, fall, fall, bound, bound}) {
                    quick.Observe(dummy, option, random);
                    const Input given = quick.Apply(charge);
                    downs.push_back(given.raw & given.mapped & 2);
                }
                return downs;
            };
            // The inputs given after the last five falling frames reach the game's
            // six frames of history by the first frame on the ground (one frame of lag).
            const auto pressedBeforeLanding = [](const std::vector<unsigned>& downs) {
                for (std::size_t i = 3; i < 7; ++i) if (!downs[i - 1] && downs[i]) return true;
                return false;
            };
            const Input downCharge{2, 2, 0, 0}, backCharge{4, 4, 0, 0};
            std::minstd_rand odd{1}, even{2};
            const auto drawnOnce = [](unsigned seed) { std::minstd_rand random{seed}; random.discard(1); return random; };
            const auto quickDown = inputs(QuickStandOption::Quick, even, downCharge), quickBack = inputs(QuickStandOption::Quick, even, backCharge);
            Require(pressedBeforeLanding(quickDown) && pressedBeforeLanding(quickBack), "Quick stand left no new Down press before the dummy landed");
            Require(quickDown[0] == 2 && quickDown[7] == 2 && quickDown[8] == 2 && !quickBack[0] && !quickBack[7] && !quickBack[8], "Quick stand changed the reply's input off the fall");
            Require(inputs(QuickStandOption::Normal, odd, downCharge) == std::vector<unsigned>(9, 2) && inputs(QuickStandOption::Delayed, odd, backCharge) == std::vector<unsigned>(9, 0),
                "Normal or Delayed tapped Down");
            Require(odd == std::minstd_rand{1} && even == std::minstd_rand{2}, "Quick stand drew a roll it does not use");
            Require(inputs(QuickStandOption::Random, odd, downCharge) == quickDown && inputs(QuickStandOption::Random, even, downCharge) == std::vector<unsigned>(9, 2),
                "Random did not follow its roll");
            Require(odd == drawnOnce(1) && even == drawnOnce(2), "Random did not draw once as the fall began");
        }
        std::puts("Training pending reply checks passed.");
        return 0;
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
}
