#include "TrainingRows.hxx"
#include "TrainingLab.hxx"
#include "MenuRows.hxx"
#include "../training/RemoteOptions.hxx"
#include "../common/Localization.hxx"
#include <algorithm>
#include <iterator>

// The Dummy and Tools pages' rows. A page whose rows are not in the table yet
// keeps its own builder and handler in TrainingPanel.cxx.
namespace sf4e { namespace ui { namespace training_rows {
namespace {
using training::Action;
using training::Command;
// The dummy's settings as the game's Training menu numbers them, and their
// names (the phone remote's table has both): 0 action, 1 guard, 2 counter hit,
// 3 quick stand, 4 either gauge.
const training::remote::DummyKind& DummyKindAt(int kind) {
    static const char* const ids[5] = {"action", "guard", "counterHit", "quickStand", "super"};
    return training::remote::DummyKindOf(ids[kind]);
}
// The setting's place among its choices, -1 until the game's own setting has been read.
int DummyIndex(int kind, int value) {
    const auto& choices = DummyKindAt(kind).choices;
    for (std::size_t i = 0; i < choices.size(); ++i) if (choices[i].value == value) return static_cast<int>(i);
    return -1;
}
// The action's last three are the pause menu's own: named, never picked here.
std::string DummyUnknown(int value) {
    if (value >= 4 && value <= 6) return loc::T(value == 4 ? "training.dummy.human" : value == 5 ? "training.record" : "training.play");
    return "";
}
// Each dummy row: which setting of the view's DummyState it reads and the command sets.
TrainingRow DummyRow(const char* id, const char* label, int kind, int training::DummyState::*field) {
    TrainingRow row;
    row.id = id; row.page = "dummy"; row.kind = RowKind::Value; row.label = label; row.detail = "training.dummy.detail";
    row.choices = [kind](const RowContext&) {
        std::vector<std::string> words;
        for (const auto& choice : DummyKindAt(kind).choices) words.push_back(loc::T(choice.key));
        return words;
    };
    row.get = [kind, field](const RowContext& c) { return DummyIndex(kind, c.view.dummy.*field); };
    row.set = [kind, field](const RowContext& c, int index) {
        Command command; command.action = Action::DummyState; command.generation = c.view.generation;
        command.dummy.*field = DummyKindAt(kind).choices[static_cast<std::size_t>(index)].value;
        if (!c.submit || !c.submit(command)) training_lab::Notice(loc::T("training.command_rejected"), true);
    };
    row.unknown = [field](const RowContext& c) { return field == &training::DummyState::action ? DummyUnknown(c.view.dummy.action) : std::string(); };
    return row;
}
// The keys a position key can be: off, or F1 to F4, F9 and F11.
constexpr int KeyChoices[] = {-1, 0, 1, 2, 3, 8, 10};
constexpr int KeyCount = static_cast<int>(std::size(KeyChoices));
TrainingRow KeyRow(const char* id, const char* label, int which) {
    TrainingRow row;
    row.id = id; row.page = "tools"; row.kind = RowKind::Value; row.label = label; row.detail = "training.key.detail";
    row.choices = [](const RowContext&) {
        std::vector<std::string> words;
        for (const int key : KeyChoices) words.push_back(key < 0 ? std::string(loc::T("common.off")) : TrainingKeyName(key));
        return words;
    };
    row.get = [which](const RowContext&) {
        const auto& keys = training_lab::State().keys;
        for (int i = 0; i < KeyCount; ++i) if (KeyChoices[i] == keys[which]) return i;
        return 0;
    };
    // One key does one thing, so the other row's key is passed over.
    row.step = [which](const RowContext&, int index, int delta) {
        const int other = training_lab::State().keys[1 - which], way = delta > 0 ? 1 : -1;
        int at = ((index + delta) % KeyCount + KeyCount) % KeyCount;
        while (KeyChoices[at] >= 0 && KeyChoices[at] == other) at = (at + KeyCount + way) % KeyCount;
        return at;
    };
    row.set = [which](const RowContext&, int index) { training_lab::State().keys[which] = KeyChoices[index]; training_lab::Save(); };
    return row;
}
std::vector<TrainingRow> MakeRows() {
    using training::DummyState;
    std::vector<TrainingRow> rows{
        DummyRow("dummy-action", "training.dummy.action", 0, &DummyState::action),
        DummyRow("dummy-guard", "training.dummy.guard", 1, &DummyState::guard),
        DummyRow("dummy-counter", "training.dummy.counter", 2, &DummyState::counterHit),
        DummyRow("dummy-quick", "training.dummy.quick", 3, &DummyState::quickStand),
        DummyRow("dummy-super", "training.dummy.super", 4, &DummyState::super),
        DummyRow("dummy-revenge", "training.dummy.revenge", 4, &DummyState::revenge)};
    TrainingRow save;
    save.id = "save-pos"; save.page = "tools"; save.label = "training.position.save"; save.detail = "training.position.save.detail";
    save.why = [](const RowContext& c) { return c.view.ready ? nullptr : "training.menu.why.not_in_fight"; };
    save.act = [](const RowContext& c) { training_lab::SavePosition(c.view, c.submit); };
    rows.push_back(save);
    TrainingRow reset;
    reset.id = "reset-pos"; reset.page = "tools"; reset.label = "training.position.reset"; reset.detail = "training.position.reset.detail";
    reset.why = [](const RowContext& c) -> const char* {
        return !c.view.ready ? "training.menu.why.not_in_fight" : !c.view.checkpoint ? "training.menu.why.no_position" : nullptr;
    };
    reset.act = [](const RowContext& c) { training_lab::ResetPosition(c.view, c.submit); };
    rows.push_back(reset);
    rows.push_back(KeyRow("key-0", "training.key.reset", training_lab::ResetKey));
    rows.push_back(KeyRow("key-1", "training.key.save", training_lab::SaveKey));
    // With an attack on View in the layout the setting changes nothing: the layout's row decides.
    TrainingRow back;
    back.id = "pad-back"; back.page = "tools"; back.kind = RowKind::Toggle; back.label = "training.key.pad_back"; back.detail = "training.key.pad_back.detail";
    back.get = [](const RowContext&) { return training_lab::State().padBack ? 1 : 0; };
    back.set = [](const RowContext&, int index) { training_lab::SetPadBack(index != 0); training_lab::Save(); };
    back.why = [](const RowContext&) { return TrainingPadButtons().viewFights ? "training.key.pad_back.layout" : nullptr; };
    back.describe = [](const RowContext&) {
        return TrainingPadButtons().viewFights ? loc::Tf("training.key.pad_back.layout", loc::Tf("button_layout.view_fight", TrainingPadNames().view))
                                               : std::string(loc::T("training.key.pad_back.detail"));
    };
    rows.push_back(back);
    return rows;
}
std::vector<std::string> ChoicesOf(const TrainingRow& row, const RowContext& context) {
    if (row.kind == RowKind::Toggle) return {loc::T("common.off"), loc::T("common.on")};
    return row.choices ? row.choices(context) : std::vector<std::string>{};
}
}
const std::vector<TrainingRow>& Rows() { static const auto rows = MakeRows(); return rows; }
const TrainingRow* Find(const std::string& id) {
    for (const auto& row : Rows()) if (id == row.id) return &row;
    return nullptr;
}
bool HasPage(const std::string& page) {
    return std::any_of(Rows().begin(), Rows().end(), [&](const TrainingRow& row) { return page == row.page; });
}
MenuEntry Entry(const TrainingRow& row, const RowContext& context) {
    const char* why = row.why ? row.why(context) : nullptr;
    const std::string detail = row.describe ? row.describe(context) : std::string(loc::T(why ? why : row.detail));
    const int index = row.get ? row.get(context) : -1;
    const auto words = ChoicesOf(row, context);
    MenuEntry entry;
    switch (row.kind) {
    case RowKind::Value: {
        const std::string value = index >= 0 && index < static_cast<int>(words.size()) ? words[static_cast<std::size_t>(index)]
            : row.unknown ? row.unknown(context) : std::string();
        entry = Value(row.id, loc::T(row.label), value, detail, !why);
        break;
    }
    case RowKind::Toggle: entry = Toggle(row.id, loc::T(row.label), index == 1, detail, !why); break;
    case RowKind::Action: entry = Row(row.id, loc::T(row.label), detail, !why); break;
    }
    OfferSteps(entry, words);
    return entry;
}
std::vector<MenuEntry> Entries(const std::string& page, const RowContext& context) {
    training_lab::Load();
    std::vector<MenuEntry> entries;
    for (const auto& row : Rows()) if (page == row.page) entries.push_back(Entry(row, context));
    return entries;
}
bool Apply(const MenuAction& action, const RowContext& context) {
    const auto* row = Find(action.id);
    if (!row) return false;
    if (row->why && row->why(context)) return true;
    if (action.kind == MenuAction::Activate && row->kind == RowKind::Action) { row->act(context); return true; }
    if (action.kind != MenuAction::Adjust || row->kind == RowKind::Action) return true;
    if (row->kind == RowKind::Toggle) { row->set(context, action.delta > 0 ? 1 : 0); return true; }
    const int count = static_cast<int>(ChoicesOf(*row, context).size());
    if (!count) return true;
    // A jump of more than one (a value picked in its panel) lands where it was picked.
    const int index = row->get(context);
    const int to = row->step ? row->step(context, index, action.delta)
        : index < 0 ? 0 : ((index + action.delta) % count + count) % count;
    row->set(context, to);
    return true;
}
} } }
