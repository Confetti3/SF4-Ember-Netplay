#pragma once
#include "PadKind.hxx"
#include "StallPresses.hxx"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
namespace sf4e { namespace input {
// Where the game is for Ember's menu.
// ReplayExport: a replay is being exported in the game's battle log. Ember's
// menu can be opened there with F10 to follow or cancel it, and the pad then
// drives it; Start stays the game's, whose pause it opens, so it does not
// open Ember's menu there.
// PracticeMatch: a Practice room's game (room::Snapshot::practice) that
// this PC fights in. Such a game ends only when its round time runs out, so
// Start or F10 opens Ember's menu over the fight, where a fighter ends it
// (End practice). The game has no pause under rollback for Start to open.
// WatchedMatch: a room game this PC only watches, under rollback. Start or
// F10 opens Ember's menu over it, where the spectator leaves the game (Stop
// watching); the game keeps running underneath, as it does for the fighters.
// MatchResult: the WIN (or DRAW) screen of a room game this PC fought, at a table with
// Instant rematch on (room::Rules::instantRematch). Ember's post-match prompt
// opens over it by itself; Start does not open the menu there.
enum class MenuContext { Unavailable, MainMenu, OfflineTraining, ReplayExport, PracticeMatch, WatchedMatch, MatchResult };
// A room game Ember's menu is shown over: the one place a fight does not keep it away.
inline bool MenuOverFight(MenuContext context) {
    return context == MenuContext::PracticeMatch || context == MenuContext::WatchedMatch || context == MenuContext::MatchResult;
}
// The pad drives Ember's menus at the main menu, the training controls in
// offline Training (opened there by Back and Start, TrainingPad.hxx), and the
// menu opened over an export or a fight. Start opens Ember at the main menu
// and over a fight.
inline bool ControllerMenuAvailable(MenuContext context) { return context != MenuContext::Unavailable; }
inline bool ControllerOpensMenu(MenuContext context) {
    return context == MenuContext::MainMenu || context == MenuContext::PracticeMatch || context == MenuContext::WatchedMatch;
}
// Where Start closes Ember's menu again, back to the full game: over a fight,
// as F10 does. At the main menu Ember is the menu, so Start keeps it.
inline bool ControllerClosesMenu(MenuContext context) {
    return context == MenuContext::PracticeMatch || context == MenuContext::WatchedMatch;
}
// The drawing thread's answer to Start's request (StartPress), the one place
// that decides it: a hidden menu opens; a shown one closes over a fight
// (ControllerClosesMenu) unless a text field is being edited, where Start
// belongs to the editor (the on-screen keyboard's Done), and otherwise stays.
enum class StartAnswer { None, Open, Close };
inline StartAnswer AnswerStart(bool visible, MenuContext context, bool textEntry) {
    if (!visible) return StartAnswer::Open;
    return ControllerClosesMenu(context) && !textEntry ? StartAnswer::Close : StartAnswer::None;
}
// Where Ember's menu can be shown: offline Training has its own controls.
inline bool MenuShownIn(MenuContext context) {
    return context == MenuContext::MainMenu || context == MenuContext::ReplayExport || MenuOverFight(context);
}
// A room game being prepared or played keeps Ember's menu away, except one
// where the menu is shown over the fight itself.
inline bool FightKeepsMenuAway(bool fighting, MenuContext context) {
    return fighting && !MenuOverFight(context);
}
// Native Pad::System publishes five adjacent uint32 input caches per player.
// Keep assignment metadata and provider input untouched for overlay polling.
inline unsigned NativeMenuHeld(const void* system) {
    const auto* bytes=static_cast<const unsigned char*>(system);unsigned held=0;
    for(unsigned side=0;side<2;++side){unsigned value;std::memcpy(&value,bytes+0x18+side*0x50,4);held|=value;}
    return held;
}
constexpr unsigned NativeStart = 0x200;
// Start as the game's five caches of each side hold it (+0x18 held, +0x1c
// rising, +0x20 falling, +0x24 repeat from the menu table, +0x28 from the
// fight table): 0x1000 in both tables, the bit whose rising edge opens the
// native pause (StartFight.hxx). NativeStart is the pad's physical bit, which
// the caches never hold.
constexpr unsigned NativeCacheStart = 0x1000;
// The cache bits kept from the game for the physical buttons a gesture owns:
// Training's Start (TrainingPad.hxx: TrainingPadEvents::owned).
inline unsigned GestureWithheld(std::uint32_t owned) { return (owned & PhysicalStart) ? NativeCacheStart : 0u; }
// Training's Start held to the game's pause (TrainingPadEvents::startHold):
// the press the gesture kept from the game reaches it now, as a rising Start
// on `side`, whatever the game's own edge saw while it was kept.
inline void PressNativeStart(void* system, unsigned side) {
    if (side > 1) return;
    auto* address=static_cast<unsigned char*>(system)+0x18+side*0x50+sizeof(std::uint32_t);
    std::uint32_t value;std::memcpy(&value,address,sizeof(value));value|=NativeCacheStart;
    std::memcpy(address,&value,sizeof(value));
}
// Start on the pad the game polls (sf4e__Pad), where it may open Ember now
// (connected, owning the menu, nothing being captured, ControllerOpensMenu):
// the one detector of Start's press. A press counts once, after every button
// was up, whatever the menu shows, so a Start still held after it closed the
// menu never counts again. Each counted press asks for the menu, and the
// drawing thread decides what it does (AnswerStart).
struct StartPress {
    bool armed = false;
    bool Update(bool allowed, unsigned physical) {
        if (!allowed) { armed = false; return false; }
        if (!physical) { armed = true; return false; }
        if (!armed || !(physical & NativeStart)) return false;
        armed = false;
        return true;
    }
};
// Clears the `withheld` buttons from both players' caches, every one by default.
inline void WithholdNativeInputs(void* system, unsigned withheld = ~0u) {
    auto* bytes=static_cast<unsigned char*>(system);
    for(unsigned side=0;side<2;++side)for(unsigned cache=0;cache<5;++cache) {
        auto* address=bytes+0x18+side*0x50+cache*sizeof(std::uint32_t);
        std::uint32_t value;std::memcpy(&value,address,sizeof(value));value&=~withheld;
        std::memcpy(address,&value,sizeof(value));
    }
}
// Who holds the pads from the game this update: Ember's menu (the overlay,
// the training controls, a fight's message box), or nobody but the window
// being behind another while the pads are polled for Ember's menu alone
// (BackgroundPlay::HidesFromGame: where Start may open the menu, so in a
// fight only a Practice match's). The menu wins when both do.
enum class PadHolder { None, Menu, WindowBehind };
inline PadHolder PadHolderOf(bool menu,bool windowBehind) {
    if(menu) return PadHolder::Menu;
    if(windowBehind) return PadHolder::WindowBehind;
    return PadHolder::None;
}
// What the captures keep from the game this update: every button while one
// holds the pads, else the buttons still held from the last ones to end.
struct MenuGate {
    PadHolder holder=PadHolder::None;
    // Kept from the game, all of them outside a fight.
    unsigned kept=0;
    // Those of `kept` that a capture Ember's menu held left; the rest a capture
    // by the window alone left, which a fight keeps none of (GatePad).
    unsigned keptForMenu=0;
    bool Capturing() const { return holder!=PadHolder::None; }
};
// Once a capture ends, the buttons held on the first update after it are kept
// (the press that closed the menu among them), each until it is let go. A
// button pressed after that reaches the game at once, even while a kept one is
// still down. A capture by the window alone leaves what the menu's kept as the
// menu's. In a fight a kept direction is the fighter's, and so is everything
// only the window kept (GatePad).
class MenuInputCapture {
public:
    MenuGate Update(PadHolder holder,unsigned held) {
        MenuGate gate;
        if(holder!=PadHolder::None) {
            menuHeld_=(capturing_&&menuHeld_)||holder==PadHolder::Menu;
            capturing_=true;gate.holder=holder;return gate;
        }
        if(capturing_) {
            capturing_=false;kept_=held;
            if(menuHeld_)keptForMenu_=held;
        }
        kept_&=held;keptForMenu_&=held;
        gate.kept=kept_;gate.keptForMenu=keptForMenu_;
        return gate;
    }
private:
    bool capturing_=false;
    // Ember's menu held the capture under way at least once.
    bool menuHeld_=false;
    unsigned kept_=0,keptForMenu_=0;
};
// Which of the netplay log's counts (sf4e::Pad::WithheldUpdates) a pad update
// in a fight this PC plays adds to: one at most, the window behind first.
// Menu: Ember held every button, for its menu or a fight's message box (FightCompose.hxx).
enum class WithheldReason { None, Focus, Menu, Kept };
// What one pad update gives the game, and so a fight's GGPO input.
struct PadGate {
    // The buttons cleared from every cache (WithholdNativeInputs).
    unsigned withheld=0;
    // Ember holds every button: Training reads no pad, and the native menu stays parked.
    bool blocked=false;
    WithheldReason counted=WithheldReason::None;
};
// The menu's gate, plus the native buttons `gestureOwns` that a gesture holds
// back from the game whether or not it did anything: Training's Start
// (TrainingPad.hxx), never a fight's. `clearedBehind`: the game's own gate
// emptied the update because the window is behind (BackgroundPlay), which the
// log counts as Focus, as it does a capture by the window alone;
// `fighting`: a GGPO session this PC fights in, the only updates the log counts.
// There the menu keeps no direction, whenever its capture ended: a player who
// holds back or down-back from the load into the round blocks and charges from
// its first frame, and one who closes Ember's menu over a fight holding a
// direction has the fighter walk at once. Kept buttons still wait for their
// release, so the press that closed the menu never becomes an attack. A
// capture the window behind made alone keeps nothing there, as the game itself
// keeps nothing once its window is back in front: a blocker holding down-back
// through a moment behind another window still blocks.
inline PadGate GatePad(const MenuGate& menu,unsigned gestureOwns,bool clearedBehind,bool fighting) {
    PadGate gate;
    unsigned kept=menu.kept;
    if(fighting)kept=menu.keptForMenu&~StallPresses::DirectionBits;
    gate.blocked=menu.Capturing();
    gate.withheld=(gate.blocked?~0u:kept)|gestureOwns;
    if(!fighting)gate.counted=WithheldReason::None;
    else if(clearedBehind||menu.holder==PadHolder::WindowBehind)gate.counted=WithheldReason::Focus;
    else if(gate.blocked)gate.counted=WithheldReason::Menu;
    else if(kept)gate.counted=WithheldReason::Kept;
    return gate;
}
// The runs of a fight's pad updates that the netplay log's withheld= counts
// give only as a number, as log lines (sf4e__Pad): the window behind another
// (Focus), when it starts and when it ends; buttons held from Ember's menu
// (Kept), once it ends, with the buttons and why it ended. Menu runs are
// Ember's menu or message box over the fight, which the overlay logs as shown
// and hidden.
class WithheldRuns {
public:
    // One pad update's gate, with GatePad's `fighting`: the lines it ends and starts, in order.
    std::vector<std::string> Update(const PadGate& gate,bool fighting) {
        const WithheldReason reason=gate.counted==WithheldReason::Focus||gate.counted==WithheldReason::Kept?gate.counted:WithheldReason::None;
        std::vector<std::string> lines;
        if(reason==reason_){if(reason!=WithheldReason::None)++updates_;return lines;}
        char line[160];
        if(reason_==WithheldReason::Focus) {
            std::snprintf(line,sizeof line,"Input: the game window was behind another for %u frame%s of the fight, until %s",
                updates_,updates_==1?"":"s",fighting?"it came to the front":"the fight ended");
            lines.emplace_back(line);
        }
        else if(reason_==WithheldReason::Kept) {
            std::snprintf(line,sizeof line,"Input: buttons 0x%x held from Ember's menu were kept from the fight for %u frame%s, until %s",
                bits_,updates_,updates_==1?"":"s",KeptEnd(reason,gate,fighting));
            lines.emplace_back(line);
        }
        reason_=reason;
        updates_=reason==WithheldReason::None?0u:1u;
        bits_=reason==WithheldReason::Kept?gate.withheld:0u;
        if(reason==WithheldReason::Focus) lines.emplace_back("Input: the game window went behind another in a fight, so the pad is unread");
        return lines;
    }
private:
    static const char* KeptEnd(WithheldReason next,const PadGate& gate,bool fighting) {
        if(!fighting) return "the fight ended";
        if(next==WithheldReason::Focus) return "the window went behind another";
        if(gate.counted==WithheldReason::Menu) return "Ember's menu took the pads again";
        return "they were let go";
    }
    WithheldReason reason_=WithheldReason::None;
    // Pad updates the run took so far, one a frame.
    unsigned updates_=0;
    // The buttons a Kept run held back as it began.
    unsigned bits_=0;
};
} }
