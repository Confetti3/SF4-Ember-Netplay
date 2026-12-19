#pragma once
#include "../common/WipeText.hxx"
#include "PressGate.hxx"
#include <memory>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace sf4e { namespace ui {
// Copied input and semantic actions: no renderer, platform, or game dependency.
struct MenuInput {
    // Fighter, Options and Chat are the Xbox X, Y and View shortcuts and the
    // F, T and C keys. The overlay passes a ControllerSample's buttons
    // straight in, so both enums number them alike (asserted in
    // ControllerNavigation.hxx). Start is the sample's Menu button: it opens
    // Ember, and while Ember is shown only the on-screen keyboard reads it (Done).
    // Leave is the Delete key: it leaves your seat from your own table card,
    // which a pad does with B. PrevTab and NextTab are LB and RB (Page Up and Down,
    // a DirectInput stick's LP and HP: MenuShortcuts): the tabs over a screen
    // (GameMenu::tabs), wrapping at the ends (StepTab). Describe is the accessibility
    // button, RT and F2: speech reads the focused row's description (MenuNarrator);
    // the menu itself does nothing with it.
    enum Button : unsigned { Up=1, Down=2, Left=4, Right=8, Select=16, Back=32, Start=64, Fighter=128, Options=256, Chat=512, Leave=1024, PrevTab=2048, NextTab=4096, Describe=8192 };
    unsigned held = 0;
    double time = 0;
    bool acceptText = false;
    // The bits of `held` that come from keyboard keys. Last, so that
    // {held, time} still initializes the other two.
    unsigned keyboard = 0;
};
// One option of a choice. The id is what the option means, so a choice whose
// options change meaning under the player closes instead of quietly sending
// something else. label is short enough for a button; detail says it in full.
// A choice that is not enabled is shown, with its reason in detail, but cannot
// be picked.
struct MenuChoice { std::string id, label, detail; bool enabled = true; };
// Whose words an entry's detail carries. The renderer asks the atlas for the
// glyphs of player-written detail when it draws it, and only then.
enum class DetailText { Interface, Name, Chat };
// Whether a row is a switch, and its state: None for any other row.
enum class MenuSwitch { None, Off, On };
// What a row's segments are. Value: the words of its value, which the screen
// steps on Adjust (Training's chips). Places: places on the row that the
// navigation lights in turn (a table card's offers): Left and Right move the
// light and, past either end, go on by placement as from any row; Select
// takes the lit one as Chosen with its id (MenuNavigation::Lit).
enum class SegmentKind { Value, Places };
enum class MenuSide { None, RightSelects, LeftBacks };
struct MenuEntry {
    std::string id, label, detail, value;
    bool enabled = true, adjustable = false, text = false, confirm = false;
    // A switch's state, set by Toggle (MenuRows.hxx) alone: an adjustable switch
    // is drawn as one that Select or Left/Right flips. A value that reads On or
    // Off among other values (Auto, a key) is no switch and stays None.
    MenuSwitch toggle = MenuSwitch::None;
    // Options make Select open a choice: Left/Right (or Up/Down) move along
    // them, Select returns Chosen with that option's id in text, Back cancels.
    // It opens on the option whose id is `chosen`, else the first. A value row
    // may carry choices too; Left/Right still adjust it while the choice is closed.
    std::vector<MenuChoice> choices;
    std::string chosen;
    // Words the value also makes room for, shared by rows that line up their
    // values though each lists its own (the In-game themes' parts).
    std::shared_ptr<const std::vector<std::string>> widthWith;
    // Focusable information with nothing to do: no Select in the legend.
    bool info = false;
    // Speech reads the value although Select neither steps nor lists it: the
    // value is the row's state (the welcome's answer marked Chosen).
    bool readValue = false;
    // The detail's first line is drawn under the label on a card wherever the row stands, for a state the page must explain
    // without the focus being on it (the archive could not be reached, a list with nothing in it).
    bool showDetail = false;
    // A value row whose Select still opens its page: Left/Right change the
    // value in place, Select shows the choices in full.
    bool opens = false;
    // What a fresh Right or Left does besides moving: Select (a Settings rail
    // head steps into its panel) or Back (out of that panel, on a row Left does
    // not change). A held direction never repeats into either.
    MenuSide side = MenuSide::None;
    // Its choices are actions, opened as a small menu at the row itself
    // (where it was clicked) rather than as a value panel or a page.
    bool popout = false;
    // In a grid, an ordinary action (Retry saving) under the cards: it and
    // every entry after it form the grid's footer, one full-width row each
    // (MenuGridCells).
    bool wide = false;
    // One of the shell's own actions (Retry saving), not the screen's: a
    // screen with a body of its own never sees it, and the menu draws it in a
    // footer under that body (GameMenu::DrawBody); a list draws it as a card.
    bool footer = false;
    // The label is a player's own text (a member's name), which may be
    // elided; an interface label must fit, and the render probe checks it.
    bool userText = false;
    // Select opens the row's full text in a reader that the pad and keys
    // scroll, for text longer than the detail pane (licences, history).
    bool reading = false;
    // What Select does, when the generic word says too little ("Ready up").
    std::string hint;
    // What the hint bar calls Left and Right on a stepped value, when "Adjust"
    // says too little ("Change").
    std::string adjustHint;
    std::size_t textLimit = 256;
    // Explicit pane transitions; empty preserves ordinary list/grid movement.
    std::string left, right, up, down;
    // Presentation-only grace during a healthy room checkpoint. Never authorizes an action.
    bool pending = false;
    // A detail that embeds a player's name, or is a chat message.
    DetailText detailText = DetailText::Interface;
    // A text row for a passphrase: the editor masks it and opens empty, and
    // its draft is wiped when the editor closes.
    bool secret = false;
    bool multiline = false;
    std::string cancelLabel;
    // Row height in unscaled pixels for a list or footer row; 0 keeps the standard
    // height. Grid cells always use the grid's card height.
    float height = 0;
    // A disabled row's pane says nothing more than its detail does: no "Unavailable".
    bool quiet = false;
    bool valueHighlighted = false;
    // A value that must read whole (a code to pass on): it goes under the label
    // when the line is too short for both, rather than being cut beside it.
    bool wholeValue = false;
    // An adjustable value's words all shown on the row as chips, the value
    // (a segment's label) among them lit ("LP MP HP EX"): Left and Right move
    // along them, and Select (with opens) takes the lit one. No arrows. Each
    // carries an id, its words and whether it can be taken now.
    std::vector<MenuChoice> segments;
    SegmentKind segmentKind = SegmentKind::Value;
    // On a row of places: the place a direction arriving on the row lights
    // (not the one nearest its side), the one Left and Right step from and the
    // one Select takes while none is lit (your own seat's Ready). Empty: none.
    std::string defaultPlace;
    // The heading this row sits under; a new one starts a group of cards.
    std::string group;
    // A match's row (a replay): each side's fighter as a small native
    // portrait at that end of the row, player 1 on the left. -1 for both
    // draws none; -1 for one draws an unknown fighter on that side. Two
    // scalars, not an array: MSVC fails on brace-initialized entries
    // ({{"a"},{"b"}}) whose type has an array member initializer.
    int fighter1 = -1, fighter2 = -1;
    bool Match() const { return fighter1 >= 0 || fighter2 >= 0; }
    // What a keyed row's id names after its prefix (a table's number in
    // "table-", a member's id in "member-", a fighter in "main-" and so on),
    // as its builder set it, so the row's card reads it instead of parsing
    // the id back. The id stays the row's name for focus and probes.
    std::uint64_t key = 0;
};
// What Select does on an entry, decided in one place so navigation and the
// legend agree. A reader wins over text, text over choices, choices over a
// confirmation (a confirmation that also carries choices asks by choosing).
// On a row of places Select takes the lit one (MenuNavigation::TakeLit).
// A value row that is also text (a number that can be typed) steps with
// Left/Right and opens its editor on Select, empty, so what is typed (on a
// keyboard or the on-screen one) is the whole number.
enum class SelectOpens { Nothing, Reader, Edit, Choice, Confirm, Activate };
// A value that is a number ("3", "100%", "-2 f"): a click steps it on either half.
inline bool MenuValueIsNumber(const MenuEntry& e) {
    const char c = e.value.empty() ? 0 : e.value[0];
    return e.adjustable && ((c >= '0' && c <= '9') || ((c == '+' || c == '-') && e.value.size() > 1));
}
// Whether Left and Right do something on the row itself: step its value, or
// light its places (SegmentKind::Places). The legend and speech read it.
inline bool MenuSteps(const MenuEntry& e) {
    return e.adjustable || (e.segmentKind == SegmentKind::Places && !e.segments.empty());
}
inline SelectOpens MenuSelectOpens(const MenuEntry& e) {
    if (!e.enabled || e.info) return SelectOpens::Nothing;
    if (e.reading) return SelectOpens::Reader;
    if (e.segmentKind == SegmentKind::Places && !e.segments.empty()) return SelectOpens::Activate;
    if (e.adjustable && e.choices.empty() && !e.opens && !e.text) return SelectOpens::Nothing;
    if (e.text) return SelectOpens::Edit;
    if (!e.choices.empty()) return SelectOpens::Choice;
    return e.confirm ? SelectOpens::Confirm : SelectOpens::Activate;
}
// A grid's cards are the entries before its first wide one; the rest are its
// footer. Rendering and navigation both read this, so what is drawn under the
// cards is also what Down reaches from them.
inline std::size_t MenuGridCells(const std::vector<MenuEntry>& entries) {
    return static_cast<std::size_t>(std::find_if(entries.begin(), entries.end(), [](const MenuEntry& e) { return e.wide; }) - entries.begin());
}
// A row's box where its board drew it, in screen pixels (MenuNavigation::Place).
struct MenuRect {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool Contains(float x, float y) const { return x >= x0 && x <= x1 && y >= y0 && y <= y1; }
};
// Where a value row's parts lie: the row's whole box, its label's box and its
// value's, the value at the right end of the row's line or, `under`, on the
// row's last line, and the label on `labelLines` lines. One layout feeds
// drawing (DrawMenuRow, a list's cards) and the pointer (PressEntry,
// MenuValueStep), so what is pressed is what is drawn there.
struct MenuRowLayout { MenuRect row, label, value; bool under = false; int labelLines = 1; };
// A row whose one-line box is `line`, with its words from `left` to `right`
// and the value `valueWidth` wide (0 for none): under the label on a line of
// its own, `underLine` tall, at the row's foot, else beside it with `gap`
// between. A label on two lines (wider than its whole line, its value already
// under it) grows the row by one more `underLine`; the label's box is all of
// the row above the value's line.
inline MenuRowLayout LayOutMenuRow(MenuRect line, float left, float right, float valueWidth, bool under, float underLine, float gap, int labelLines = 1) {
    MenuRowLayout at;
    at.under = under;
    at.labelLines = labelLines;
    at.row = line;
    at.row.y1 += underLine * static_cast<float>((under ? 1 : 0) + labelLines - 1);
    const float valueTop = under ? at.row.y1 - underLine : at.row.y0;
    at.value = {right - valueWidth, valueTop, right, at.row.y1};
    at.label = {left, at.row.y0, under || valueWidth <= 0 ? right : right - valueWidth - gap, under ? valueTop : at.row.y1};
    return at;
}
// What a press at (x, y) does to an adjustable row laid out `at`: -1 or 1 to
// step it, 0 for Select. Only the value's own line steps, from the value's
// left edge to the row's right end: a switch (`toggle`, the step that flips
// it, 0 for none) on its last `switchWidth`; a number on either half; a word
// on its arrows, `arrowWidth` at each end (the word itself opens its list).
inline int MenuValueStep(const MenuEntry& e, const MenuRowLayout& at, float x, float y, int toggle, float switchWidth, float arrowWidth) {
    const MenuRect& v = at.value;
    if (!e.adjustable || !e.enabled || v.x1 <= v.x0 || x < v.x0 || y < v.y0 || y > v.y1) return 0;
    if (toggle) return x < v.x1 - switchWidth ? 0 : toggle;
    if (!MenuValueIsNumber(e) && x >= v.x0 + arrowWidth && x <= v.x1 - arrowWidth) return 0;
    return x < (v.x0 + v.x1) * .5f ? -1 : 1;
}
// What a direction does on a board (rows placed) when no placed row lies that
// way: Stay keeps the focus where it is; Flow goes on to the next placed row
// in entry order (Down, Right) or the previous one (Up, Left), for a board
// whose panels stand side by side but read as one column (Create, the welcome),
// and past its last a fresh Down goes to its first, a fresh Up from its first
// to its last, as a list's do.
enum class MenuEdge { Stay, Flow };
// The tab `delta` steps to from `current` of `count`, wrapping at both ends:
// the one rule for LB and RB (Page Up and Down), the tab strip's end marks and
// the hint bar's. With no current tab (-1) the next is the first and the
// previous the last; with no tabs it is -1.
inline int StepTab(int current, int delta, int count) {
    if (count <= 0) return -1;
    if (current < 0 || current >= count) return delta < 0 ? count - 1 : 0;
    return ((current + delta) % count + count) % count;
}
// The steps a held direction gives, the one rule for every reader of the
// directions (a list or board, a choice, a question, a notice, the on-screen
// keyboard): one at once, then again after RepeatDelay and every
// RepeatInterval while it stays held. Up and Down win over Left and Right, so
// a diagonal moves vertically, never adjusting a value by accident. Give it
// the directions that count (through the reader's PressGate) every frame the
// reader reads them; Reset when the reader opens.
class DirectionRepeat {
public:
    static constexpr double RepeatDelay=.35, RepeatInterval=.085;
    // The direction bits (MenuInput::Up, Down, Left, Right) to step on this frame.
    unsigned Step(unsigned held, double time) {
        const unsigned direction=Dominant(held);
        bool step=direction && direction!=direction_;
        if(step) next_=time+RepeatDelay;
        else if(direction && time>=next_) { step=true; next_=time+RepeatInterval; }
        direction_=direction;
        return step?direction:0;
    }
    void Reset() { direction_=0; next_=0; }
    // Counts the directions held now as stepped and never repeats them: they
    // step again only once let go or changed. For a reader whose directions
    // changed meaning under a held one, or that opens on one held.
    void Hold(unsigned held) { direction_=Dominant(held); next_=std::numeric_limits<double>::infinity(); }
private:
    static unsigned Dominant(unsigned held) { return (held&3) ? (held&3) : (held&12); }
    unsigned direction_=0;
    double next_=0;
};
struct MenuAction {
    // Shortcut: a Fighter/Options/Chat/Leave press, its button in delta.
    // Chosen: a choice entry's option, its id in text.
    enum Kind { None, Activate, Adjust, TextAccepted, Returned, Close, Back, SubmitText, Shortcut, Chosen } kind = None;
    std::string id, text;
    int delta = 0;
    // A Back that came from Escape or Backspace, which always goes back;
    // only a pad's B may mean "leave my seat".
    bool keyboard = false;
    // Accepted text can be a passphrase, so no copy of an action leaves it
    // behind. (With this destructor, copies stand in for moves.)
    ~MenuAction() { WipeText(text); }
};
// The step an LB or RB press (Page Up or Down) asks of a tab strip: -1 or 1
// for a Shortcut whose button is PrevTab or NextTab, else 0. GameMenu's tabs
// read it, and so does a body with a strip of its own (the room board's
// narrow tabs), then StepTab.
inline int TabDelta(const MenuAction& a) {
    if (a.kind != MenuAction::Shortcut || !a.id.empty()) return 0;
    return a.delta == MenuInput::PrevTab ? -1 : a.delta == MenuInput::NextTab ? 1 : 0;
}
class MenuNavigation {
public:
    explicit MenuNavigation(const std::string& root = "home") : stack_{root} { states_[root]; }
    const std::string& Screen() const { return stack_.back(); }
    const std::string& Root() const { return stack_.front(); }
    const std::string& Parent() const { return stack_.size()>1 ? stack_[stack_.size()-2] : stack_.front(); }
    void Push(const std::string& screen) {
        if (screen.empty() || screen == Screen()) return;
        Cancel(); stack_.push_back(screen); states_[screen].onStrip = false; Rearm();
    }
    // `screen` takes the place of the top `depth` screens, the root never
    // among them: whatever is open on the screen shown (a reader, a choice)
    // closes, those screens leave the stack and `screen` is pushed, so Back
    // from it goes where Back from the first of them went. A tab replacing the
    // tab shown is depth 1 (at the root it is pushed); 0 is Push.
    void Replace(const std::string& screen, std::size_t depth = 1) {
        Cancel();
        // A tab stepped from the strip keeps the directions on the strip.
        const bool onStrip = TabsFocused();
        stack_.resize(stack_.size() - (std::min)(depth, stack_.size() - 1));
        if (!screen.empty() && screen != Screen()) { stack_.push_back(screen); states_[screen].onStrip = onStrip; }
        Rearm();
    }
    void Home() { Cancel(); stack_.resize(1); Rearm(); }
    void Cancel() {
        const bool modal = mode_ != Modal::None;
        mode_ = Modal::None; modalId_.clear(); WipeText(draft_); choiceIds_.clear();
        if (modal) Rearm();
    }
    // A screen opening (pushed, returned to, a modal closing): what is held
    // now counts once released, see PressGate. The rows placed so far were
    // the old screen's, and nothing is lit on a row of places.
    void Rearm() { gate_.Rearm(); repeat_.Reset(); placing_.clear(); placed_.clear(); light_ = {}; pointed_ = {}; }
    // This frame's presses through the screen's gate, for a reader that
    // answers them in the screen's place (a focused toast). What it takes
    // stays held for the screen, so the next frame does not see it again:
    // one press is spent once.
    unsigned Take(unsigned held) { unsigned counted=0, pressed=0; return Read(held,counted,pressed) ? pressed : 0; }
    // Where a board drew a row this frame; PressEntry places every box it is
    // given. The next frame's directions move from a placed focus to the
    // nearest placed row that way (Update). A screen that places nothing (a
    // GameMenu list) keeps the list's movement.
    // `clip` is the part of the screen the row's scroll shows, the clip it is
    // drawn under (an empty MenuRect for a row outside any scroll): a row
    // placed out of its sight is reached only from a row in the same scroll,
    // so a direction never jumps into a list's hidden rows from beside it
    // (Nearest).
    void Place(const std::string& id, MenuRect box, MenuRect clip) { placing_.push_back({id, box, clip}); }
    // Where row `id` was placed so far this frame; null when nothing placed it yet.
    const MenuRect* PlacedNow(const std::string& id) const {
        for(const auto& p:placing_) if(p.id==id) return &p.box;
        return nullptr;
    }
    // What the board on this screen does at its edges (MenuEdge); Stay unless set.
    void SetEdge(MenuEdge edge) { states_[Screen()].edge = edge; }
    MenuEdge Edge() const { return states_.at(Screen()).edge; }
    // The entries its menu draws beside the list rather than in it, on this
    // screen (Home's card in its pane and the links over it; none when the card
    // is drawn as a row). They are a region of their own: the list's Up and
    // Down pass over them, so the bottom row goes round to the top rather than
    // across to the card, and a neighbour a row names (Right on the list) leads
    // in. Among themselves they move by where they were drawn (Place) and stay
    // at the region's edges. It is the one rule: Move and ListEnd read it, and
    // so does the menu's layout (IsAside), instead of guessing from how the
    // rows name each other.
    void SetAside(std::vector<std::string> ids) { states_[Screen()].aside = std::move(ids); }
    bool IsAside(const std::string& id) const {
        const auto state=states_.find(Screen());
        return state!=states_.end()&&std::find(state->second.aside.begin(),state->second.aside.end(),id)!=state->second.aside.end();
    }
    // The focused row: none while the directions are on the tab strip, which
    // keeps the row it left for the way back.
    const std::string& Focus() const { const auto& s = states_.at(Screen()); return s.onStrip ? NoId() : s.id; }
    // The screen's tab strip (GameMenu::tabs) is a stop above its rows, so the
    // directions reach it as LB and RB do: a fresh Up on the top row moves
    // onto it where a list would go round to its last row (Move), Left and
    // Right there step the tabs (the Shortcut LB and RB send), Down or Select
    // come back to the row. A tab stepped from the strip keeps the directions
    // there (Replace); a row focused or a screen opened some other way does not.
    bool TabsFocused() const { return states_.at(Screen()).onStrip; }
    // The row the screen is about: the focused one, or while the directions are
    // on the strip the one they left and Down goes back to. What a screen shows
    // beside its list (a detail pane, an export's subject) reads this, so it
    // stays put on the strip; Focus() is only the focus frame's target.
    const std::string& Row() const { return states_.at(Screen()).id; }
    // The screen has a tab strip over its rows (GameMenu::tabs), set each frame
    // before Update like SetAside: Up from the top row reaches it.
    void SetStrip(bool has) { auto& s = states_[Screen()]; s.strip = has; if (!has) s.onStrip = false; }
    // The one open modal, if any; it belongs to the entry named by modalId_.
    // Confirming, Choosing, Editing and Reading each name exactly one mode.
    enum class Modal { None, Confirm, Choice, Edit, Read };
    Modal Mode() const { return mode_; }
    bool Editing() const { return mode_ == Modal::Edit; }
    // The editor's highlighted button: Accept, unless a moving pointer went to
    // Cancel. The controller's Select presses it; the editor's keyboard
    // acceptance gesture always accepts.
    bool EditAccepts() const { return editAccept_; }
    void EditAccepts(bool accept) { if (Editing()) editAccept_ = accept; }
    // A reader is open on this entry; Back closes it.
    bool Reading() const { return mode_ == Modal::Read; }
    const std::string& ReadingId() const { return Reading() ? modalId_ : NoId(); }
    // A yes/no question about the entry, drawn as a dialog.
    bool Confirming() const { return mode_ == Modal::Confirm; }
    // A choice is a dialog its owning body draws in place.
    bool Choosing() const { return mode_ == Modal::Choice; }
    // A confirmation or a choice: a question the player answers with Select.
    bool Asking() const { return Confirming() || Choosing(); }
    bool ConfirmSelected() const { return confirmSelected_; }
    // A pointer moving over a confirmation's button highlights it.
    void ConfirmSelected(bool accept) { if (Confirming()) confirmSelected_ = accept; }
    // The highlighted option of an open choice.
    std::size_t ChoiceIndex() const { return choiceIndex_; }
    // How many options an open choice shows on a row (MenuChoiceColumns); its owner sets it.
    std::size_t choiceColumns = 1;
    void ChoiceIndex(std::size_t index) { if (index < choiceIds_.size()) choiceIndex_ = index; }
    // The pointer focused the row (moving onto it or pressing it), or
    // highlighted the option: while the focus and option are still the ones it
    // gave, lists leave their scroll alone (ScrollToFocus). Any other move ends
    // the record at the next Read, so coming back to the row later scrolls; a
    // press or a screen opening ends it too.
    void Point(const std::string& id, const std::vector<MenuEntry>& entries) { Focus(id, entries); if (Focus() == id) pointed_ = Here(); }
    void PointChoice(std::size_t index) { ChoiceIndex(index); pointed_ = Here(); }
    bool Pointed() const { return !pointed_.first.empty() && pointed_ == Here(); }
    const std::string& EditingId() const { return Editing() ? modalId_ : NoId(); }
    // The entry an open confirmation or choice belongs to.
    const std::string& DialogId() const { return Asking() ? modalId_ : NoId(); }
    const std::string& Draft() const { return draft_; }
    // Swapped in, then the parameter is wiped too: a moved-from short string
    // keeps its characters in its own buffer.
    void Draft(std::string text) { WipeText(draft_); draft_.swap(text); WipeText(text); }
    // The open editor holds a passphrase (MenuEntry::secret).
    bool EditingSecret() const { return Editing() && secret_; }
    float& Scroll() { return states_[Screen()].scroll; }
    void Reconcile(const std::vector<MenuEntry>& entries) {
        auto& state=states_[Screen()];
        auto it=std::find_if(entries.begin(),entries.end(),[&](const MenuEntry& e){return e.id==state.id;});
        if (it!=entries.end()) state.index=static_cast<std::size_t>(it-entries.begin());
        else if (!entries.empty()) { state.index=(std::min)(state.index,entries.size()-1); state.id=entries[state.index].id; }
        else { state.id.clear(); state.index=0; }
        const auto valid = [&](bool text) {
            return std::any_of(entries.begin(), entries.end(), [&](const MenuEntry& e) {
                return e.id == modalId_ && (text ? e.text : (e.confirm || !e.choices.empty()) && SameChoices(e)) &&
                    (e.enabled || e.pending);
            });
        };
        // A transient checkpoint must not discard a draft. Removed entries,
        // changed kinds and genuinely unavailable actions still cancel immediately.
        const bool readable = std::any_of(entries.begin(), entries.end(), [&](const MenuEntry& e) { return e.id == modalId_ && e.reading; });
        if ((Asking() && !valid(false)) || (Editing() && !valid(true)) || (Reading() && !readable)) Cancel();
        if (mode_ != Modal::None) {
            const auto target = std::find_if(entries.begin(), entries.end(),
                [&](const MenuEntry& e) { return e.id == modalId_; });
            state.id = modalId_; state.index = static_cast<std::size_t>(target - entries.begin());
        }
        ReconcileLight(entries);
    }
    // The entry to focus on this screen once its entries exist, for a screen
    // just pushed whose rows are built on its first frame.
    void Prefer(const std::string& id) { if (states_[Screen()].id != id) light_ = {}; states_[Screen()].id = id; }
    // A focus moved here other than by a direction (the pointer, a screen's own
    // rule) starts with nothing lit on a row of places: its first Select lights.
    void Focus(const std::string& id,const std::vector<MenuEntry>& entries) {
        if (mode_ != Modal::None && id != modalId_) return;
        auto it=std::find_if(entries.begin(),entries.end(),[&](const MenuEntry& e){return e.id==id;});
        if(it!=entries.end()) { auto& s=states_[Screen()]; if(s.id!=id) light_={}; s.id=id; s.index=it-entries.begin(); s.onStrip=false; }
    }
    // The segment lit on row `id`, a row of places (SegmentKind::Places), or
    // empty while none is: until a direction arrives on the row, its first
    // Select, or the pointer moving onto one (Light). It may name a place the
    // row no longer offers, which Select then sends once to be refused.
    const std::string& Lit(const std::string& id) const { return light_.row == id ? light_.segment : NoId(); }
    // The pointer moved onto segment `segment` of row `id`: the row takes the
    // focus and the segment the light, as no question is open.
    void Light(const std::string& id, const std::string& segment, const std::vector<MenuEntry>& entries) {
        if (mode_ != Modal::None) return;
        Point(id, entries);
        if (Focus() == id) light_ = {id, segment};
    }
    MenuAction Return() {
        if (mode_ != Modal::None) { Cancel(); return {}; }
        if (stack_.size()>1) { stack_.pop_back(); Rearm(); return {MenuAction::Returned}; }
        return {MenuAction::Close};
    }
    MenuAction Choose(const std::vector<MenuEntry>& entries) {
        Reconcile(entries);
        if (entries.empty() || mode_ != Modal::None) return {};
        const auto& e=entries[states_[Screen()].index];
        switch (MenuSelectOpens(e)) {
        case SelectOpens::Reader: mode_=Modal::Read; modalId_=e.id; return {};
        case SelectOpens::Edit: mode_=Modal::Edit; modalId_=e.id; secret_=e.secret; draft_=e.secret||e.adjustable?std::string():e.value; editAccept_=true; return {};
        case SelectOpens::Choice: case SelectOpens::Confirm: Open(e); return {};
        case SelectOpens::Activate: return {MenuAction::Activate,e.id};
        case SelectOpens::Nothing: break;
        }
        return {};
    }
    // Opens the entry's choice as if the player had selected it, for a
    // choice that the player asked for some other way (Back on a place).
    bool Ask(const std::string& id,const std::vector<MenuEntry>& entries) {
        Reconcile(entries);
        if (mode_ != Modal::None) return false;
        const auto it=std::find_if(entries.begin(),entries.end(),[&](const MenuEntry& e){return e.id==id;});
        if (it==entries.end() || !it->enabled || it->choices.empty()) return false;
        Focus(id,entries); Open(*it); return true;
    }
    MenuAction Confirm(bool accept,const std::vector<MenuEntry>& entries) {
        Reconcile(entries);
        if (!Confirming()) return {};
        const auto entry = std::find_if(entries.begin(), entries.end(), [&](const MenuEntry& e) {
            return e.id == modalId_ && e.enabled && e.confirm;
        });
        if (accept && entry == entries.end()) return {};
        const auto id=modalId_; Cancel();
        return accept ? MenuAction{MenuAction::Activate,id} : MenuAction{};
    }
    // Option `index` of the open choice, as it was when the choice opened;
    // Reconcile has already closed a changed one.
    MenuAction Pick(std::size_t index,const std::vector<MenuEntry>& entries) {
        Reconcile(entries);
        if (!Choosing() || index >= choiceIds_.size()) return {};
        const auto entry = std::find_if(entries.begin(), entries.end(), [&](const MenuEntry& e) { return e.id == modalId_; });
        if (entry == entries.end() || !entry->enabled || !entry->choices[index].enabled) return {};
        MenuAction a{MenuAction::Chosen, modalId_, choiceIds_[index]}; Cancel(); return a;
    }
    // A pane's button takes a choice of the row it stands beside, with no
    // chooser opened: the Chosen action Pick gives, handed out by the next
    // Update. Nothing is taken while a question is open or for a choice the
    // row does not offer enabled.
    bool Press(const std::string& id,const std::string& choice,const std::vector<MenuEntry>& entries) {
        Reconcile(entries);
        if (mode_ != Modal::None || !Offers(id,choice,entries)) return false;
        pressed_={MenuAction::Chosen,id,choice}; return true;
    }
    MenuAction AcceptText(const std::vector<MenuEntry>& entries) {
        Reconcile(entries); if(!Editing()) return {};
        auto it=std::find_if(entries.begin(),entries.end(),[&](const MenuEntry& e){return e.id==modalId_;});
        if(it==entries.end()||!it->enabled||draft_.size()>it->textLimit) return {};
        MenuAction a{MenuAction::TextAccepted,modalId_,draft_}; Cancel(); return a;
    }
    MenuAction Update(MenuInput in,const std::vector<MenuEntry>& entries,int columns=1,bool deferBack=false,bool deferText=false) {
        Reconcile(entries);
        if (pressed_.kind != MenuAction::None) {
            // The pane's press stands only while its row still offers the choice.
            const MenuAction taken = std::exchange(pressed_, MenuAction{});
            if (Offers(taken.id,taken.text,entries)) return taken;
        }
        columns = (std::max)(1, columns);
        unsigned held=0, pressed=0;
        if(!Read(in.held,held,pressed)) return {};
        // Renderers finish the current screen before committing a return, so
        // the outgoing frame still has its body, focus and scroll state.
        // Back, from the Back button or a row's Left (MenuSide::LeftBacks).
        const auto back=[&](unsigned key) {
            if(!deferBack||mode_!=Modal::None) return Return();
            MenuAction action{MenuAction::Back}; action.keyboard=(in.keyboard&key)!=0; return action;
        };
        if(pressed&MenuInput::Back) return back(MenuInput::Back);
        // The reader scrolls with held directions, which its renderer reads. LB and RB
        // still step the screen's tabs, as the reader holds the list, not the strip above it.
        if(Reading()) {
            const unsigned tab=pressed&(MenuInput::PrevTab|MenuInput::NextTab);
            return tab ? MenuAction{MenuAction::Shortcut,{},{},static_cast<int>(tab&(~tab+1))} : MenuAction{};
        }
        if(Editing()) {
            // The editor supplies the keyboard's explicit accept. Pad Select
            // presses the highlighted button, which is Accept unless the
            // pointer moved to Cancel. Directions stay with the text cursor.
            if(!in.acceptText) {
                if(!(pressed&MenuInput::Select)) return {};
                if(!editAccept_) { Cancel(); return {}; }
            }
            return deferText ? MenuAction{MenuAction::SubmitText} : AcceptText(entries);
        }
        const unsigned shortcut=pressed&(MenuInput::Fighter|MenuInput::Options|MenuInput::Chat|MenuInput::Leave|MenuInput::PrevTab|MenuInput::NextTab);
        if(shortcut&&mode_==Modal::None) return {MenuAction::Shortcut,{},{},static_cast<int>(shortcut&(~shortcut+1))};
        // A held direction steps at once, then repeats: in the list, a choice
        // and a question alike (DirectionRepeat).
        const unsigned stepped=repeat_.Step(held,in.time);
        if(Choosing()) {
            // In a grid of options (choiceColumns), Up and Down move a row; Left and Right one option.
            const std::size_t up=stepped&MenuInput::Up?choiceColumns:stepped&MenuInput::Left?1:0;
            const std::size_t down=stepped&MenuInput::Down?choiceColumns:stepped&MenuInput::Right?1:0;
            if(up&&choiceIndex_>=up) choiceIndex_-=up;
            if(down&&choiceIndex_+down<choiceIds_.size()) choiceIndex_+=down;
            return pressed&MenuInput::Select ? Pick(choiceIndex_,entries) : MenuAction{};
        }
        if(Confirming()) {
            if(stepped&(MenuInput::Up|MenuInput::Left)) confirmSelected_=false;
            if(stepped&(MenuInput::Down|MenuInput::Right)) confirmSelected_=true;
            if(pressed&MenuInput::Select) return Confirm(confirmSelected_,entries);
            return {};
        }
        // On the tab strip: Left and Right step the tabs, Down or Select come back to the row.
        if(states_[Screen()].onStrip) {
            if((pressed&MenuInput::Select)||(stepped&MenuInput::Down)) { states_[Screen()].onStrip=false; return {}; }
            const unsigned tab=pressed&MenuInput::Left?MenuInput::PrevTab:pressed&MenuInput::Right?MenuInput::NextTab:0;
            return tab ? MenuAction{MenuAction::Shortcut,{},{},static_cast<int>(tab)} : MenuAction{};
        }
        // A row of places takes Select for the place it lights (TakeLit).
        if(pressed&MenuInput::Select) return entries.empty()?MenuAction{}:IsPlaces(entries[states_[Screen()].index])?TakeLit(entries[states_[Screen()].index]):Choose(entries);
        if(!stepped||entries.empty()) return {};
        // A fresh Right on a rail's head selects it; a fresh Left on a panel's row goes back (MenuSide).
        const auto& focused=entries[states_[Screen()].index];
        if((pressed&MenuInput::Right)&&focused.side==MenuSide::RightSelects) return Choose(entries);
        if((pressed&MenuInput::Left)&&focused.side==MenuSide::LeftBacks) return back(MenuInput::Left);
        // A direction that lands on a row of places lights the place nearest the
        // side it came from: the last coming leftwards, else the first.
        const std::string from=states_[Screen()].id;
        const auto moved=Move(stepped,pressed,entries,columns);
        const auto& s=states_[Screen()];
        if(s.id!=from) {
            const auto& e=entries[s.index];
            light_=IsPlaces(e)?LitSegment{e.id,ArrivalPlace(e,(stepped&MenuInput::Left)!=0)}:LitSegment{};
        }
        return moved;
    }
private:
    static const std::string& NoId() { static const std::string none; return none; }
    // Row `id` is there and enabled, and offers `choice` enabled.
    static bool Offers(const std::string& id,const std::string& choice,const std::vector<MenuEntry>& entries) {
        const auto entry = std::find_if(entries.begin(), entries.end(), [&](const MenuEntry& e) { return e.id == id; });
        if (entry == entries.end() || !entry->enabled) return false;
        return std::any_of(entry->choices.begin(), entry->choices.end(), [&](const MenuChoice& c) { return c.id == choice && c.enabled; });
    }
    static bool IsPlaces(const MenuEntry& e) { return e.segmentKind==SegmentKind::Places&&!e.segments.empty(); }
    // Select on a row of places: the lit place as Chosen with its id, for the
    // screen to send or to refuse with its reason (one it cannot take now);
    // with none lit, the first lights. A place lit and gone since (a seat
    // taken under the light) is sent once as it was, for the screen to refuse
    // rather than take what is offered now, and the light goes out: the next
    // Select lights again.
    MenuAction TakeLit(const MenuEntry& e) {
        if(Lit(e.id).empty()) {
            // A row with a default place takes it at once, leaving no light behind (the row
            // may stop offering it); any other lights its first.
            if(!e.defaultPlace.empty()) return e.enabled?MenuAction{MenuAction::Chosen,e.id,e.defaultPlace}:MenuAction{};
            light_={e.id,e.segments.front().id};
            return {};
        }
        const MenuAction lit{MenuAction::Chosen,e.id,light_.segment};
        if(std::none_of(e.segments.begin(),e.segments.end(),[&](const MenuChoice& c){return c.id==light_.segment;})) light_={};
        return e.enabled?lit:MenuAction{};
    }
    // A focused row of places keeps its light, even on a place it no longer
    // offers, which is then drawn lit nowhere (TakeLit). A row no longer
    // focused, or no longer of places, has none.
    void ReconcileLight(const std::vector<MenuEntry>& entries) {
        if(light_.row.empty()) return;
        const auto row=std::find_if(entries.begin(),entries.end(),[&](const MenuEntry& e){return e.id==light_.row;});
        if(light_.row!=Focus()||row==entries.end()||!IsPlaces(*row)) light_={};
        // A row with a default place never keeps a light on a place it no longer
        // has (your seat taken is your own card now): Select takes its default.
        else if(!row->defaultPlace.empty()&&std::none_of(row->segments.begin(),row->segments.end(),[&](const MenuChoice& c){return c.id==light_.segment;})) light_={};
    }
    // The place a direction arriving on a row of places lights: its default, else
    // the nearest its side (the last coming leftwards, the first otherwise).
    static const std::string& ArrivalPlace(const MenuEntry& e,bool leftwards) {
        return e.defaultPlace.empty()?(leftwards?e.segments.back():e.segments.front()).id:e.defaultPlace;
    }
    // The place Left and Right step from: the lit one, else the default.
    const std::string& Standing(const MenuEntry& e) const { return Lit(e.id).empty()?e.defaultPlace:Lit(e.id); }
    // What a direction does from the focused row: its explicit neighbour, the
    // aside's own moves, a value row's Adjust, a row of places' light, else a
    // move by where the rows were drawn or by their order.
    MenuAction Move(unsigned direction, unsigned pressed, const std::vector<MenuEntry>& entries, int columns) {
        auto& s=states_[Screen()]; const auto& e=entries[s.index];
        // A fresh Up with no row above goes onto the tab strip, when the screen has one.
        const bool strip=s.strip&&(pressed&direction&MenuInput::Up)!=0;
        int delta=(direction&MenuInput::Left)?-1:(direction&MenuInput::Right)?1:0;
        const auto& neighbor=delta<0?e.left:delta>0?e.right:direction&MenuInput::Up?e.up:e.down;
        if(!neighbor.empty()){Focus(neighbor,entries);return {};}
        int index=static_cast<int>(s.index), count=static_cast<int>(entries.size());
        // The aside's rows move among themselves by where they were drawn, and stay at its edges;
        // only the list's rows (or a neighbour a row names) lead out of it.
        if(IsAside(e.id)) {
            if(const Placement* at=Placed(e.id)) {
                const auto to=Nearest(*at,delta,direction&MenuInput::Up?-1:direction&MenuInput::Down?1:0,entries);
                if(to<entries.size()&&IsAside(entries[to].id)) { s.index=to; s.id=entries[to].id; }
            }
            return {};
        }
        // A row of places: Left and Right light its places in turn (with none
        // lit, the one at that end); past either end they move on below.
        if(delta&&IsPlaces(e)) {
            const auto lit=std::find_if(e.segments.begin(),e.segments.end(),[&](const MenuChoice& c){return c.id==Standing(e);});
            const int at=lit==e.segments.end()?(delta>0?-1:static_cast<int>(e.segments.size())):static_cast<int>(lit-e.segments.begin());
            if(at+delta>=0&&at+delta<static_cast<int>(e.segments.size())) { light_={e.id,e.segments[static_cast<std::size_t>(at+delta)].id}; return {}; }
        }
        // A grid's footer rows sit under its cards, one per line.
        const int cells=columns>1?static_cast<int>(MenuGridCells(entries)):count;
        if(delta&&e.adjustable&&(columns==1||index>=cells)) return e.enabled ? MenuAction{MenuAction::Adjust,e.id,{},delta} : MenuAction{};
        // A board moves by where it drew its rows; a list by their order, and
        // so does a body that places none of its own, with only the shell's
        // footer under it placed (BodyPlaced).
        // A list, and a board that reads as one column (MenuEdge::Flow), wrap
        // from one end to the other on a fresh Up or Down; a held direction's
        // repeats stop at the end, so holding never spins round. Grids and
        // other boards keep the focus at their edges.
        const bool wrap=(pressed&direction&(MenuInput::Up|MenuInput::Down))!=0;
        if(const Placement* at=BodyPlaced(entries)?Placed(e.id):nullptr) {
            const int dy=direction&MenuInput::Up?-1:direction&MenuInput::Down?1:0;
            auto to=Nearest(*at,delta,dy,entries);
            if(to==entries.size()&&s.edge==MenuEdge::Flow) to=NextPlaced(s.index,delta+dy,entries);
            if(to==entries.size()&&strip) { s.onStrip=true; return {}; }
            if(to==entries.size()&&s.edge==MenuEdge::Flow&&wrap&&dy) to=EndPlaced(dy>0,entries);
            if(to<entries.size()) { s.index=to; s.id=entries[to].id; }
            return {};
        }
        if(index>=cells) {
            if(direction&MenuInput::Up) index=index>cells?index-1:cells-1;
            else if((direction&MenuInput::Down)&&index+1<count) ++index;
        }
        else if(columns==1&&!s.aside.empty()&&(direction&(MenuInput::Up|MenuInput::Down))) {
            const int way=direction&MenuInput::Up?-1:1;
            int to=index+way;
            while(to>=0&&to<count&&IsAside(entries[to].id)) to+=way;
            if(to<0&&strip) { s.onStrip=true; return {}; }
            if(to<0||to>=count) { if(!wrap) return {}; to=ListEnd(entries,way>0); }
            index=to;
        }
        else if(direction&MenuInput::Up) {
            if(index>=columns)index-=columns;
            else if(strip) { s.onStrip=true; return {}; }
            else if(columns==1&&wrap)index=ListEnd(entries,false);
        }
        else if(direction&MenuInput::Down) {
            if(index/columns<(cells-1)/columns)index=(std::min)(cells-1,index+columns);
            else if(cells<count)index=cells;
            else if(columns==1&&wrap)index=ListEnd(entries,true);
        }
        else if(columns>1 && delta && index/columns==(index+delta)/columns && index+delta>=0 && index+delta<cells) index+=delta;
        if(index<0) index=0;
        s.index=index; s.id=entries[index].id;
        return {};
    }
    // A row where its board drew it (Place), and what its scroll shows.
    struct Placement {
        std::string id;
        MenuRect box, clip;
        bool Clipped() const { return clip.x1 > clip.x0 && clip.y1 > clip.y0; }
        // Its middle is out of its scroll's sight.
        bool Hidden() const { return Clipped() && !clip.Contains((box.x0 + box.x1) * .5f, (box.y0 + box.y1) * .5f); }
        bool SameClip(const Placement& other) const {
            const auto same = [](float a, float b) { return a - b < .5f && b - a < .5f; };
            return same(clip.x0, other.clip.x0) && same(clip.y0, other.clip.y0) && same(clip.x1, other.clip.x1) && same(clip.y1, other.clip.y1);
        }
    };
    // The frame's input, read once a frame by Update or Take: the buttons that
    // count (PressGate; Up with Down and Left with Right cancel) and, of
    // those, the ones newly down. False on the frame the screen opens, which
    // counts nothing. The rows placed last frame become the ones moved among.
    bool Read(unsigned raw, unsigned& held, unsigned& pressed) {
        placed_.swap(placing_); placing_.clear();
        if((raw&3)==3) raw&=~3u;
        if((raw&12)==12) raw&=~12u;
        const bool opening=!gate_.Armed();
        held=gate_.Held(raw); pressed=gate_.Pressed(held);
        if(pressed || pointed_!=Here()) pointed_={};
        return !opening;
    }
    const Placement* Placed(const std::string& id) const {
        for(const auto& p:placed_) if(p.id==id) return &p;
        return nullptr;
    }
    // Whether the screen's body placed a row of its own last frame: the
    // shell's footer rows (MenuEntry::footer) are placed under any body, so
    // they alone make no board.
    bool BodyPlaced(const std::vector<MenuEntry>& entries) const {
        return std::any_of(placed_.begin(),placed_.end(),[&](const Placement& p) {
            const auto e=std::find_if(entries.begin(),entries.end(),[&](const MenuEntry& entry){return entry.id==p.id;});
            return e!=entries.end()&&!e->footer&&!IsAside(e->id);
        });
    }
    // The entry placed nearest past `from` in the direction (dx, dy). Past:
    // its centre is beyond from's centre that way, and it overlaps from
    // across (a button inside a heading counts) or lies at least as far past
    // from's edge as it lies off to the side, so a heading in the next column
    // is not Up from the top row. Nearest: the gap along that axis plus twice
    // the offset across it, ties to the one sharing more of from's width across
    // (or height), then to the earlier entry. entries.size() for
    // none: the board's edge, where the focus stays.
    std::size_t Nearest(const Placement& at, int dx, int dy, const std::vector<MenuEntry>& entries) const {
        struct Span { float min, max; float Centre() const { return (min+max)*.5f; } };
        const auto along=[&](const MenuRect& r) { return dx ? Span{r.x0,r.x1} : Span{r.y0,r.y1}; };
        const auto across=[&](const MenuRect& r) { return dx ? Span{r.y0,r.y1} : Span{r.x0,r.x1}; };
        const auto apart=[](Span a, Span b) { return (std::max)(0.f, (std::max)(b.min-a.max, a.min-b.max)); };
        const float way=static_cast<float>(dx ? dx : dy);
        const MenuRect& from=at.box;
        const Span f=along(from);
        // How much two spans share: of two rows equally near, the one more
        // squarely that way wins (Wait in Training over Table options, Up from
        // Leave room under both).
        const auto shared=[](Span a, Span b) { return (std::min)(a.max,b.max)-(std::max)(a.min,b.min); };
        std::size_t best=entries.size(); float bestScore=0, bestShared=0;
        for(std::size_t i=0;i<entries.size();++i) {
            const Placement* p=Placed(entries[i].id);
            // A row scrolled out of sight is reached only from its own scroll.
            if(!p || p==&at || (p->Hidden() && !p->SameClip(at))) continue;
            const MenuRect* r=&p->box;
            const float gap=apart(f,along(*r)), offset=apart(across(from),across(*r));
            if((along(*r).Centre()-f.Centre())*way<=0 || gap<offset) continue;
            const float score=gap+2*offset, overlap=shared(across(from),across(*r));
            if(best==entries.size() || score<bestScore-.5f || (score<=bestScore+.5f && overlap>bestShared+.5f)) { best=i; bestScore=score; bestShared=overlap; }
        }
        return best;
    }
    // The placed entry after `from` in entry order (way 1) or before it (-1);
    // entries.size() for none.
    std::size_t NextPlaced(std::size_t from, int way, const std::vector<MenuEntry>& entries) const {
        for(std::size_t i=from;way>0?i+1<entries.size():i>0;) {
            i=way>0?i+1:i-1;
            if(Placed(entries[i].id)) return i;
        }
        return entries.size();
    }
    // The first placed entry in entry order (`first`), else the last;
    // entries.size() for none.
    std::size_t EndPlaced(bool first, const std::vector<MenuEntry>& entries) const {
        for(std::size_t k=0;k<entries.size();++k) {
            const std::size_t i=first?k:entries.size()-1-k;
            if(Placed(entries[i].id)) return i;
        }
        return entries.size();
    }
    // Where a list wraps to: its first entry (`first`), else its last, passing
    // over the entry the menu draws beside the list (`aside`, SetAside). Nothing
    // is inferred from how the rows name each other: a partner on a row's line
    // (Frame data's two fighters) is in the list, and so is a card drawn as a row.
    int ListEnd(const std::vector<MenuEntry>& entries, bool first) const {
        const int count=static_cast<int>(entries.size());
        for(int k=0;k<count;++k) {
            const int i=first?k:count-1-k;
            if(!IsAside(entries[i].id)) return i;
        }
        return first?0:count-1;
    }
    void Open(const MenuEntry& e) {
        mode_=e.choices.empty()?Modal::Confirm:Modal::Choice; modalId_=e.id; confirmSelected_=false; choiceIndex_=0;
        for (const auto& c : e.choices) {
            if (c.id == e.chosen) choiceIndex_ = choiceIds_.size();
            choiceIds_.push_back(c.id);
        }
    }
    bool SameChoices(const MenuEntry& e) const {
        return e.choices.size() == choiceIds_.size() &&
            std::equal(choiceIds_.begin(), choiceIds_.end(), e.choices.begin(),
                [](const std::string& id, const MenuChoice& c) { return id == c.id; });
    }
    struct State { std::string id; std::vector<std::string> aside; std::size_t index=0; float scroll=0; MenuEdge edge=MenuEdge::Stay; bool strip=false, onStrip=false; };
    std::vector<std::string> stack_;
    std::map<std::string,State> states_;
    // The open modal and the entry it belongs to. choiceIds_ holds the option
    // ids as they were when a choice opened; draft_ is an editor's text.
    Modal mode_=Modal::None;
    std::string modalId_,draft_;
    // What a pane's button pressed, for the next Update (Press).
    MenuAction pressed_;
    std::vector<std::string> choiceIds_;
    bool confirmSelected_=false, editAccept_=true, secret_=false;
    // What the pointer last focused: the row, and the option while a question is open (Pointed).
    std::pair<std::string, std::size_t> pointed_;
    std::pair<std::string, std::size_t> Here() const { return {Focus(), Asking() ? choiceIndex_ : ~std::size_t(0)}; }
    PressGate gate_{true};
    std::size_t choiceIndex_=0;
    // The rows placed this frame, and those placed on the last, which this
    // frame's directions read.
    std::vector<Placement> placing_, placed_;
    DirectionRepeat repeat_;
    // The place lit on the focused row of places (Lit), by id.
    struct LitSegment { std::string row, segment; } light_;
};
} }
