#include "TrainingRowKit.hxx"
#include <algorithm>

// The Reversal Settings tab (spec 3.4): a carousel of Wake-up, On block and On hit
// over one set of rows for the mode shown, then the rows all three share; and
// the Reply slots page (3.8).
namespace sf4e { namespace ui { namespace training_rows {
namespace {
using training::Reversal;
using training::ReversalCount;
const char* const ModeKeys[ReversalCount] = {"training.menu.rev.mode.wake", "training.menu.rev.mode.block", "training.menu.rev.mode.hit"};
const char* const OnKeys[ReversalCount] = {"training.menu.rev.wake.on", "training.menu.rev.block.on", "training.menu.rev.hit.on"};
const char* const Suffix[ReversalCount] = {"Wake", "Block", "Hit"};
using training::ReversalSetting;
training::ReversalPlan& By(const RowContext& c, int trigger) { return LabOf(c).plans.by[trigger]; }
// One setting of a reversal, read and set through the accessor the phone's options use too.
int Value(const RowContext& c, int trigger, ReversalSetting setting) { return training::ReversalValue(By(c, trigger), setting); }
void SetValue(const RowContext& c, int trigger, ReversalSetting setting, int value) { training::ReversalValue(By(c, trigger), setting, &value); CommitPlans(c); }
Read Reading(int trigger, ReversalSetting setting) { return [trigger, setting](const RowContext& c) { return Value(c, trigger, setting); }; }
Write Writing(int trigger, ReversalSetting setting) { return [trigger, setting](const RowContext& c, int value) { SetValue(c, trigger, setting, value); }; }
bool On(const RowContext& c, int trigger) { return Value(c, trigger, ReversalSetting::On) != 0; }
std::string Mode(int trigger) { return loc::T(ModeKeys[trigger]); }
// The reply's slots as "On, ]HP[ x3" so a screen reader says all of it.
std::string SlotText(const training::ReplySlotSetting& slot) {
    if (slot.moves.empty()) return loc::T("training.slot.empty");
    std::string text = std::string(loc::T(slot.on ? "common.on" : "common.off")) + ", " + slot.moves;
    if (slot.weight > 1) text += " x" + std::to_string(slot.weight);
    return text;
}
// A row of one reversal, shown while the carousel is on it and greyed with its reason while it is off.
TrainingRow OfTrigger(TrainingRow row, int trigger, bool needsOn) {
    row.listed = [trigger](const RowContext&) { return ReversalMode() == trigger; };
    if (!needsOn) return row;
    const char* const detail = row.detail;
    row.why = [trigger](const RowContext& c) { return On(c, trigger) ? nullptr : "training.menu.why.reversal_off"; };
    row.describe = [trigger, detail](const RowContext& c) {
        return On(c, trigger) ? std::string(loc::T(detail)) : loc::Tf("training.menu.why.reversal_off", Mode(trigger));
    };
    return row;
}
std::vector<Option> Replies(const RowContext& c) {
    std::vector<Option> options{{training::AnySlotSource, loc::T("training.menu.rev.with.any")}};
    for (int slot = 0; slot < training::SlotCount; ++slot) {
        const auto& moves = LabOf(c).slots[slot].moves;
        options.push_back({slot, loc::Tf("training.slot", slot + 1) + " - " + (moves.empty() ? std::string(loc::T("training.slot.empty")) : moves)});
    }
    options.push_back({training::RecordingsSource, loc::T("training.menu.rev.with.recordings")});
    return options;
}
}
std::vector<TrainingRow> ReversalRows() {
    std::vector<TrainingRow> rows;
    auto carousel = Pick("rev.carousel", "reply", "training.menu.rev.carousel", "training.menu.rev.carousel.detail",
        [](const RowContext& c) {
            std::vector<Option> options;
            for (int t = 0; t < ReversalCount; ++t) options.push_back({t, Mode(t) + ": " + loc::T(On(c, t) ? "common.on" : "common.off")});
            return options;
        },
        [](const RowContext&) { return ReversalMode(); }, [](const RowContext&, int mode) { ReversalMode() = mode; });
    carousel.carousel = true;
    rows.push_back(carousel);
    for (int t = 0; t < ReversalCount; ++t) {
        const std::string id = std::string("rev.") + (t == 0 ? "wake" : t == 1 ? "block" : "hit") + ".";
        const std::string phone = Suffix[t];
        auto on = OfTrigger(Switch(Intern(id + "on"), "reply", OnKeys[t], "training.menu.rev.on.detail",
            [t](const RowContext& c) { return On(c, t); },
            [t](const RowContext& c, bool value) { SetValue(c, t, ReversalSetting::On, value); }), t, false);
        on.phone = Intern("reply" + phone + "On");
        rows.push_back(on);
        auto with = OfTrigger(Pick(Intern(id + "with"), "reply", "training.menu.rev.with", "training.menu.rev.with.detail", Replies,
            Reading(t, ReversalSetting::Source), Writing(t, ReversalSetting::Source)), t, true);
        with.phone = Intern("replyWith" + phone);
        // Nothing to play: no typed slot on and no recording on.
        const auto base = with.describe;
        with.describe = [base](const RowContext& c) {
            const auto& slots = LabOf(c).slots;
            const bool slotOn = std::any_of(slots.begin(), slots.end(), [](const auto& slot) { return slot.on; });
            return base(c) + (!slotOn && !c.view.replyable ? std::string("\n") + loc::T("training.reply.no_recordings_on") : std::string());
        };
        rows.push_back(with);
        auto timing = OfTrigger(Pick(Intern(id + "timing"), "reply", "training.reply.timing", "training.reply.timing.detail",
            [](const RowContext&) {
                std::vector<Option> options;
                for (int n = training::MinReplyTiming; n <= training::MaxReplyTiming; ++n) options.push_back({n, (n > 0 ? "+" : "") + std::to_string(n) + " f"});
                return options;
            },
            Reading(t, ReversalSetting::Timing), Writing(t, ReversalSetting::Timing)), t, true);
        timing.phone = Intern("replyTiming" + phone);
        rows.push_back(timing);
        auto chance = OfTrigger(Pick(Intern(id + "chance"), "reply", "training.reply.chance", "training.reply.chance.detail",
            [](const RowContext&) { return Numbered({25, 50, 75, 100}, "%"); },
            Reading(t, ReversalSetting::Chance), Writing(t, ReversalSetting::Chance)), t, true);
        chance.phone = Intern("replyChance" + phone);
        rows.push_back(chance);
        auto stance = OfTrigger(Switch(Intern(id + "stance"), "reply", "training.reply.vary_stance", "training.reply.vary_stance.detail",
            [t](const RowContext& c) { return Value(c, t, ReversalSetting::Stance) != 0; },
            [t](const RowContext& c, bool value) { SetValue(c, t, ReversalSetting::Stance, value); }), t, true);
        stance.phone = Intern("replyStance" + phone);
        rows.push_back(stance);
    }
    rows.push_back(Open("rev.slots", "reply", "training.menu.rev.slots", "training.menu.rev.slots.detail", "reply-slots", [](const RowContext& c) {
        const auto& slots = LabOf(c).slots;
        return loc::Tf("training.menu.rev.slots.count", std::count_if(slots.begin(), slots.end(), [](const auto& slot) { return slot.on; }), training::SlotCount);
    }));
    rows.push_back(Pick("rev.order", "reply", "training.reply.order", "training.menu.rev.order.detail",
        [](const RowContext&) { return std::vector<Option>{{0, loc::T("training.order.random")}, {1, loc::T("training.order.in_order")}}; },
        [](const RowContext& c) { return LabOf(c).plans.order == training::Order::InOrder ? 1 : 0; },
        [](const RowContext& c, int value) { LabOf(c).plans.order = value ? training::Order::InOrder : training::Order::Random; CommitPlans(c); }));
    auto clear = Do("rev.clear-all", "reply", "training.reply.clear_all", "training.reply.clear_all.detail", [](const RowContext& c) {
        for (auto& slot : LabOf(c).slots) slot = {};
        CommitPlans(c);
    });
    clear.confirm = Always;
    clear.why = [](const RowContext& c) {
        const auto& slots = LabOf(c).slots;
        return std::any_of(slots.begin(), slots.end(), [](const auto& slot) { return !slot.moves.empty(); }) ? nullptr : "training.menu.why.slots_empty";
    };
    rows.push_back(clear);
    // The eight reply slots, a page of their own: Left and Right turn one on or off, Select opens it.
    for (int n = 0; n < training::SlotCount; ++n) {
        TrainingRow row;
        row.id = Intern("slots." + std::to_string(n)); row.page = "reply-slots"; row.kind = RowKind::Value; row.label = "training.reply.slot"; row.detail = "training.reply.slot.detail";
        row.name = [n](const RowContext&) { return loc::Tf("training.reply.slot", n + 1); };
        row.text = [n](const RowContext& c) { return SlotText(LabOf(c).slots[n]); };
        row.on = [n](const RowContext& c) { return LabOf(c).slots[n].on; };
        row.adjust = [n](const RowContext& c, int delta) {
            auto& slot = LabOf(c).slots[n];
            if (slot.moves.empty()) return;
            slot.on = delta > 0; CommitPlans(c);
        };
        row.act = [n](const RowContext& c) { LabOf(c).slotAt = n; LabOf(c).lit.clear(); TrainingNavigation().Push("reply-slot"); };
        rows.push_back(row);
    }
    return rows;
}
} } }
