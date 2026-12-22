// The three reversals' plans (ReplyPlans.hxx): what an old single plan
// migrates to, the stun each answers, and which are valid.
#include "../training/ReplyPlans.hxx"
#include <cstdio>
#include <stdexcept>
using namespace sf4e::training;
void Require(bool pass, const char* why) { if (!pass) throw std::runtime_error(why); }
bool Values(const ReversalPlan& plan, int chance, int timing, bool stance) {
    return plan.chance == chance && plan.timing == timing && plan.varyStance == stance;
}
int main() {
    try {
        DummyPlan old; old.chance = 75; old.timing = 12; old.blocks = 4; old.varyStance = true; old.order = Order::InOrder;
        const auto migrated = [&](int when) { DummyPlan plan = old; plan.when = when; return MigratePlan(plan); };
        const auto on = [](const ReplyPlans& plans) {
            return (plans.by[0].on ? 1 : 0) | (plans.by[1].on ? 2 : 0) | (plans.by[2].on ? 4 : 0);
        };
        // Off, hit, block, getting up, any, a block count: which reversals come on.
        const int expected[ReplyTriggers] = {0, 4, 2, 1, 7, 2};
        for (int when = 0; when < ReplyTriggers; ++when) {
            const ReplyPlans plans = migrated(when);
            Require(on(plans) == expected[when], "An old plan turned on the wrong reversals");
            Require(ValidReplyPlans(plans), "A migrated plan was not valid");
            Require(plans.order == Order::InOrder, "A migrated plan lost the old order");
            for (const auto& reversal : plans.by)
                Require(Values(reversal, 75, 12, true) && reversal.source == AnySlotSource, "A migrated plan lost the old values");
        }
        // Blocks: one for after blocking and for any, the old count for a block count.
        Require(migrated(2).blocks == 1 && migrated(4).blocks == 1 && migrated(5).blocks == 4, "On block's count did not follow the old trigger");
        Require(migrated(0).blocks == 4, "An old plan's count was not kept for later");
        // The stun each reversal answers comes from which it is; On block's
        // from its count too.
        Require(ReversalTrigger(migrated(2), 1) == 2 && ReversalTrigger(migrated(5), 1) == BlockCountReply, "On block did not wait for its count");
        Require(ReversalTrigger(migrated(5), 0) == 3 && ReversalTrigger(migrated(5), 2) == 1, "Wake-up or On hit answered another stun");
        // A new set starts off, On block after one block.
        ReplyPlans fresh;
        Require(on(fresh) == 0 && fresh.blocks == 1 && fresh[Reversal::OnBlock].chance == 100 && fresh.order == Order::Random && ValidReplyPlans(fresh),
            "A new set did not start off");
        // Invalid: values out of range, a bad source, too many choices.
        const auto broken = [](void (*edit)(ReplyPlans&)) { ReplyPlans plans = MigratePlan(DummyPlan{}); edit(plans); return !ValidReplyPlans(plans); };
        Require(broken([](ReplyPlans& p) { p.by[2].chance = 101; }), "A chance over 100 was accepted");
        Require(broken([](ReplyPlans& p) { p.by[0].timing = MaxReplyTiming + 1; }), "A timing past a second was accepted");
        Require(broken([](ReplyPlans& p) { p.by[0].timing = MinReplyTiming - 1; }), "A timing too early was accepted");
        Require(broken([](ReplyPlans& p) { p.blocks = 0; }), "No blocks was accepted");
        Require(broken([](ReplyPlans& p) { p.blocks = MaxReplyBlocks + 1; }), "Too many blocks were accepted");
        Require(broken([](ReplyPlans& p) { p.order = static_cast<Order>(2); }), "An order past the last was accepted");
        Require(broken([](ReplyPlans& p) { p.by[2].source = RecordingsSource + 1; }), "A source past the recordings was accepted");
        Require(broken([](ReplyPlans& p) { p.by[2].source = AnySlotSource - 1; }), "A source before any slot was accepted");
        Require(broken([](ReplyPlans& p) { p.by[0].choices.resize(SlotCount + 1); }), "More choices than slots were accepted");
        Require(broken([](ReplyPlans& p) { p.by[1].choices.resize(1); }), "A choice with no moves was accepted");
        // Timing 0 is a reversal; a delayed reply waits up to a second past the free frame.
        ReplyPlans timed; timed.by[0].timing = 30;
        Require(ValidReplyPlans(timed) && MaxReplyTiming == 60 && MinReplyTiming == -5, "A delayed reply was refused");
        for (const int blocks : {1, MaxReplyBlocks}) { timed.blocks = blocks; Require(ValidReplyPlans(timed), "A block count in range was refused"); }
        std::puts("Reply plans checks passed.");
        return 0;
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
}
