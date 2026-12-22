// Settings: seven tabs, each a rail of panels. A panel (SettingsPanel) is the
// model: its id, a heading, the one builder of its rows and, for a few, a
// picture beside them. A tab's screen ("tab-gameplay") has one row per panel;
// Select opens the panel as its own screen, the tab and the panel's id
// ("tab-gameplay/defaults"), so Back closes it. Each setting has one panel; a
// link row on another tab names it and goes there. A
// few pages stand on their own (Page): Player from Home and a room's Controls
// row, Controllers from Pad setup, Profile from Home, Sent reports from the
// Support panel, and About (Home's Help & about). Player, Profile and About
// show again rows whose home is a panel, from the same builders, so every row
// keeps its id and the shell's handlers serve both.
#include "ApplicationShell.hxx"
#include "AreaNames.hxx"
#include "CardEditRows.hxx"
#include "FightChatFeed.hxx"
#include "ControllersScreen.hxx"
#include "LineIcons.hxx"
#include "LinkRows.hxx"
#include "MenuRows.hxx"
#include "MusicPanel.hxx"
#include "PlayerCard.hxx"
#include "RowId.hxx"
#include "Theme.hxx"
#include "V2.hxx"
#include "VulkanRows.hxx"
#include "VersionLine.hxx"
#include "WatchedPicture.hxx"
#include "../common/FighterCatalog.hxx"
#include "../common/LocalTime.hxx"
#include "../common/Localization.hxx"
#include "../common/MatchFrameMeter.hxx"
#include "../platform/LocaleWindows.hxx"
#include "../session/TrainingCall.hxx"
#include <imgui.h>
#include <algorithm>
#include <memory>
#include <cfloat>
#include <cmath>
#include <ctime>

namespace sf4e { namespace ui {
namespace {
// The room board's ready-made layouts, by their column (PlayerPreferences::roomColumn),
// and the one a column is nearest: Board first, Balanced, Chat first.
constexpr int RoomPresets[] = {28, 36, 56};
const char* const RoomPresetKeys[] = {"settings.room_preset.board", "settings.room_preset.balanced", "settings.room_preset.chat"};
int RoomPreset(int column) { return column <= 30 ? 0 : column >= 50 ? 2 : 1; }
// Each in-game theme part's row, by netplay::GameThemePart: its id, the words
// under it, and those it shows with no theme found (its name is netplay::GameThemeLabels).
struct GameThemeRow { const char *id, *detail, *none; };
constexpr GameThemeRow GameThemeRows[netplay::GameThemePartCount] = {
    {"game-theme-main-menu", "settings.game_theme_screen_detail", "settings.game_theme_screen_none"},
    {"game-theme-title", "settings.game_theme_screen_detail", "settings.game_theme_screen_none"},
    {"game-theme-chara-select", "settings.game_theme_screen_detail", "settings.game_theme_screen_none"},
    {"game-theme-stage-select", "settings.game_theme_screen_detail", "settings.game_theme_screen_none"},
    {"game-theme-versus", "settings.game_theme_screen_detail", "settings.game_theme_screen_none"},
    {"game-theme-pause-menu", "settings.game_theme_screen_detail", "settings.game_theme_screen_none"},
    {"game-theme-network", "settings.game_theme_screen_detail", "settings.game_theme_screen_none"},
    {"game-theme-edition-marks", "settings.game_theme_screen_detail", "settings.game_theme_screen_none"},
    {"game-theme-buttons", "settings.game_theme_screen_detail", "settings.game_theme_screen_none"},
    {"game-theme-menu-sounds", "settings.game_theme_screen_detail", "settings.game_theme_screen_none"},
    {"game-theme-battle-hud", "settings.game_theme_battle_hud_detail", "settings.game_theme_battle_hud_none"}};
// What a note on a theme (netplay::GameThemeNote) adds to its name, and to the row's words
// when it is the pick: nothing for no note, and none beyond the name for the game having closed on it.
struct GameThemeNoteText { const char *suffix, *detail; };
constexpr GameThemeNoteText GameThemeNotes[] = {
    {nullptr, nullptr},
    {"settings.game_theme_closed", nullptr},
    {"settings.game_theme_mismatch", "settings.game_theme_mismatch_detail"},
    {"settings.game_theme_unreadable", "settings.game_theme_unreadable_detail"},
    {"settings.game_theme_missing", "settings.game_theme_missing_detail"}};
static_assert(sizeof GameThemeNotes / sizeof *GameThemeNotes == static_cast<std::size_t>(netplay::GameThemeNote::PicturesMissing) + 1, "one entry for each note");
// "Automatic" first, then every locale by its own name.
std::vector<MenuChoice> LanguageChoices() {
    std::vector<MenuChoice> choices;
    std::string preference = "auto";
    do {
        choices.push_back({preference, preference == "auto" ? loc::Tf("settings.language.system_with", loc::NativeName(platform::ResolveUiLocale("auto"))) :
            std::string(loc::NativeName(loc::ResolveLocale(preference, {}, {})))});
        preference = std::string(loc::NextPreference(preference, 1));
    } while (preference != "auto" && choices.size() < 64);
    return choices;
}
// When a report was sent, in this PC's time, as 2026-10-09 14:03.
std::string ReportTime(std::int64_t time) {
    const auto text = LocalTime(static_cast<std::uint64_t>(time));
    return text.empty() ? "-" : text;
}
// What a row whose setting cannot change now says instead.
const char* Reason(const ShellView& v) { return v.canEditPreferences ? loc::T("settings.auto_save") : loc::T("settings.leave_room_to_edit"); }
}

// A Settings panel: its id, unique across the tabs, its heading (a locale
// key), the icon on its rail head, the one builder of its rows and, for a
// panel with something to show beside them, its picture. Each is a named
// constant in SettingsScreens::Tabs; its screen is its tab and its id ("tab-interface/screen"), the id the menu walk
// and the journeys open it by.
struct ApplicationShell::SettingsPanel {
    using Build = std::vector<MenuEntry> (*)(ApplicationShell&, const ShellView&);
    using Picture = void (*)(ApplicationShell&, const ShellView&);
    const char* id;
    const char* heading;
    LineIcon icon;
    Build rows;
    Picture picture = nullptr;
};

class ApplicationShell::SettingsScreens final : public ScreenPanel {
    using Shell = ApplicationShell;
    using Entries = std::vector<MenuEntry>;
public:
    struct Tab { const char* screen; const char* label; std::vector<const SettingsPanel*> panels; };
    // The tabs in order, each with its panels in the order its rail shows them.
    static const std::vector<Tab>& Tabs() {
        using I = LineIcon;
        static const SettingsPanel controller{"controller", "settings.group.controller", I::User, &ControllerPanel},
            buttons{"buttons", "settings.group.buttons", I::Adjustments, &ButtonsPanel}, advanced{"advanced", "settings.group.advanced", I::ChartBar, &AdvancedPanel},
            defaults{"defaults", "screen.defaults", I::Flag, &Defaults}, training{"training", "home.training", I::Flame, &Training},
            display{"screen", "settings.group.screen", I::Typography, &ScreenText},
            vulkan{"vulkan", "settings.group.vulkan", I::Palette, &Vulkan}, vulkanOptions{"vulkan-options", "settings.group.vulkan_options", I::Wave, &VulkanOptions},
            matchHud{"match-hud", "settings.match_hud", I::LayoutNavbar, &MatchHud, &MatchHudPicture},
            roomLayout{"room-layout", "settings.group.room_layout", I::LayoutDashboard, &RoomLayout, &RoomLayoutPicture},
            watched{"watched", "settings.group.watched", I::Movie, &Watched, &PictureSpot},
            gameThemes{"game-themes", "settings.group.game_themes", I::Brush, &GameThemeParts}, sounds{"sounds", "settings.group.sounds", I::Volume, &Sounds},
            music{"music", "music.title", I::Music, &Music},
            speech{"speech", "speech.setting", I::Speakerphone, &Speech}, help{"help", "settings.group.help", I::Help, &Help},
            profile{"profile", "home.profile", I::Id, &ProfilePanel, &ProfileCard}, country{"country", "settings.place", I::World, &Country},
            privacy{"privacy", "settings.group.privacy", I::ShieldStar, &Privacy},
            connections{"connections", "settings.group.connections", I::Discord, &Connections}, friends{"friends", "profile.tab.friends", I::Users, &Friends},
            updates{"updates", "screen.updates", I::World, &Updates}, support{"support", "settings.group.support", I::Bug, &Support},
            about{"about", "home.about", I::Info, &AboutRows};
        static const std::vector<Tab> tabs = {
            {"tab-account", "settings.tab.account", {&profile, &country, &privacy, &connections, &friends}},
            {"tab-controls", "settings.tab.controls", {&controller, &buttons, &advanced}},
            {"tab-gameplay", "settings.tab.gameplay", {&defaults, &training}},
            {"tab-interface", "settings.tab.interface", {&display, &matchHud, &roomLayout, &watched, &gameThemes}},
            {"tab-audio", "settings.tab.audio", {&sounds, &music}},
            {"tab-access", "settings.tab.accessibility", {&speech, &help}},
            {"tab-system", "settings.tab.system", {&updates, &vulkan, &vulkanOptions, &support, &about}}};
        return tabs;
    }
    static const Tab* TabOf(const std::string& screen) {
        const std::string tab = SettingsTabOf(screen);
        for (const auto& t : Tabs()) if (tab == t.screen) return &t;
        return nullptr;
    }
    // The built panel a panel's screen or its head's id ("tab-gameplay/defaults")
    // names; null for the tab itself and for any other row (Retry saving).
    static const BuiltPanel* Built(const Shell& s, const std::string& id) {
        const auto slash = id.find('/');
        if (slash == std::string::npos) return nullptr;
        for (const auto& b : s.settingsPanels_) if (id.compare(slash + 1, std::string::npos, b.panel->id) == 0) return &b;
        return nullptr;
    }

