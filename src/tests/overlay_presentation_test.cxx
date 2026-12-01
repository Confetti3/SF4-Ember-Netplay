#include "../ui/OverlayPresentation.hxx"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include "test_support.hxx"
// A reader of the hold, on the game thread, while the drawing thread answers
// opens: from the moment an open is asked until the menu is hidden again, the
// pads are held at every read, through the handoff from "asked" to "shown".
static void CheckHandoff() {
    using sf4e::ui::MenuPads;
    MenuPads pads; pads.Place(sf4e::input::MenuContext::MainMenu, false);
    std::atomic<bool> running{true}, hide{false};
    std::thread drawer([&] {
        bool shown = false;
        while (running.load()) {
            const auto taken = pads.Take();
            if (taken.kind != MenuPads::Kind::None) shown = true;
            else if (hide.load()) shown = false;
            pads.Publish(shown, taken);
        }
    });
    bool held = true;
    for (int round = 0; round < 20000 && held; ++round) {
        hide = false;
        pads.Request(MenuPads::Kind::Controls);
        for (int read = 0; read < 50 && held; ++read) held = pads.Holds();
        hide = true;
        while (pads.Holds()) std::this_thread::yield();
    }
    running = false; drawer.join();
    CHECK(held);
}
int main() {
    using sf4e::netplay::MatchState;
    using sf4e::input::MenuContext;
    using sf4e::ui::OverlayPresentation;
    for (unsigned flags = 0; flags < 16; ++flags) {
        CHECK(sf4e::NativePauseMenuOpen(flags, -1) == false);
        CHECK(sf4e::NativePauseMenuOpen(flags, 0) == ((flags & 1) != 0));
        CHECK(sf4e::NativePauseMenuOpen(flags, 1) == ((flags & 1) != 0));
    }
    // Training load-state hold, replay Back freeze, and native online wait
    // must leave the passive overlays visible without a pause-menu player.
    CHECK(!sf4e::NativePauseMenuOpen(1, -1));
    CHECK(!sf4e::NativePauseMenuOpen(8, -1));
    CHECK(!sf4e::NativePauseMenuOpen(4, -1));
    for (int shell = 0; shell < 2; ++shell)
        for (int controls = 0; controls < 2; ++controls)
            for (int paused = 0; paused < 2; ++paused)
                CHECK(sf4e::ui::PassiveOverlayShown(shell != 0, controls != 0, paused != 0) == (!shell && !controls && !paused));
    sf4e::SetNativePauseForTest(true); CHECK(sf4e::battlePause.Paused());
    sf4e::battlePause.CloseBattle(); CHECK(!sf4e::battlePause.Paused());
    sf4e::SetNativePauseForTest(true);
    sf4e::battlePause.StartBattle(); CHECK(!sf4e::battlePause.Paused());
    OverlayPresentation menu;
    menu.Update(MenuContext::Unavailable, MatchState::None, false, true);
    menu.Open(); CHECK(!menu.Visible());
    menu.Update(MenuContext::MainMenu, MatchState::None, false, true); CHECK(menu.Visible());
    menu.Toggle(); CHECK(!menu.Visible()); menu.Open(); CHECK(menu.Visible());
    // Alt-tab keeps the shell on screen, and an unfocused window cannot toggle it.
    menu.Update(MenuContext::MainMenu, MatchState::None, false, false); CHECK(menu.Visible());
    menu.Toggle(); CHECK(menu.Visible());
    // The pad needs no focus: Start opens the shell and the shell closes itself.
    menu.Close(); CHECK(!menu.Visible());
    menu.Update(MenuContext::MainMenu, MatchState::None, false, false); menu.Open(); CHECK(menu.Visible());
    menu.Close(); CHECK(!menu.Visible()); menu.Open(); CHECK(menu.Visible());
    menu.Update(MenuContext::MainMenu, MatchState::None, false, true); CHECK(menu.Visible());
    menu.Update(MenuContext::MainMenu, MatchState::Preparing, false, true);
    menu.Open(); menu.Toggle(); CHECK(!menu.Visible() && !menu.Available());
    menu.Update(MenuContext::Unavailable, MatchState::Playing, false, true); CHECK(!menu.Visible());
    menu.Update(MenuContext::Unavailable, MatchState::PostMatch, false, true); CHECK(!menu.Visible());
    menu.Update(MenuContext::MainMenu, MatchState::PostMatch, false, true); CHECK(menu.Visible() && menu.Reopened());
    // A transient foreground drop after the fight must not hide the shell or
    // reopen it a second time; a sustained absence still hides it.
    for (unsigned i = 0; i + 1 < OverlayPresentation::AwayFrames; ++i) {
        menu.Update(MenuContext::Unavailable, MatchState::PostMatch, false, true); CHECK(menu.Visible() && !menu.Reopened());
    }
    menu.Update(MenuContext::MainMenu, MatchState::PostMatch, false, true); CHECK(menu.Visible() && !menu.Reopened());
    for (unsigned i = 0; i < OverlayPresentation::AwayFrames; ++i) menu.Update(MenuContext::Unavailable, MatchState::PostMatch, false, true);
    CHECK(!menu.Visible() && !menu.Available());
    menu.Update(MenuContext::MainMenu, MatchState::PostMatch, false, true); CHECK(menu.Visible() && !menu.Reopened());
    menu.Close(); menu.Update(MenuContext::MainMenu, MatchState::PostMatch, false, true); CHECK(!menu.Visible() && !menu.Reopened());
    menu.Update(MenuContext::MainMenu, MatchState::None, true, true); CHECK(!menu.Visible());
    menu.Open(); CHECK(menu.Visible());
    for (unsigned i = 0; i < OverlayPresentation::AwayFrames; ++i) menu.Update(MenuContext::Unavailable, MatchState::None, true, true);
    CHECK(!menu.Visible());
    menu.Update(MenuContext::MainMenu, MatchState::None, true, true); CHECK(menu.Visible());
    // A room's Training left for the room (F10, "Back to room"): the menu was
    // closed for Training and comes back once the main menu is in front, saying
    // why, once, and not while the game is still in Training.
    {
        OverlayPresentation back;
        back.Update(MenuContext::MainMenu, MatchState::None, false, true); CHECK(back.Visible());
        back.Close("Training");
        for (unsigned i = 0; i < OverlayPresentation::AwayFrames; ++i) back.Update(MenuContext::OfflineTraining, MatchState::None, false, true);
        CHECK(!back.Available() && !back.Visible());
        back.ReopenWhenBack("back from Training");
        back.Update(MenuContext::OfflineTraining, MatchState::None, false, true); CHECK(!back.Visible() && !back.Reopened());
        back.Update(MenuContext::MainMenu, MatchState::None, false, true);
        CHECK(back.Visible() && back.Reopened() && std::string(back.Why()) == "back from Training");
        back.Update(MenuContext::MainMenu, MatchState::None, false, true); CHECK(back.Visible() && !back.Reopened());
        // Without the return asked for, the main menu after Training keeps the menu closed, as before.
        OverlayPresentation plain;
        plain.Update(MenuContext::MainMenu, MatchState::None, false, true); plain.Close("Training");
        for (unsigned i = 0; i < OverlayPresentation::AwayFrames; ++i) plain.Update(MenuContext::OfflineTraining, MatchState::None, false, true);
        plain.Update(MenuContext::MainMenu, MatchState::None, false, true); CHECK(!plain.Visible() && !plain.Reopened());
    }
    // A grant withdrawn before the fight (a late spectator link) goes straight
    // from Preparing to PostMatch, and the shell must come back all the same.
    OverlayPresentation late;
    late.Update(MenuContext::MainMenu, MatchState::Preparing, false, true); CHECK(!late.Visible() && !late.Available());
    late.Update(MenuContext::MainMenu, MatchState::PostMatch, false, true); CHECK(late.Visible() && late.Reopened());
    // A game cut short (its room closed under it, its connection or the helper
    // lost) goes from Preparing or Playing, or through Failed, straight to
    // None, with no PostMatch. The shell comes back all the same, saying why,
    // once the main menu is in front, and never while the game still runs.
    for (const auto last : {MatchState::Preparing, MatchState::Playing, MatchState::Failed}) {
        OverlayPresentation cut;
        cut.Update(MenuContext::MainMenu, MatchState::None, false, true);
        cut.Update(MenuContext::MainMenu, MatchState::Preparing, false, true);
        for (unsigned i = 0; i < OverlayPresentation::AwayFrames; ++i) cut.Update(MenuContext::Unavailable, last, false, true);
        CHECK(!cut.Available() && !cut.Visible());
        for (unsigned i = 0; i < OverlayPresentation::AwayFrames; ++i) {
            cut.Update(MenuContext::Unavailable, MatchState::None, false, true); CHECK(!cut.Visible() && !cut.Reopened());
        }
        cut.Update(MenuContext::MainMenu, MatchState::None, false, true);
        CHECK(cut.Visible() && cut.Reopened() && std::string(cut.Why()) == "a game was cut short");
        cut.Update(MenuContext::MainMenu, MatchState::None, false, true); CHECK(cut.Visible() && !cut.Reopened());
    }
    {
        // Cut short at the main menu (the start never reached the battle): at once.
        OverlayPresentation early;
        early.Update(MenuContext::MainMenu, MatchState::None, false, true); early.Close();
        early.Update(MenuContext::MainMenu, MatchState::Preparing, false, true); CHECK(!early.Visible());
        early.Update(MenuContext::MainMenu, MatchState::None, false, true);
        CHECK(early.Visible() && early.Reopened() && std::string(early.Why()) == "a game was cut short");
        // A room left after its game's end reopens once, for the end, and not again for the leave.
        OverlayPresentation left;
        left.Update(MenuContext::MainMenu, MatchState::None, false, true);
        left.Update(MenuContext::Unavailable, MatchState::Playing, false, true);
        left.Update(MenuContext::MainMenu, MatchState::PostMatch, false, true);
        CHECK(left.Visible() && left.Reopened() && std::string(left.Why()) == "a match ended");
        left.Close("Back on Ember's Home");
        left.Update(MenuContext::MainMenu, MatchState::None, false, true); CHECK(!left.Visible() && !left.Reopened());
    }
    // A Practice match this PC fights, and a game it only watches, are places
    // for the menu: once the fight runs, Start or F10 opens it there. Any other
    // fight, and that fight's own end (a spectator's leave retires its stream),
    // still hide it at once; the game's end brings the board back as after any game.
    for (const auto context : {MenuContext::PracticeMatch, MenuContext::WatchedMatch}) {
        OverlayPresentation over;
        over.Update(MenuContext::MainMenu, MatchState::None, false, true);
        over.Update(MenuContext::MainMenu, MatchState::Preparing, false, true);
        CHECK(!over.Available() && !over.Visible());
        over.Update(MenuContext::Unavailable, MatchState::Playing, false, true);
        over.Open(); CHECK(!over.Available() && !over.Visible());
        over.Update(context, MatchState::Playing, false, true);
        CHECK(over.Available() && !over.Visible());
        over.Open(); CHECK(over.Visible());
        over.Toggle(); CHECK(!over.Visible());
        over.Toggle(); CHECK(over.Visible());
        over.Update(context, MatchState::Playing, false, false); CHECK(over.Visible());
        over.Update(MenuContext::Unavailable, MatchState::Playing, false, true);
        CHECK(!over.Visible() && !over.Available());
        over.Open(); CHECK(!over.Visible());
        over.Update(MenuContext::MainMenu, MatchState::PostMatch, false, true);
        CHECK(over.Visible() && over.Reopened());
    }
    // The log says why the shell showed or hid.
    {
        OverlayPresentation why;
        why.Update(MenuContext::MainMenu, MatchState::None, false, true);
        CHECK(std::string(why.Why()) == "the main menu is in front");
        why.Toggle(); CHECK(!why.Visible() && std::string(why.Why()) == "F10");
        why.Open("Start"); CHECK(why.Visible() && std::string(why.Why()) == "Start");
        why.Close("Back on Ember's Home"); CHECK(!why.Visible() && std::string(why.Why()) == "Back on Ember's Home");
        why.Open(); CHECK(std::string(why.Why()) == "opened");
        why.Update(MenuContext::MainMenu, MatchState::Preparing, false, true);
        CHECK(!why.Visible() && std::string(why.Why()) == "a game is starting or running");
        why.Update(MenuContext::MainMenu, MatchState::PostMatch, false, true);
        CHECK(why.Visible() && std::string(why.Why()) == "a match ended");
    }
    // Game-thread open requests wait for the drawing thread and coalesce, Play first.
    {
        using Kind = sf4e::ui::MenuPads::Kind;
        sf4e::ui::MenuPads requests;
        CHECK(requests.Take().kind == Kind::None);
        requests.Request(Kind::Controls); requests.Request(Kind::Play);
        CHECK(requests.Take().kind == Kind::Play && requests.Take().kind == Kind::None);
        requests.Request(Kind::Play); requests.Request(Kind::Controls);
        CHECK(requests.Take().kind == Kind::Play);
        requests.Request(Kind::Controls);
        CHECK(requests.Take().kind == Kind::Controls);
    }
    {
        // The menu's hold on the pads, as the overlay and the pad update use it.
        using sf4e::input::MenuContext;
        using sf4e::ui::MenuPads;
        OverlayPresentation shell; shell.Update(MenuContext::MainMenu, MatchState::None, false, false); shell.Close();
        // Start arrives after a frame took the opens and before that frame
        // publishes the menu still hidden: the request holds the pads until
        // the next frame has shown the menu.
        MenuPads pads; pads.Place(MenuContext::MainMenu, false);
        CHECK(!pads.Holds() && pads.Takes() && pads.StartOpens());
        auto taken = pads.Take();
        pads.Request(MenuPads::Kind::Controls);          // the game thread, mid-frame
        CHECK(pads.Holds());
        pads.Publish(shell.Visible(), taken);           // that frame: still hidden
        CHECK(!shell.Visible() && pads.Holds());
        taken = pads.Take();
        CHECK(taken.kind == MenuPads::Kind::Controls);
        shell.Open();
        CHECK(pads.Holds());                            // taken, not yet published
        pads.Publish(shell.Visible(), taken);
        CHECK(shell.Visible() && pads.Holds());
        // A request the menu cannot answer lets the pads go once answered.
        MenuPads refused; refused.Place(MenuContext::MainMenu, false);
        OverlayPresentation fight; fight.Update(MenuContext::MainMenu, MatchState::Preparing, false, true);
        refused.Request(MenuPads::Kind::Controls);
        CHECK(refused.Holds());
        const auto none = refused.Take(); if (none.kind != MenuPads::Kind::None && fight.Available()) fight.Open();
        refused.Publish(fight.Visible(), none);
        CHECK(!refused.Holds());
        // Drawing stops with the menu shown, so its last word stays "shown":
        // a match being prepared takes the pads from it at once, and they stay
        // the game's after the match until the main menu is back. Start opens
        // nothing while the match is prepared, so the pads are not even taken.
        CHECK(pads.Holds());
        pads.Place(MenuContext::MainMenu, true); CHECK(!pads.Holds() && !pads.Takes() && !pads.StartOpens());
        pads.Place(MenuContext::Unavailable, true); CHECK(!pads.Holds());
        pads.Place(MenuContext::Unavailable, false); CHECK(!pads.Holds() && !pads.Takes());
        pads.Place(MenuContext::MainMenu, false); CHECK(pads.Holds());
        // A brief drop of the native menu is ridden out, as the menu's own
        // availability rides it; Training past that takes the pads back.
        for (unsigned i = 0; i + 1 < OverlayPresentation::AwayFrames; ++i) { pads.Place(MenuContext::Unavailable, false); CHECK(pads.Holds()); }
        pads.Place(MenuContext::MainMenu, false);
        for (unsigned i = 0; i + 1 < OverlayPresentation::AwayFrames; ++i) pads.Place(MenuContext::OfflineTraining, false);
        CHECK(pads.Holds());
        pads.Place(MenuContext::OfflineTraining, false); CHECK(!pads.Holds() && !pads.Takes());
        // Over an export the menu holds them again, once no match is being
        // prepared; Start is the game's pause there, so only a shown menu takes them.
        pads.Place(MenuContext::ReplayExport, true); CHECK(!pads.Holds());
        pads.Place(MenuContext::ReplayExport, false); CHECK(pads.Holds() && !pads.StartOpens());
        // Over a Practice match this PC fights, and over a game it only
        // watches, Start opens the menu and its request holds the pads at
        // once, so neither the press nor anything after it reaches the fight
        // while the menu is up; the fighter gives the game neutral input. The
        // fight's end gives the pads back at once.
        for (const auto context : {MenuContext::PracticeMatch, MenuContext::WatchedMatch}) {
            MenuPads over; over.Place(context, true);
            CHECK(!over.Holds() && over.Takes() && over.StartOpens());
            over.Request(MenuPads::Kind::Controls); CHECK(over.Holds());
            over.Publish(true, over.Take()); CHECK(over.Holds());
            over.Place(context, true); CHECK(over.Holds());
            over.Place(MenuContext::Unavailable, true); CHECK(!over.Holds() && !over.Takes() && !over.StartOpens());
            over.Place(context, true); over.Publish(false, over.Take()); CHECK(!over.Holds());
        }
        // A display reset drops the opens waiting and what was shown, until a frame says again.
        MenuPads reset; reset.Place(MenuContext::MainMenu, false);
        reset.Request(MenuPads::Kind::Play); reset.Publish(true, MenuPads::Taken{});
        CHECK(reset.Holds());
        reset.Reset();
        CHECK(!reset.Holds() && reset.Take().kind == MenuPads::Kind::None && reset.Takes());
    }
    {
        // A watched game's hint: for its first ten seconds, whatever the clock read when it began,
        // not again while it lasts, and again for the next game.
        sf4e::ui::TimedHint hint(10);
        CHECK(!hint.Due(false, 0));
        CHECK(hint.Due(true, 5) && hint.Due(true, 14.9) && !hint.Due(true, 15) && !hint.Due(true, 60));
        CHECK(!hint.Due(false, 61));
        CHECK(hint.Due(true, 62) && !hint.Due(true, 72));
        sf4e::ui::TimedHint first(10);
        CHECK(first.Due(true, 0) && first.Due(true, 9.9) && !first.Due(true, 10));
        // On a clock that keeps going (the process clock, not ImGui's, which a DX9
        // reset restarts), the same watched game stays expired however long it runs.
        sf4e::ui::TimedHint resumed(10);
        CHECK(resumed.Due(true, 1000) && !resumed.Due(true, 1011) && !resumed.Due(true, 1012) && !resumed.Due(true, 5000));
    }
    {
        // "F10 or Start": whole for its first seconds, fading over the last half second,
        // then gone until it applies again.
        sf4e::ui::TimedHint hint(sf4e::ui::ShortcutHintSeconds);
        const auto alpha = [&](bool applies, double now) { return sf4e::ui::ShortcutHintAlpha(hint.Left(applies, now)); };
        CHECK(alpha(true, 100) == 1 && alpha(true, 103.5) == 1 && alpha(true, 103.75) == .5f && alpha(true, 104) == 0 && alpha(true, 900) == 0);
        CHECK(alpha(false, 901) == 0 && alpha(true, 902) == 1);
    }
    // A fight hides the pointer when it starts; the mouse moving shows it for the rest of that game, and it is shown whenever no game is on.
    {
        sf4e::ui::HiddenPointer pointer;
        const auto at = [](float x, float y) { return std::optional<sf4e::ui::HiddenPointer::Point>({x, y}); };
        CHECK(!pointer.Hidden(false, at(100, 100)));
        CHECK(pointer.Hidden(true, at(100, 100)));
        CHECK(pointer.Hidden(true, at(103, 104)));
        CHECK(!pointer.Hidden(true, at(125, 105)));
        CHECK(!pointer.Hidden(true, at(125, 105)) && !pointer.Hidden(true, at(300, 300)));
        CHECK(!pointer.Hidden(false, at(300, 300)) && pointer.Hidden(true, at(300, 300)));
        // The game ends, or the window loses focus: the pointer is shown, and a game on again hides it again.
        CHECK(!pointer.Hidden(false, at(300, 300)));
        CHECK(pointer.Hidden(true, at(300, 300)));
        CHECK(pointer.Hidden(true, std::nullopt));
        CHECK(!pointer.Hidden(true, at(40, 40)));
        // A pointer first seen after the game began is where the move is measured from, not a move.
        sf4e::ui::HiddenPointer late;
        CHECK(late.Hidden(true, std::nullopt) && late.Hidden(true, at(500, 500)) && late.Hidden(true, at(503, 500)));
        CHECK(!late.Hidden(true, at(520, 500)));
    }
    // A pad press hides the pointer until the mouse really moves; a held or released button and a nudge keep it hidden.
    {
        sf4e::ui::PadPointer pointer;
        const auto at = [](float x, float y) { return std::optional<sf4e::ui::HiddenPointer::Point>({x, y}); };
        CHECK(!pointer.Hidden(false, at(100, 100)));
        CHECK(pointer.Hidden(true, at(100, 100)));
        CHECK(pointer.Hidden(true, at(103, 104)) && pointer.Hidden(false, at(105, 105)));
        // A move shows it even under a held button; only the next press hides it again, also on the very next frame.
        CHECK(pointer.Hidden(true, at(105, 105)) && !pointer.Hidden(true, at(125, 105)) && !pointer.Hidden(true, at(125, 105)));
        CHECK(!pointer.Hidden(false, at(125, 105)) && pointer.Hidden(true, at(125, 105)));
        CHECK(!pointer.Hidden(false, at(200, 105)) && pointer.Hidden(true, at(200, 105)));
        // The pointer away keeps it hidden; it comes back elsewhere shown.
        CHECK(pointer.Hidden(false, std::nullopt));
        CHECK(!pointer.Hidden(false, at(300, 300)));
        // A press with the pointer away: where it comes back is the start, a move from there shows it.
        CHECK(pointer.Hidden(true, std::nullopt) && pointer.Hidden(false, at(1, 1)) && !pointer.Hidden(false, at(30, 1)));
    }
    {
        // The pointer as every overlay keeps it (OverlayPointer).
        using Game = sf4e::ui::PointerFrame::Game;
        const auto at = [](float x, float y) { return std::optional<sf4e::ui::MovedPointer::Point>({x, y}); };
        const auto frameOf = [](Game game, bool focused, bool passive, bool pad = false, bool taken = false) {
            sf4e::ui::PointerFrame f; f.game = game; f.focused = focused; f.passive = passive; f.padHeld = pad; f.taken = taken; return f;
        };
        // A fought game with nothing over it hides it as it starts, owned; the mouse moving shows it, given back.
        sf4e::ui::OverlayPointer fought;
        auto choice = fought.Update(frameOf(Game::Fought, true, true), at(10, 10));
        CHECK(choice.hidden && choice.owned && !choice.free);
        choice = fought.Update(frameOf(Game::Fought, true, true), at(60, 10));
        CHECK(!choice.hidden && !choice.owned && !choice.free);
        // A game started under Ember's menu, or behind another window, keeps it until it is the game's again.
        sf4e::ui::OverlayPointer covered;
        CHECK(!covered.Update(frameOf(Game::Fought, true, false, false, true), at(10, 10)).hidden);
        CHECK(covered.Update(frameOf(Game::Fought, true, true), at(10, 10)).hidden);
        sf4e::ui::OverlayPointer away;
        CHECK(!away.Update(frameOf(Game::Fought, false, true), at(10, 10)).owned);
        // A Practice match's table keeps it; a pad press there hides it.
        sf4e::ui::OverlayPointer table;
        CHECK(!table.Update(frameOf(Game::Table, true, true), at(10, 10)).hidden);
        CHECK(table.Update(frameOf(Game::Table, true, true, true), at(10, 10)).hidden);
        // A watched game with nothing over it: free and shown, a pad press or all.
        sf4e::ui::OverlayPointer watched;
        choice = watched.Update(frameOf(Game::Watched, true, true, true), at(10, 10));
        CHECK(choice.free && !choice.hidden && !choice.owned);
        // Under Ember's menu it is the menu's like anywhere else, not free.
        choice = watched.Update(frameOf(Game::Watched, true, false, false, true), at(10, 10));
        CHECK(!choice.free && choice.owned);
    }
    CheckHandoff();
    std::cout << "Safe-menu, focus, offline, loading, fight and rematch visibility passed\n";
}
