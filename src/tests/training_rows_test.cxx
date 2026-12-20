// The Training menu's row table (TrainingRows.hxx): every row names words the
// catalogs have and a page that is there, values step and wrap through their
// choices, a greyed row says why and does nothing, the carousels list their
// mode's rows, and the menu's entries come from the table.
#include "../ui/TrainingRows.hxx"
#include "../ui/TrainingLab.hxx"
#include "../common/Localization.hxx"
#include "../training/RemoteOptions.hxx"
#include "test_support.hxx"
#include <imgui.h>
#include <algorithm>
#include <cstring>
#include <set>
#include <string>
#include <vector>

using namespace sf4e;
using namespace sf4e::ui;
using namespace sf4e::ui::training_rows;

namespace {
bool Known(const char* key) { return key && *key && std::strcmp(loc::T(key), key) != 0; }
const MenuEntry* Entry(const std::vector<MenuEntry>& entries, const char* id) {
    for (const auto& entry : entries) if (entry.id == id) return &entry;
    return nullptr;
}
std::vector<std::string> Ids(const std::vector<MenuEntry>& entries) {
    std::vector<std::string> ids;
    for (const auto& entry : entries) ids.push_back(entry.id);
    return ids;
}
MenuAction Adjust(const char* id, int delta) { MenuAction a; a.kind = MenuAction::Adjust; a.id = id; a.delta = delta; return a; }
MenuAction Activate(const char* id) { MenuAction a; a.kind = MenuAction::Activate; a.id = id; return a; }
}

