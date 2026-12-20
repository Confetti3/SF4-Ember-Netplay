#pragma once
#include "TrainingPanel.hxx"
#include "MenuNavigation.hxx"
#include <functional>
#include <string>
#include <vector>

// The Training menu's rows as one table: each row says once what it is (its
// id, page, kind, words), how its value is read and set, when it is greyed and
// why, and its default. The menu (TrainingPanel.cxx) builds its entries and
// takes their actions from here instead of matching ids in a chain.
namespace sf4e { namespace ui { namespace training_rows {

// What a row reads and sends through: this frame's view and the session's queue.
struct RowContext {
    const training::View& view;
    const TrainingSubmit& submit;
};
enum class RowKind {
    Value,  // Left and Right step through its choices; Select opens them all
    Toggle, // Off or On: Right is On, Left is Off
    Action, // Select does it
};
struct TrainingRow {
    const char* id = "";
    // The page the row is on (the Training menu's screen id).
    const char* page = "";
    RowKind kind = RowKind::Action;
    // Locale keys for the label and the line under it.
    const char* label = "";
    const char* detail = "";
    // A Value's choices in the words its row shows, in the order Left and Right
    // step through them; a Toggle's are Off and On.
    std::function<std::vector<std::string>(const RowContext&)> choices;
    // The index of the value shown now (-1 while it is unknown) and what
    // setting index does. A Toggle reads 0 for Off and 1 for On.
    std::function<int(const RowContext&)> get;
    std::function<void(const RowContext&, int index)> set;
    // Where a step of delta from index lands, when not along the choices
    // with wrapping (a key that passes over the other row's key).
    std::function<int(const RowContext&, int index, int delta)> step;
    // What Select does on an Action.
    std::function<void(const RowContext&)> act;
    // Why the row is greyed now, as a locale key, or nullptr while it can be
    // used. The greyed row stays focusable and its description says why.
    std::function<const char*(const RowContext&)> why;
    // A description that is no fixed key (one naming a button), shown instead of detail.
    std::function<std::string(const RowContext&)> describe;
    // What the value reads while get is -1 (a setting not yet read, or one
    // this row names but never picks).
    std::function<std::string(const RowContext&)> unknown;
};
// Every row the table holds, in the order each page shows them.
const std::vector<TrainingRow>& Rows();
// The row by id, or nullptr.
const TrainingRow* Find(const std::string& id);
// Whether the table has rows for this page.
bool HasPage(const std::string& page);
// The page's rows as the menu's entries, with their choices offered.
std::vector<MenuEntry> Entries(const std::string& page, const RowContext& context);
MenuEntry Entry(const TrainingRow& row, const RowContext& context);
// Does what action asks of a row of the table: true when the row is the
// table's (a greyed row takes the action and does nothing).
bool Apply(const MenuAction& action, const RowContext& context);
} } }
