#include "TrainingRowKit.hxx"
#include "../training/PracticeSettings.hxx"
#include <algorithm>
#include <iterator>

// The Screen Display tab (spec 3.5) and the pages under it: Classic meter,
// Hitboxes, Data panel and HUD parts. Every row writes a MeterOptions field.
namespace sf4e { namespace ui { namespace training_rows {
namespace {
using training::HudPart;
using training::MeterOptions;
using training::MeterStyle;
MeterOptions& Meter(const RowContext& c) { return LabOf(c).meter; }
void Changed() { training_lab::Save(); }
bool MeterOff(const RowContext& c) { return !Meter(c).bars; }
const char* NeedsMeter(const RowContext& c) { return MeterOff(c) ? "training.menu.why.meter_off" : nullptr; }
std::vector<Option> Sizes(const RowContext&) {
    return {{0, loc::T("size.small")}, {1, loc::T("size.standard")}, {2, loc::T("size.large")}};
}
std::vector<Option> OffOn(const RowContext&) { return {{0, loc::T("common.off")}, {1, loc::T("common.on")}}; }
// A value kept in an int field of the meter's options.
template <class T>
TrainingRow Field(const char* id, const char* page, const char* label, const char* detail, Options options, T MeterOptions::* field, const char* phone) {
    auto row = Pick(id, page, label, detail, std::move(options), [field](const RowContext& c) { return static_cast<int>(Meter(c).*field); },
        [field](const RowContext& c, int value) { Meter(c).*field = static_cast<T>(value); Changed(); });
    row.phone = phone;
    return row;
}
TrainingRow Part(const char* page, const char* idStem, const HudPart& part, const char* detail) {
    std::string id = std::string(idStem) + part.key;
    std::replace(id.begin(), id.end(), '_', '-');
    auto row = Switch(Intern(id), page, part.label, detail, [part](const RowContext& c) { return Meter(c).*part.shown; },
        [part](const RowContext& c, bool on) { Meter(c).*part.shown = on; Changed(); });
    row.phone = part.key;
    return row;
}
template <std::size_t N>
std::string Count(const RowContext& c, const HudPart (&parts)[N], const char* skip = nullptr) {
    int shown = 0, all = 0;
    for (const auto& part : parts) if (!skip || std::string(part.key) != skip) { ++all; shown += Meter(c).*part.shown ? 1 : 0; }
    return loc::Tf("training.menu.disp.count", shown, all);
}
TrainingRow ReaderLink(const char* id, const char* label, const char* detail, const char* opens) {
    return Open(id, "display", label, detail, opens, [](const RowContext&) { return std::string(); });
}
}
std::vector<TrainingRow> DisplayRows() {
    std::vector<TrainingRow> rows;
    // The meter's style, or off: Off keeps the style for when it comes back.
    auto meter = Pick("disp.meter", "display", "training.menu.disp.meter", "training.meter.style.detail",
        [](const RowContext&) {
            return std::vector<Option>{{0, loc::T("common.off")}, {1, loc::T("training.meter.style.angled")}, {2, loc::T("training.meter.style.flat")}, {3, loc::T("training.meter.style.classic")}};
        },
        [](const RowContext& c) { return MeterOff(c) ? 0 : static_cast<int>(Meter(c).style) + 1; },
        [](const RowContext& c, int value) {
            Meter(c).bars = value != 0;
            if (value) Meter(c).style = static_cast<MeterStyle>(value - 1);
            Changed();
        });
    meter.phone = "style";
    rows.push_back(meter);
    auto needs = [](TrainingRow row) { row.why = NeedsMeter; return row; };
    rows.push_back(needs(Field("disp.frames", "display", "training.meter.frames_shown", "training.meter.frames_shown.detail",
        [](const RowContext&) { return Numbered({60, 90, 120}); }, &MeterOptions::shown, "shown")));
    rows.push_back(needs(Field("disp.position", "display", "training.meter.position", "training.meter.position.detail",
        [](const RowContext&) { return Numbered({12, 25, 40, 55, 70, 82, 92}, "%"); }, &MeterOptions::position, "position")));
    rows.push_back(needs(Field("disp.history", "display", "training.meter.history", "training.meter.history.detail",
        [](const RowContext&) {
            std::vector<Option> options;
            for (const int frames : training::MeterHistoryChoices) options.push_back({frames, loc::Tf("training.meter.history_seconds", frames / 60)});
            return options;
        }, &MeterOptions::history, "history")));
    rows.push_back(needs(Field("disp.after-pause", "display", "training.meter.after_pause", "training.meter.after_pause.detail",
        [](const RowContext&) { return std::vector<Option>{{0, loc::T("training.meter.after_pause.start_over")}, {1, loc::T("training.meter.after_pause.continue")}}; },
        &MeterOptions::continuous, "afterPause")));
    rows.push_back(needs(Field("disp.scroll", "display", "training.meter.scroll", "training.meter.scroll.detail",
        [](const RowContext&) { return std::vector<Option>{{0, loc::T("training.meter.scroll.pages")}, {1, loc::T("training.meter.scroll.smooth")}}; },
        &MeterOptions::smooth, "scroll")));
    auto recovery = needs(Part("display", "disp.", HudPart{"recovery", "training.meter.hud_recovery", &MeterOptions::recovery}, "training.meter.hud_recovery.detail"));
    recovery.phone = "recovery";
    rows.push_back(recovery);
    auto classic = Open("disp.classic", "display", "training.meter.classic", "training.meter.classic.detail", "classic", [](const RowContext& c) { return Count(c, training::ClassicParts); });
    classic.why = [](const RowContext& c) { return Meter(c).style == MeterStyle::Classic ? nullptr : "training.menu.why.needs_classic"; };
    rows.push_back(classic);
    auto hitboxes = Field("disp.hitboxes", "display", "training.hitboxes", "training.hitboxes.detail", OffOn, &MeterOptions::hitboxes, "hitboxes");
    hitboxes.opens = "hitboxes";
    rows.push_back(hitboxes);
    rows.push_back(Field("disp.inputs", "display", "training.meter.hud_inputs", "training.meter.hud_part.detail",
        [](const RowContext&) {
            std::vector<Option> options;
            for (int i = 0; i < training::InputDisplays; ++i) options.push_back({i, loc::T(training::InputDisplayChoices[i].label)});
            return options;
        }, &MeterOptions::inputs, "inputs"));
    auto data = Field("disp.data", "display", "training.data", "training.data.detail", OffOn, &MeterOptions::data, "data");
    data.opens = "data";
    rows.push_back(data);
    rows.push_back(Field("disp.size", "display", "training.meter.hud_size", "training.meter.hud_size.detail", Sizes, &MeterOptions::size, "size"));
    rows.push_back(Open("disp.parts", "display", "training.hud", "training.hud.detail", "parts", [](const RowContext& c) { return Count(c, training::HudParts, "hud_bars"); }));
    rows.push_back(ReaderLink("disp.history-read", "training.input_history", "training.input_history.detail", "input-history"));
    rows.push_back(ReaderLink("disp.lastmove", "training.frame_data", "training.frame_data.detail", "last-move"));
    // Always last: the way to look at the fight without the menu (the overlay hides the menu while it is held).
    auto live = Info("disp.live", "display", "training.menu.disp.live", "training.menu.disp.live.detail",
        [](const RowContext&) { return loc::Tf("training.menu.disp.live.value", KeyboardPrompts() ? "Tab" : "LT"); });
    live.describe = [](const RowContext&) { return loc::Tf("training.menu.disp.live.detail", KeyboardPrompts() ? "Tab" : "LT"); };
    rows.push_back(live);
    // The Classic meter page: a bar height, then its six parts.
    {
        static_assert(sizeof(training::ClassicBarHeights) / sizeof(*training::ClassicBarHeights) == training::HudSizes, "Each bar height needs a size name");
        auto height = Pick("classic.bar-height", "classic", "training.meter.bar_height", "training.meter.bar_height.detail",
            [](const RowContext&) {
                std::vector<Option> options;
                const char* const names[] = {"size.small", "size.standard", "size.large"};
                for (int i = 0; i < training::HudSizes; ++i) options.push_back({training::ClassicBarHeights[i], loc::T(names[i])});
                return options;
            },
            [](const RowContext& c) { return Meter(c).barHeight; }, [](const RowContext& c, int value) { Meter(c).barHeight = value; Changed(); });
        height.phone = "barHeight";
        rows.push_back(height);
        for (const auto& part : training::ClassicParts) rows.push_back(Part("classic", "classic.", part, "training.meter.hud_part.detail"));
    }
    for (const auto& part : training::HitboxParts) rows.push_back(Part("hitboxes", "hitboxes.", part, "training.hitboxes.part.detail"));
    rows.push_back(Field("data.fighters", "data", "training.data.fighters", "training.data.fighters.detail",
        [](const RowContext&) {
            std::vector<Option> options;
            for (int i = 0; i < training::DataFighters; ++i) options.push_back({i, loc::T(training::DataFighterChoices[i].label)});
            return options;
        }, &MeterOptions::dataFighters, "dataFighters"));
    rows.push_back(Field("data.opacity", "data", "training.data.opacity", "training.data.opacity.detail",
        [](const RowContext&) { return Numbered({40, 60, 80, 100}, "%"); }, &MeterOptions::dataOpacity, "dataOpacity"));
    for (const auto& part : training::DataParts) rows.push_back(Part("data", "data.", part, "training.data.part.detail"));
    for (const auto& part : training::HudParts) if (std::string(part.key) != "hud_bars") rows.push_back(Part("parts", "parts.", part, "training.meter.hud_part.detail"));
    // The readers: each player's input history (longer than the detail pane, so
    // Select opens it in a reader; TrainingPanel.cxx draws it), and the last move's frame data.
    rows.push_back(Reader("history.p1", "input-history", "training.player_one", "training.history.detail"));
    rows.push_back(Reader("history.p2", "input-history", "training.player_two", "training.history.detail"));
    auto clear = Do("history.clear", "input-history", "training.clear_history", "training.clear_history.detail", [](const RowContext& c) {
        training::Command command; command.action = training::Action::ClearHistory; Send(c, command);
    });
    clear.confirm = Always;
    rows.push_back(clear);
    for (int player = 0; player < 2; ++player) {
        auto row = Reader(player ? "lastmove.p2" : "lastmove.p1", "last-move", player ? "training.player_two" : "training.player_one", "training.frame_data.detail");
        row.describe = [player](const RowContext& c) { return TrainingFrameData(c.view.meter, player); };
        rows.push_back(row);
    }
    return rows;
}
} } }
