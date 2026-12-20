// The three reversals' plans (ReplyPlans.hxx): what an old single plan
// migrates to, what they show as the old single trigger, and which are valid.
#include "../training/ReplyPlans.hxx"
#include <cstdio>
#include <stdexcept>
using namespace sf4e::training;
void Require(bool pass, const char* why) { if (!pass) throw std::runtime_error(why); }
bool Values(const DummyPlan& plan, int chance, int timing, bool stance) {
    return plan.chance == chance && plan.timing == timing && plan.varyStance == stance && plan.order == Order::InOrder;
}
int main() {
    try {
        DummyPlan old; old.chance = 75; old.timing = 12; old.blocks = 4; old.varyStance = true; old.order = Order::InOrder;
        const auto migrated = [&](int when) { DummyPlan plan = old; plan.when = when; return MigratePlan(plan); };
        const auto on = [](const ReplyPlans& plans) {
            return (ReversalOn(plans, 0) ? 1 : 0) | (ReversalOn(plans, 1) ? 2 : 0) | (ReversalOn(plans, 2) ? 4 : 0);
        };
        // Off, hit, block, getting up, any, a block count: which reversals come on.
        const int expected[ReplyTriggers] = {0, 4, 2, 1, 7, 2};
        for (int when = 0; when < ReplyTriggers; ++when) {
            const ReplyPlans plans = migrated(when);
            Require(on(plans) == expected[when], "An old plan turned on the wrong reversals");
            Require(ValidReplyPlans(plans), "A migrated plan was not valid");
            for (const auto& reversal : plans.by)
                Require(Values(reversal.plan, 75, 12, true) && reversal.source == AnySlotSource, "A migrated plan lost the old values");
            for (int i = 0; i < ReversalCount; ++i) Require(!ReversalOn(plans, i) || plans.by[i].plan.when == ReversalWhen[i], "A reversal answered another stun");
            Require(LegacyWhen(plans) == when, "The migrated plans did not show as the old trigger");
            Require(LegacyPlan(plans).chance == 75 && LegacyPlan(plans).when == when, "The old plan did not come back");
        }
        // Blocks: one for after blocking and for any, the old count for a block count.
        Require(migrated(2)[Reversal::OnBlock].blocks == 1 && migrated(4)[Reversal::OnBlock].blocks == 1 && migrated(5)[Reversal::OnBlock].blocks == 4,
            "On block's count did not follow the old trigger");
        Require(migrated(0)[Reversal::OnBlock].blocks == 4, "An old plan's count was not kept for later");
        Require(TriggerWhen(migrated(2)[Reversal::OnBlock]) == 2 && TriggerWhen(migrated(5)[Reversal::OnBlock]) == BlockCountReply,
            "On block did not wait for its count");
        // A new set starts off, On block after one block.
        ReplyPlans fresh;
        Require(on(fresh) == 0 && fresh[Reversal::OnBlock].blocks == 1 && fresh[Reversal::OnBlock].chance == 100 && ValidReplyPlans(fresh), "A new set did not start off");
        // The old trigger chosen again: one reversal, as the old choice meant.
        ReplyPlans plans = migrated(4); plans.by[2].source = 3;
        ReplyPlans chosen = WithLegacyWhen(plans, 2);
        Require(on(chosen) == 2 && LegacyWhen(chosen) == 2 && chosen.by[2].source == 3, "Choosing after blocking did not leave On block alone on");
        chosen = WithLegacyWhen(chosen, BlockCountReply);
        Require(LegacyWhen(chosen) == BlockCountReply && chosen[Reversal::OnBlock].blocks == 2, "Choosing a block count did not ask for two blocks");
        Require(LegacyWhen(WithLegacyWhen(chosen, 0)) == 0, "Choosing off left a reversal on");
        // All three on with different values is not "any".
        plans = migrated(4); plans[Reversal::OnHit].chance = 50;
        Require(LegacyWhen(plans) == 3, "Different values showed as any");
        // Invalid: a reversal answering another stun, values out of range, a bad source.
        const auto broken = [](void (*edit)(ReplyPlans&)) { ReplyPlans plans = MigratePlan(DummyPlan{}); edit(plans); return !ValidReplyPlans(plans); };
        Require(broken([](ReplyPlans& p) { p.by[1].plan.when = 3; }), "On block answering a knockdown was accepted");
        Require(broken([](ReplyPlans& p) { p.by[0].plan.when = 4; }), "Wake-up answering any stun was accepted");
        Require(broken([](ReplyPlans& p) { p.by[2].plan.chance = 101; }), "A chance over 100 was accepted");
        Require(broken([](ReplyPlans& p) { p.by[0].plan.timing = MaxReplyTiming + 1; }), "A timing past a second was accepted");
        Require(broken([](ReplyPlans& p) { p.by[0].plan.timing = MinReplyTiming - 1; }), "A timing too early was accepted");
        Require(broken([](ReplyPlans& p) { p.by[1].plan.blocks = 0; }), "No blocks was accepted");
        Require(broken([](ReplyPlans& p) { p.by[1].plan.blocks = MaxReplyBlocks + 1; }), "Too many blocks were accepted");
        Require(broken([](ReplyPlans& p) { p.by[2].source = RecordingsSource + 1; }), "A source past the recordings was accepted");
        Require(broken([](ReplyPlans& p) { p.by[2].source = AnySlotSource - 1; }), "A source before any slot was accepted");
        Require(broken([](ReplyPlans& p) { p.by[0].plan.choices.resize(SlotCount + 1); }), "More choices than slots were accepted");
        std::puts("Reply plans checks passed.");
        return 0;
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
}
