#include "ApplicationShell.hxx"
#include "AreaNames.hxx"
#include "MenuPresentation.hxx"
#include "PlayerCard.hxx"
#include "PlayerPage.hxx"
#include "NetworkFeedback.hxx"
#include "FriendsPanel.hxx"
#include "PublicRoomsCards.hxx"
#include "RowId.hxx"
#include "RankingsCards.hxx"
#include "RankingsDetail.hxx"
#include "ScreenPanel.hxx"
#include "SignInSites.hxx"
#include "Theme.hxx"
#include "../common/Localization.hxx"
#include <imgui.h>
#include <cstring>

// The panels that own screens, as the shell routes a drawn frame's parts to
// them (ScreenPanel). Each holds nothing of its own: it reaches the panel, and
// the shell's state that the panel's rows need, through the frame's shell.
namespace sf4e { namespace ui {

// The Ember ID screens: the identity, its backup, linked accounts, tournament
// matches, Connect Discord and the sign-in sites' Connect screens.
class ApplicationShell::IdentityScreens final : public ScreenPanel {
public:
    bool Owns(const std::string& screen) const override { return IdentityPanel::Owns(screen); }
    std::vector<MenuEntry> Rows(const ScreenFrame& f, bool, std::string& title) const override {
        auto rows = f.shell.identity_.Rows(f.view, f.screen, title);
        // A match link's row is focused once the matches screen lists it.
        if (f.screen == "tournament-matches") {
            const auto focus = f.shell.identity_.TakeFocus(rows);
            if (!focus.empty()) f.shell.menu_.navigation.Focus(focus, rows);
        }
        return rows;
    }
    // The panel's own line, when it has one, replaces the shell's.
    void Status(const ScreenFrame& f, std::string& status, Tone& tone) const override {
        std::string own; Tone ownTone = Tone::Neutral;
        if (f.shell.identity_.Status(own, ownTone, f.shell.clock_.Now())) { status = own; tone = ownTone; }
    }
    bool Activate(const ScreenFrame& f, const MenuAction& a, const Submit&) const override {
        f.shell.identity_.Activate(a, f.view, f.shell.menu_.navigation);
        return true;
    }
    bool Adjust(const ScreenFrame& f, const MenuAction& a, const Submit&) const override {
        f.shell.identity_.Accept(a, f.view);
        return true;
    }
    bool Choose(const ScreenFrame& f, const MenuAction& a, const Submit&) const override {
        f.shell.identity_.Accept(a, f.view);
        return true;
    }
};

// Public rooms: the list, its toolbar and cards. Quick join and the one-press
// setup are the shell's and the Ember ID panel's, pressed from here.
class ApplicationShell::PublicRoomsScreens final : public ScreenPanel {
public:
    bool Owns(const std::string& screen) const override { return PublicRoomsPanel::Owns(screen); }
    std::vector<MenuEntry> Rows(const ScreenFrame& f, bool, std::string& title) const override {
        auto& shell = f.shell;
        if (ModerationGate::Owns(f.screen)) return shell.publicRooms_.Gate().Rows(f.screen, title);
        if (f.screen == PublicRoomsPanel::FiltersScreen) {
            title = loc::T("public.filters");
            return PublicRoomsPanel::FilterRows(shell.preferences_.roomFilter, shell.preferences_.quickJoinAnyClass, PublicRoomsPanel::FilterContextOf(f.view));
        }
        if (f.screen == PublicRoomsPanel::AreasScreen) {
            title = loc::T("public.filter_areas_title");
            return PublicRoomsPanel::AreaRows(shell.preferences_.roomFilter, PublicRoomsPanel::FilterContextOf(f.view));
        }
        title = loc::T("screen.public_rooms");
        const std::string bridge = shell.identity_.ServiceFor(f.view, netplay::Ask::PublicRooms);
        return shell.publicRooms_.Rows(f.view, bridge, shell.identity_.Waiting(), shell.identity_.PublicSetup(), PublicListWidth(),
            shell.preferences_.roomFilter, shell.identity_.Discord(f.view).state == netplay::DiscordLink::State::None);
    }
    // Also asked on Create (UpdateStatus), with that screen.
    void Status(const ScreenFrame& f, std::string& status, Tone& tone) const override {
        std::string own = status; Tone ownTone = tone;
        if (f.shell.publicRooms_.Status(f.view, f.screen, own, ownTone, f.shell.clock_.Now(), f.shell.preferences_.roomFilter)) { status = own; tone = ownTone; }
    }
    bool Activate(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override {
        auto& shell = f.shell; auto& nav = shell.menu_.navigation;
        if (a.id == "pr-paste") { shell.PasteRoomLink(f.view, submit); return true; }
        if (a.id == "pr-quick") { shell.QuickJoin(f.view); return true; }
        // The confirmed setup runs in the Ember ID panel; a locked ID is unlocked on its own screen first.
        if (a.id == "pr-setup") { shell.identity_.SetUpPublicRooms(f.view); shell.error_.clear(); return true; }
        // Link Discord, as Settings > Discord's account row does; Back returns here.
        if (a.id == PublicRoomsPanel::RankedNoticeRow) { shell.identity_.OpenDiscordAccount(f.view, nav); return true; }
        if (a.id == "pr-setup-id") { shell.identity_.ClearPublicSetup(); nav.Push("identity"); return true; }
        return ChangeFilter(f, a) || shell.publicRooms_.Activate(a, nav);
    }
    // Left and Right on a filter row, as the preferences' own rows save.
    bool Adjust(const ScreenFrame& f, const MenuAction& a, const Submit&) const override { return ChangeFilter(f, a); }
    void Shortcut(const ScreenFrame& f, const MenuAction& a) const override { f.shell.publicRooms_.Shortcut(a, f.view); }
    // The toolbar, room cards and state cards are drawn by PublicRoomsCards. The
    // cards get the setup and each card's phase from the panels, not from the rows.
    GameMenu::Card Card(const ScreenFrame& f, double now) const override {
        ApplicationShell* shell = &f.shell; const ShellView* view = &f.view;
        const PublicSetupView setup = shell->identity_.PublicSetup();
        return [shell, view, setup, now](const MenuEntry& e, ImVec2 min, ImVec2 max) {
            return DrawPublicCard(*view, shell->publicRooms_, setup, shell->publicRooms_.PhaseOf(e.id), e, min, max,
                e.id == shell->menu_.navigation.Focus(), now);
        };
    }
    GameMenu::Detail Detail(const ScreenFrame& f) const override {
        ApplicationShell* shell = &f.shell; const ShellView* view = &f.view;
        return [shell, view](const std::string& id) { DrawPublicPreview(*view, shell->publicRooms_, id, shell->clock_.Now()); };
    }
    // The gate's screens are each a page to read over its actions (ModerationNotice.hxx).
    GameMenu::Body Body(const ScreenFrame& f) const override {
        if (!ModerationGate::Owns(f.screen)) return {};
        ApplicationShell* shell = &f.shell; const std::string* screen = &f.screen;
        return [shell, screen](const std::vector<MenuEntry>& rows, MenuNavigation& nav, MenuAction& action, float height, const MenuVisualFeedback& feedback) {
            DrawModerationNotice(shell->publicRooms_.Gate().Notice(*screen), rows, nav, action, height, feedback, shell->menu_.Held());
        };
    }
    // The filter is a saved preference, so the filters page says how its save stands.
    bool ReportsSave(const std::string& screen) const override { return screen == PublicRoomsPanel::FiltersScreen || screen == PublicRoomsPanel::AreasScreen; }
    // The list leads with a toolbar of three cells, in one row on a wide list and two on a narrow one.
    ScreenGrid Grid(const ScreenFrame& f) const override {
        if (!f.rows || f.rows->empty() || f.rows->front().id != "pr-quick") return {};
        return {PublicListWidth() >= 600 * Scale() ? 3 : 2, 46};
    }
private:
    // The filter is a saved preference: a change takes the usual save, and only
    // while the preferences can be edited (not mid-room), as any setting does.
    static bool ChangeFilter(const ScreenFrame& f, const MenuAction& a) {
        auto& shell = f.shell;
        auto filter = shell.preferences_.roomFilter;
        bool anyClass = shell.preferences_.quickJoinAnyClass;
        if (!PublicRoomsPanel::ChangeFilter(a, PublicRoomsPanel::FilterHome(f.view), filter, anyClass)) return false;
        if (f.view.canEditPreferences && (filter != shell.preferences_.roomFilter || anyClass != shell.preferences_.quickJoinAnyClass)) {
            shell.preferences_.roomFilter = filter;
            shell.preferences_.quickJoinAnyClass = anyClass;
            shell.preferencesDirty_ = true; shell.saveAt_ = shell.clock_.Now() + .45; shell.error_.clear();
        }
        return true;
    }
public:
    // Public rooms say where they sit and the player's area, or that it is not set,
    // and Options refreshes the list while it can. An opening room's card is
    // information, so the cursor waits on its Stop row.
    void Dress(const ScreenFrame& f, GameMenu& menu) const override {
        const ShellView& v = f.view;
        menu.eyebrow = loc::T("online.eyebrow_browse");
        // The gate's screens are the moderation's words alone, which speech reads from the page.
        if (ModerationGate::Owns(f.screen)) { menu.pageWords = f.shell.publicRooms_.Gate().Notice(f.screen).Words(); return; }
        const Area home = PublicRoomsPanel::HomeArea(v);
        if (home != Area::None) menu.headerChips.push_back({loc::Tf("public.your_area", AreaName(home)), palette::Ready});
        else menu.headerChips.push_back({loc::T("public.area_unset"), v2::Colors().muted});
        menu.paneWidth = 380;
        if (f.shell.publicRooms_.Refreshable(v)) menu.shortcutHints = ShortcutHints({{MenuInput::Options, loc::T("legend.refresh")}});
        if (v.session.room == netplay::RoomState::Opening && f.rows && menu.navigation.Focus() == "pr-opening") menu.navigation.Focus("cancel-open", *f.rows);
    }
};

// Rankings: the player's standing and the board.
class ApplicationShell::RankingsScreens final : public ScreenPanel {
public:
    bool Owns(const std::string& screen) const override { return RankingsPanel::Owns(screen); }
    std::vector<MenuEntry> Rows(const ScreenFrame& f, bool, std::string& title) const override {
        return f.shell.rankings_.Rows(f.view, f.screen, f.shell.identity_.Waiting(), title);
    }
    void Status(const ScreenFrame& f, std::string& status, Tone& tone) const override {
        std::string own = status; Tone ownTone = tone;
        if (f.shell.rankings_.Status(f.view, f.screen, own, ownTone)) { status = own; tone = ownTone; }
    }
    bool Activate(const ScreenFrame& f, const MenuAction& a, const Submit&) const override {
        auto& shell = f.shell; auto& nav = shell.menu_.navigation;
        // Connect Discord is the Ember ID panel's.
        if (a.id == DiscordConnectScreen) { shell.identity_.Activate(a, f.view, nav); return true; }
        // A player of the board opens their profile.
        if (const auto opening = shell.rankings_.PlayerOf(f.view, a)) { shell.OpenPlayer(opening->key, opening->known); return true; }
        return shell.rankings_.Activate(a, f.view, nav);
    }
    void Shortcut(const ScreenFrame& f, const MenuAction& a) const override { f.shell.rankings_.Shortcut(a); }
    // Your standing is a list of cards beside the detail pane; the two boards draw themselves as the site's.
    GameMenu::Card Card(const ScreenFrame& f, double) const override {
        if (DrawsBoard(f)) return {};
        const ShellView* view = &f.view;
        return [view](const MenuEntry& e, ImVec2 min, ImVec2 max) { return DrawRankingsRow(*view, e, min, max); };
    }
    GameMenu::Detail Detail(const ScreenFrame& f) const override {
        if (!f.rows || DrawsBoard(f)) return {};
        const ShellView* view = &f.view; const std::vector<MenuEntry>* rows = f.rows;
        return [view, rows](const std::string& id) {
            for (const auto& e : *rows) if (e.id == id) { DrawRankingsDetail(*view, e); return; }
        };
    }
    GameMenu::Body Body(const ScreenFrame& f) const override {
        if (!DrawsBoard(f)) return {};
        ApplicationShell* shell = &f.shell; const ShellView* view = &f.view; const std::string* screen = &f.screen;
        return [shell, view, screen](const std::vector<MenuEntry>& rows, MenuNavigation&, MenuAction& action, float, const MenuVisualFeedback&) {
            shell->rankings_.DrawBoard(*view, *screen, shell->menu_, rows, action);
        };
    }
    // The three pages, your own, the board and the points board, are tabs; Options refreshes them while it can.
    // Your class and your rating take the pane as the site's Rating details page. In a board's page, Back
    // returns to its side list, and says so.
    void Dress(const ScreenFrame& f, GameMenu& menu) const override {
        const auto& shown = ShownPage(f);
        menu.tabs.clear();
        for (const auto& page : RankingsPanel::Pages) menu.tabs.emplace_back(page.screen, MenuScreenName(page.screen));
        menu.tab = static_cast<int>(&shown - RankingsPanel::Pages);
        menu.customDetail = !shown.drawsBoard && RankingsDrawsDetail(f.view, menu.navigation.Focus());
        if (f.shell.rankings_.Refreshable()) menu.shortcutHints = ShortcutHints({{MenuInput::Options, loc::T("legend.refresh")}});
        if (RankingsPanel::ListFocused(f.screen, menu.navigation.Focus())) {
            menu.ownsBack = true;
            menu.backHint = loc::T(shown.backHint);
        }
    }
private:
    // The page on show; the shell hands this panel only screens it owns.
    static const RankingsPanel::PageRow& ShownPage(const ScreenFrame& f) { return *RankingsPanel::PageOf(f.screen); }
    static bool DrawsBoard(const ScreenFrame& f) { return ShownPage(f).drawsBoard; }
};

// Profile: the player's Card and Fighters pages, under the strip Friends and
// the awards wall share.
class ApplicationShell::ProfileScreens final : public ScreenPanel {
public:
    bool Owns(const std::string& screen) const override { return ProfilePanel::Owns(screen); }
    std::vector<MenuEntry> Rows(const ScreenFrame& f, bool, std::string& title) const override {
        // The levels part of the card, as of this frame (the published card is last frame's).
        PlayerCardView levels;
        player_card::Fill(levels, f.shell.ShownLevels(f.view), f.shell.preferences_.mainFighter);
        const bool connect = f.shell.identity_.Discord(f.view).state == netplay::DiscordLink::State::None;
        return f.shell.profile_.Rows(f.view, f.shell.preferences_, f.screen, levels, f.view.canEditPreferences, connect, title);
    }
    // A strip tile opens the Fighters page on that fighter, Edit card its page; Connect Discord is the Ember ID panel's.
    // A fighter's row on the Fighters page makes it the main, which the shell's own rows do.
    bool Activate(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override {
        auto& nav = f.shell.menu_.navigation;
        if (a.id == DiscordConnectScreen) { f.shell.identity_.Activate(a, f.view, nav); return true; }
        // Most played opens that player's profile, as every place that names a player does.
        if (a.id == player_card::MostPlayedRow) {
            netplay::profiles::Key key;
            netplay::profiles::Known known;
            if (ProfilePanel::MostPlayedOf(f.view, key, known)) f.shell.OpenPlayer(key, known);
            return true;
        }
        return f.shell.profile_.Activate(f.view, a, nav, submit, f.shell.replays_.Queue(), f.shell.error_);
    }
    // Y on the Card tab is Edit card, X Fighter select (the room's own X while one is joined).
    void Shortcut(const ScreenFrame& f, const MenuAction& a) const override {
        if (f.screen != ProfilePanel::CardScreen) return;
        auto& shell = f.shell;
        if (a.delta == MenuInput::Options) shell.menu_.navigation.Push(CardEditRow);
        else if (a.delta == MenuInput::Fighter && shell.selectionAvailable_) {
            shell.selectionFresh_ = true; shell.selectionOpenOn_ = SelectionStart::Board;
            shell.menu_.navigation.Push(FighterSelectRow);
        }
    }
    GameMenu::Body Body(const ScreenFrame& f) const override {
        ApplicationShell* shell = &f.shell; const ShellView* view = &f.view; const std::string* screen = &f.screen;
        return [shell, view, screen](const std::vector<MenuEntry>& rows, MenuNavigation& nav, MenuAction& action, float height, const MenuVisualFeedback&) {
            shell->profile_.Draw(*view, shell->preferences_, *screen, rows, nav, action, height);
        };
    }
    void Dress(const ScreenFrame& f, GameMenu& menu) const override {
        ProfilePanel::Dress(menu, f.screen, f.shell.preferences_.displayName, f.view.offersArchive);
        // In a room X is the room's own shortcut on every screen (RoomShortcut).
        if (f.screen == ProfilePanel::CardScreen && f.view.session.room == netplay::RoomState::Idle) menu.shortcutHints = ShortcutHints({{MenuInput::Fighter, loc::T("home.fighter_select")}, {MenuInput::Options, loc::T("card.edit")}});
    }
};

// Friends: the tab under Profile's strip, the pages over it (Add a friend, Sent, Blocked) and the
// question a Join asks. The tab draws a board of its own; the pages are lists.
class ApplicationShell::FriendsScreens final : public ScreenPanel {
public:
    bool Owns(const std::string& screen) const override { return FriendsPanel::Owns(screen); }
    std::vector<MenuEntry> Rows(const ScreenFrame& f, bool, std::string& title) const override {
        return f.shell.friends_.Rows(f.view, f.screen, title);
    }
    // Connect Discord is the Ember ID panel's.
    bool Activate(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override {
        auto& nav = f.shell.menu_.navigation;
        if (a.id == DiscordConnectScreen) { f.shell.identity_.Activate(a, f.view, nav); return true; }
        const bool taken = f.shell.friends_.Activate(f.view, a, nav, submit);
        f.shell.OpenFriendsPlayer();
        return taken;
    }
    bool Adjust(const ScreenFrame& f, const MenuAction& a, const Submit&) const override { return f.shell.friends_.Adjust(a); }
    bool Choose(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override {
        const bool taken = f.shell.friends_.Choose(f.view, a, submit);
        f.shell.OpenFriendsPlayer();
        return taken;
    }
    // Find a player's results and recent opponents draw their picture, flag, class and name.
    GameMenu::Card Card(const ScreenFrame& f, double) const override {
        if (f.screen != FriendsPanel::AddScreen) return {};
        const ApplicationShell* shell = &f.shell; const ShellView* view = &f.view;
        return [shell, view](const MenuEntry& e, ImVec2 min, ImVec2 max) { return shell->friends_.DrawFind(*view, e, min, max); };
    }
    void Shortcut(const ScreenFrame& f, const MenuAction& a) const override { f.shell.friends_.Shortcut(f.view, a, f.shell.menu_.navigation); }
    // The tab and its pages take X, Y and Delete before the room's own, so More is reachable on a pad in a room.
    bool TakesShortcut(const ScreenFrame& f, const MenuAction& a) const override { return FriendsPanel::OnTab(f.screen) && FriendsPanel::Takes(a.delta); }
    GameMenu::Body Body(const ScreenFrame& f) const override {
        if (f.screen != FriendsPanel::Screen) return {};
        ApplicationShell* shell = &f.shell; const ShellView* view = &f.view;
        return [shell, view](const std::vector<MenuEntry>& rows, MenuNavigation&, MenuAction& action, float height, const MenuVisualFeedback&) {
            shell->friends_.Draw(*view, shell->menu_, rows, action, height);
        };
    }
    void Dress(const ScreenFrame& f, GameMenu& menu) const override {
        if (f.screen == FriendsPanel::Screen) ProfilePanel::Dress(menu, f.screen, f.shell.preferences_.displayName, f.view.offersArchive);
        else if (FriendsPanel::Shown(f.screen)) menu.eyebrow = loc::Tf("profile.eyebrow", f.shell.preferences_.displayName);
        if (f.rows) f.shell.friends_.Dress(f.view, f.screen, *f.rows, menu);
    }
};

// Another player's profile (Card, Fighters, Sets, Awards, and the pick list of players that go by one name) and the
// player's own Sets tab, which is the same list for their own name. PlayerPage holds the state and decides what shows;
// this hands it the shell's friends paths, queue and navigation.
class ApplicationShell::PlayerScreens final : public ScreenPanel {
public:
    bool Owns(const std::string& screen) const override { return PlayerPage::Owns(screen); }
    std::vector<MenuEntry> Rows(const ScreenFrame& f, bool idle, std::string& title) const override {
        return f.shell.player_.Rows(f.view, f.screen, idle, title);
    }
    void Status(const ScreenFrame& f, std::string& status, Tone& tone) const override { f.shell.player_.Status(f.view, f.screen, status, tone); }
    bool Activate(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override {
        auto& shell = f.shell;
        return shell.player_.Activate(f.view, a, HandsOf(f, submit));
    }
    bool Adjust(const ScreenFrame& f, const MenuAction& a, const Submit&) const override { return f.shell.player_.Adjust(a); }
    bool Choose(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override {
        return f.shell.player_.Choose(f.view, a, HandsOf(f, submit));
    }
    void Shortcut(const ScreenFrame& f, const MenuAction& a) const override {
        if (f.rows) f.shell.player_.Shortcut(f.view, a, f.screen, *f.rows, f.shell.menu_.navigation);
    }
    // More (Y) on the Card tab is reachable in a room too.
    bool TakesShortcut(const ScreenFrame& f, const MenuAction& a) const override { return f.shell.player_.TakesShortcut(f.screen, a); }
    GameMenu::Card Card(const ScreenFrame& f, double) const override;
    GameMenu::Detail Detail(const ScreenFrame& f) const override {
        if (!f.rows || !f.shell.player_.Sets().IsList(f.screen)) return {};
        ApplicationShell* shell = &f.shell; const ShellView* view = &f.view; const std::vector<MenuEntry>* rows = f.rows;
        return [shell, view, rows](const std::string& id) { shell->player_.DrawDetail(*view, id, shell->menu_.navigation, *rows); };
    }
    // The tabs with a board of their own draw it; the Sets lists and the pick list are rows.
    GameMenu::Body Body(const ScreenFrame& f) const override {
        if (f.screen != player_page::CardScreen && f.screen != player_page::FightersScreen && f.screen != player_page::AwardsScreen) return {};
        ApplicationShell* shell = &f.shell; const ShellView* view = &f.view; const std::string* screen = &f.screen;
        return [shell, view, screen](const std::vector<MenuEntry>& rows, MenuNavigation& nav, MenuAction& action, float height, const MenuVisualFeedback&) {
            shell->player_.Draw(*view, *screen, rows, nav, action, height);
        };
    }
    ScreenGrid Grid(const ScreenFrame& f) const override;
    void Dress(const ScreenFrame& f, GameMenu& menu) const override {
        static const std::vector<MenuEntry> none;
        f.shell.player_.Dress(f.view, f.screen, f.shell.preferences_.displayName, f.rows ? *f.rows : none, menu);
    }
private:
    static PlayerPage::Hands HandsOf(const ScreenFrame& f, const Submit& submit) {
        auto& shell = f.shell;
        return PlayerPage::Hands{shell.menu_.navigation, shell.friends_, shell.replays_.Queue(), shell.replays_.Playlist(), submit, shell.error_};
    }
};

// A fighter page's card: fighter select's art, the one the page ticks lit and marked. `fighterOf` reads a
// row's id (-1 when it names no fighter).
static GameMenu::Card FighterCard(std::function<int(const std::string&)> fighterOf, std::function<bool(int)> ticked) {
    return [fighterOf, ticked](const MenuEntry& e, ImVec2 min, ImVec2 max) {
        const int fighter = fighterOf(e.id);
        if (fighter < 0) return false;
        const bool on = ticked(fighter);
        DrawMainPortrait(fighter, on, min, max);
        if (on) ImGui::GetWindowDrawList()->AddText(ImVec2(max.x - 18 * Scale(), min.y + 3 * Scale()), palette::Ember, "\xE2\x9C\x93");
        return true;
    };
}

// The pick list's rows are drawn by the page, and the Sets lists' set cards by the archive tab's drawing; the filter's fighters
// are fighter select's grid, as the archive's own.
GameMenu::Card ApplicationShell::PlayerScreens::Card(const ScreenFrame& f, double) const {
    const ApplicationShell* shell = &f.shell; const ShellView* view = &f.view; const std::string* screen = &f.screen;
    if (f.screen == player_page::SetsFighterScreen)
        return FighterCard([](const std::string& id) { return ArchiveTab::FighterOf(id); }, [shell](int fighter) { return shell->player_.Sets().Ticked(fighter); });
    return [shell, view, screen](const MenuEntry& e, ImVec2 min, ImVec2 max) { return shell->player_.DrawCard(*view, *screen, e, min, max); };
}
ScreenGrid ApplicationShell::PlayerScreens::Grid(const ScreenFrame& f) const {
    if (f.screen != player_page::SetsFighterScreen) return {};
    const RosterGrid roster = LayOutRosterGrid(ImGui::GetContentRegionAvail().x);
    return {roster.columns + 3, roster.cardHeight * .66f};
}

// The Replays tab strip over a screen, and whether matches watched are saved too.
void ApplicationShell::DressReplayTabs(const ScreenFrame& f, GameMenu& menu) {
    menu.tabs = f.shell.replays_.Tabs(f.view);
    for (int i = 0; i < static_cast<int>(menu.tabs.size()); ++i)
        if (menu.tabs[i].first == f.screen) { menu.tab = i; menu.eyebrow = std::string(loc::T("replays.title")) + " \xC2\xB7 " + menu.tabs[i].second; }
    const bool watched = f.shell.preferences_.recordWatched;
    menu.headerChips.push_back({std::string(loc::T("replays.save_watched")) + " \xC2\xB7 " + loc::T(watched ? "common.on" : "common.off"), watched ? palette::Ready : v2::Colors().muted});
}

// Replays: the list, Inputs and stats, and an export's caption page.
class ApplicationShell::ReplaysScreens final : public ScreenPanel {
public:
    bool Owns(const std::string& screen) const override { return ReplaysPanel::Owns(screen); }
    std::vector<MenuEntry> Rows(const ScreenFrame& f, bool idle, std::string& title) const override {
        return f.shell.replays_.Rows(f.view, f.screen, f.shell.Navigation().Parent(), idle, title);
    }
    // Only an empty status line takes the panel's, so its place among the
    // shell's reports does not change what shows.
    void Status(const ScreenFrame& f, std::string& status, Tone& tone) const override {
        f.shell.replays_.Status(f.view, f.screen, status, tone);
    }
    bool Activate(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override {
        return f.shell.replays_.Activate(a, f.view, f.shell.preferences_, f.shell.menu_.navigation, submit, f.shell.error_);
    }
    // An export's on/off row is also kept as the player's choice for the next
    // export, when preferences can be saved here; otherwise it is this export's only.
    bool Adjust(const ScreenFrame& f, const MenuAction& a, const Submit&) const override {
        const auto saved = f.shell.replays_.Accept(a);
        if (saved && f.view.canEditPreferences && f.shell.preferences_.*saved != (a.delta > 0)) {
            f.shell.preferences_.*saved = a.delta > 0;
            f.shell.preferencesDirty_ = true; f.shell.saveAt_ = f.shell.clock_.Now() + .45; f.shell.error_.clear();
        }
        return true;
    }
    bool Choose(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override {
        // Player card on a match opens that player's profile; Find this player's sets opens the archive's tab, which is its
        // own panel's.
        if (const auto opening = f.shell.replays_.PlayerToOpen(f.view, a)) f.shell.OpenPlayer(opening->key, opening->known);
        else if (const auto name = f.shell.replays_.PlayerToFind(f.view, a)) f.shell.archive_.OpenFor(*name, f.shell.menu_.navigation);
        else f.shell.replays_.Choose(a, f.view, f.shell.preferences_, f.shell.menu_.navigation, submit, f.shell.error_);
        return true;
    }
    // The match and set cards and the focused one's pane, and Export video's
    // preview, on the tabbed screens (Inputs and a set's page are plain lists).
    GameMenu::Card Card(const ScreenFrame& f, double) const override {
        // The filter's fighters are fighter select's grid, a ticked one lit and marked.
        if (f.screen == "replay-filter")
            return FighterCard([](const std::string& id) { const auto fighter = ReplaysPanel::FilterFighter(id); return fighter ? *fighter : -1; },
                [shell = &f.shell](int fighter) { return shell->replays_.Ticked(fighter); });
        if (!Tabbed(f.screen) && f.screen != "replay-playlist") return {};
        const ApplicationShell* shell = &f.shell; const ShellView* view = &f.view;
        return [shell, view](const MenuEntry& e, ImVec2 min, ImVec2 max) { return shell->replays_.DrawCard(*view, e, min, max); };
    }
    GameMenu::Detail Detail(const ScreenFrame& f) const override {
        if (!Tabbed(f.screen) || !f.rows) return {};
        ApplicationShell* shell = &f.shell; const ShellView* view = &f.view; const std::string* screen = &f.screen; const std::vector<MenuEntry>* rows = f.rows;
        return [shell, view, screen, rows](const std::string& id) { shell->replays_.DrawDetail(*view, *screen, id, shell->menu_.navigation, *rows); };
    }
    ScreenGrid Grid(const ScreenFrame& f) const override {
        if (f.screen != "replay-filter") return {};
        // Smaller cards than fighter select's, so Sort, Show and Side stay on screen under them.
        const RosterGrid roster = LayOutRosterGrid(ImGui::GetContentRegionAvail().x);
        return {roster.columns + 3, roster.cardHeight * .66f};
    }
    // The tabs, the pane beside a list (its own over a replay, a set and an
    // export), and whether matches watched are saved too.
    void Dress(const ScreenFrame& f, GameMenu& menu) const override {
        if (!Tabbed(f.screen)) return;
        const std::string& focus = menu.navigation.Focus();
        menu.customDetail = f.screen == "replay-export" || focus.compare(0, 7, "replay:") == 0 || focus.compare(0, 4, "set:") == 0;
        if (f.screen != "replay-export") menu.paneWidth = 380;
        DressReplayTabs(f, menu);
    }
private:
    static bool Tabbed(const std::string& screen) { return screen == "replays" || screen == "replay-sets" || screen == "replay-export"; }
};

// The public replay archive: its sets, the filters and the fighter page. Its tab sits in Replays' strip
// (ReplaysPanel::Tabs lists it), and Watch now fills the one set queue Replays' Next game row plays from.
class ApplicationShell::ArchiveScreens final : public ScreenPanel {
public:
    bool Owns(const std::string& screen) const override { return ArchiveTab::Owns(screen); }
    std::vector<MenuEntry> Rows(const ScreenFrame& f, bool idle, std::string& title) const override {
        return f.shell.archive_.Rows(f.view, f.screen, idle, title);
    }
    void Status(const ScreenFrame& f, std::string& status, Tone& tone) const override { f.shell.archive_.Status(f.view, f.screen, status, tone); }
    bool Activate(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override { return f.shell.archive_.Activate(a, f.view, submit, f.shell.menu_.navigation, f.shell.replays_.Queue(), f.shell.error_); }
    bool Adjust(const ScreenFrame& f, const MenuAction& a, const Submit&) const override { return f.shell.archive_.Adjust(a); }
    bool Choose(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override {
        // Player card on a set opens that player's profile.
        if (const auto opening = f.shell.archive_.PlayerOf(a)) { f.shell.OpenPlayer(opening->key, opening->known); return true; }
        return f.shell.archive_.Choose(a, f.view, submit, f.shell.menu_.navigation, f.shell.replays_.Queue(), f.shell.replays_.Playlist(), f.shell.error_);
    }
    void Shortcut(const ScreenFrame& f, const MenuAction& a) const override { f.shell.archive_.Shortcut(a, f.view, f.screen, f.shell.menu_.navigation); }
    GameMenu::Card Card(const ScreenFrame& f, double) const override {
        const ApplicationShell* shell = &f.shell; const ShellView* view = &f.view;
        if (f.screen == ArchiveTab::FighterScreen)
            return FighterCard([](const std::string& id) { return ArchiveTab::FighterOf(id); }, [shell](int fighter) { return shell->archive_.Ticked(fighter); });
        return [shell, view](const MenuEntry& e, ImVec2 min, ImVec2 max) { return shell->archive_.DrawCard(*view, e, min, max); };
    }
    GameMenu::Detail Detail(const ScreenFrame& f) const override {
        if (f.screen != ArchiveTab::Screen || !f.rows) return {};
        ApplicationShell* shell = &f.shell; const ShellView* view = &f.view; const std::vector<MenuEntry>* rows = f.rows;
        return [shell, view, rows](const std::string& id) { shell->archive_.DrawDetail(*view, id, shell->menu_.navigation, *rows); };
    }
    ScreenGrid Grid(const ScreenFrame& f) const override {
        if (f.screen != ArchiveTab::FighterScreen) return {};
        const RosterGrid roster = LayOutRosterGrid(ImGui::GetContentRegionAvail().x);
        return {roster.columns + 3, roster.cardHeight * .66f};
    }
    // On the list: the tabs, the pane, the filter as header chips, and the hint bar's shortcuts.
    void Dress(const ScreenFrame& f, GameMenu& menu) const override {
        if (f.screen != ArchiveTab::Screen) return;
        menu.customDetail = ArchiveTab::IsRow(menu.navigation.Focus());
        menu.paneWidth = 380;
        DressReplayTabs(f, menu);
        for (const auto& chip : f.shell.archive_.Chips()) menu.headerChips.push_back({chip, v2::Colors().muted});
        menu.shortcutHints = f.shell.archive_.Hints(f.view, f.screen);
    }
};

const ScreenPanel* ApplicationShell::ScreenOf(const std::string& screen) {
    // No two panels own a screen, so the order they are asked in decides nothing, except that a member's page and its
    // Report page are asked before the room's panel, which owns every screen whose name begins with "room".
    static const PublicRoomsScreens publicRooms{};
    static const RankingsScreens rankings{};
    static const ProfileScreens profile{};
    static const FriendsScreens friends{};
    static const ReplaysScreens replays{};
    static const ArchiveScreens archive{};
    static const PlayerScreens player{};
    static const IdentityScreens identity{};
    static const ScreenPanel* const owners[] = {&publicRooms, &rankings, &profile, &friends, &replays, &archive, &player, &identity, &SettingsOwner(), &OnlineOwner(),
        &WelcomeOwner(), &NewsOwner(), &AwardsOwner(), &NotificationsOwner(), &RoomReportOwner(), &RoomMemberOwner(), &RoomOwner()};
    for (const ScreenPanel* owner : owners)
        if (owner->Owns(screen)) return owner;
    return nullptr;
}
} }