    // The pages outside the tabs.
    struct Page { const char* screen; const char* title; SettingsPanel::Build rows; };
    static const Page* PageOf(const std::string& screen) {
        static const Page pages[] = {
            {"player", "player.title", &Controls},
            {"controllers", "controllers.title", &ControllerList},
            {"profile", "profile.title", &ProfilePanel},
            {"card-edit", "card.edit", &CardEdit},
            {card_edit::PinsScreen, "card.pins_row", &CardPins},
            {card_edit::LookingScreen, "card.looking_row", &CardLooking},
            {"main-character", "profile.choose_main_title", &MainCharacters},
            {"sent-reports", "reports.sent_list", &SentReports},
            {"about", "about.title", &About},
            {MusicLibraryScreen, "music.library", &MusicLibrary},
            {MusicMixScreen, "music.mix", &MusicMix}};
        for (const auto& p : pages) if (screen == p.screen) return &p;
        return nullptr;
    }

    // The builders. Each says what its rows are; a tab's panel and a page share them.
    static Entries ControllerPanel(Shell& s, const ShellView& v) {
        return ControllerSettingRows(s.preferences_, v.controller, v.pads, gamepads::LayerPending(s.preferences_.controllerLayer, v.runningControllerLayer),
            v.canChangeController, v.canEditPreferences);
    }
    static Entries ButtonsPanel(Shell& s, const ShellView& v) {
        return ButtonSettingRows(s.preferences_, v.controller, v.inputDevice.type, v.gameplayBrand, v.pads, v.canEditPreferences,
            v.session.room == netplay::RoomState::Idle, v.padLayer);
    }
    static Entries AdvancedPanel(Shell& s, const ShellView& v) {
        const auto& p = s.preferences_;
        return {OnOffValue(p, "lower-input-lag", loc::T("player.lower_input_lag"), loc::T("player.lower_input_lag_detail"), v.canEditPreferences),
            OnOffValue(p, "lower-keyboard-lag", loc::T("player.lower_keyboard_lag"), loc::T("player.lower_keyboard_lag_detail"), v.canEditPreferences)};
    }
    // The game window's own switches, on Screen and text.
    static Entries WindowRows(Shell& s, const ShellView& v) {
        const auto& p = s.preferences_;
        return {OnOffValue(p, "borderless", loc::T("player.borderless"), loc::T("player.borderless_detail"), v.canEditPreferences),
            OnOffValue(p, "actual-size", loc::T("player.actual_size"), loc::T("player.actual_size_detail"), v.canEditPreferences),
            OnOffValue(p, "faster-display", loc::T("player.faster_display"), loc::T("player.faster_display_detail"), v.canEditPreferences),
            OnOffValue(p, "background-play", loc::T("player.background_play"), loc::T("player.background_play_detail"), v.canEditPreferences)};
    }
    // Vulkan (DXVK) and its options (VulkanRows.hxx).
    static VulkanRowsInput VulkanInput(Shell& s, const ShellView& v) { return {s.preferences_, v.dxvk, v.canEditPreferences, Reason(v)}; }
    // A build that carries no DXVK (no SF4E_DXVK_DLL at configure: Status::version is empty, CarriesDxvk) has no Vulkan to switch, so neither panel is shown.
    static Entries Vulkan(Shell& s, const ShellView& v) { if (!CarriesDxvk(v.dxvk)) return {}; auto rows = VulkanRows(VulkanInput(s, v)); for (auto& r : VulkanGpuRows(VulkanInput(s, v))) rows.push_back(std::move(r)); return rows; }
    // System has room for two panels on a 720-line screen (Interface has none): the switch with the GPU rows, then pacing and picture.
    static Entries VulkanOptions(Shell& s, const ShellView& v) { if (!CarriesDxvk(v.dxvk)) return {}; auto rows = VulkanPacingRows(VulkanInput(s, v)); for (auto& r : VulkanImageRows(VulkanInput(s, v))) rows.push_back(std::move(r)); return rows; }
    // The Player page: the name, then the rows of Controls' panels and the window's.
    static Entries Controls(Shell& s, const ShellView& v) {
        Entries rows = {NameRow(s, v)};
        for (const auto build : {&ControllerPanel, &ButtonsPanel, &AdvancedPanel, &WindowRows})
            for (auto& row : build(s, v)) rows.push_back(std::move(row));
        return rows;
    }
    static Entries ControllerList(Shell& s, const ShellView& v) { return ControllerRows(v.padLayer, v.pads, s.preferences_.layoutProfiles, v.canChangeController, v.canEditPreferences); }
    // The flag beside the player's name; Select opens the country picker.
    static MenuEntry CountryRow(Shell& s, const ShellView& v) {
        auto row = Row("country", loc::T("settings.country"), v.canEditPreferences ? loc::T("settings.country_detail") : Reason(v), v.canEditPreferences);
        row.value = CountryPicker::ChoiceText(s.preferences_.country, v.automaticCountry);
        return row;
    }
    // The country and the area they play from, which Left and Right step and Select lists (AreaChoiceTexts).
    static Entries Country(Shell& s, const ShellView& v) {
        auto area = Value("area", loc::T("settings.area"), AreaChoiceText(s.preferences_.area, v.automaticArea),
            v.canEditPreferences ? loc::T("settings.area_detail") : Reason(v), v.canEditPreferences);
        OfferSteps(area, AreaChoiceTexts(v.automaticArea));
        return {CountryRow(s, v), area};
    }
    // The rows Profile and Edit card share.
    static MenuEntry NameRow(Shell& s, const ShellView& v) { return TextRow("name", loc::T("profile.player_name"), s.preferences_.displayName, 31, v.canEditPreferences); }
    static MenuEntry MainRow(Shell& s) {
        const std::string name = selection::FindFighter(s.preferences_.mainFighter)->name;
        auto row = Row("main-character", loc::T("profile.main_character"), loc::Tf("profile.main_character_detail", name));
        row.value = name;
        return row;
    }
    static MenuEntry SteamRow(Shell& s, const ShellView& v) {
        return OnOffValue(s.preferences_, "share-steam", loc::T("profile.share_steam"), loc::T("profile.share_steam_detail"), v.canEditPreferences);
    }
    static MenuEntry RecordRow(const ShellView& v) {
        const auto& record = v.preferences.record;
        auto row = Row("record", loc::T("profile.record"), record.available ? loc::Tf("profile.record_detail", record.wins, record.losses) : loc::T("profile.record_unavailable"));
        row.info = true;
        row.value = record.available ? RecordValue(record) : loc::T("common.unavailable");
        return row;
    }
    static MenuEntry AwardsRow(const ShellView& v) {
        auto row = Row("awards", loc::T("screen.awards"), loc::T("awards.entry_detail"));
        row.value = EarnedCount(v);
        return row;
    }
    static Entries ProfilePanel(Shell& s, const ShellView& v) { return {NameRow(s, v), MainRow(s), RecordRow(v), AwardsRow(v)}; }
    // Edit card (from the Card tab): what the card shows, each row's own page,
    // keyboard or switch, beside the card as others see it. The title and icon
    // are worn on the awards wall, which their rows open. How the player plays
    // and which awards show are CardEditRows. In a room none of it changes.
    static Entries CardEdit(Shell& s, const ShellView& v) {
        const auto measured = CardMeasured(v);
        const card_edit::Context card{s.preferences_, measured, v.canEditPreferences};
        const auto& p = s.preferences_;
        const auto award = [&](const char* label, const char* id, const std::string& worn, bool title) {
            auto row = Row(id, loc::T(label), v.canEditPreferences ? loc::T("card.award_detail") : loc::T("profile.leave_room_to_edit"), v.canEditPreferences);
            const auto found = WornAward(v, worn);
            row.value = found ? (title ? AwardTitle(found) : AwardIconName(*found.family)) : std::string(loc::T("card.none"));
            row.group = loc::T("card.awards");
            return row;
        };
        auto name = NameRow(s, v), flag = CountryRow(s, v), main = MainRow(s);
        if (!v.canEditPreferences) { main.enabled = false; main.detail = loc::T("profile.leave_room_to_edit"); }
        Entries rows = {name, flag, main, award("card.title_row", "card-title", p.wornTitle, true), award("card.icon_row", "card-icon", p.wornIcon, false), card_edit::PinsEntry(card)};
        rows.back().group = loc::T("card.awards");
        for (auto& row : card_edit::PlayEntries(card)) { row.group = loc::T("card.how_heading"); rows.push_back(std::move(row)); }
        rows.push_back(card_edit::SteamEntry(card));
        // A row that opens something says Choose, and a stepped one says nothing for Select (card_edit::PlayEntries).
        for (auto& row : rows) if (row.hint.empty() && !row.adjustable) row.hint = loc::T("menu.choose");
        return rows;
    }
    static Entries CardPins(Shell& s, const ShellView& v) {
        const auto measured = CardMeasured(v);
        return card_edit::PinEntries({s.preferences_, measured, v.canEditPreferences});
    }
    static Entries CardLooking(Shell& s, const ShellView& v) {
        const auto measured = CardMeasured(v);
        return card_edit::LookingEntries({s.preferences_, measured, v.canEditPreferences});
    }
    // What the game measures for the card: the controller, the connection, Windows' area and the counters.
    static card_edit::Measured CardMeasured(const ShellView& v) { return card_edit::MeasuredOf(v, AwardCounters(v)); }
    // A card row's press, saved like any setting. One that passes a limit changes nothing and says why.
    static void CardChanged(Shell& s, const card_edit::Change& change, const netplay::PlayerPreferences& prior) {
        if (change.refusal) { s.Refuse(loc::T(change.refusal)); return; }
        if (!change.changed) return;
        if (!s.preferences_.Valid()) { s.preferences_ = prior; s.error_ = loc::T("error.invalid_value"); return; }
        s.preferencesDirty_ = true; s.saveAt_ = s.clock_.Now() + .45; s.error_.clear();
    }
    static Entries MainCharacters(Shell&, const ShellView& v) {
        Entries rows;
        for (const int id : selection::RosterDisplayOrder) {
            rows.push_back(Row("main-" + std::to_string(id), selection::FindFighter(id)->name,
                v.canEditPreferences ? loc::T("profile.choose_main_detail") : loc::T("profile.leave_room_to_edit"), v.canEditPreferences));
            rows.back().hint = loc::T("menu.hint.save_main");
            rows.back().key = static_cast<std::uint64_t>(id);
        }
        return rows;
    }
    // Create and Defaults edit the same room settings (RoomSetupRows); the title is the page's.
    static Entries Defaults(Shell& s, const ShellView& v) {
        std::string title;
        return s.RoomSetupRows(v, "defaults", v.session.room == netplay::RoomState::Opening, Reason(v), title);
    }
    // How wide the F6 Training controls open (DrawTrainingFlyout).
    static MenuEntry TrainingWidthRow(Shell& s, const ShellView& v) {
        return Value("training-width", loc::T("settings.training_width"), TrainingWidthText(s.preferences_.trainingWidth), loc::T("settings.training_width_detail"), v.canEditPreferences);
    }
    static Entries Training(Shell& s, const ShellView& v) {
        return {OnOffValue(s.preferences_, "training-auto-ready", loc::T("settings.training_auto_ready"),
            loc::Tf("settings.training_auto_ready_detail", room::TrainingCall::ReadyWindowMs / 1000), v.canEditPreferences),
            TrainingWidthRow(s, v)};
    }
    // The watched game's picture, and where it sits and how big (the panel's map also drags it there).
    static Entries Watched(Shell& s, const ShellView& v) {
        const auto& p = s.preferences_;
        const int corners[] = {4, 3, 2, 1};
        const char* sizes[] = {loc::T("size.small"), loc::T("size.standard"), loc::T("size.large")};
        const bool shown = v.CanEditRoomSettings() && p.pictureMode != netplay::PictureOff;
        return {PictureMode(s, v),
            Value("picture-corner", loc::T("settings.picture_corner"), MatchStripAnchorName(corners[p.pictureSpot % 4]), loc::T("settings.picture_corner_detail"), shown),
            Value("picture-size", loc::T("settings.picture_size"), sizes[p.pictureSpot / 4], loc::T("settings.picture_size_detail"), shown)};
    }
    // What leaves this PC: the Steam profile, games played and watched, Discord
    // activity and invitations, problem reports (Select reads what one holds).
    static Entries Privacy(Shell& s, const ShellView& v) {
        const auto& p = s.preferences_;
        auto send = OnOffValue(p, "send-reports", loc::T("reports.setting"),
            loc::Tf("reports.setting_detail", reports::AutomaticPerDay) + "\n\n" + loc::T("reports.payload") + "\n\n" + loc::T("reports.what_is_sent"), v.canEditPreferences);
        send.reading = true;
        return {SteamRow(s, v), OnOffValue(p, "replay-share", loc::T("replays.share"), loc::T("replays.share_detail"), v.canEditPreferences),
            OnOffValue(p, "replay-save-watched", loc::T("replays.save_watched"), loc::T("replays.save_watched_detail"), v.canEditPreferences),
            send};
    }
    // The account linked to the Ember ID leads: ranked games, points, friends, shared replays and tournaments need it, and
    // it may not be the one in the Discord app. The community server is the last row.
    static Entries Connections(Shell& s, const ShellView& v) {
        const auto& p = s.preferences_;
        return {s.identity_.DiscordAccountRow(s.identity_.Discord(v)),
            OnOffValue(p, "presence", loc::T("discord.show_activity"), v.discordStatus, v.canEditPreferences),
            OnOffValue(p, "invites", loc::T("discord.allow_invitations"), p.discordPresence ? loc::T("discord.invitation_detail") : loc::T("discord.enable_first"), v.canEditPreferences && p.discordPresence),
            LinkRow(*platform::FindLink("discord"), v.services, loc::T("discord.server"))};
    }
    // The watched game's picture: Small, Big or Off (PlayerPreferences::pictureMode).
    static MenuEntry PictureMode(Shell& s, const ShellView& v) {
        const char* const names[] = {"size.small", "size.large", "room.v2.picture_none"};
        return Value("watched-picture", loc::T("settings.watched_picture"), loc::T(names[s.preferences_.pictureMode]), loc::T("settings.watched_picture_detail"), v.CanEditRoomSettings());
    }
    static MenuEntry ScaleRow(Shell& s, const ShellView& v) {
        return Value("scale", loc::T("settings.interface_size"), InterfaceSizeText(s.preferences_.interfaceScale), std::string(loc::T("settings.interface_size_detail")) + "\n" + Reason(v), v.canEditPreferences);
    }
    static MenuEntry Tv(Shell& s, const ShellView& v) {
        return Toggle("tv", loc::T("settings.tv_mode"), s.preferences_.tvMode, loc::T("settings.tv_mode_detail"), v.canEditPreferences);
    }
    // A part's theme (PlayerPreferences::gameThemes), from the themes Ember found with that
    // part. A saved theme that is gone shows as the game's own, which is what the game loads.
    static MenuEntry GameTheme(Shell& s, const ShellView& v, netplay::GameThemePart part) {
        const GameThemeRow& r = GameThemeRows[part];
        const auto& themes = v.gameThemes[part];
        const auto& notes = v.gameThemeNotes[part];
        const std::string& theme = s.preferences_.gameThemes[part];
        const bool found = std::find(themes.begin(), themes.end(), theme) != themes.end();
        // A theme the game closed on, or that was refused, stays pickable (its files may be fixed), and says so.
        const auto noteOf = [&](const std::string& name) {
            const auto note = notes.find(name);
            return GameThemeNotes[static_cast<int>(note == notes.end() ? netplay::GameThemeNote::None : note->second)];
        };
        const auto shown = [&](const std::string& name) { const char* suffix = noteOf(name).suffix; return suffix ? loc::Tf(suffix, name) : name; };
        const std::string game = loc::T("settings.game_theme_game");
        // The crash guard covers the battle HUD only, so only that row warns that a broken theme can close the game.
        std::string detail = themes.empty() ? std::string(loc::T(r.none)) : std::string(loc::T(r.detail));
        if (!themes.empty() && part == netplay::GameThemeBattleHud) detail += std::string(" ") + loc::T("settings.game_theme_risk");
        if (found && noteOf(theme).detail) detail = loc::Tf(noteOf(theme).detail, theme);
        auto row = Value(r.id, loc::T(netplay::GameThemeLabels[part]), found ? shown(theme) : game, detail, v.canEditPreferences && !themes.empty());
        // Select lists the game's own and the themes; a pick is the steps to it (OfferSteps).
        std::vector<std::string> labels;
        for (const auto& name : themes) labels.push_back(shown(name));
        labels.insert(labels.begin(), game);
        OfferSteps(row, labels);
        return row;
    }
    static Entries GameThemeParts(Shell& s, const ShellView& v) {
        Entries rows;
        for (int part = 0; part < netplay::GameThemePartCount; ++part) rows.push_back(GameTheme(s, v, static_cast<netplay::GameThemePart>(part)));
        // Each part lists its own themes, so each value would take its own width and the arrows would
        // stand at a different place on every row. They all take the widest part's.
        const auto words = std::make_shared<std::vector<std::string>>();
        for (const auto& row : rows) for (const auto& choice : row.choices) words->push_back(choice.label);
        for (auto& row : rows) row.widthWith = words;
        return rows;
    }
    static Entries MatchHud(Shell& s, const ShellView& v) {
        const auto& p = s.preferences_;
        const char* sizes[] = {loc::T("size.small"), loc::T("size.standard"), loc::T("size.large")};
        return {OnOffValue(p, "hud", loc::T("settings.match_hud"), Reason(v), v.canEditPreferences),
            Value("hud-layout", loc::T("settings.match_hud_layout"), MatchStripLayoutName(p.matchHudLayout), loc::T("settings.match_hud_layout_detail"), v.canEditPreferences),
            Value("hud-name-offset", loc::T("settings.name_offset"), MatchHudNameOffsetText(p.matchHudNameOffset), loc::T("settings.name_offset_detail"), v.canEditPreferences && p.matchHudLayout == 1),
            Value("hud-size", loc::T("settings.match_hud_size"), sizes[(std::max)(0, (std::min)(2, p.matchHudSize))], loc::T("settings.match_hud_size_detail"), v.canEditPreferences),
            Value("hud-position", loc::T("settings.match_hud_position"), MatchStripAnchorName(p.matchHudAnchor), loc::T("settings.match_hud_position_detail"), v.canEditPreferences),
            Value("hud-spacing", loc::T("settings.edge_spacing"), p.matchHudRaised ? loc::T("spacing.raised") : loc::T("spacing.normal"), loc::T("settings.edge_spacing_detail"), v.canEditPreferences),
            OnOffValue(p, "match-frame-meter", loc::T("settings.match_frame_meter"),
                loc::T(match_frame_meter::Allowed(v.room.serverOwned) ? "settings.match_frame_meter_detail" : "settings.match_frame_meter_private"), v.canEditPreferences),
            OnOffValue(p, "class-emblems", loc::T("settings.class_emblems"), loc::T("settings.class_emblems_detail"), v.canEditPreferences)};
    }
    static Entries Sounds(Shell& s, const ShellView& v) {
        const auto& p = s.preferences_;
        return {OnOffValue(p, "ready-sound", loc::T("settings.ready_sound"), loc::T("settings.ready_sound_detail"), v.canEditPreferences),
            Value("ready-volume", loc::T("settings.ready_sound_volume"), std::to_string(p.readySoundVolume) + "%", loc::T("settings.ready_sound_volume_detail"), v.canEditPreferences && p.readySound),
            Row("ready-test", loc::T("settings.ready_sound_test"), loc::T("settings.ready_sound_test_detail"), v.canEditPreferences && p.readySound)};
    }
    // The music player's own pages (MusicPanel.hxx), which the panel's Music settings shows too. The
    // game side holds the choices and answers each request. Audio's Music panel is the player's first page.
    static MusicView MusicOf(const ShellView& v) { return {v.music, v.preferences.music}; }
    static std::string MusicPageOf(const std::string& screen) { return screen == SettingsMusicScreen ? MusicScreen : screen; }
    static Entries Music(Shell&, const ShellView& v) { return MusicRowsOf(MusicOf(v), MusicScreen); }
    static Entries MusicLibrary(Shell&, const ShellView& v) { return MusicRowsOf(MusicOf(v), MusicLibraryScreen); }
    static Entries MusicMix(Shell&, const ShellView& v) { return MusicRowsOf(MusicOf(v), MusicMixScreen); }
    // A press on the music rows, sent to the game side as the panel sends it.
    static bool MusicPress(const ScreenFrame& f, const MenuAction& a, const Submit& submit) {
        if (!IsMusicScreen(MusicPageOf(f.screen))) return false;
        return MusicAct(MusicOf(f.view), [&](const music::Request& request) { return submit(ShellAction{commands::Music{request}}); }, a, f.shell.menu_.navigation);
    }
    // Accessibility's Help links to two settings that help reading but live on
    // Interface: each link row shows its setting's name and value, and Select
    // goes to that row on its panel (Activate).
    struct Link { const char* id; MenuEntry (*target)(Shell&, const ShellView&); };
    static constexpr Link Links[] = {{"goto-scale", &ScaleRow}, {"goto-tv", &Tv}};
    static Entries Help(Shell& s, const ShellView& v) {
        const int key = netplay::ValidPanelKey(s.preferences_.panelKey) ? s.preferences_.panelKey : netplay::DefaultPanelKey;
        Entries rows = {OnOffValue(s.preferences_, "shortcut-hint", loc::T("settings.shortcut_hint"), loc::T("settings.shortcut_hint_detail"), v.canEditPreferences),
            Value("panel-key", loc::T("settings.panel_key"), netplay::PanelKeyName(key), loc::T("settings.panel_key_detail"), v.canEditPreferences)};
        const std::string where = loc::Tf("settings.link_detail", loc::T("settings.tab.interface"), loc::T("settings.group.screen"));
        for (const Link& link : Links) {
            const MenuEntry there = link.target(s, v);
            rows.push_back(Row(link.id, there.label, where));
            rows.back().value = there.value;
            rows.back().readValue = true;
        }
        return rows;
    }
    // Language and size, TV mode, and the game window's own switches. Help's links and the
    // language save's error lead there.
    static constexpr const char* ScreenTextPanel = "tab-interface/screen";
    static Entries ScreenText(Shell& s, const ShellView& v) {
        Entries rows = {s.LanguageRow(), ScaleRow(s, v), Tv(s, v)};
        for (auto& row : WindowRows(s, v)) rows.push_back(std::move(row));
        rows.push_back(OnOffValue(s.preferences_, "menu-artwork", loc::T("settings.menu_artwork"), loc::T("settings.menu_artwork_detail"), v.canEditPreferences));
        return rows;
    }
    // The room board's layout, which its grips also drag (RoomGrips). Its parts:
    // hiding one gives its place to the other, or both to the tables. With the
    // chat panel, its filter, its result lines and its fight chat
    // (FightChatRows). A room leaves all of it open (ShellView::CanEditRoomSettings).
    static Entries RoomLayout(Shell& s, const ShellView& v) {
        const auto& p = s.preferences_;
        const int column = p.roomColumn, split = p.roomSplit;
        const bool open = v.CanEditRoomSettings();
        Entries rows{Value("arrange-column", loc::T("settings.room_column"), std::to_string(column) + "%", loc::T("settings.room_column_detail"), open),
            Value("arrange-split", loc::T("settings.room_split"), std::to_string(split) + " / " + std::to_string(100 - split), loc::T("settings.room_split_detail"), open),
            Value("arrange-preset", loc::T("settings.room_preset"), loc::T(RoomPresetKeys[RoomPreset(column)]), loc::T("settings.room_preset_detail"), open),
            Toggle("arrange-members", loc::T("room.members"), p.roomShowMembers, loc::T("settings.room_show_members_detail"), open),
            Toggle("arrange-chat", loc::T("room.chat"), p.roomShowChat, loc::T("settings.room_show_chat_detail"), open),
            Value("arrange-tables", loc::T("settings.room_tables"), loc::T(p.roomTableGrid ? "settings.room_tables_grid" : "settings.room_tables_list"), loc::T("settings.room_tables_detail"), open),
            Value("arrange-pictures", loc::T("settings.room_pictures"), loc::T(p.roomCharacterPictures ? "settings.room_pictures_characters" : "settings.room_pictures_portraits"), loc::T("settings.room_pictures_detail"), open),
            OnOffValue(p, "chat-filter", loc::T("settings.chat_filter"), loc::T("settings.chat_filter_detail"), open),
            OnOffValue(p, "chat-results", loc::T("settings.chat_results"), loc::T("settings.chat_results_detail"), open)};
        const auto fight = FightChatRows(p.fightChat, open);
        rows.insert(rows.end(), fight.begin(), fight.end());
        rows.push_back(Row("arrange-reset", loc::T("settings.room_layout_reset"), loc::T("settings.room_layout_reset_detail"), open));
        return rows;
    }
    static Entries Speech(Shell& s, const ShellView& v) { return s.AccessibilityRows(v); }
    // Appear offline, the friend code and Turn off friends (FriendsPanel), which the panel itself answers.
    static Entries Friends(Shell& s, const ShellView& v) { return s.friends_.SettingsRows(v); }
    // Newest first: when, how it went, and the ID the report service gave it.
    static Entries SentReports(Shell&, const ShellView& v) {
        Entries rows;
        const auto& sent = v.services.sentReports;
        // An unreadable record says so first: it is why nothing goes without asking.
        if (!v.services.sentReadable) rows.push_back(InfoRow("sent-unreadable", loc::T("reports.history_unreadable"), "", loc::T("reports.history_unreadable_detail")));
        for (std::size_t i = sent.size(); i-- > 0;)
            rows.push_back(InfoRow("sent-" + std::to_string(i), ReportTime(sent[i].time), ReportStatusLabel(sent[i].status),
                std::string(loc::T(sent[i].kind == "problem" ? "reports.row" : "reports.crash_report")) + "\n\n" + ReportRecordText(sent[i])));
        if (rows.empty()) rows.push_back(InfoRow("sent-none", loc::T("reports.none"), "", loc::T("reports.none_detail")));
        return rows;
    }
    // The service message, on the row whose actions asked for it; its own words otherwise.
    static std::string Outcome(const ShellView& v, std::initializer_list<platform::ServiceAction> own, std::string idle) {
        for (const auto action : own) if (v.services.lastAction == action && !v.services.message.empty()) return v.services.message;
        return idle;
    }
    static Entries Updates(Shell& s, const ShellView& v) {
        using platform::ServiceAction;
        s.channelPick_.Settle(v.services.channel, v.services.pending);
        // The version on this PC and the channel its update checks use, as Home's
        // corner shows them, above the check itself; the build in its pane.
        Entries rows = {InfoRow("version", loc::T("updates.installed_version"), VersionLine(InstalledVersion(v)),
                v.build.empty() ? std::string(loc::T("updates.installed_version_detail")) : loc::Tf("about.version_detail", v.build)),
            ChannelRow(v.services.channel, &s.channelPick_, v.services.pending),
            Row("updates", loc::T("updates.check"), Outcome(v, {ServiceAction::CheckUpdates, ServiceAction::InstallUpdate, ServiceAction::OpenRecovery}, loc::T("about.updates_detail")), !v.services.pending),
            // Saved on its own, as the language is: it is no room or fighter preference.
            Toggle("launch-update-check", loc::T("settings.update_check"), s.launchCheck_,
                s.launchCheckSaveError_.empty() ? std::string(loc::T("settings.update_check_detail")) : s.launchCheckSaveError_)};
        // The found release, as the launch question offers it: the game closes and the Updates window installs it.
        if (const auto& offer = v.services.offer)
            rows.push_back(ConfirmRow("update-now", loc::T("updates.launch_now"),
                v.canEditPreferences ? loc::Tf("updates.launch_text", offer->tag, InstalledVersion(v)) : std::string(loc::T("about.leave_room_first")), v.canEditPreferences && !v.services.pending));
        if (v.network == netplay::NetworkAvailability::Unavailable)
            rows.push_back(ConfirmRow("recovery", loc::T("about.open_recovery"),
                v.canEditPreferences ? loc::T("about.open_recovery_detail") : loc::T("about.leave_room_first"), v.canEditPreferences && !v.services.pending));
        return rows;
    }
    static Entries Support(Shell&, const ShellView& v) {
        using platform::ServiceAction;
        auto sent = Row("sent-reports", loc::T("reports.sent_list"), loc::T("reports.sent_list_detail"));
        sent.value = std::to_string(v.services.sentReports.size());
        Entries rows = {Row("diagnostics", loc::T("about.export_diagnostics"), Outcome(v, {ServiceAction::ExportDiagnostics}, loc::T("about.export_diagnostics_detail")), !v.services.pending),
            sent, Row("problem-report", loc::T("reports.problem"), loc::T("reports.problem_detail"), !v.services.pending)};
        // Ember's links follow the report, in the table's order (Links.hxx).
        for (const auto& link : platform::Links) rows.push_back(LinkRow(link, v.services));
        return rows;
    }
    // The controls, credits and licence are longer than the detail pane, so
    // Select opens them in a reader a pad or keyboard can scroll.
    static Entries AboutRows(Shell&, const ShellView& v) {
        const auto reading = [](MenuEntry e) { e.reading = true; return e; };
        return {reading(Row("help", loc::T("about.controls"), std::string(loc::T("about.controls_detail")) + "\n\n" + loc::T("about.controls_keyboard"))),
            reading(Row("credits", loc::T("about.ember"), loc::Tf("about.ember_detail", v.build))),
            reading(Row("font", loc::T("about.font_license"), FontLicense()))};
    }
    // Home's Help & about: the System tab's rows on one page, in its old order
    // (about, support with Ember's links, updates); Sent reports joined it from Support.
    static Entries About(Shell& s, const ShellView& v) {
        Entries rows = AboutRows(s, v);
        const Entries support = Support(s, v), updates = Updates(s, v);
        rows.insert(rows.end(), support.begin(), support.end());
        rows.insert(rows.end(), updates.begin(), updates.end());
        return rows;
    }