int main() {
    ImGui::CreateContext();
    ImGui::GetIO().DisplaySize = ImVec2(1280, 800);
    ImGui::GetIO().Fonts->Build();
    ImGui::NewFrame();
    training::View view; view.available = view.ready = true; view.generation = 7;
    std::vector<training::Command> sent; bool accept = true;
    const TrainingSubmit submit = [&](const training::Command& c) { sent.push_back(c); return accept; };
    const RowContext context{view, submit};

    // The table: ids once each, in the menu's id alphabet, every word in the
    // catalogs, a value with something to step, an action with something to do,
    // a link to a page, and every phone option a real one.
    std::set<std::string> ids;
    for (const auto& row : Rows()) {
        CHECK_MSG(ids.insert(row.id).second, "%s", row.id);
        for (const char* c = row.id; *c; ++c) CHECK_MSG((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '.', "%s", row.id);
        CHECK_MSG(Known(row.label) && Known(row.detail), "%s", row.id);
        CHECK_MSG(*row.page && HasPage(row.page), "%s", row.id);
        if (row.kind == RowKind::Value)
            CHECK_MSG((row.choices && row.get && row.set && row.choices(context).size() >= 2) || row.adjust || row.act || *row.opens, "%s", row.id);
        if (row.kind == RowKind::Toggle) CHECK_MSG(row.get && row.set, "%s", row.id);
        if (row.kind == RowKind::Action) CHECK_MSG(static_cast<bool>(row.act), "%s", row.id);
        if (row.kind == RowKind::Link) CHECK_MSG(*row.opens != 0, "%s", row.id);
        if (row.phone) CHECK_MSG(training::remote::FindOption(row.phone) != nullptr, "%s", row.id);
        CHECK(Find(row.id) == &row);
    }
    // The six tabs are pages, and no page of the old menu is left.
    CHECK(Tabs().size() == 6);
    for (const char* tab : Tabs()) CHECK_MSG(HasPage(tab), "%s", tab);
    for (const char* old : {"home", "tools", "frame-data", "hud", "history"}) CHECK_MSG(!HasPage(old), "%s", old);
    // A greyed row says why in a word the catalogs have.
    {
        training::View idle = view; idle.ready = false; idle.checkpoint = false;
        const RowContext idleContext{idle, submit};
        for (const auto& row : Rows()) {
            const char* why = row.why ? row.why(idleContext) : nullptr;
            if (why && !row.describe) CHECK_MSG(Known(why), "%s", row.id);
        }
    }

    // Dummy Settings in the spec's order; the action the pause menu set to
    // Record is named, though no choice picks it, and Controls reads Dummy.
    view.dummy.guard = 1; view.dummy.action = 5; view.dummy.counterHit = 0; view.dummy.quickStand = 0;
    auto dummy = Entries("dummy", context);
    CHECK((Ids(dummy) == std::vector<std::string>{"dummy.controls", "dummy.action", "dummy.counter", "dummy.guard", "dummy.block-count", "dummy.quick"}));
    CHECK(Entry(dummy, "dummy.action")->value == loc::T("training.record") && Entry(dummy, "dummy.action")->choices.empty());
    CHECK(Entry(dummy, "dummy.controls")->value == loc::T("training.menu.dummy.controls.dummy"));
    const auto* guard = Entry(dummy, "dummy.guard");
    CHECK(guard->adjustable && guard->choices.size() >= 2 && guard->chosen == "#" + std::to_string(Find("dummy.guard")->get(context)));
    CHECK(guard->value == guard->choices[static_cast<std::size_t>(Find("dummy.guard")->get(context))].label);
    // Left and Right step the dummy through the game's choices, wrapping;
    // only the setting changed is in the command.
    const auto guards = Find("dummy.guard")->choices(context);
    const int at = Find("dummy.guard")->get(context), n = static_cast<int>(guards.size());
    CHECK(at >= 0);
    CHECK(Apply(Adjust("dummy.guard", -at - 1), context));
    CHECK(sent.size() == 1 && sent[0].action == training::Action::DummyState && sent[0].generation == 7 && sent[0].dummy.action == -1);
    CHECK(sent[0].dummy.guard == training::remote::DummyKindOf("guard").choices[static_cast<std::size_t>(n - 1)].value);
    // Controls on the CPU greys Action and says why; back to Dummy restores the stance last chosen.
    sent.clear(); view.dummy.action = 1;
    CHECK(Apply(Adjust("dummy.controls", 1), context) && sent.size() == 1 && sent[0].dummy.action == 3);
    view.dummy.action = 3; dummy = Entries("dummy", context);
    CHECK(!Entry(dummy, "dummy.action")->enabled && Entry(dummy, "dummy.action")->detail == loc::T("training.menu.why.controls_not_dummy"));
    sent.clear();
    CHECK(Apply(Adjust("dummy.action", 1), context) && sent.empty());
    view.dummy.action = 1; CHECK(Apply(Adjust("dummy.action", 1), context) && sent.size() == 1 && sent[0].dummy.action == 2);
    view.dummy.action = 3; sent.clear();
    CHECK(Apply(Adjust("dummy.controls", -1), context) && sent.size() == 1 && sent[0].dummy.action == 2);
    // A setting not yet read is greyed and says so.
    view.dummy.counterHit = -1; sent.clear(); dummy = Entries("dummy", context);
    CHECK(!Entry(dummy, "dummy.counter")->enabled && Entry(dummy, "dummy.counter")->detail == loc::T("training.menu.why.not_reported"));
    CHECK(Apply(Adjust("dummy.counter", 1), context) && sent.empty());
    view.dummy.counterHit = 0;
    // Block count needs On block, and writes its plan's count.
    auto& lab = training_lab::State();
    lab.plans = {};
    CHECK(!Entry(Entries("dummy", context), "dummy.block-count")->enabled);
    lab.plans[training::Reversal::OnBlock].on = true; sent.clear();
    CHECK(Entry(Entries("dummy", context), "dummy.block-count")->enabled);
    CHECK(Apply(Adjust("dummy.block-count", 1), context) && lab.plans.blocks == 2);
    CHECK(!sent.empty() && sent.back().action == training::Action::DummyPlans);
    // A refused command says so.
    accept = false; sent.clear();
    CHECK(Apply(Adjust("dummy.quick", 1), context));
    bool failed = false;
    CHECK(TrainingNotice(failed) == loc::T("training.command_rejected") && failed);
    accept = true;

    // Basic: no position saved yet greys Reset and says why; Select on it sends nothing.
    view.checkpoint = false; sent.clear();
    auto basic = Entries("basic", context);
    CHECK(Ids(basic).front() == "basic.save-pos" && Ids(basic)[1] == "basic.reset-pos" && !Entry(basic, "basic.remote") && !Entry(basic, "basic.back-to-room"));
    CHECK(Entry(basic, "basic.save-pos")->enabled && !Entry(basic, "basic.reset-pos")->enabled);
    CHECK(Entry(basic, "basic.reset-pos")->detail == loc::T("training.menu.why.no_position"));
    CHECK(Apply(Activate("basic.reset-pos"), context) && sent.empty());
    view.checkpoint = true;
    basic = Entries("basic", context);
    CHECK(Entry(basic, "basic.reset-pos")->enabled && Entry(basic, "basic.reset-pos")->detail == loc::T("training.position.reset.detail"));
    CHECK(Apply(Activate("basic.reset-pos"), context) && sent.size() == 1 && sent[0].action == training::Action::Restore && sent[0].requestId);
    // Out of a fight both say they wait for one.
    view.ready = false; basic = Entries("basic", context);
    CHECK(Entry(basic, "basic.save-pos")->detail == loc::T("training.menu.why.not_in_fight") && !Entry(basic, "basic.save-pos")->enabled);
    view.ready = true;
    // Corner: Left and Right pick the wall, Select places the fighters there.
    sent.clear();
    CHECK(Apply(Adjust("basic.corner-dummy", 1), context) && sent.empty());
    CHECK(Apply(Activate("basic.corner-dummy"), context) && sent.size() == 1 && sent[0].action == training::Action::Corner && sent[0].cornered == 1);
    // In a room's Training the way back to it is listed.
    TrainingRoomStatus room; room.room = "Friday";
    const RowContext roomContext{view, submit, nullptr, &room};
    CHECK(Entry(Entries("basic", roomContext), "basic.back-to-room") != nullptr);

    // The position keys: one key does one thing, so a step passes over the other row's key.
    lab.keys = {{1, 2}};
    auto shortcuts = Entries("shortcuts", context);
    CHECK(Entry(shortcuts, "sc.reset")->value == "F2" && Entry(shortcuts, "sc.save")->value == "F3");
    CHECK(Apply(Adjust("sc.reset", 1), context) && lab.keys[0] == 3);
    CHECK(Apply(Adjust("sc.reset", -1), context) && lab.keys[0] == 1);
    // Off is never passed over, by either key, and the list wraps.
    CHECK(Apply(Adjust("sc.reset", -2), context) && lab.keys[0] == -1);
    CHECK(Apply(Adjust("sc.reset", -1), context) && lab.keys[0] == 10);
    CHECK(Entry(Entries("shortcuts", context), "sc.reset")->value == "F11");
    // View on the pad: Right is On, Left is Off; greyed while the layout gives View an attack.
    CHECK(Apply(Adjust("sc.pad", -1), context) && !TrainingPadBackOn() && !lab.flags.padBack);
    CHECK(Apply(Adjust("sc.pad", 1), context) && TrainingPadBackOn());
    CHECK(Entry(Entries("shortcuts", context), "sc.pad")->toggle == MenuSwitch::On);
    input::TrainingButtons attacked; attacked.viewFights = true; SetTrainingPadButtons(attacked);
    const auto back = *Entry(Entries("shortcuts", context), "sc.pad");
    CHECK(!back.enabled && back.detail.find(loc::Tf("button_layout.view_fight", TrainingPadNames().view)) != std::string::npos);
    CHECK(Apply(Adjust("sc.pad", -1), context) && TrainingPadBackOn());
    SetTrainingPadButtons({});
    // Shortcut Settings: each flag is its row's On/Off and reaches the game thread's copy.
    {
        const char* const ids[] = {"sc.game-menu", "sc.corner-dummy", "sc.corner-you", "sc.record", "sc.play", "sc.hud"};
        bool input::ShortcutFlags::* const flags[] = {&input::ShortcutFlags::gameMenu, &input::ShortcutFlags::cornerDummy, &input::ShortcutFlags::cornerYou,
            &input::ShortcutFlags::record, &input::ShortcutFlags::play, &input::ShortcutFlags::hud};
        training_lab::SetShortcutFlags({});
        for (int i = 0; i < 6; ++i) {
            CHECK(Apply(Adjust(ids[i], -1), context) && !(lab.flags.*flags[i]) && !(TrainingShortcuts().*flags[i]));
            // Exactly that one is off.
            int off = 0; for (const auto flag : flags) off += TrainingShortcuts().*flag ? 0 : 1;
            CHECK(off == 1 && TrainingShortcuts().menuTap && TrainingShortcuts().padBack);
            CHECK(Apply(Adjust(ids[i], 1), context) && lab.flags.*flags[i]);
        }
        // The menu's tap cannot go Off while the pad has no controls button of its own.
        CHECK(Apply(Adjust("sc.menu", -1), context) && lab.flags.menuTap);
        CHECK(Entry(Entries("shortcuts", context), "sc.menu")->detail == loc::T("training.menu.sc.menu.why"));
        input::TrainingButtons quick; quick[gamepads::TrainingControlsButton].mask = 8; SetTrainingPadButtons(quick);
        CHECK(Apply(Adjust("sc.menu", -1), context) && !lab.flags.menuTap && !TrainingShortcuts().menuTap);
        CHECK(Apply(Adjust("sc.menu", 1), context) && lab.flags.menuTap);
        SetTrainingPadButtons({});
        // The pad's Back is one flag, read by the game thread from the same bits.
        CHECK(Apply(Adjust("sc.pad", -1), context) && !lab.flags.padBack && !TrainingShortcuts().padBack && !TrainingPadBackOn());
        CHECK(Apply(Adjust("sc.pad", 1), context) && lab.flags.padBack && TrainingPadBackOn());
    }

    // Recording: the carousel first, then the eight slots; each mode lists its own rows.
    view.lengths = {}; view.lengths[0] = 90; view.on[0] = true; view.selected = 0; view.mode = training::Mode::Idle;
    RecordingMode() = 0;
    auto recording = Ids(Entries("recording", context));
    CHECK(recording.size() == 13 && recording[0] == "rec.carousel" && recording[1] == "rec.slot-0" && recording[8] == "rec.slot-7");
    CHECK(std::find(recording.begin(), recording.end(), "rec.countdown") != recording.end() && std::find(recording.begin(), recording.end(), "rec.order") == recording.end());
    // The slot that records says so in words, and Select on it, recorded, asks first.
    auto slots = Entries("recording", context);
    CHECK(Entry(slots, "rec.slot-0")->value.find(loc::T("training.menu.rec.slot.target")) == 0 && Entry(slots, "rec.slot-0")->confirm);
    CHECK(!Entry(slots, "rec.slot-1")->confirm && Entry(slots, "rec.slot-1")->value == loc::T("training.slot.empty"));
    // Select on another slot makes it the one that records; Left on a recorded slot turns it off.
    sent.clear();
    CHECK(Apply(Activate("rec.slot-1"), context) && sent.size() == 1 && sent[0].action == training::Action::Select && sent[0].slot == 1);
    sent.clear();
    CHECK(Apply(Adjust("rec.slot-0", -1), context) && sent.size() == 1 && sent[0].action == training::Action::SlotOn && !sent[0].on);
    sent.clear(); CHECK(Apply(Adjust("rec.slot-1", 1), context) && sent.empty());
    // Right on the carousel shows Playback: its rows, none of Record's.
    CHECK(Apply(Adjust("rec.carousel", 1), context) && RecordingMode() == 1);
    recording = Ids(Entries("recording", context));
    CHECK(std::find(recording.begin(), recording.end(), "rec.order") != recording.end() && std::find(recording.begin(), recording.end(), "rec.countdown") == recording.end());
    CHECK(!Entry(Entries("recording", context), "rec.slot-0")->confirm);
    // In Playback Select plays the slot and closes the controls once done.
    sent.clear();
    CHECK(Apply(Activate("rec.slot-0"), context) && sent.size() == 1 && sent[0].action == training::Action::Play);
    RecordingMode() = 0;

    // Reversal: the carousel shows one reversal's rows, then the three the reversals share.
    lab.plans = {}; ReversalMode() = 0;
    auto reversal = Ids(Entries("reply", context));
    CHECK((reversal == std::vector<std::string>{"rev.carousel", "rev.wake.on", "rev.wake.with", "rev.wake.timing", "rev.wake.chance", "rev.wake.stance", "rev.slots", "rev.order", "rev.clear-all"}));
    // Its values are greyed, with the reversal named, until it is on.
    auto replyEntries = Entries("reply", context);
    CHECK(!Entry(replyEntries, "rev.wake.timing")->enabled && Entry(replyEntries, "rev.wake.timing")->detail == loc::Tf("training.menu.why.reversal_off", loc::T("training.menu.rev.mode.wake")));
    sent.clear();
    CHECK(Apply(Adjust("rev.wake.on", 1), context) && lab.plans[training::Reversal::WakeUp].on);
    CHECK(!sent.empty() && sent.back().action == training::Action::DummyPlans);
    CHECK(Entry(Entries("reply", context), "rev.wake.timing")->enabled);
    // The carousel's modes say which reversal is on.
    CHECK(Entry(Entries("reply", context), "rev.carousel")->value == std::string(loc::T("training.menu.rev.mode.wake")) + ": " + loc::T("common.on"));
    CHECK(Apply(Adjust("rev.carousel", 1), context) && ReversalMode() == 1 && Ids(Entries("reply", context))[1] == "rev.block.on");
    ReversalMode() = 0;
    // A reversal's rows and the phone's options are one setting: each value
    // the phone writes is the row's choice at the same place.
    for (const auto& row : Rows()) {
        if (std::strcmp(row.page, "reply") || !row.phone || !row.get) continue;
        const auto* option = training::remote::FindOption(row.phone);
        CHECK_MSG(option && option->lab, "%s", row.id);
        if (!option || !option->lab) continue;
        for (std::size_t k = 0; k < option->choices.size(); ++k) {
            training::remote::Settings phone{lab.meter, lab.plans, lab.check, lab.recording};
            CHECK(training::remote::WriteLab(phone, row.phone, option->choices[k].value));
            lab.plans = phone.plans;
            CHECK_MSG(row.get(context) == static_cast<int>(k), "%s %d", row.id, static_cast<int>(k));
        }
    }
    lab.plans = {};
    // Restore default on Reversal Settings turns the reversals off and keeps
    // On block's count, which is the Dummy tab's.
    lab.plans.blocks = 3; lab.plans.order = training::Order::InOrder;
    RestoreDefaults("reply", context);
    CHECK(!lab.plans[training::Reversal::WakeUp].on && lab.plans.order == training::Order::Random && lab.plans.blocks == 3);
    lab.plans = {};
    // Empty all slots asks first, and is greyed with nothing to empty.
    CHECK(Entry(Entries("reply", context), "rev.clear-all")->confirm && !Entry(Entries("reply", context), "rev.clear-all")->enabled);

    // Screen Display: the meter off greys what only the meter shows.
    lab.meter = {};
    CHECK(Entry(Entries("display", context), "disp.frames")->enabled);
    CHECK(Apply(Adjust("disp.meter", -1), context) && !lab.meter.bars);
    CHECK(!Entry(Entries("display", context), "disp.frames")->enabled);
    CHECK(Apply(Adjust("disp.meter", 1), context) && lab.meter.bars);

    // A value Restore default would change is marked for the value colour;
    // one at its default is not, and the lab is left as it was.
    lab.meter = {};
    auto display = Entries("display", context);
    CHECK(!Entry(display, "disp.frames")->valueHighlighted && !Entry(display, "disp.meter")->valueHighlighted);
    CHECK(Apply(Adjust("disp.frames", 1), context) && lab.meter.shown == 90);
    display = Entries("display", context);
    CHECK(Entry(display, "disp.frames")->valueHighlighted && !Entry(display, "disp.meter")->valueHighlighted && lab.meter.shown == 90);
    // Rows read the lab their context names: another lab's values show and
    // are marked against its own defaults, and the overlay's lab is not read.
    {
        training_lab::Lab other; other.meter.shown = 120; other.meter.bars = false;
        const RowContext elsewhere{view, submit, nullptr, nullptr, &other};
        const auto shown = Entries("display", elsewhere);
        CHECK(Entry(shown, "disp.frames")->value == "120" && Entry(shown, "disp.frames")->valueHighlighted && Entry(shown, "disp.meter")->valueHighlighted);
        CHECK(lab.meter.shown == 90 && lab.meter.bars && other.meter.shown == 120);
    }
    view.dummy.action = 1; view.dummy.quickStand = 0;
    dummy = Entries("dummy", context);
    CHECK(Entry(dummy, "dummy.action")->valueHighlighted && !Entry(dummy, "dummy.quick")->valueHighlighted && view.dummy.action == 1);
    lab.meter = {};
    // Restore default on Shortcut Settings turns every shortcut On again; each
    // one turned Off is marked until then, and none after.
    {
        const char* const flagIds[] = {"sc.menu", "sc.game-menu", "sc.pad", "sc.corner-dummy", "sc.corner-you", "sc.record", "sc.play", "sc.hud"};
        training_lab::SetShortcutFlags(input::ShortcutFlags::FromBits(0));
        auto marked = Entries("shortcuts", context);
        for (const char* id : flagIds) CHECK_MSG(Entry(marked, id)->valueHighlighted, "%s", id);
        RestoreDefaults("shortcuts", context);
        CHECK(lab.flags == input::ShortcutFlags{} && TrainingShortcuts() == input::ShortcutFlags{} && TrainingPadBackOn());
        marked = Entries("shortcuts", context);
        for (const char* id : flagIds) CHECK_MSG(!Entry(marked, id)->valueHighlighted && Entry(marked, id)->toggle == MenuSwitch::On, "%s", id);
    }

    // Every battle gets the plan and how a recording starts again, so a
    // command a reset dropped reaches the next battle; the same battle once.
    lab.recording.countdown = 3;
    for (const std::uint64_t generation : {std::uint64_t(40), std::uint64_t(41)}) {
        view.generation = generation; sent.clear();
        TrainingHotkeys(view, submit);
        const auto count = [&](training::Action action) {
            return std::count_if(sent.begin(), sent.end(), [&](const training::Command& c) { return c.action == action && c.generation == generation; });
        };
        CHECK(count(training::Action::DummyPlans) == 1 && count(training::Action::RecordingStart) == 1);
        CHECK(std::any_of(sent.begin(), sent.end(), [](const training::Command& c) { return c.action == training::Action::RecordingStart && c.start.countdown == 3; }));
        sent.clear(); TrainingHotkeys(view, submit);
        CHECK(sent.empty());
    }
    lab.recording = {}; view.generation = 7;

    // An id the table does not have is left to its page's own handler.
    CHECK(!Apply(Adjust("reply-order", 1), context) && !Apply(Activate("record"), context));
    ImGui::EndFrame();
    ImGui::DestroyContext();
    std::puts("Training rows: the table, its entries and its actions passed");
    return 0;
}
