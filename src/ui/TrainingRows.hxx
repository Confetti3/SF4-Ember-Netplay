#pragma once
#include "TrainingPanel.hxx"
#include "MenuNavigation.hxx"
#include <functional>
#include <string>
#include <vector>

// The Training menu's rows as one table: each row says once what it is (its
// id, page, kind, words), how its value is read and set, when it is greyed and
// why. The menu (TrainingPanel.cxx) builds its entries and
// takes their actions from here instead of matching ids in a chain.
namespace sf4e { namespace ui {
namespace training_lab { struct Lab; }
namespace training_rows {

// What a row reads and sends through: this frame's view and the session's queue.
// send: the menu's own way to send a command (it keeps the request to wait
// for and may close the controls once it is done); without it a row sends
// through submit alone.
using TrainingSend = std::function<bool(training::Command command, bool closeAfter)>;
struct RowContext {
    const training::View& view;
    const TrainingSubmit& submit;
    const TrainingSend* send = nullptr;
    // Where a member waits in their room's Training, or nullptr.
    const TrainingRoomStatus* room = nullptr;
    // The lab the rows read and write (LabOf), or nullptr for the overlay's
    // own (training_lab::State). Restore default's marks read a defaulted copy.
    training_lab::Lab* lab = nullptr;
};
// Sends a command of the row's, as the menu does; false when it was refused.
bool Send(const RowContext& context, training::Command command, bool closeAfter = false);
enum class RowKind {
    Value,  // Left and Right step through its choices; Select opens them all
    Toggle, // Off or On: Right is On, Left is Off
    Action, // Select does it
    Link,   // Select opens another page of the menu; its value reads what is on it
    Info,   // focusable, nothing to change
    Text,   // Select edits a line of text
    Reader, // Select opens its words in the reader (a player's input history)
};
struct TrainingRow {
    // For a value row with an On/Off part (a slot): whether it is on, so X turns it the other way.
    std::function<bool(const RowContext&)> on;
    const char* id = "";
    // The page the row is on (the Training menu's screen id).
    const char* page = "";
    RowKind kind = RowKind::Action;
    // Locale keys for the label and the line under it.
    const char* label = "";
    const char* detail = "";
    // A label that is no fixed key (Slot 3), shown instead of label.
    std::function<std::string(const RowContext&)> name;
    // A Value that Left and Right step by themselves (a slot's On and Off):
    // no choices are offered, and Select does act or opens its page.
    std::function<void(const RowContext&, int delta)> adjust;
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
    // What Select does on an Action, or on a Value with no choices to open.
    std::function<void(const RowContext&)> act;
    // Why the row is greyed now, as a locale key, or nullptr while it can be
    // used. The greyed row stays focusable and its description says why.
    std::function<const char*(const RowContext&)> why;
    // A description that is no fixed key (one naming a button), shown instead of detail.
    std::function<std::string(const RowContext&)> describe;
    // A Link's page, and the words an Info, Link or Text row's value reads.
    const char* opens = "";
    std::function<std::string(const RowContext&)> text;
    // Select asks first while this says so (an Action that empties, a slot that
    // would be recorded over).
    std::function<bool(const RowContext&)> confirm;
    // A row that is not on its page at all just now (a mode of a carousel,
    // a button the screen has none of).
    std::function<bool(const RowContext&)> listed;
    // A carousel: picks which of its page's rows show, and is no setting, so
    // Restore default neither changes nor marks it.
    bool carousel = false;
    // The phone remote's option for the same setting, or nullptr.
    const char* phone = nullptr;
    // What a Text row does with the line accepted.
    std::function<void(const RowContext&, const std::string&)> accept;
    // What the value reads while get is -1 (a setting not yet read, or one
    // this row names but never picks).
    std::function<std::string(const RowContext&)> unknown;
    // The buttons and keys a Shortcut Settings row names ("View + Down", "F7, LB + RB"), drawn beside it.
    std::function<std::string(const RowContext&)> keys;
};
// Every row the table holds, in the order each page shows them.
const std::vector<TrainingRow>& Rows();
// The row by id, or nullptr.
const TrainingRow* Find(const std::string& id);
// Whether the table has rows for this page.
bool HasPage(const std::string& page);
// The page's rows as the menu's entries, with their choices offered; the
// reply slot's page adds its move list (PickEntries).
std::vector<MenuEntry> Entries(const std::string& page, const RowContext& context);
MenuEntry Entry(const TrainingRow& row, const RowContext& context);
// Does what action asks of a row of the table: true when the row is the
// table's (a greyed row takes the action and does nothing).
bool Apply(const MenuAction& action, const RowContext& context);
// The six tabs in the order the strip shows them, as page ids (Basic's is also the root's first page).
const std::vector<const char*>& Tabs();
// Whether a page is one of the tabs.
bool IsTab(const std::string& page);
// Restore default (TrainingPageDefaults.cxx): whether a page has settings to
// put back, and putting them back.
bool HasDefaults(const std::string& page);
void RestoreDefaults(const std::string& page, const RowContext& context);
// Marks the entries whose value is not what Restore default puts back
// (MenuEntry::valueHighlighted), so the menu draws them in the value colour.
void MarkChanged(const std::string& page, const RowContext& context, std::vector<MenuEntry>& entries);
// The keys a row names (TrainingRow::keys), or nothing.
std::string Keys(const std::string& id, const RowContext& context);
// X on the pad: a toggle flips, and a row with an On/Off part (a slot) turns it
// the other way. False when the row has neither or cannot change now.
bool Flip(const std::string& id, const RowContext& context);
// The carousels' modes, kept for the session: Recording's (0 Record, 1 Playback) and Reversal's (0 Wake-up, 1 On block, 2 On hit).
int& RecordingMode();
int& ReversalMode();
// The reply slot page's move list (TrainingPageSlot.cxx), one row a move with
// its strengths as chips, and what Left, Right and Select do on them: true
// when the action was one of theirs.
std::vector<MenuEntry> PickEntries(const training::View& view);
bool ApplyPick(const MenuAction& action, const RowContext& context);
} } }