    // The pictures beside a panel's rows. The Profile panel shows the profile card
    // (the L tag) as others will see it.
    static void ProfileCard(Shell&, const ShellView&) {
        ImGui::Dummy(ImVec2(0, 8 * Scale()));
        const auto p = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(0, v2::Tag(ImGui::GetWindowDrawList(), p, ImGui::GetContentRegionAvail().x, MenuPlayerCard().profile, v2::TagSize::L)));
    }
    static void HudStrip(const netplay::PlayerPreferences& p) {
        MatchStripView preview;
        preview.names[0] = loc::T("settings.player_one");
        preview.names[1] = loc::T("settings.player_two");
        preview.pingMs = 68; preview.rollbackFrames = 2; preview.appliedDelay = 3;
        preview.size = p.matchHudSize; preview.raised = p.matchHudRaised; preview.anchor = p.matchHudAnchor; preview.layout = p.matchHudLayout; preview.nameOffset = p.matchHudNameOffset;
        preview.spectators = 2;
        DrawMatchStripPreview(preview);
    }
    // The match HUD, and where it sits: drag it to another place, or click one.
    static void MatchHudPicture(Shell& s, const ShellView& v) {
        auto& p = s.preferences_;
        HudStrip(p);
        if (!v.canEditPreferences) return;
        ImGui::Dummy(ImVec2(0, 8 * Scale()));
        const int picked = v2::SpotMap("##hud-spot", {{.5f, .88f}, {.16f, .88f}, {.84f, .88f}, {.16f, .12f}, {.84f, .12f}, {.5f, .12f}}, p.matchHudAnchor, {.26f, .1f});
        if (picked >= 0 && picked != p.matchHudAnchor) { p.matchHudAnchor = picked; s.preferencesDirty_ = true; s.saveAt_ = s.clock_.Now() + .45; }
    }
    // Where the watched game's picture sits and how big, on a small screen. The
    // corners in pictureSpot's order: top right, top left, bottom right, bottom left.
    static void PictureSpot(Shell& s, const ShellView& v) {
        auto& p = s.preferences_;
        const float share = WatchedPictureShareFor(p.pictureSpot), c = share * .5f + .03f;
        const int corner = p.pictureSpot % 4;
        const int picked = v2::SpotMap("##picture-spot", {{1 - c, c}, {c, c}, {1 - c, 1 - c}, {c, 1 - c}}, corner, {share, share});
        if (picked >= 0 && picked != corner && v.CanEditRoomSettings()) { p.pictureSpot = p.pictureSpot / 4 * 4 + picked; s.preferencesDirty_ = true; s.saveAt_ = s.clock_.Now() + .45; }
    }
    // The room board as the layout arranges it, with the grips that drag it
    // while its rows are open.
    static void RoomLayoutPicture(Shell& s, const ShellView& v) { s.DrawRoomLayoutPreview(v.CanEditRoomSettings()); }

