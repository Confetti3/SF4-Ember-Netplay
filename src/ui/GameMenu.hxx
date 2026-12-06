#pragma once
#include "MenuNavigation.hxx"
#include "MenuFeedback.hxx"
#include "Theme.hxx"
#include "V2.hxx"
#include "MenuGlyphs.hxx"
#include "MenuDialogs.hxx"
#include "MenuProbes.hxx"
#include "MenuSpeech.hxx"
#include "FighterArt.hxx"
#include "../common/Country.hxx"
#include "../netplay/Levels.hxx"
#include <functional>
#include <optional>
#include <imgui.h>
namespace sf4e { namespace ui {
class SelectionArt;
void SetMenuArt(SelectionArt* art);
// The art SetMenuArt gave, or null; the passive HUD draws its prompts from it.
SelectionArt* MenuArt();
// The fallbacks name a button with no known glyph: the game's menu functions
// LK and MK on a DirectInput stick, a raw input's name in the pad setup
// summary, or the recovery window's stick buttons "1"/"2". They are copied.
void SetMenuGlyphs(int deviceType,unsigned selectPhysical,unsigned backPhysical,const char* selectFallback="LK",const char* backFallback="MK",gamepads::PromptBrand brand={});
// The device's menu buttons as Pad::MenuButtons answers them, glyphs included.
void SetMenuGlyphs(int deviceType,const input::MenuButtons& buttons,gamepads::PromptBrand brand={});
// The player's speech settings, which every menu reads as it draws.
void SetMenuSpeech(const netplay::SpeechPreferences& speech);
// How many descriptions the accessibility button has read since the last call.
int TakeMenuDescribes();
// Says a notice that shows on its own (a toast) once, after what speech is saying, with speech on.
void SayMenuNotice(const std::string& text);
// The accessibility button's name on the device the player last used ("RT", "R2", "F2").
std::string AccessibilityKeyName();
// What the player's fighter points say, for the card (PLAYER_CARD.md, View models).
enum class CardLevels {
    // No answer yet.
    Pending,
    // No Discord account is connected, or the service does not count points.
    NoAccount, Unavailable,
    // The read failed and there is nothing from before: the points show when the service answers.
    Unreachable,
    // Counted: `fighters` and the rest are filled.
    Counted,
};
// One fighter of the card's strip: its points (0 for not played), the frame tier
// the bridge gave them and counted games.
struct CardFighter { int fighter = -1; std::uint64_t points = 0; int tier = 0; std::uint64_t games = 0; };
struct CardFacts { std::uint64_t games = 0; int winPercent = 0, fightersPlayed = 0; };
struct PlayerCardView {
    std::string name;
    // The flag before the name: the country the player shows, or none.
    CountryCode country;
    // The card as the L tag draws it (title, icon, facts).
    v2::TagView profile;
    CardLevels levels = CardLevels::Pending;
    // The main (-1 for none) with its counts, and the account's (BP): what the
    // Card tab's points lines, meters and words read. All 0 until a game is
    // counted, and in every state but Counted.
    int mainFighter = -1;
    netplay::levels::Level main, account;
    // The strip: the main, then the two highest others played.
    std::vector<CardFighter> fighters;
    CardFacts facts;
    // Friend requests waiting: the Friends tab's count.
    int requests = 0;
};
void SetMenuPlayerCard(PlayerCardView view);
const PlayerCardView& MenuPlayerCard();
// Home's news: the newest releases, a title and a "date · version" line each.
struct MenuNewsItem { std::string title, meta; };
void SetMenuNews(std::vector<MenuNewsItem> news);
// Value rows (the Settings board): On and Off as a switch Select flips, a
// number between the arrows that step it, anything else its value and a
// chevron, Select opening every choice in a popup. DrawMenuValue draws one
// right-aligned in `box`.
bool MenuValueIsToggle(const MenuEntry& e);
// What the hint bar says for Left and Right on a focused row: empty when it
// names nothing (a row that does not step, a disabled one, a switch, which
// Select flips), else the row's adjustHint or "Adjust".
std::string MenuAdjustHint(const MenuEntry& e);
void DrawMenuValue(ImDrawList* draw, const MenuEntry& e, v2::Box box, bool enabled, ImU32 text);
// A board row at `at`, `width` wide, laid out (MenuRowLayout) as FitMenuRow
// shares it: 48 px, its words 14 px in from both ends and 8 px between label
// and value beside it, growing by v2::UnderLine for a value under its label
// and by another for a label wider than its whole line, which wraps. The one
// layout a row's height, drawing and pointer read.
MenuRowLayout LayOutBoardRow(const MenuEntry& e, ImVec2 at, float width);
// A value row's words on a board: the label in its box (on two lines, v2::Heading,
// where the layout wrapped it), and the value in its own (DrawMenuValue), or a
// fixed value and the chevron when Select opens it.
void DrawMenuRow(ImDrawList* draw, const MenuEntry& e, const MenuRowLayout& at, bool enabled);
// The width a row's value wants: a switch its own, a value its widest word
// (its value or any of its choices) with the arrows or chevron.
float MenuValueWidth(const MenuEntry& e);
// How a value row's label and value share its `room` (v2::ShareLine): the
// value wants MenuValueWidth and gives way down to a floor that does not
// depend on its word now (a control's under half the row, a fixed value's its
// chevron's place), so rows never move as values change. Lay the row
// out with the result (LayOutBoardRow, a list's cards): its value to
// PressEntry and DrawMenuRow, and the row v2::UnderLine taller when the value
// goes under the label, and once more when the label alone is wider than the
// row and wraps.
v2::Share FitMenuRow(const MenuEntry& e, float room, float gap, bool grows = true);
// Centres the last item, the focused row or option, in its scrolling list,
// unless the pointer focused it (MenuNavigation::Pointed): the list would
// slide under a still pointer and hand the focus to the next row.
void ScrollToFocus(const MenuNavigation& nav);
// Scrolls the current window as a page being read: Up and Down held (`held`,
// the menu's held buttons) move it smoothly. The wheel and the scroll bar are
// the window's own.
void ScrollHeld(unsigned held);
// A row's box on a board as a button: the moving pointer focuses the row,
// and a press focuses it and is Select on it, or steps its value when it lands
// on the value where `layout` put it (MenuValueStep; a row with no value
// leaves it empty). Nothing answers while a question or the keyboard is open.
// With `scroll` the focused row scrolls into view. With `choose` false a press
// is only reported, for a box that means something else when pressed (a
// panel's head).
struct EntryHit { bool pressed, hovered; };
EntryHit PressEntry(MenuNavigation& nav, const std::vector<MenuEntry>& rows, const MenuEntry& e, v2::Box b, MenuAction& action,
    bool scroll = false, const MenuRowLayout& layout = {}, bool choose = true);
// How a board draws one value row (GameMenu::DrawBoardRow).
struct BoardRowStyle {
    // Where the focused row's choices open (GameMenu::bodyChoices' column).
    v2::Box column;
    // The words drawn as enabled (MenuVisualFeedback::Enabled).
    bool enabled = true;
    // The focused row scrolls into view (a focus that just changed).
    bool scroll = false;
    // False: a press is only reported (a closed Settings panel's rows); the
    // row shows neither hover nor focus.
    bool choose = true;
    // A free-standing card (v2::CardGround) rather than a row in a panel (v2::RowGround).
    bool card = false;
};
struct BoardRowHit { v2::Box box; EntryHit hit; };
// A value row's height on a board `width` wide (LayOutBoardRow): 48 px, and
// v2::UnderLine more when its value goes under its label and again when its
// label wraps. For a pass that sizes a panel first.
float BoardRowHeight(const MenuEntry& e, float width);
const std::vector<MenuNewsItem>& MenuNews();
// The legend's Select and Back glyphs for the device in use (SetMenuGlyphs).
const char* MenuSelectGlyph();
const char* MenuBackGlyph();
// The glyph of a shortcut press (MenuInput::Fighter, Options, Chat, Leave,
// PrevTab, NextTab) on the device the prompts are drawn for, or null where it
// has no such button (ControllerNavigation.hxx, MenuShortcuts).
const char* MenuShortcutGlyph(unsigned press);
// The hint for a shortcut press, a button that presses it, where the device
// the prompts are drawn for has the shortcut (Delete's Leave only on the
// keyboard); none elsewhere.
std::optional<LegendHint> ShortcutHint(unsigned press, std::string label);
// ShortcutHint for each of these presses, those the device has.
std::vector<LegendHint> ShortcutHints(const std::vector<std::pair<unsigned, std::string>>& shortcuts);
// The menu art behind a full-window menu, under a tint; false without art.
// A game's own backdrop (SetMenuBackdropDrawer) is drawn instead where it
// draws one.
bool DrawMenuBackdrop();
// A game's own backdrop, drawn by DrawMenuBackdrop into `draw` over the whole
// screen (`min` to `max`, the main viewport) before the menu's art: true when
// it drew one, which then stands alone; false leaves the menu art and its
// tint, as without a drawer. Render thread. Unset (the default),
// DrawMenuBackdrop is as it always was. Empty clears it.
using MenuBackdropDrawer=std::function<bool(ImDrawList* draw,ImVec2 min,ImVec2 max)>;
void SetMenuBackdropDrawer(MenuBackdropDrawer drawer);
// The menu's own art (SetMenuArt's MenuBackdrop) under its tint, fitted to
// `min` to `max` in `draw`: what DrawMenuBackdrop shows without a game's
// backdrop, and what a game's backdrop fades its first picture in from.
// False without art.
bool DrawMenuArt(ImDrawList* draw,ImVec2 min,ImVec2 max);
// A card's corner marker (SAVED, MAIN), fitted to the card's width. `at` is its
// top-left corner, or its top-right when rightAligned. Returns the badge's drawn width.
float DrawCardBadge(ImVec2 at,float width,const char* text,const char* probe,bool rightAligned=false);
// An Ultra's mark (an `ultra` with a badge, UltraBadge: SF4's 0 to 2) with
// its top-right corner at `topRight`, at most `height` tall: the game's own
// I, II or W (SelectionArt::UltraIcon), never more than twice its size, or
// where the game has none its badge drawn in Ember. Nothing while the icon
// still loads, or for an Ultra with no badge. Returns its width.
float DrawUltraMark(ImDrawList* d,ImVec2 topRight,float height,int ultra);
// How wide DrawUltraMark draws `badge` in Ember, `height` tall: the badge in
// the heading font at 80% of the height, with 22% of the height either side.
float UltraBadgeWidth(float height,const char* badge);
// The fighter pickers' select grid (the catalog's rosterOrder): up to eight across beside
// the preview, fewer on a narrow window. cardHeight is in unscaled pixels, as
// GameMenu::Draw takes it.
struct RosterGrid { int columns; float cardHeight; };
RosterGrid LayOutRosterGrid(float windowWidth);
// `backing` fills the tile behind the art, which is transparent around the
// fighter. A picture is the game's portrait or the fighter's whole figure,
// hung from the tile's top; a fighter the catalog does not have (-1: none) is
// the "?" a missing picture draws.
void DrawCharacterPortrait(int fighter,ImVec2 min,ImVec2 max,ImU32 backing=palette::Rgb(ember::ProductTheme().portrait));
void DrawCharacterPortrait(const FighterPicture& picture,ImVec2 min,ImVec2 max,ImU32 backing=palette::Rgb(ember::ProductTheme().portrait));
// A frame that shows a fighter large (the card's hero and its strip's tiles), on no backing of its own: the figure as
// large as the frame lets it, standing on the frame's foot. Where the art has no figure the portrait stands in, and a
// portrait that is a small face (ember::PictureShapes::portraitIsFace) is drawn no larger than twice its own pixels,
// in the frame's middle, rather than blown up to the frame.
void DrawFigure(const FighterPicture& picture,ImVec2 min,ImVec2 max);
// The most a face standing in for a figure is enlarged, in screen pixels to the picture's.
constexpr float FaceMostEnlargement=2.f;
// A main fighter's card: the portrait, the name under it, and the Main badge when `saved`.
void DrawMainPortrait(int fighter,bool saved,ImVec2 min,ImVec2 max);
// The picture's image at the size it is drawn, for a place that lays it out
// itself; a figure the art lacks is the portrait. Empty before the art loads.
SelectionImage FighterImage(const FighterPicture& picture,float drawnHeight);
// Set once per overlay frame. Only the visible player screen consumes it.
void SetMenuInput(MenuInput input);
// Editors own keyboard Select and acceptance; pad Select still reaches them.
MenuInput ReadMenuInput(bool textEditing=false,bool typesText=false,unsigned additionalPad=0);
// The MenuInput bits of the menu keys held now; ReadMenuInput adds them to
// the pad's, and surfaces that only need to know whether the keyboard was
// used read them alone. While a text field has the keyboard only the arrows,
// Enter and Escape count, so typing never presses a menu key; typesText
// says a field holds the keyboard even before ImGui has activated it.
unsigned KeyboardMenuBits(bool typesText=false);
// True while the legend shows keyboard keys: the gameplay device is the
// keyboard, or a key moved the menu after the pad last did.
bool KeyboardPrompts();
// While no menu reads input (the training HUD over a fight), the prompts
// still follow the device last used: a press of the pad's (padHeld, its
// ControllerSample buttons), or a menu key or F-key.
void NoteMenuDevice(unsigned padHeld);
// Whether the last new menu press was the keyboard's (a menu key or typing), before the selected device's type is
// considered. A pad press after it takes over; the prompt latch NoteMenuDevice and ReadMenuInput update.
bool MenuKeyboardLast();
// The device the prompts are drawn for: PadKeyboard, or the pad's type.
int MenuPromptDevice();
// An embedded screen (fighter select, the training flyout) hands its parent
// what it does not handle itself: Close, or a shortcut the parent owns.
void ForwardMenuAction(MenuAction action);
MenuAction TakeForwardedMenuAction();
// Where fighter select starts when its parent opens it for one change: the
// roster (the board, its fighter cards), the fighter's own page on its Ultra
// row (a winner who keeps the fighter), the costume or Ultra cards over that
// page, the stage page, or the options page. Board: no one change, the board.
enum class SelectionStart { Board, Roster, LookUltra, Costumes, Ultras, Stage, Options };
// What the parent tells an embedded screen before drawing it: where its Back
// from the root goes, and the parent's shortcuts it forwards and so advertises.
// fresh: the parent has just opened this screen, so it starts at its first
// page; TakeEmbeddedFresh reads it once. openOn: the parent opened fighter
// select for one change, so it starts on that page and hands Close back once
// the pick is made, or on Back from that page.
struct EmbeddedReturn { std::string exitName; std::vector<LegendHint> shortcutHints; bool fresh=false; SelectionStart openOn=SelectionStart::Board; };
void SetEmbeddedReturn(EmbeddedReturn context);
const EmbeddedReturn& EmbeddedReturnContext();
bool TakeEmbeddedFresh();
// What a notice's button does when it closes the notice. The shell reads it
// from GameMenu::TakeNoticeResult and acts on it. Dismissed is Back or the
// header's Close; Acknowledged is a button that only closes it.
enum class NoticeResult { None, Dismissed, Acknowledged, CreatePublicRoom, HideGameSettings, OpenButtonLayout, LeaveButtonLayout, UpdateNow, SkipUpdate, ReportPlayer };
struct NoticeButton { std::string label; NoticeResult result=NoticeResult::Acknowledged; };
// selected: the button highlighted when the notice opens (the first by default).
// The card shows `eyebrow` beside Ember's mark and `chip` at the top right.
// asked: the player's own action opened it, so speech reads it at once
// instead of announcing it (MenuNarrator).
struct NoticeDialog { std::string text,heading; std::vector<NoticeButton> buttons; int selected=0; std::string eyebrow; v2::HeaderChip chip{}; bool asked=false; };
class GameMenu {
public:
    MenuNavigation navigation;
    // The X/Y/View hints for the screen being drawn, in the hint bar.
    std::vector<LegendHint> shortcutHints;
    // The screen the hint bar's bell and status open (a Shortcut to it); empty for none.
    std::string statusLeads;
    // A text box on this screen holds the keyboard whether or not ImGui has
    // activated it this frame, so letters, Space, Backspace and Delete are
    // text and never menu keys.
    bool typesText = false;
    // What Back does on this screen when it is not the usual return; empty
    // for Back.
    std::string backHint;
    // The display name of the navigation's root screen, used by its children's
    // Back button; empty uses MenuScreenLabel. An embedded menu names itself
    // ("Fighter select"), not the shell's "Home".
    std::string rootName;
    // Where Back from the root screen goes ("Room", "SF4"). The root's header
    // button reads "< Back / exitName", or backHint when there is no exitName;
    // Home shows its header button only with one.
    std::string exitName;
    // Back does nothing on this screen (Home inside a room), so the legend
    // does not offer it.
    bool backInert = false;
    // The menu art and its shade behind a full-window menu; left out where
    // what is under the window shows through it.
    bool backdrop = true;
    // Small print in the hint bar's right end while there is no status: Home's
    // (and the launcher window's) version and channel, in Muted. Empty for none.
    std::string footerNote;
    // The tabs over this screen, each a screen id and its label, and
    // the one shown. Pressing one, or LB/RB (Page Up/Down) to a neighbour, returns a
    // Shortcut whose id names it; the owner switches. Empty for none.
    std::vector<std::pair<std::string,std::string>> tabs;
    // A picture before each tab's label, by the tabs' order (v2::Tabs); empty for none.
    std::vector<SelectionImage> tabPictures;
    // The words over the title (where the screen sits, as "ONLINE PLAY · HOST") and the
    // chips at the header's right end. Empty for none.
    std::string eyebrow;
    std::vector<v2::HeaderChip> headerChips;
    // What a body's page says beside its rows (a notice's text), in reading
    // order: the accessibility button reads it before the focused row's
    // description. Empty for a screen whose rows say all of it.
    std::vector<std::string> pageWords;
    // Home's links: an icon each for the row of the entries with this id,
    // drawn at the right end of the brand's band (DrawHeaderLinks), over the
    // player's card, and placed there. They are part of Home's aside
    // (MenuNavigation::SetAside). The screen puts a link's row among the
    // entries only where the card is shown (v2::SideBySide), so a row that
    // is not drawn is not there, and the pad reaches exactly what the mouse
    // can. Empty on every other screen.
    struct HeaderLink { std::string id; v2::IconDraw icon; };
    std::vector<HeaderLink> headerLinks;
    // The cards' width (unscaled) beside the detail pane, each card with the
    // first line of its detail and its value as a chip (Online play, Join); 0 for the usual split.
    float listWidth=0;
    // The detail pane's width (unscaled) beside the cards (Public rooms); 0 for the usual split.
    float paneWidth=0;
    // The detail pane on the cards' left, on the screen's own ground (launch recovery).
    bool paneLeft=false;
    // Cards show their label and value only, and the focused row's detail
    // stands on one line over the hint bar (the music player). Speech and the
    // value panel still have the whole detail.
    bool oneLine=false;
    // Where a body shows the focused row's open choices. The body sets it each frame.
    // card, column: a value panel on `card` inside `column`, as on the cards; with no card
    // named the panel opens at the focused row's own box. inPlace: the body draws the
    // choices itself (your own table card's strip), so the menu draws no panel of them.
    struct BodyChoices {
        // How many choices stand on a line (what Up and Down step by), and whether the pointer is on one.
        struct InPlace { std::size_t across = 1; bool hovered = false; };
        v2::Box card, column;
        std::optional<InPlace> inPlace;
    } bodyChoices;
    int tab=-1;
    bool listEnabled=true, ownsBack=false, customDetail=false;
    unsigned additionalInput=0;
    // A toast holds focus (the shell's toasts): the list gets no input, and
    // the buttons newly pressed through the list's gate (MenuNavigation::Take)
    // are left in toastPressed for the toast to answer; a right click is Back.
    bool toastFocused=false;
    unsigned toastPressed=0;
    // A card over the list while the screen waits for something outside the
    // menu (a button capture): measure gives the height its content needs at a
    // content width, draw fills it. It sits centred on the list, or centred in
    // the larger band beside the focused row when it would cover that row, so
    // the row stays readable. Presentation only; empty draws none.
    struct ListCard { std::function<float(float)> measure; std::function<void()> draw; };
    ListCard listCard;
    // A body's content height, when its screen lays it out before drawing it and
    // has made the window tall enough for all of it (the post-match prompt): the
    // body's window takes it as its content size and shows no scroll bar, so it
    // is right on its first frame and on the frame the content changes, not one
    // frame later by what was drawn there before. 0: the body measures as it draws.
    // The screen sets it each frame it wants it and clears it after Draw.
    float bodyContent = 0;
    // What Draw keeps around a body in a window `windowWidth` wide, with or
    // without an eyebrow (no tabs, not Home, not a flyout): its top pad, the
    // header (v2::MeasureHeader) and the item spacing ImGui leaves after its
    // group, and the hint bar with its gap (v2::HintBarHeight, v2::HintBarGap).
    // A screen that sizes its window to its body adds this to the body.
    static float ChromeHeight(float windowWidth, bool eyebrow);
    using Detail = std::function<void(const std::string&)>;
    // Return false for ordinary actions embedded in an artwork grid, so their
    // labels still render (for example, Retry saving after a portrait failure).
    using Card = std::function<bool(const MenuEntry&, ImVec2, ImVec2)>;
    // The body renders in place of the list, so it is handed the same visual
    // feedback the list uses. Presentation only: dispatch still gates on the
    // live entry, never on the smoothed verdict.
    using Body = std::function<void(const std::vector<MenuEntry>&,MenuNavigation&,MenuAction&,float,const MenuVisualFeedback&)>;
    // Room status updates reserve a fixed area so asynchronous feedback cannot
    // move the controls under a mouse click or controller highlight.
    // statusTone is the status line's severity. The shell's only feedback
    // channel is this string, so a failure must not read like ordinary text.
    MenuAction Draw(const char* title,const std::vector<MenuEntry>& entries,
                    const char* status = "",const Detail& detail = {},int columns=1,const Card& card = {},const Body& body = {},bool flyout=false,float cardHeight=100,
                    Tone statusTone=Tone::Neutral,bool home=false);
    // A modal notice: owns menu input until a button, Back or the header's Close
    // ends it. A notice has one or more buttons, each with its own result;
    // Left and Right choose between them, the first is highlighted when it
    // opens, and Select takes the highlighted one. Back always declines
    // (NoticeResult::Dismissed). The result waits for TakeNoticeResult, which
    // the notice's owner reads after the menu has drawn, so a notice can never
    // claim another's outcome: opening one drops a result nobody took.
    // An empty heading reads "Notice"; only ShowError gives the error heading
    // and colour.
    void ShowNotice(NoticeDialog notice);
    // The usual notice: one button, OK unless okLabel names it.
    void ShowNotice(std::string text,std::string heading={},std::string okLabel={});
    // Something failed: the notice says so in its heading.
    void ShowError(std::string text) { ShowNotice(std::move(text)); noticeError_=true; }
    bool NoticeError() const { return !notice_.empty()&&noticeError_; }
    // Closes the notice without an answer.
    void CloseNotice() { notice_.clear(); noticeSelected_=0; noticeResult_=NoticeResult::None; navigation.Rearm(); }
    bool NoticeOpen() const { return !notice_.empty(); }
    // Which notice is, or was last, on show: it counts each one shown, so an owner can tell its own notice's
    // result from that of one that took its place.
    unsigned NoticeSerial() const { return noticeSerial_; }
    // How the last notice closed, once; None while it is open or nobody closed one.
    NoticeResult TakeNoticeResult() { const auto result=noticeResult_; noticeResult_=NoticeResult::None; return result; }
    // The menu buttons held this frame (a notice that owns the input holds none), for a body
    // that scrolls with them.
    unsigned Held() const { return held_; }
    // One value row on a board, `width` wide from `at`, for a body to draw:
    // laid out once (LayOutBoardRow) for PressEntry and
    // DrawMenuRow, on its ground with the focus marks; the focused row's
    // choices open in style.column (bodyChoices).
    BoardRowHit DrawBoardRow(const std::vector<MenuEntry>& rows,const MenuEntry& e,ImVec2 at,float width,MenuAction& action,const BoardRowStyle& style);
private:
    // One frame of Draw: what its caller handed it and what the frame's input
    // decided (ReadFrame), for the parts that draw the screen and Finish.
    struct Frame {
        const char* title; const std::vector<MenuEntry>& entries; const char* status; const Detail& detail;
        int columns; const Card& card; const Body& body; bool flyout; float cardHeight; Tone statusTone; bool home;
        MenuAction action{};
        // The list and its pane stand side by side (v2::SideBySide), worked out once in Draw: Home's card and
        // the links over it, or the focused row's detail, are drawn in the pane.
        bool split = false;
        // The menu buttons held (none while a notice owns them).
        unsigned held = 0;
        // As the frame began: an editor or question open, a choice open, a
        // notice open; the editor's text accepted by its keyboard gesture.
        bool modalAtStart = false, choosingAtStart = false, noticeOpen = false, acceptEditText = false;
        // Back asked for by the header, the hint bar or the right button; Finish answers it.
        bool backRequested = false;
        // A value panel or popout is open over the screen, so no choice popup.
        bool valuePanel = false;
        // A choice here opens as a popup (DrawChoiceModal): no body draws it
        // in place and no value panel or popout holds it.
        bool ChoicePopup() const { return !body && !valuePanel; }
    };
    // The frame's input (GameMenu.cxx): the pad and keys, a notice's or a
    // toast's answer, the navigation's action and what speech says.
    void ReadFrame(Frame& f);
    // Parts of Draw (GameMenuDraw.cxx), each in its box cut from the window.
    // The title or Home's brand, and the tabs; `content` loses what they take.
    void DrawHeader(Frame& f, v2::Box& content, bool narrow);
    // Home's links, right-aligned in `band` and centred on its height.
    void DrawHeaderLinks(Frame& f, v2::Box band);
    // A screen's own body in place of the cards, the footer of the shell's
    // own rows (MenuEntry::footer) under it, and its value panel.
    void DrawBody(Frame& f, v2::Box content);
    // The cards and, beside them, the focused card's detail or Home's player
    // card and news; then the value panel and the list card over them.
    void DrawCards(Frame& f, v2::Box content);
    // The cards in `list`; returns the focused card's box.
    v2::Box DrawCardList(Frame& f, v2::Box list, bool split);
    void DrawHomePane(Frame& f, v2::Box pane);
    void DrawDetailPane(Frame& f, v2::Box pane);
    // With oneLine: the focused row's detail, on one line in `line`.
    void DrawDetailLine(Frame& f, v2::Box line);
    // The focused row's choices, while they are open: a panel on its card
    // inside `column`, or a popout. False while none is open.
    bool DrawValuePanel(Frame& f, v2::Box card, v2::Box column);
    // Open choices close on a click off them, a frame late, wherever they are drawn.
    // BeginChoices takes last frame's click and says whether they stay open, and
    // whether this is the frame they opened on; EndChoices notes this frame's click
    // (the click that opened them is not one).
    struct ChoicesFrame { bool open, opening; };
    ChoicesFrame BeginChoices();
    void EndChoices(ChoicesFrame choices, bool hovered);
    // The frame's part for choices a body draws itself: no panel, the same closing.
    bool HoldChoicesInPlace(const BodyChoices::InPlace& in);
    // The hint bar on the window's bottom edge: what the buttons do now, each
    // also a button, and the status.
    void DrawHintBar(Frame& f, v2::Box bar);
    // The dialogs over the screen, then the frame's bookkeeping and its answer.
    MenuAction Finish(Frame& f);
    // The Shortcut to the tab `step` (-1, 1) away from the current one (StepTab).
    MenuAction TabAction(int step) const { return {MenuAction::Shortcut, tabs[StepTab(tab, step, static_cast<int>(tabs.size()))].first}; }
    // Parts of Draw. The dialogs and their helpers (ConfirmationButtons,
    // AnswerConfirmation) live in MenuDialogs.cxx.
    // An open dialog owns the legend and the header: Select names its
    // highlighted button and Back what dismissing it does. False when none is open.
    bool DialogLegend(const std::vector<MenuEntry>& entries,std::string& select,std::string& back) const;
    std::vector<DialogButton> ConfirmationButtons(const std::vector<MenuEntry>& entries) const;
    void AnswerConfirmation(const std::vector<MenuEntry>& entries,int clicked,int selected,MenuAction& action);
    // listCard over the list (listMin to listMax), clear of the focused row (rowMin to rowMax) where it can be.
    void DrawListCard(ImVec2 listMin,ImVec2 listMax,ImVec2 rowMin,ImVec2 rowMax,float unit);
    void DrawConfirmationModal(const std::vector<MenuEntry>& entries,MenuAction& action);
    // A reader in place of the list; held Up/Down scroll it.
    void DrawReader(const std::vector<MenuEntry>& entries,const Detail& detail,float height,unsigned held);
    void DrawChoiceModal(const std::vector<MenuEntry>& entries,MenuAction& action);
    void DrawNoticeModal(bool noticeOpen);
    // The editor's keys. With the on-screen keyboard (the pad used last)
    // the pad types: directions move over the keys, Select presses one, X
    // deletes, Y spaces, LB switches capitals and Start is Done; B still cancels.
    void ReadEditInput(const std::vector<MenuEntry>& entries,MenuInput& input);
    bool OnScreenKeyboard(const MenuEntry* editing) const;
    // Presses `key` (a character, or shift, delete, space, done, recent-N); true for Done.
    bool PressKey(const MenuEntry& entry,const std::string& key);
    // The key the on-screen keyboard is on, as speech says it; empty while it is not shown.
    std::string SpokenKey(const std::vector<MenuEntry>& entries) const;
    // The keyboard in `room` pixels of height: its keys shrink to fit.
    void DrawKeyboard(const MenuEntry& entry,const std::vector<MenuEntry>& entries,MenuAction& action,float room);
    void DrawEditModal(const std::vector<MenuEntry>& entries,bool acceptEditText,MenuAction& action);
    // Says what changed on this frame (MenuNarrator), with speech on. button
    // is an open dialog's highlighted button; primary is what Select does.
    void Narrate(const char* title,const std::vector<MenuEntry>& entries,const MenuEntry* focus,const std::string& button,const char* primary,bool adjustable,double now,bool describe);
    // Closes the notice with the result of the button, or Back, that did it.
    void DismissNotice(NoticeResult result) { notice_.clear(); noticeSelected_=0; noticeResult_=result; }
    // Where an open popout sits (Values), set on the frame it opens; whether
    // choices are open (a popout, a value panel or a body's own), and close on this frame's outside click.
    ImVec2 popoutAt_{};bool valuesOpen_=false,valuesClose_=false;
    // How many choices across the open choices show (DrawValuePanel, HoldChoicesInPlace), 0 while none is open.
    std::size_t valuesAcross_=0;
std::string lastScreen_,lastFocus_,lastEdit_,notice_,noticeHeading_,noticeEyebrow_;
v2::HeaderChip noticeChip_{};
    std::vector<NoticeButton> noticeButtons_;
    bool noticeAsked_=false;
    int noticeSelected_=0;
    NoticeResult noticeResult_=NoticeResult::None;
    unsigned noticeSerial_=0;
    bool noticeError_=false;
    PressGate noticeGate_;
    int lastFrame_ = -2;
    unsigned held_ = 0, describeHeld_ = 0;
    std::size_t lastChoice_ = ~std::size_t(0);
    // The on-screen keyboard: its key (row -1 the Recent names), capitals, the
    // gate its presses come through, whether it changed the draft this frame, and the
    // texts accepted this session by entry (ponytail: not saved across launches).
    int keyRow_=1,keyColumn_=0;bool capitals_=false,keyTyped_=false;PressGate keyGate_;
    // The directions' repeat for the notice and the on-screen keyboard, which
    // read them in the list's place (never both at once); the list's own is
    // the navigation's.
    DirectionRepeat dialogRepeat_;
    // The button a hint pressed on this frame, which the next frame's input
    // carries (DrawHintBar, ReadFrame).
    unsigned hintPress_=0;
    std::map<std::string,std::vector<std::string>> recentText_;
    UiClock clock_;
    MenuVisualFeedback feedback_;
    MenuNarrator narrator_;
};
} }
