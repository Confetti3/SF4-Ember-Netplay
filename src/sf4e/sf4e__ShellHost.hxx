#pragma once
// Ember's shell over the runtime: each frame the published runtime snapshot
// becomes the shell's view, and what the player does in it becomes runtime
// commands. The host that draws the overlay (SF4's sf4e__Overlay.cxx) owns
// the graphics device and the frame; this owns the shell and everything
// between it and the runtime that is not the game's.
//
// The player's pick and the selection screen are still the game's (ShellGame):
// they are SF4's native pick type until the catalog reaches the shell
// (EMBER_LIBRARY.md, step 5).

#include "../ui/ApplicationShell.hxx"
#include "../ui/ControllerNavigation.hxx"
#include "../ui/MenuSummons.hxx"
#include <functional>
#include "sf4e__NetplayFacade.hxx"

namespace ember {

// What only the game knows of the shell's frame.
class ShellGame {
public:
    using RuntimeSnapshot = sf4e::NetplayFacade::RuntimeSnapshot;
    // The game's part of the view, filled after the runtime's: the player's
    // pick and what the shell says of it, whether that pick can be readied,
    // the display advice and the build.
    // view.canReady arrives holding the runtime's answer: the game ANDs its
    // own into it (canReady = canReady && ...) and never sets it.
    virtual void FillView(const RuntimeSnapshot& snapshot, sf4e::ui::ShellView& view) = 0;
    // The watched game's picture (ShellView::watchedPicture), asked while a
    // game is watched and its picture is wanted (ui::WatchedPictureToTake),
    // before Ember draws anything in the frame: the game's own frame at
    // `width` x `height`, opaque. The empty id when the game cannot take it;
    // the menu then shows the game through itself, dimmed (ShellView::SeeThrough).
    virtual ImTextureID WatchedPicture(unsigned /*width*/, unsigned /*height*/) { return {}; }
    // The table page's Ultra and Appearance rows step the pick; nothing is
    // sent. False when the pick cannot change now.
    virtual bool StepSelection(const sf4e::ui::SelectionStep& step, const RuntimeSnapshot& snapshot) = 0;
    // Training select's Start, at the idle main menu: the game enters
    // Training with the player's pick and the dummy.
    virtual void StartTraining(const RuntimeSnapshot& snapshot) = 0;
    // The pick a Ready carries: fighter, stage and the stages Random may land on.
    virtual void AddPick(sf4e::commands::Ready& ready) = 0;
    // The selection screen the shell shows inside its own page: the dummy's
    // on Training select, else the player's.
    virtual void DrawSelection(bool dummy, const RuntimeSnapshot& snapshot) = 0;
    // Training select's Hitboxes row (Capabilities::hitboxes): shows the
    // fighters' boxes over the game's Training, or not, and keeps the choice;
    // the view's hitboxesShown is the game's to fill (FillView). False when
    // it was not kept. A game without the viewer is never asked.
    virtual bool ShowHitboxes(bool) { return false; }
    // Settings' Background artwork row (ShellView::offersMenuArtwork, which the
    // game fills with menuArtworkShown in FillView): shows the game's artwork
    // behind the menu, or not, and keeps the choice. False when it was not
    // kept. A game that does not offer the row is never asked.
    virtual bool ShowMenuArtwork(bool) { return false; }
    // Settings' Screen mode row (ShellView::offersScreenMode, which the game
    // fills with screenMode in FillView): keeps the choice, 0 Game's setting,
    // 1 Window, 2 Borderless, for the game's next start. False when it was
    // not kept. A game that does not offer the row is never asked.
    virtual bool SetScreenMode(int) { return false; }
    // Settings' Music settings (SettingsFeatures::music): the game opens its
    // music player's settings over itself. False when it did not; a game
    // without a music player is never asked.
    virtual bool ShowMusicSettings() { return false; }
protected:
    ~ShellGame() = default;
};

class ShellHost {
public:
    sf4e::ui::ApplicationShell& Shell() { return shell_; }

    // The shown shell, one frame. `developer` draws the developer page (empty
    // in a player's build); fight chat is drawn over the fight at `seat`.
    // Returns why the menu closes after this frame, or null while it stays open.
    const char* Draw(const ShellGame::RuntimeSnapshot& snapshot, const sf4e::NetplayStatus& status,
        const sf4e::ui::ControllerNavigation& navigation, ShellGame& game,
        const sf4e::ui::ApplicationShell::DrawSelection& developer, const sf4e::ui::FightChatSeat& seat);
    // Hidden, the shell still takes identity answers, ends a cancelled Discord
    // sign-in on its service, keeps the room chat, follows the room, saves a
    // room's open settings, sends the quick lines asked for since the last
    // frame (`quickLines`, FightChatInput::TakeQuickLines) and draws fight
    // chat over the fight at `seat`.
    void Background(const ShellGame::RuntimeSnapshot& snapshot, ShellGame& game, unsigned quickLines, const sf4e::ui::FightChatSeat& seat);
    // The events the game opens Ember's menu for by itself, once each
    // (ui::MenuSummons): calls open(name) for each new one. `menuAvailable`:
    // the menu could open now. Away from the main menu an event waits until
    // the player is back; the shell turns the menu to the screen each is about.
    void Summon(const ShellGame::RuntimeSnapshot& snapshot, bool menuAvailable, const std::function<void(const char*)>& open);

private:
    // Hands a menu command to the runtime, a Ready with the game's pick.
    static bool Submit(sf4e::RuntimeRequest request, ShellGame& game);
    // What the shell reads on every frame, hidden or shown
    // (ApplicationShell::Background): the session, the room, the identity, a
    // watched or finished game, and the player's preferences with their save's
    // state, which fight chat and the quick lines read over a fight. No `can...`
    // gate is here: what those open is the shown menu's to do. The room is lent
    // (copied once per change, not per match frame; the caller gives it back) and
    // only its few notices (at most RoomNoticesKept) are copied. Idle times and
    // start holds were stamped when the snapshot was sent; the shell counts them
    // on from the stamp where it reads them, so the room is never patched.
    void FillBackground(sf4e::ui::ShellView& view, const ShellGame::RuntimeSnapshot& snapshot);
    sf4e::ui::ApplicationShell shell_;
    // The room the drawn shell shows, kept across frames (Draw).
    sf4e::ui::RoomCarry roomCarry_;
    sf4e::ui::MenuSummons summons_;
};

} // namespace ember