    // A tab's screen: its panels built once for the frame, then a row per
    // panel, or the open panel's own rows.
    static Entries TabRows(Shell& s, const ShellView& v, const Tab& tab, const std::string& screen) {
        auto& built = s.settingsPanels_;
        built.clear();
        for (const SettingsPanel* panel : tab.panels) {
            auto rows = panel->rows(s, v);
            if (rows.empty()) continue;
            built.push_back({panel, std::move(rows)});
            for (auto& row : built.back().rows) row.group = loc::T(panel->heading);
        }
        if (screen != tab.screen) {
            const BuiltPanel* open = Built(s, screen);
            if (!open) return {};
            // Left on a row it does not change goes back to the rail.
            Entries rows = open->rows;
            for (auto& row : rows) if (!row.adjustable || !row.enabled) row.side = MenuSide::LeftBacks;
            return rows;
        }
        Entries heads;
        for (const auto& b : built) {
            // The head says what its panel holds: its first values, and every row's name in its detail.
            std::string summary, names;
            int values = 0;
            for (const auto& row : b.rows) {
                names += (names.empty() ? "" : " \xC2\xB7 ") + row.label;
                // A value that is not set ("-": no friend code yet) is left out, and a switch says what it switches: "Show activity: On".
                if (row.info || row.value.empty() || row.value == "-" || values >= 3) continue;
                ++values;
                summary += (summary.empty() ? "" : " \xC2\xB7 ") + (row.toggle != MenuSwitch::None ? row.label + ": " + row.value : row.value);
            }
            heads.push_back(Row(screen + "/" + b.panel->id, loc::T(b.panel->heading), names));
            heads.back().value = summary;
            heads.back().hint = loc::T("settings.panel.open_action");
            // Its rows show beside the rail already; Right steps into them, as Select does.
            heads.back().side = MenuSide::RightSelects;
        }
        return heads;
    }
    static void DrawBoard(Shell& shell, const ShellView& v, const Entries& entries, MenuNavigation& nav, MenuAction& action, float height, const MenuVisualFeedback& feedback);

