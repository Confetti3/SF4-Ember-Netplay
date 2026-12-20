#include "TrainingRowKit.hxx"
#include <algorithm>

// The row table's frame: the pages' rows gathered, and the menu's entries and
// actions made from them. The rows themselves are in TrainingPage*.cxx.
namespace sf4e { namespace ui { namespace training_rows {
namespace {
std::vector<TrainingRow> MakeRows() {
    std::vector<TrainingRow> rows;
    for (auto* page : {&BasicRows, &DummyRows, &RecordingRows, &ReversalRows, &SlotRows, &DisplayRows, &CheckRows, &ShortcutRows}) {
        auto more = (*page)();
        rows.insert(rows.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
    }
    return rows;
}
std::vector<std::string> ChoicesOf(const TrainingRow& row, const RowContext& context) {
    if (row.kind == RowKind::Toggle) return {loc::T("common.off"), loc::T("common.on")};
    return row.choices ? row.choices(context) : std::vector<std::string>{};
}
// A value that Select does something with, or opens a page from, rather than lists.
bool SelectActs(const TrainingRow& row) { return row.kind == RowKind::Value && (row.adjust || row.act || *row.opens); }
}
const std::vector<const char*>& Tabs() {
    static const std::vector<const char*> tabs{"basic", "dummy", "recording", "reply", "display", "check"};
    return tabs;
}
bool IsTab(const std::string& page) {
    for (const char* tab : Tabs()) if (page == tab) return true;
    return false;
}
int& RecordingMode() { static int mode = 0; return mode; }
int& ReversalMode() { static int mode = 0; return mode; }
bool Send(const RowContext& context, training::Command command, bool closeAfter) {
    command.generation = context.view.generation;
    if (context.send) return (*context.send)(std::move(command), closeAfter);
    command.requestId = training_lab::NextRequest();
    return context.submit && context.submit(command);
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
    const std::string label = row.name ? row.name(context) : std::string(loc::T(row.label));
    const std::string detail = row.describe ? row.describe(context) : std::string(loc::T(why ? why : row.detail));
    const int index = row.get ? row.get(context) : -1;
    const auto words = ChoicesOf(row, context);
    const std::string text = row.text ? row.text(context) : std::string();
    const bool asks = row.confirm && row.confirm(context);
    MenuEntry entry;
    switch (row.kind) {
    case RowKind::Value: {
        std::string value = index >= 0 && index < static_cast<int>(words.size()) ? words[static_cast<std::size_t>(index)] : std::string();
        if (value.empty()) value = !text.empty() ? text : row.unknown ? row.unknown(context) : std::string();
        entry = Value(row.id, label, value, detail, !why);
        if (SelectActs(row)) { entry.opens = true; entry.adjustable = row.adjust || !words.empty(); entry.confirm = asks; }
        else OfferSteps(entry, words);
        break;
    }
    case RowKind::Toggle: entry = Toggle(row.id, label, index == 1, detail, !why); OfferSteps(entry, words); break;
    case RowKind::Action: entry = asks ? ConfirmRow(row.id, label, detail, !why) : Row(row.id, label, detail, !why); break;
    case RowKind::Reader: entry = Row(row.id, label, detail, !why); entry.reading = true; break;
    case RowKind::Link: entry = Value(row.id, label, text, detail, !why); entry.adjustable = false; entry.opens = true; break;
    case RowKind::Info: entry = InfoRow(row.id, label, text, detail); entry.enabled = !why; break;
    case RowKind::Text: entry = TextRow(row.id, label, text, 48, !why); entry.detail = detail; break;
    }
    return entry;
}
std::vector<MenuEntry> Entries(const std::string& page, const RowContext& context) {
    training_lab::Load();
    std::vector<MenuEntry> entries;
    for (const auto& row : Rows()) if (page == row.page && (!row.listed || row.listed(context))) entries.push_back(Entry(row, context));
    if (page == "reply-slot") for (auto& pick : PickEntries(context.view)) entries.push_back(std::move(pick));
    MarkChanged(page, context, entries);
    return entries;
}
std::string Keys(const std::string& id, const RowContext& context) {
    const auto* row = Find(id);
    return row && row->keys ? row->keys(context) : std::string();
}
bool Flip(const std::string& id, const RowContext& context) {
    const auto* row = Find(id);
    if (!row || (row->why && row->why(context))) return false;
    if (row->kind == RowKind::Toggle) { row->set(context, row->get(context) ? 0 : 1); return true; }
    if (row->kind == RowKind::Value && row->on && row->adjust) { row->adjust(context, row->on(context) ? -1 : 1); return true; }
    return false;
}
bool Apply(const MenuAction& action, const RowContext& context) {
    const auto* row = Find(action.id);
    if (!row) return ApplyPick(action, context);
    if (row->why && row->why(context)) return true;
    if (action.kind == MenuAction::TextAccepted) { if (row->accept) row->accept(context, action.text); return true; }
    if (action.kind == MenuAction::Activate) {
        if (row->act) row->act(context);
        else if (*row->opens) TrainingNavigation().Push(row->opens);
        return true;
    }
    if (action.kind != MenuAction::Adjust) return true;
    if (row->kind != RowKind::Value && row->kind != RowKind::Toggle) return true;
    if (row->adjust) { row->adjust(context, action.delta); return true; }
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
