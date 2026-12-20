#include "TrainingRowKit.hxx"
#include "../common/FighterCatalog.hxx"
#include <algorithm>
#include <iterator>

// The Combo Check tab (spec 3.6), its fighters page, and Shortcut Settings (3.7).
namespace sf4e { namespace ui { namespace training_rows {
namespace {
using training::Action;
using training::Command;
using training::Mode;
training::combo_check::Settings& Settings(const RowContext& c) { return LabOf(c).check; }
bool Idle(const RowContext& c) { return c.view.ready && c.view.mode == Mode::Idle && !c.view.check.running; }
const char* NotRunning(const RowContext& c) { return c.view.check.running ? "training.menu.why.check_running" : nullptr; }
bool Checked(const RowContext& c, int fighter) { const auto& list = Settings(c).fighters; return std::find(list.begin(), list.end(), fighter) != list.end(); }
// The fighters on, in the roster's order, so the runs go as the select screen reads.
void CheckFighter(const RowContext& c, int fighter, bool on) {
    auto& list = Settings(c).fighters;
    list.erase(std::remove(list.begin(), list.end(), fighter), list.end());
    if (!on) return;
    std::vector<int> ordered;
    for (const int id : selection::RosterDisplayOrder) if (id == fighter || Checked(c, id)) ordered.push_back(id);
    list = std::move(ordered);
}
int Stance(const RowContext& c) { return Settings(c).standing && Settings(c).crouching ? 2 : Settings(c).crouching ? 1 : 0; }
// The key a position hotkey can be: off, or F1 to F4, F9 and F11.
constexpr int KeyChoices[] = {-1, 0, 1, 2, 3, 8, 10};
constexpr int KeyCount = static_cast<int>(std::size(KeyChoices));
// A hotkey for one position action; one key does one thing, so the other's key is passed over.
TrainingRow KeyRow(const char* id, const char* label, int which) {
    TrainingRow row;
    row.id = id; row.page = "shortcuts"; row.kind = RowKind::Value; row.label = label; row.detail = "training.key.detail";
    row.choices = [](const RowContext&) {
        std::vector<std::string> words;
        for (const int key : KeyChoices) words.push_back(key < 0 ? std::string(loc::T("common.off")) : TrainingKeyName(key));
        return words;
    };
    row.get = [which](const RowContext& c) {
        const auto& keys = LabOf(c).keys;
        for (int i = 0; i < KeyCount; ++i) if (KeyChoices[i] == keys[which]) return i;
        return 0;
    };
    row.step = [which](const RowContext& c, int index, int delta) {
        const int other = LabOf(c).keys[1 - which], way = delta > 0 ? 1 : -1;
        int at = ((index + delta) % KeyCount + KeyCount) % KeyCount;
        while (KeyChoices[at] >= 0 && KeyChoices[at] == other) at = (at + KeyCount + way) % KeyCount;
        return at;
    };
    row.set = [which](const RowContext& c, int index) { LabOf(c).keys[which] = KeyChoices[index]; training_lab::Save(); };
    return row;
}
// Start's tap is the menu's only pad way in without a controls button of the layout's own.
bool MenuStaysReachable() { return TrainingPadButtons()[gamepads::TrainingControlsButton].mask != 0; }
// One shortcut's On/Off switch; its description says what it does and names the pad and keyboard keys.
TrainingRow Flag(const char* id, const char* label, const char* detail, bool input::ShortcutFlags::* flag, std::function<std::string(const RowContext&)> keys) {
    auto row = Switch(id, "shortcuts", label, detail, [flag](const RowContext& c) { return LabOf(c).flags.*flag; },
        [flag](const RowContext& c, bool on) { auto flags = LabOf(c).flags; flags.*flag = on; training_lab::SetShortcutFlags(flags); training_lab::Save(); });
    row.describe = [detail, keys](const RowContext& c) { return std::string(loc::T(detail)) + "  " + keys(c); };
    row.keys = keys;
    return row;
}
}
std::vector<TrainingRow> CheckRows() {
    std::vector<TrainingRow> rows;
    TrainingRow combo;
    combo.id = "check.combo"; combo.page = "check"; combo.kind = RowKind::Value; combo.label = "training.combo_check.record"; combo.detail = "training.combo_check.record.detail";
    combo.text = [](const RowContext& c) {
        const auto& check = c.view.check;
        return check.recording ? std::string(loc::T("training.combo_check.recording")) : check.frames ? loc::Tf("training.combo_check.hits", check.hits) : std::string(loc::T("training.combo_check.none"));
    };
    combo.why = [](const RowContext& c) { return Idle(c) ? nullptr : "training.menu.why.not_in_fight"; };
    combo.act = [](const RowContext& c) { Command command; command.action = Action::ComboRecord; Send(c, command, true); };
    rows.push_back(combo);
    auto fighters = Open("check.fighters", "check", "training.combo_check.fighters", "training.combo_check.fighters.detail", "check-fighters",
        [](const RowContext& c) { return loc::Tf("training.combo_check.fighters.count", Settings(c).fighters.size(), selection::FighterCount); });
    fighters.why = NotRunning;
    rows.push_back(fighters);
    auto stance = Pick("check.stance", "check", "training.combo_check.stance", "training.combo_check.stance.detail",
        [](const RowContext&) {
            return std::vector<Option>{{0, loc::T("training.combo_check.stance.standing")}, {1, loc::T("training.combo_check.stance.crouching")}, {2, loc::T("training.combo_check.stance.both")}};
        },
        [](const RowContext& c) { return Stance(c); },
        [](const RowContext& c, int value) { Settings(c).standing = value != 1; Settings(c).crouching = value != 0; training_lab::Save(); });
    stance.why = NotRunning; stance.phone = "checkStanding";
    rows.push_back(stance);
    auto speed = Pick("check.speed", "check", "training.combo_check.speed", "training.combo_check.speed.detail",
        [](const RowContext&) { return std::vector<Option>{{0, loc::T("training.combo_check.speed.normal")}, {1, loc::T("training.combo_check.speed.fast")}}; },
        [](const RowContext& c) { return Settings(c).fast ? 1 : 0; }, [](const RowContext& c, int value) { Settings(c).fast = value != 0; training_lab::Save(); });
    speed.why = NotRunning; speed.phone = "checkSpeed";
    rows.push_back(speed);
    auto start = Do("check.start", "check", "training.combo_check.start", "training.combo_check.start.detail", [](const RowContext& c) {
        Command command; command.action = Action::ComboStart; command.check = Settings(c); Send(c, command, true);
    });
    start.listed = [](const RowContext& c) { return !c.view.check.running; };
    start.why = [](const RowContext& c) { return Idle(c) && c.view.check.frames > 0 && !Settings(c).fighters.empty() ? nullptr : "training.menu.why.record_combo"; };
    rows.push_back(start);
    auto stop = Do("check.stop", "check", "training.combo_check.stop", "training.combo_check.stop.detail", [](const RowContext& c) { Command command; command.action = Action::ComboStop; Send(c, command); });
    stop.listed = [](const RowContext& c) { return c.view.check.running; };
    stop.why = [](const RowContext& c) { return c.view.ready ? nullptr : "training.menu.why.not_in_fight"; };
    rows.push_back(stop);
    // One row a run, as it is done: the fighter, the stance and the hits that landed.
    for (int i = 0; i < 2 * selection::FighterCount; ++i) {
        const auto at = static_cast<std::size_t>(i);
        auto run = Info(Intern("check.result-" + std::to_string(i)), "check", "training.combo_check.run.standing", "training.combo_check.run.landed", [at](const RowContext& c) {
            const auto& check = c.view.check; const auto& run = check.runs[at];
            return run.done ? loc::Tf("training.combo_check.run.hits", run.hits, check.hits) : std::string(loc::T("training.combo_check.run.waiting"));
        });
        run.listed = [at](const RowContext& c) { return at < c.view.check.runs.size(); };
        run.name = [at](const RowContext& c) {
            const auto& run = c.view.check.runs[at];
            return loc::Tf(run.crouching ? "training.combo_check.run.crouching" : "training.combo_check.run.standing", training_lab::FighterName(run.fighter));
        };
        run.describe = [at](const RowContext& c) {
            const auto& check = c.view.check; const auto& run = check.runs[at];
            return run.done ? std::string(loc::T(training::combo_check::Landed(run, check.hits) ? "training.combo_check.run.landed" : "training.combo_check.run.dropped")) : std::string();
        };
        rows.push_back(run);
    }
    // The fighters page: every fighter at once, then one each in the roster's order.
    rows.push_back(Do("check.all", "check-fighters", "training.combo_check.all", "training.combo_check.all.detail", [](const RowContext& c) {
        const bool all = Settings(c).fighters.size() == static_cast<std::size_t>(selection::FighterCount);
        Settings(c).fighters.clear();
        if (!all) for (const int id : selection::RosterDisplayOrder) Settings(c).fighters.push_back(id);
        training_lab::Save();
    }));
    for (const int fighter : selection::RosterDisplayOrder) {
        auto row = Switch(Intern("check.f-" + std::to_string(fighter)), "check-fighters", "training.combo_check.fighters", "training.combo_check.fighters.detail",
            [fighter](const RowContext& c) { return Checked(c, fighter); }, [fighter](const RowContext& c, bool on) { CheckFighter(c, fighter, on); training_lab::Save(); });
        row.name = [fighter](const RowContext&) { return training_lab::FighterName(fighter); };
        // Select flips it, as the old grid did.
        row.act = [fighter](const RowContext& c) { CheckFighter(c, fighter, !Checked(c, fighter)); training_lab::Save(); };
        rows.push_back(row);
    }
    return rows;
}
std::vector<TrainingRow> ShortcutRows() {
    std::vector<TrainingRow> rows;
    const auto names = [](const RowContext&) { return TrainingPadNames(); };
    rows.push_back(Info("sc.func", "shortcuts", "training.menu.sc.func", "training.menu.sc.func.detail", [names](const RowContext& c) { return std::string(names(c).view); }));
    auto menu = Flag("sc.menu", "training.menu.sc.menu", "training.menu.sc.menu.detail", &input::ShortcutFlags::menuTap,
        [names](const RowContext& c) { return std::string(names(c).start) + ", F6"; });
    // Off needs another way in: a controls button on the pad.
    const auto menuSet = menu.set;
    menu.set = [menuSet](const RowContext& c, int index) {
        if (index == 0 && !MenuStaysReachable()) return;
        menuSet(c, index);
    };
    menu.why = [](const RowContext& c) { return LabOf(c).flags.menuTap && !MenuStaysReachable() ? "training.menu.sc.menu.why" : nullptr; };
    const auto menuWords = menu.describe;
    menu.describe = [menuWords](const RowContext& c) {
        return LabOf(c).flags.menuTap && !MenuStaysReachable() ? std::string(loc::T("training.menu.sc.menu.why")) : menuWords(c);
    };
    rows.push_back(menu);
    rows.push_back(Flag("sc.game-menu", "training.menu.sc.game_menu", "training.menu.sc.game_menu.detail", &input::ShortcutFlags::gameMenu,
        [names](const RowContext& c) { return std::string(names(c).start); }));
    rows.push_back(KeyRow("sc.reset", "training.key.reset", training_lab::ResetKey));
    rows.push_back(KeyRow("sc.save", "training.key.save", training_lab::SaveKey));
    // With an attack on View in the layout the setting changes nothing: the layout's row decides.
    TrainingRow pad = Switch("sc.pad", "shortcuts", "training.key.pad_back", "training.key.pad_back.detail",
        [](const RowContext& c) { return LabOf(c).flags.padBack; },
        [](const RowContext& c, bool on) { auto flags = LabOf(c).flags; flags.padBack = on; training_lab::SetShortcutFlags(flags); training_lab::Save(); });
    pad.why = [](const RowContext&) { return TrainingPadButtons().viewFights ? "training.key.pad_back.layout" : nullptr; };
    pad.describe = [](const RowContext&) {
        return TrainingPadButtons().viewFights ? loc::Tf("training.key.pad_back.layout", loc::Tf("button_layout.view_fight", TrainingPadNames().view))
                                               : std::string(loc::T("training.key.pad_back.detail"));
    };
    rows.push_back(pad);
    rows.push_back(Flag("sc.corner-dummy", "training.menu.sc.corner", "training.menu.sc.corner.detail", &input::ShortcutFlags::cornerDummy,
        [names](const RowContext& c) { return std::string(names(c).view); }));
    rows.push_back(Flag("sc.corner-you", "training.menu.sc.corner_you", "training.menu.sc.corner.detail", &input::ShortcutFlags::cornerYou,
        [names](const RowContext& c) { return std::string(names(c).view) + " + Down"; }));
    rows.push_back(Flag("sc.record", "training.record", "training.menu.sc.record.detail", &input::ShortcutFlags::record,
        [](const RowContext&) { return TrainingKeyName(TrainingRecordKey) + ", " + TrainingPadChord(); }));
    rows.push_back(Flag("sc.play", "training.play", "training.menu.sc.play.detail", &input::ShortcutFlags::play,
        [](const RowContext&) { return TrainingKeyName(TrainingPlayKey); }));
    rows.push_back(Flag("sc.hud", "training.menu.sc.hud", "training.menu.sc.hud.detail", &input::ShortcutFlags::hud,
        [](const RowContext&) { return std::string("F5"); }));
    auto room = Info("sc.room", "shortcuts", "training.back_to_room", "training.back_to_room.detail", [](const RowContext&) { return std::string("F10"); });
    room.listed = [](const RowContext& c) { return c.room && c.room->InRoom(); };
    room.describe = [](const RowContext& c) { return c.room ? loc::Tf("training.back_to_room.detail", c.room->room) : std::string(); };
    rows.push_back(room);
    return rows;
}
} } }
