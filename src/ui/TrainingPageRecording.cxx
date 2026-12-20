#include "TrainingRowKit.hxx"
#include "TrainingRemote.hxx"
#include <algorithm>

// The Recording Settings tab (spec 3.3): a carousel of Record and Playback over the
// eight recording slots, and the rows of whichever mode is shown.
namespace sf4e { namespace ui { namespace training_rows {
namespace {
using training::Action;
using training::Command;
using training::Mode;
bool Recording() { return RecordingMode() == 0; }
bool Idle(const RowContext& c) { return c.view.ready && c.view.mode == Mode::Idle; }
const char* SlotWhy(const RowContext& c) { return Idle(c) ? nullptr : "training.menu.why.not_in_fight"; }
const char* NeedsRecorded(const RowContext& c) {
    return !Idle(c) ? "training.menu.why.not_in_fight" : c.view.lengths[c.view.selected] > 0 ? nullptr : "training.menu.why.slot_empty";
}
bool ShownIn(bool recording) { return Recording() == recording; }
// "Records here, 94 f, On": the slot's words in one value, so no part of it is a colour or a place alone.
std::string SlotValue(const RowContext& c, int slot) {
    const auto& view = c.view;
    std::string text = view.lengths[slot] > 0 ? std::string(loc::T(view.on[slot] ? "common.on" : "common.off")) + ", " + std::to_string(view.lengths[slot]) + " f"
        : std::string(loc::T("training.slot.empty"));
    if (Recording() && slot == view.selected) text = std::string(loc::T("training.menu.rec.slot.target")) + ", " + text;
    return text;
}
TrainingRow Slot(int slot) {
    TrainingRow row;
    row.id = Intern("rec.slot-" + std::to_string(slot)); row.page = "recording"; row.kind = RowKind::Value; row.label = "training.slot"; row.detail = "training.menu.rec.slot.detail";
    row.name = [slot](const RowContext&) { return loc::Tf("training.slot", slot + 1); };
    row.text = [slot](const RowContext& c) { return SlotValue(c, slot); };
    row.why = SlotWhy;
    row.describe = [slot](const RowContext& c) {
        const auto& view = c.view;
        if (const char* why = SlotWhy(c)) return std::string(loc::T(why));
        const bool recorded = view.lengths[slot] > 0;
        std::string text = recorded ? loc::Tf("training.menu.rec.slot.detail", view.lengths[slot]) : std::string(loc::T("training.menu.rec.slot.empty"));
        if (!Recording()) return text + (recorded ? std::string("\n") + loc::T("training.menu.rec.slot.play") : std::string());
        if (slot != view.selected) return text + "\n" + loc::T("training.menu.rec.slot.choose");
        return text + "\n" + (recorded ? loc::T("training.record.overwrite") : loc::Tf("training.record.standby_detail", TrainingKeyName(TrainingRecordKey), TrainingPadChord()));
    };
    row.on = [slot](const RowContext& c) { return c.view.on[slot]; };
    // Left and Right turn a recorded slot on or off for Play and the dummy's reply.
    row.adjust = [slot](const RowContext& c, int delta) {
        if (c.view.lengths[slot] <= 0) return;
        Command command; command.action = Action::SlotOn; command.slot = slot; command.on = delta > 0;
        Send(c, command);
    };
    row.act = [slot](const RowContext& c) {
        const auto& view = c.view;
        Command select; select.action = Action::Select; select.slot = slot;
        if (!Recording()) {
            // Play it: this slot, as Play does, then back to the fight.
            if (view.lengths[slot] <= 0) return;
            if (slot != view.selected && !Send(c, select)) return;
            Command play; play.action = Action::Play;
            Send(c, play, true);
            return;
        }
        if (slot != view.selected) { Send(c, select); return; }
        Command record; record.action = Action::AdvanceRecording;
        Send(c, record, true);
    };
    // Select on the slot that records, already recorded, asks before recording over it.
    row.confirm = [slot](const RowContext& c) { return Recording() && slot == c.view.selected && c.view.lengths[slot] > 0; };
    row.phone = Intern("slot" + std::to_string(slot));
    return row;
}
}
std::vector<TrainingRow> RecordingRows() {
    std::vector<TrainingRow> rows;
    auto carousel = Pick("rec.carousel", "recording", "training.menu.rec.carousel", "training.menu.rec.carousel.detail",
        [](const RowContext&) { return std::vector<Option>{{0, loc::T("training.record")}, {1, loc::T("training.menu.rec.playback")}}; },
        [](const RowContext&) { return RecordingMode(); }, [](const RowContext&, int mode) { RecordingMode() = mode; });
    rows.push_back(carousel);
    for (int slot = 0; slot < training::SlotCount; ++slot) {
        auto row = Slot(slot);
        rows.push_back(row);
    }
    auto start = Pick("rec.start", "recording", "training.menu.rec.start", "training.menu.rec.start.detail",
        [](const RowContext&) { return std::vector<Option>{{0, loc::T("training.menu.rec.start.standby")}, {1, loc::T("training.menu.rec.start.first_input")}}; },
        [](const RowContext&) { return training_lab::State().recording.onFirstInput ? 1 : 0; },
        [](const RowContext& c, int value) { training_lab::State().recording.onFirstInput = value == 1; training_lab::Save(); training_lab::SendRecordingStart(c.view, c.submit); });
    start.listed = [](const RowContext&) { return ShownIn(true); };
    start.phone = "recStart";
    rows.push_back(start);
    auto countdown = Pick("rec.countdown", "recording", "training.menu.rec.countdown", "training.menu.rec.countdown.detail",
        [](const RowContext&) {
            std::vector<Option> options;
            for (const int seconds : training::CountdownChoices) options.push_back({seconds, seconds ? std::to_string(seconds) + " s" : std::string(loc::T("common.off"))});
            return options;
        },
        [](const RowContext&) { return training_lab::State().recording.countdown; },
        [](const RowContext& c, int value) { training_lab::State().recording.countdown = value; training_lab::Save(); training_lab::SendRecordingStart(c.view, c.submit); });
    countdown.listed = start.listed;
    countdown.phone = "recCountdown";
    rows.push_back(countdown);
    auto mirror = Do("rec.mirror", "recording", "training.mirror", "training.mirror.detail", [](const RowContext& c) { Command command; command.action = Action::Mirror; Send(c, command); });
    mirror.why = NeedsRecorded;
    mirror.listed = start.listed;
    rows.push_back(mirror);
    auto clear = Do("rec.clear", "recording", "training.clear_recording", "training.clear_recording.detail", [](const RowContext& c) { Command command; command.action = Action::Clear; Send(c, command); });
    clear.confirm = Always; clear.why = NeedsRecorded; clear.listed = start.listed;
    rows.push_back(clear);
    auto mode = Pick("rec.mode", "recording", "training.play", "training.menu.rec.mode.detail",
        [](const RowContext&) { return std::vector<Option>{{0, loc::T("training.play.once")}, {1, loc::T("training.loop")}}; },
        [](const RowContext& c) { return c.view.loop ? 1 : 0; },
        [](const RowContext& c, int value) { Command command; command.action = Action::Loop; command.loop = value != 0; Send(c, command); });
    // Two ways, named by direction as the old Play row was: Left plays once, Right loops; neither wraps.
    mode.step = [](const RowContext&, int, int delta) { return delta > 0 ? 1 : 0; };
    mode.listed = [](const RowContext&) { return ShownIn(false); };
    mode.phone = "loop";
    rows.push_back(mode);
    auto order = Pick("rec.order", "recording", "training.order", "training.order.detail",
        [](const RowContext&) { return std::vector<Option>{{0, loc::T("training.order.random")}, {1, loc::T("training.order.in_order")}}; },
        [](const RowContext& c) { return c.view.order == training::Order::InOrder ? 1 : 0; },
        [](const RowContext& c, int value) { Command command; command.action = Action::PlayOrder; command.order = value ? training::Order::InOrder : training::Order::Random; Send(c, command); });
    order.step = mode.step;
    order.listed = mode.listed;
    order.phone = "order";
    rows.push_back(order);
    // The library: Save as and Load take their actions in TrainingLab.cxx (HandleRecordingLibrary).
    TrainingRow save;
    save.id = "rec.save"; save.page = "recording"; save.kind = RowKind::Text; save.label = "training.save_recording"; save.detail = "training.save_recording.detail";
    save.why = [](const RowContext& c) { return c.view.lengths[c.view.selected] > 0 && !training_lab::State().directory.empty() ? nullptr : "training.menu.why.slot_empty"; };
    save.text = [](const RowContext&) { return std::string(); };
    save.listed = mode.listed;
    rows.push_back(save);
    TrainingRow load;
    load.id = "rec.load"; load.page = "recording"; load.kind = RowKind::Value; load.label = "training.load_recording"; load.detail = "training.load_recording.detail";
    load.adjust = [](const RowContext&, int) {}; load.act = [](const RowContext&) {};
    load.text = [](const RowContext&) {
        const auto& files = training_lab::Recordings();
        return files.empty() ? std::string(loc::T("training.recording_none")) : files[(std::min)(training_lab::RecordingChoice(), files.size() - 1)];
    };
    load.why = [](const RowContext& c) { return !training_lab::Recordings().empty() && Idle(c) ? nullptr : "training.menu.why.no_files"; };
    load.listed = mode.listed;
    rows.push_back(load);
    return rows;
}
} } }