    bool Owns(const std::string& screen) const override {
        return TabOf(screen) || PageOf(screen) || screen == CountryPicker::Screen;
    }
    Entries Rows(const ScreenFrame& f, bool, std::string& title) const override {
        auto& s = f.shell;
        if (const Tab* tab = TabOf(f.screen)) {
            title = loc::T("home.settings");
            return TabRows(s, f.view, *tab, f.screen);
        }
        if (f.screen == CountryPicker::Screen) return CountryRows(s, f.view, title);
        const Page& page = *PageOf(f.screen);
        title = loc::T(page.title);
        return page.rows(s, f.view);
    }
    // The letters board, where the language's initials fit a grid. A typed
    // letter goes to its first country, and the board shows that letter's.
    static Entries CountryRows(Shell& s, const ShellView& v, std::string& title);
    // The failed language save is about the row on the Interface tab (Screen
    // and text), so it speaks there only; every report the shell puts
    // after the panels' word outranks it.
    void Status(const ScreenFrame& f, std::string& status, Tone& tone) const override {
        const auto& error = f.shell.languageSaveError_;
        if (!error.empty() && f.screen == ScreenTextPanel) { status = error; tone = Tone::Error; }
    }
    bool Activate(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override {
        if (MusicPress(f, a, submit)) return true;
        for (const Link& link : Links)
            if (a.id == link.id) {
                f.shell.ShowTab(ScreenTextPanel);
                f.shell.menu_.navigation.Prefer(link.target(f.shell, f.view).id);
                return true;
            }
        if (FriendsPanel::SettingsRow(a.id) && f.shell.friends_.Activate(f.view, a, f.shell.menu_.navigation, submit)) return true;
        return CardActivate(f, a);
    }
    bool Adjust(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override { return MusicPress(f, a, submit) || CardAdjust(f, a); }
    bool Choose(const ScreenFrame& f, const MenuAction& a, const Submit& submit) const override { return MusicPress(f, a, submit); }
    // Left or Right on the card's rows (CardEditRows), while the preferences can change.
    bool CardAdjust(const ScreenFrame& f, const MenuAction& a) const {
        if (!card_edit::OnCardScreen(f.screen) || !card_edit::Owns(a.id)) return false;
        if (!f.view.canEditPreferences) return true;
        auto& s = f.shell;
        const auto prior = s.preferences_;
        CardChanged(s, card_edit::Adjust(s.preferences_, CardMeasured(f.view), a.id, a.delta), prior);
        return true;
    }
    // Select on the card's rows: the two that open a page, and the switches, which it flips.
    static bool CardActivate(const ScreenFrame& f, const MenuAction& a) {
        if (!card_edit::OnCardScreen(f.screen) || !card_edit::Owns(a.id)) return false;
        auto& s = f.shell;
        if (a.id == card_edit::PinsRow || a.id == card_edit::LookingRow) { s.menu_.navigation.Push(a.id); return true; }
        if (!f.view.canEditPreferences) return true;
        const auto prior = s.preferences_;
        CardChanged(s, card_edit::Press(s.preferences_, CardMeasured(f.view), a.id), prior);
        return true;
    }
    bool ReportsSave(const std::string& screen) const override {
        // About and the sent reports have no Saved line.
        return Owns(screen) && screen != "about" && screen != "sent-reports";
    }
    void Dress(const ScreenFrame& f, GameMenu& menu) const override {
        const auto& s = f.shell;
        if (f.screen == CountryPicker::Screen) {
            // The header names the choice in use; a typed letter goes to a country, so letters are no shortcuts here.
            menu.headerChips.push_back({CountryPicker::ChoiceText(s.preferences_.country, f.view.automaticCountry), v2::Colors().accentLight});
            menu.typesText = true;
        }
        const Tab* tab = TabOf(f.screen);
        if (!tab) return;
        // The Friends panel's chips (Appearing offline, not updated) show on it as on the tab.
        if (f.rows && f.screen == FriendsPanel::SettingsScreen) f.shell.friends_.Dress(f.view, f.screen, *f.rows, menu);
        // Settings · Tab, and · Panel while one is open.
        menu.eyebrow = std::string(loc::T("home.settings")) + " \xC2\xB7 " + loc::T(tab->label);
        if (const BuiltPanel* open = Built(s, f.screen)) menu.eyebrow += std::string(" \xC2\xB7 ") + loc::T(open->panel->heading);
        if (f.screen != tab->screen) menu.backHint = loc::T("settings.panel.close_action");
        for (const auto& t : Tabs()) {
            if (t.screen == tab->screen) menu.tab = static_cast<int>(menu.tabs.size());
            menu.tabs.push_back({t.screen, loc::T(t.label)});
        }
    }
    GameMenu::Body Body(const ScreenFrame& f) const override {
        Shell* s = &f.shell; const ShellView* v = &f.view;
        if (SettingsTab(f.screen))
            return [s, v](const std::vector<MenuEntry>& e, MenuNavigation& n, MenuAction& a, float h, const MenuVisualFeedback& fb) { DrawBoard(*s, *v, e, n, a, h, fb); };
        if (f.screen == CountryPicker::Screen && s->countryPicker_.Lettered())
            return [s, v](const std::vector<MenuEntry>& e, MenuNavigation& n, MenuAction& a, float, const MenuVisualFeedback&) { s->countryPicker_.DrawBoard(e, n, a, v->automaticCountry); };
        return {};
    }
    GameMenu::Card Card(const ScreenFrame& f, double) const override {
        Shell* s = &f.shell; const ShellView* v = &f.view;
        if (f.screen == CountryPicker::Screen)
            return [s, v](const MenuEntry& e, ImVec2 min, ImVec2 max) { return s->countryPicker_.DrawRow(e, v->automaticCountry, min, max); };
        // Each family on the pins page stands on its tier's plate.
        if (f.screen == card_edit::PinsScreen)
            return [v](const MenuEntry& e, ImVec2 min, ImVec2 max) { return card_edit::DrawPinRow(e, AwardCounters(*v), min, max); };
        // The main-character grid is fighter select's.
        if (f.screen == "main-character")
            return [v](const MenuEntry& e, ImVec2 min, ImVec2 max) {
                if (e.id.compare(0, 5, "main-") != 0) return false;
                const int id = static_cast<int>(e.key);
                DrawMainPortrait(id, id == v->preferences.mainFighter, min, max);
                return true;
            };
        return {};
    }
    ScreenGrid Grid(const ScreenFrame& f) const override {
        if (f.screen != "main-character") return {};
        const RosterGrid roster = LayOutRosterGrid(ImGui::GetContentRegionAvail().x);
        return {roster.columns, roster.cardHeight};
    }
    GameMenu::Detail Detail(const ScreenFrame& f) const override {
        Shell* s = &f.shell; const ShellView* v = &f.view;
        const std::string screen = f.screen;
        // A tab's panel shows its picture whichever of its rows a reader reads.
        if (SettingsTab(screen))
            return [s, v](const std::string& id) {
                for (const auto& b : s->settingsPanels_)
                    if (b.panel->picture && std::any_of(b.rows.begin(), b.rows.end(), [&](const MenuEntry& e) { return e.id == id; })) { b.panel->picture(*s, *v); return; }
            };
        // Edit card and its pages show the card as others see it, with each change before it is saved.
        if (card_edit::OnCardScreen(screen))
            return [s, v](const std::string&) {
                const auto card = ProfilePanel::OwnPanel(*v, s->preferences_);
                const auto p = ImGui::GetCursorScreenPos();
                const float width = ImGui::GetContentRegionAvail().x;
                const float height = DrawOtherCard(ImGui::GetWindowDrawList(), {p, ImVec2(p.x + width, p.y)}, card);
                ImGui::Dummy(ImVec2(width, height));
            };
        if (screen == "profile" || screen == "main-character")
            return [v, screen](const std::string& id) {
                const auto chosen = screen == "main-character" ? RowKey<int>(id, "main-") : std::nullopt;
                const int fighter = chosen.value_or(v->preferences.mainFighter);
                const auto space = ImGui::GetContentRegionAvail();
                const float size = (std::min)(220 * Scale(), (std::min)(space.x, space.y - 12 * Scale()));
                if (size >= 48 * Scale()) {
                    const auto p = ImGui::GetCursorScreenPos();
                    DrawCharacterPortrait(fighter, p, ImVec2(p.x + size, p.y + size));
                    ImGui::Dummy(ImVec2(size, size));
                }
            };
        if (screen == "controllers")
            return [s, v](const std::string& id) {
                const auto pad = std::find_if(v->pads.begin(), v->pads.end(), [&](const gamepads::PadView& p) { return id == "pad-" + std::to_string(p.id); });
                if (pad != v->pads.end()) DrawControllerDetail(*pad, s->preferences_.buttonPrompts);
            };
        return {};
    }
};

std::vector<MenuEntry> ApplicationShell::SettingsScreens::CountryRows(Shell& s, const ShellView& v, std::string& title) {
    auto& picker = s.countryPicker_;
    auto& nav = s.menu_.navigation;
    const auto build = [&](const std::string& letter) {
        return picker.Lettered() ? picker.BoardRows(s.preferences_.country, v.automaticCountry, v.canEditPreferences, letter) :
            picker.Rows(s.preferences_.country, v.automaticCountry, v.canEditPreferences);
    };
    title = loc::T("settings.country");
    auto rows = build(nav.Focus());
    if (!nav.Editing())
        for (const ImWchar typed : ImGui::GetIO().InputQueueCharacters) {
            const auto row = picker.Jump(typed, nav.Focus());
            if (row.empty()) continue;
            if (picker.Lettered()) rows = build(row);
            nav.Focus(row, rows);
        }
    return rows;
}

const ScreenPanel& ApplicationShell::SettingsOwner() {
    static const SettingsScreens settings{};
    return settings;
}
bool ApplicationShell::SettingsTab(const std::string& screen) { return screen.compare(0, 4, "tab-") == 0; }
std::string ApplicationShell::SettingsTabOf(const std::string& screen) { return screen.substr(0, screen.find('/')); }
void ApplicationShell::ShowTab(const std::string& screen) {
    auto& nav = menu_.navigation;
    const std::string tab = SettingsTabOf(screen);
    // The tab shown leaves with the panel open on it; at the root the tab is pushed.
    nav.Replace(tab, SettingsTabOf(nav.Screen()) != nav.Screen() ? 2 : 1);
    if (tab == screen) return;
    nav.Prefer(screen);
    nav.Push(screen);
}

MenuEntry ApplicationShell::LanguageRow() const {
    const auto value = languagePreference_ == "auto" ? loc::Tf("settings.language.system_with", loc::NativeName(loc::Active())) :
        std::string(loc::NativeName(loc::ResolveLocale(languagePreference_, {}, {})));
    auto row = Value("language", loc::T("settings.language"), value, languageSaveError_.empty() ? std::string(loc::T("settings.language.detail")) : languageSaveError_, true);
    // Select lists the languages by their own names; browsing them changes nothing.
    row.choices = LanguageChoices();
    row.chosen = languagePreference_;
    return row;
}

bool ApplicationShell::AdjustSetting(netplay::PlayerPreferences& p, const MenuAction& a) {
    using namespace netplay;
    const auto clamp = [](int value, int least, int most) { return (std::max)(least, (std::min)(most, value)); };
    const std::string& id = a.id;
    if (AdjustFightChat(id, a.delta, p.fightChat)) return true;
    if (id == "hud-layout") p.matchHudLayout = clamp(p.matchHudLayout + a.delta, 0, 1);
    else if (id == "hud-name-offset") p.matchHudNameOffset = clamp(p.matchHudNameOffset + 2 * a.delta, -MaxMatchHudNameOffset, MaxMatchHudNameOffset);
    else if (id == "panel-key") p.panelKey = netplay::StepPanelKey(p.panelKey, a.delta);
    else if (id == "hud-size") p.matchHudSize = clamp(p.matchHudSize + a.delta, 0, 2);
    else if (id == "hud-position") p.matchHudAnchor = clamp(p.matchHudAnchor + a.delta, 0, MaxMatchHudAnchor);
    else if (id == "hud-spacing") p.matchHudRaised = a.delta > 0;
    else if (id == "arrange-column") p.roomColumn = clamp(p.roomColumn + RoomColumnStep * a.delta, MinRoomColumn, MaxRoomColumn);
    else if (id == "arrange-split") p.roomSplit = clamp(p.roomSplit + RoomSplitStep * a.delta, MinRoomSplit, MaxRoomSplit);
    else if (id == "arrange-preset") p.roomColumn = RoomPresets[clamp(RoomPreset(p.roomColumn) + a.delta, 0, 2)];
    else if (id == "arrange-members") p.roomShowMembers = a.delta > 0;
    else if (id == "arrange-chat") p.roomShowChat = a.delta > 0;
    else if (id == "arrange-tables") p.roomTableGrid = a.delta > 0;
    else if (id == "arrange-pictures") p.roomCharacterPictures = a.delta > 0;
    else if (id == "tv") p.tvMode = a.delta > 0;
    else if (id == "area") p.area = p.area.Stepped(a.delta);
    else if (id == "picture-corner") p.pictureSpot = p.pictureSpot / 4 * 4 + (p.pictureSpot % 4 + 4 + a.delta) % 4;
    else if (id == "picture-size") p.pictureSpot = p.pictureSpot % 4 + 4 * clamp(p.pictureSpot / 4 + a.delta, 0, 2);
    else if (id == "watched-picture") p.pictureMode = clamp(p.pictureMode + a.delta, PictureSmall, PictureOff);
    else if (id == "ready-volume") p.readySoundVolume = clamp(p.readySoundVolume + 10 * a.delta, 10, 100);
    else if (id == "training-width") p.trainingWidth = TrainingWidthStepped(p.trainingWidth, a.delta);
    // Stepped on the 0.05 grid, so a value reached by stepping down is exactly the one the range and the save check.
    else if (id == "scale") p.interfaceScale = (std::max)(MinInterfaceScale, (std::min)(MaxInterfaceScale, std::round((p.interfaceScale + InterfaceScaleStep * a.delta) / InterfaceScaleStep) * InterfaceScaleStep));
    else return false;
    return true;
}

bool ApplicationShell::AdjustGameTheme(netplay::PlayerPreferences& p, const ShellView& v, const MenuAction& a) {
    for (int part = 0; part < netplay::GameThemePartCount; ++part) {
        if (a.id != GameThemeRows[part].id) continue;
        auto names = v.gameThemes[part];
        names.insert(names.begin(), std::string()); // the game's own (empty) first
        Step(p.gameThemes[part], names, a.delta);
        return true;
    }
    return false;
}

// A Settings tab, as the design's board: the rail of panels on the left
// (360 px wide with all closed, 220 while one is open), the panel's rows in a
// section beside it with its picture, and the focused row's words under them.
// Narrow, the rail and the open panel each take the whole width in turn.
void ApplicationShell::SettingsScreens::DrawBoard(Shell& shell, const ShellView& v, const std::vector<MenuEntry>& entries, MenuNavigation& nav, MenuAction& action,
    float height, const MenuVisualFeedback& feedback) {
    const float s = Scale(), width = ImGui::GetContentRegionAvail().x, font = ImGui::GetFontSize();
    const auto& c = v2::Colors();
    auto* d = ImGui::GetWindowDrawList();
    const auto& panels = shell.settingsPanels_;
    const std::string& screen = nav.Screen(), tab = SettingsTabOf(screen), focus = nav.Focus();
    const bool open = tab != screen, narrow = v2::Narrow(ImGui::GetWindowWidth(), s), changed = focus != shell.settingsFocus_;
    shell.settingsFocus_ = focus;
    // The panel shown is the open one, else the head the pad is about (Row);
    // none while another row (Retry saving) has the focus.
    const BuiltPanel* shown = Built(shell, open ? screen : nav.Row());

    v2::Box body{ImGui::GetCursorScreenPos(), ImVec2(ImGui::GetCursorScreenPos().x + width, ImGui::GetCursorScreenPos().y + height)};
    v2::CutTop(body, 0, 8 * s);
    // The rail: a head per panel with its icon, name, and while all are closed
    // its summary and state word. The heading gives way last: the state word
    // drops first (from every head, so the column stays even), then a heading
    // too wide for its room wraps and its head grows (v2::Heading).
    if (!narrow || !open) {
        const v2::Box rail = v2::CutLeft(body, narrow ? width : (open ? 220 : 360) * s, 16 * s);
        const float x = rail.min.x + 48 * s, size = (open ? 16 : 20) * s;
        const char* state = loc::T("settings.panel.closed");
        float sw = open ? 0 : FLT_MAX;
        for (const auto& p : panels) sw = (std::min)(sw, v2::HeadWord(loc::T(p.panel->heading), size, state, rail.max.x - 10 * s - x, 10 * s));
        const float room = rail.max.x - 10 * s - x - (sw > 0 ? sw + 10 * s : 0);
        float y = rail.min.y;
        for (const auto& panel : panels) {
            const char* heading = loc::T(panel.panel->heading);
            MenuEntry head;
            head.id = tab + "/" + panel.panel->id;
            const std::string& id = head.id;
            const bool isOpen = open && &panel == shown, focused = !open && id == focus;
            const float grows = v2::HeadingHeight(heading, room, size) - size;
            const v2::Box h{ImVec2(rail.min.x, y), ImVec2(rail.max.x, y + (open ? 52 : 64) * s + grows)};
            y = h.max.y + 8 * s;
            ReportMenuCard(id.c_str(), h.min, h.max);
            const auto [pressed, hovered] = PressEntry(nav, entries, head, h, action, false, {}, false);
            if (pressed) {
                if (!open) { nav.Focus(id, entries); action = nav.Choose(entries); }
                else action = isOpen ? MenuAction{MenuAction::Back} : MenuAction{MenuAction::Shortcut, id};
            }
            d->AddRectFilled(h.min, h.max, focused || isOpen ? c.header : hovered ? c.hover : v2::PanelGround(), 4 * s);
            d->AddRect(h.min, h.max, isOpen ? c.accentLight : c.border, 4 * s, 0, s);
            if (isOpen) d->AddRectFilled(h.min, ImVec2(h.min.x + 4 * s, h.max.y), c.accent, 4 * s, ImDrawFlags_RoundCornersLeft);
            // The panel's icon on its tile: Ember and filled while open.
            const ImVec2 a(h.min.x + 10 * s, h.min.y + (h.H() - 28 * s) * .5f), tileEnd(a.x + 28 * s, a.y + 28 * s);
            if (isOpen) d->AddRectFilled(a, tileEnd, c.accent, 4 * s);
            else d->AddRect(a, tileEnd, c.muted, 4 * s, 0, s);
            DrawLineIcon(d, panel.panel->icon, ImVec2(a.x + 5 * s, a.y + 5 * s), 18 * s, isOpen ? c.ink : c.text);
            if (open) v2::Heading(d, ImVec2(x, h.min.y + (h.H() - size - grows) * .5f), room, heading, size, c.text);
            else {
                if (sw > 0) v2::Text(d, ImVec2(h.max.x - 10 * s - sw, h.min.y + (h.H() - font) * .5f), sw, state, font, c.muted);
                v2::Heading(d, ImVec2(x, h.min.y + 10 * s), room, heading, size, c.text);
                // The summary is a preview of the panel's values (the player's name among them), cut where it must be.
                const auto row = std::find_if(entries.begin(), entries.end(), [&](const MenuEntry& e) { return e.id == id; });
                if (row != entries.end()) v2::Text(d, ImVec2(x, h.min.y + 36 * s + grows), room, row->value, 14 * s, c.muted, nullptr, false, false);
            }
            if (focused) v2::Focus(d, h.min, h.max);
        }
    }
    if (narrow && !open) return;

    // The section and, under it, the focused row's words (the panel's while closed).
    const MenuEntry* words = nullptr;
    for (const auto& e : entries) if (e.id == focus) words = &e;
    // The words' bar: the design's height, taller when they wrap past it. A
    // row Select opens in the reader (the controls, credits, font licence)
    // shows only its first paragraph here; the whole text waits for Select.
    const std::string detail = !words ? std::string() : words->reading ? words->detail.substr(0, words->detail.find('\n')) : words->detail;
    const float wrapped = words ? v2::WordsHeight(body.W(), detail) : 0;
    const v2::Box bar = v2::CutBottom(body, (std::max)((ImGui::GetIO().DisplaySize.y / s <= 720 ? 52 : 74) * s, wrapped), 8 * s);
    v2::Words(d, bar, words ? words->label : std::string(), detail, true);
    if (!shown) return;
    v2::Box section = v2::Panel(d, body, loc::T(shown->panel->heading), loc::T(open ? "settings.panel.open" : "settings.preview"), open);

    // The picture, beside the rows, for a panel with something to show.
    if (shown->panel->picture && !narrow && section.W() >= 760 * s) {
        const v2::Box pv = v2::CutRight(section, 380 * s);
        v2::SectionHeading(d, ImVec2(pv.min.x, pv.min.y + 12 * s), loc::T("settings.preview"));
        ImGui::SetCursorScreenPos(ImVec2(pv.min.x, pv.min.y + 32 * s));
        ImGui::BeginChild("settings preview", ImVec2(pv.W() - 12 * s, pv.H() - 44 * s), 0, ImGuiWindowFlags_NoNavInputs);
        shown->panel->picture(shell, v);
        ImGui::EndChild();
    }
    // The rows: on the Ember rule while the panel is open, dimmed while it is only shown.
    if (open) d->AddRectFilled(section.min, ImVec2(section.min.x + 3 * s, section.max.y), c.accent);
    const v2::Box list = v2::Inset(section, 12 * s, 8 * s);
    ImGui::SetCursorScreenPos(list.min);
    // A long panel's scrollbar stands in the section's margin right of the
    // rows, so it never covers the focus mark's right edge.
    ImGui::BeginChild("settings rows", ImVec2(section.max.x - list.min.x, list.H()), 0, ImGuiWindowFlags_NoNavInputs);
    const float rowWidth = (std::min)(list.W(), ImGui::GetContentRegionAvail().x);
    // The open panel's rows are the screen's entries: its values offered, and
    // the shell's own (Retry saving). A panel only shown draws its rows as built.
    for (const MenuEntry& e : open ? entries : shown->rows) {
        const auto p = ImGui::GetCursorScreenPos();
        // While closed a row opens its panel; while open its value's ends step it, anything else on it is Select.
        const auto row = shell.menu_.DrawBoardRow(entries, e, p, rowWidth, action, {list, open && feedback.Enabled(e), open && e.id == focus && changed, open});
        if (row.hit.pressed && !open) action = {MenuAction::Shortcut, tab + "/" + shown->panel->id};
        ImGui::SetCursorScreenPos(ImVec2(p.x, row.box.max.y + 4 * s));
    }
    ImGui::EndChild();
}
} }
