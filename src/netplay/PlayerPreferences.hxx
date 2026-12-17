#pragma once
#include <array>
#include <cstdio>
#include <string>
#include <map>
#include <utility>
#include <vector>
#include "../common/ButtonPrompts.hxx"
#include "../common/BackdropMode.hxx"
#include "../common/ChoiceTable.hxx"
#include "../common/Area.hxx"
#include "../common/ButtonLayoutTypes.hxx"
#include "../common/Country.hxx"
#include "../common/GameCatalog.hxx"
#include "../common/InputDelay.hxx"
#include "../common/MusicChoices.hxx"
#include "../common/ProductIdentity.hxx"
#include "../common/QuickChat.hxx"
#include "../common/RoomRules.hxx"
#include "ProfileRecord.hxx"
#include "SettingsGuard.hxx"
#include "SpeechPreferences.hxx"
#include "Profiles.hxx"
#include "PublicRoomFilter.hxx"
#include "TableSetup.hxx"

namespace sf4e { namespace netplay {

struct LobbySettings {
    bool editionSelect = true;
    int roundCount = 3;
    int roundTime = 99;
    bool operator==(const LobbySettings& other) const {
        return editionSelect == other.editionSelect && roundCount == other.roundCount && roundTime == other.roundTime;
    }
    bool Valid() const {
        return room::ValidRoundCount(roundCount) && room::ValidRoundTime(roundTime);
    }
};

// How far the name plates move either way, in 720p game units.
constexpr int MaxMatchHudNameOffset = 60;
// The Interface size, in steps of 0.05: below 1.00x fits more on a large monitor.
constexpr float MinInterfaceScale = .7f, MaxInterfaceScale = 1.5f, InterfaceScaleStep = .05f;
// `scale` as saved, or 1.00x when it is outside the range (an older or hand-edited file).
inline float InterfaceScaleOrDefault(float scale) { return scale >= MinInterfaceScale && scale <= MaxInterfaceScale ? scale : 1.f; }
// The match HUD positions run from 0 (bottom center) to this one (top center).
constexpr int MaxMatchHudAnchor = 5;
// The room board's layout grips (Customise.dc.html), in percent: the members
// and chat column's share of the board's width, and the members' share of that
// column over chat. Each snaps to its step from the default.
constexpr int PictureSmall = 0, PictureBig = 1, PictureOff = 2;
constexpr int MinRoomColumn = 28, MaxRoomColumn = 60, DefaultRoomColumn = 36, RoomColumnStep = 4;
constexpr int MinRoomSplit = 26, MaxRoomSplit = 74, DefaultRoomSplit = 56, RoomSplitStep = 6;

// A room saved to open again (Create › Template, Room settings › Save as
// template): the room's own settings and each table's rules and name.
struct RoomTemplate {
    std::string name;
    std::string roomName = "Private room";
    int capacity = 16;
    bool isPublic = false, practice = false;
    room::DelayPolicy delayPolicy = room::DelayPolicy::Own;
    // How many tables a private Classic room opens with (room::Snapshot::tableCount).
    int tableCount = static_cast<int>(room::ClassicTableCount);
    // The room's Wired players only rule (room::Snapshot::wiredOnly).
    bool wiredOnly = false;
    // The room's Max ping, 0 for off (room::Snapshot::maxPingMs).
    int maxPingMs = 0;
    // Whether the room, a private one, is hidden from its members' friends (room::Snapshot::friendsHidden).
    bool friendsHidden = false;
    // Who plays the room's games (room::Snapshot::teams), where the game and the room offer pairs, public or private.
    room::Teams teams = room::Teams::Singles;
    TableSetup tables;
    bool Valid() const {
        if (name.empty() || name.size() > 32 || roomName.empty() || roomName.size() > 64 || capacity < 2 || capacity > static_cast<int>(room::MaxMembers) ||
            (isPublic && practice) || tableCount < 1 || tableCount > static_cast<int>(room::TableCount) || !room::MaxPingValid(maxPingMs) ||
            !room::ValidTeams(static_cast<int>(teams)) || !tables.Valid()) return false;
        // Its tables' rules are ones tables of its Teams hold (room::RulesAt: no pair play at a table of singles).
        for (const room::Rules& rules : tables.rules)
            if (!(room::RulesAt(rules, teams) == rules) || (isPublic && room::PrivatePairPlay(rules.pairPlay))) return false;
        for (unsigned char c : name + roomName) if (c < 32 || c == 127) return false;
        return true;
    }
    bool operator==(const RoomTemplate& rhs) const {
        return name == rhs.name && roomName == rhs.roomName && capacity == rhs.capacity && isPublic == rhs.isPublic &&
            practice == rhs.practice && delayPolicy == rhs.delayPolicy && tableCount == rhs.tableCount && wiredOnly == rhs.wiredOnly &&
            maxPingMs == rhs.maxPingMs && friendsHidden == rhs.friendsHidden && teams == rhs.teams && tables == rhs.tables;
    }
};
constexpr std::size_t MaxRoomTemplates = 12;

// The parts of an in-game theme (sf4e__GameThemes.cxx), in Settings order,
// and the key each part's pick is saved under.
// Each menu screen is a part of its own, so its pick can come from any theme.
enum GameThemePart {
    GameThemeMainMenu, GameThemeTitle, GameThemeCharaSelect, GameThemeStageSelect, GameThemeVersus,
    GameThemePauseMenu, GameThemeNetwork, GameThemeEditionMarks, GameThemeButtons, GameThemeMenuSounds,
    GameThemeBattleHud, GameThemePartCount };
constexpr const char* GameThemeKeys[GameThemePartCount] = {
    "gameThemeMainMenu", "gameThemeTitle", "gameThemeCharaSelect", "gameThemeStageSelect", "gameThemeVersus",
    "gameThemePauseMenu", "gameThemeNetwork", "gameThemeEditionMarks", "gameThemeButtons", "gameThemeMenuSounds",
    "gameThemeBattleHud" };
// What Ember knows about a theme for a part that the player should be told: the game closed
// while loading it (turned off at the next start), or it was refused before use because its
// HUD pictures do not match the HUD layout, or its HUD files could not be read, or it is used
// though its HUD layout names pictures its sheet lacks (the game draws those as none).
enum class GameThemeNote : unsigned char { None, ClosedGame, PicturesMismatch, Unreadable, PicturesMissing };
// A pick the game closed on while loading it, turned off for that part at the next start.
struct GameThemeTurnedOff { GameThemePart part; std::string theme; };
// The words each part goes by (locale ids), in the same order.
constexpr const char* GameThemeLabels[GameThemePartCount] = {
    "settings.game_theme_main_menu", "settings.game_theme_title", "settings.game_theme_chara_select", "settings.game_theme_stage_select",
    "settings.game_theme_versus", "settings.game_theme_pause_menu", "settings.game_theme_network", "settings.game_theme_edition_marks",
    "settings.game_theme_buttons", "settings.game_theme_menu_sounds", "settings.game_theme_battle_hud" };

// Fight chat (docs/design/FIGHT_CHAT.md): which room chat shows over a fight this
// PC plays or watches, and the quick lines a fighter sends from it.
struct FightChatPreferences {
    // MyTable: what the members at this player's own table say (its fighters,
    // queue and watchers); Everyone: the whole room; Off: nothing over a fight.
    enum class Scope { MyTable, Everyone, Off };
    Scope scope = Scope::MyTable;
    // The key that opens the message box over a fight, for a player whose
    // Enter is a game button. None: the feed shows and there is no box.
    enum class Key { Enter, T, Y, None };
    Key key = Key::Enter;
    // The key a fight opens the box on: none with Chat in matches Off, which is all of fight chat off.
    Key KeyInEffect() const { return scope == Scope::Off ? Key::None : key; }
    // Back and a direction on the pad, or F1 to F4, send a quick line in a fight.
    bool quickLines = true;
    // Whether a fight takes the quick lines' buttons and keys: Off is all of
    // fight chat off, so it leaves them to the game whatever quickLines says.
    bool QuickLinesOn() const { return quickLines && scope != Scope::Off; }
    // The line each slot sends: Up, Right, Down and Left with Back held (F1 to F4).
    QuickLine slots[quickchat::Slots] = {QuickLine::GoodGame, QuickLine::OneMore, QuickLine::Sorry, QuickLine::Lag};
    bool operator==(const FightChatPreferences& other) const {
        for (int slot = 0; slot < quickchat::Slots; ++slot) if (slots[slot] != other.slots[slot]) return false;
        return scope == other.scope && key == other.key && quickLines == other.quickLines;
    }
    bool operator!=(const FightChatPreferences& other) const { return !(*this == other); }
    bool Valid() const;
};
// Fight chat's two choices as tables (common/ChoiceTable.hxx), each row in its
// enum's order, which is the order Right steps through them. Preferences only
// ever hold a value of its table (Valid, and the saved file is read by word).
// A scope: the word it is saved as and its catalog key.
struct FightChatScopeRow { FightChatPreferences::Scope value; const char* word; const char* key; };
constexpr FightChatScopeRow FightChatScopes[] = {
    {FightChatPreferences::Scope::MyTable, "table", "settings.fight_chat_table"},
    {FightChatPreferences::Scope::Everyone, "everyone", "settings.fight_chat_everyone"},
    {FightChatPreferences::Scope::Off, "off", "common.off"},
};
static_assert(choices::InOrder(FightChatScopes), "the scope table is in Scope's order");
// A message key: the word it is saved as, its name (the letter on its keycap,
// the same in every language, or where `translated` a catalog key) and its
// virtual key (none for None, which opens no box). Each choice types a letter
// or sends: a key that moves the focus instead, as Tab does, would take the
// field's when pressed again in the open box.
struct FightChatKeyRow { FightChatPreferences::Key value; const char* word; const char* name; bool translated; unsigned virtualKey; };
constexpr FightChatKeyRow FightChatKeys[] = {
    {FightChatPreferences::Key::Enter, "enter", "key.enter", true, 0x0D},
    {FightChatPreferences::Key::T, "t", "T", false, 0x54},
    {FightChatPreferences::Key::Y, "y", "Y", false, 0x59},
    {FightChatPreferences::Key::None, "off", "common.off", true, 0},
};
static_assert(choices::InOrder(FightChatKeys), "the key table is in Key's order");
inline bool FightChatPreferences::Valid() const {
    for (const QuickLine line : slots) if (!quickchat::FindRow(line)) return false;
    return choices::Holds(FightChatScopes, scope) && choices::Holds(FightChatKeys, key);
}

struct PlayerPreferences {
    std::string displayName = "Player";
    // Before the player chooses one, the product's unset main (ember::UnsetMain): also what a start that could not read the
    // saved settings has, so a product whose main starts unset never shows a main nobody chose.
    int mainFighter = ember::UnsetMain();
    ProfileRecord record;
    int inputDelay = DefaultInputDelay;
    // Auto readies with the connection check's delay (AutoInputDelay) instead of
    // inputDelay. It is on until the player chooses a number.
    bool autoInputDelay = true;
    // How Auto uses the recommendation (AutoDelayStyle), Balanced unless chosen.
    int autoDelayStyle = 0;
    // On by default so a stall or rollback spike is visible, but Small: the standard strip drew the eye mid-fight.
    bool showMatchHud = true;
    int matchHudSize = 0;
    bool matchHudRaised = false;
    // "F10 or Start" for a few seconds each time Ember's menu closes.
    bool showShortcutHint = true;
    // Where the strip sits: 0 bottom center, 1 bottom left, 2 bottom right, 3 top left, 4 top right,
    // 5 top center (above the game's round timer).
    int matchHudAnchor = 0;
    // Where the watched game's picture sits: its corner (0 top right, 1 top
    // left, 2 bottom right, 3 bottom left) plus 4 times its size (0 small,
    // 1 medium, 2 large). Set from Settings or by dragging the picture.
    int pictureSpot = 0;
    // The award family (netplay/Awards.hxx id) whose title, and whose icon, the player wears;
    // empty for the identity's own. Kept here until the backend stores it.
    std::string wornTitle, wornIcon;
    // What the card shows of how this player plays (Edit card, docs/design/PROFILE.md). cardDevice: 0 Automatic
    // (the controller in use, profiles::AutomaticDevice), 1 to 4 a chosen device (profiles::Device), 5 Not shown.
    // The connection is the game's own measure, which the player only shows or hides; the area is the one choice in
    // Settings (PlayerPreferences::area), whose Hidden also hides it on the card.
    // cardLooking is the bits of profiles::LookingBit, at most two. cardPins are the award families the card shows,
    // at most four; none is Automatic, the highest families.
    int cardDevice = 0;
    bool cardShowLink = true;
    std::uint8_t cardLooking = 0;
    std::vector<std::string> cardPins;
    // The room board's column and the members' share of it (MinRoomColumn).
    int roomColumn = DefaultRoomColumn, roomSplit = DefaultRoomSplit;
    // 0 the Ember strip (one panel), 1 split: names over the game's PLAYER labels and a small telemetry panel.
    int matchHudLayout = 1;
    // Moves the split layout's name plates down (positive) or up, in 720p game units.
    // USF4's own HUD position option moves the PLAYER labels the plates cover.
    int matchHudNameOffset = 0;
    // The announcer calls out when the other fighter at this player's table readies.
    bool readySound = true;
    // Public room classes show beside players' names on this screen. Off hides
    // them here only: games still count and others still see this player's.
    bool classEmblems = true;
    // TV mode (Settings > Interface): a quarter larger, inside a 5% safe area.
    bool tvMode = false;
    // Background artwork (Settings > Interface > Look): Ember's own art, or
    // the game's own pictures behind Ember's full-window menus
    // (ui/MenuBackdrop.hxx), from the start or from the second page on
    // (common/BackdropMode.hxx).
    backdrop::Mode backdropMode = backdrop::Mode::StaticThenGallery;
    // The first-run welcome (speech, language, controller) was shown or
    // skipped. A profile saved before it existed counts as welcomed; a fresh
    // install is set false when the runtime loads it (StartHelper).
    bool welcomed = true;
    // Called out of Training to their table, the player is readied at once
    // instead of being given the time to ready themselves.
    bool trainingAutoReady = false;
    // The game the player watches, over Ember's menu: PictureSmall in a corner
    // (pictureSpot) over an opaque menu, PictureBig in the room board's
    // tables' place (a corner elsewhere), PictureOff dimmed behind the menu.
    int pictureMode = PictureSmall;
    // The room board's Members and Chat panels; hidden, the other one or
    // the tables take their place.
    bool roomShowMembers = true, roomShowChat = true;
    // The room board's tables: one per line, each player's fighter at their
    // end of it, or with roomTableGrid two or three across.
    bool roomTableGrid = false;
    // The room board's fighters: each player's whole figure in their costume
    // and colour, or with roomCharacterPictures off the game's portraits.
    bool roomCharacterPictures = true;
    // Room chat is shown with listed words hidden (ui::FilterChat). Only this
    // player's screen changes; the room still holds what was written.
    bool chatFilter = true;
    // The training frame meter over the player's own matches and those they
    // watch. It only reads the game and shows confirmed frames.
    bool matchFrameMeter = false;
    // Percent of the game's own voice volume, in steps of ten.
    int readySoundVolume = 100;
    // The game's sound and the pads keep working while another window, such
    // as OBS, is in front (sf4e__BackgroundPlay.cxx).
    bool backgroundPlay = false;
    // The music player's choices (docs/design/MUSIC_PLAYER.md). Only the
    // music player changes them (commands::Music), so a save of the other
    // settings keeps them (AcceptedPreferences).
    music::Choices music;
    // The theme each part loads its files from (sf4e__GameThemes.cxx), by
    // GameThemePart: a folder in <game>\ember\themes, or empty for the game's own.
    std::array<std::string, GameThemePartCount> gameThemes;
    // Experimental (sf4e__InputLag.cxx): the battle reads each input in the
    // frame it was made instead of the next. A room's match does so only when
    // both fighters have it on, for them and whoever watches; offline battles
    // follow this setting.
    bool lowerInputLag = false;
    // Experimental: key presses become key states as the pad update reads
    // them, not a frame later. Only this PC's keyboard changes.
    bool lowerKeyboardLag = false;
    // The game draws each frame on its own thread, a frame behind; on, Ember
    // starts the game with that thread off (GameDisplayConfig.hxx:
    // RenderingThreadOverride). Read at startup, so a change takes effect on
    // the next launch. It changes only how this PC draws, never the match.
    bool fasterDisplay = true;
    // The player's Borderless window: the game's full screen becomes a
    // window without a frame over the monitor it is on. SF4 renders at its
    // monitor's largest 16:9 size with bars beside it (sf4e__Borderless);
    // SFxT keeps the game's own resolution (the game adapter's display window).
    // Read at startup, like fasterDisplay. Only this PC's picture changes.
    bool borderless = false;
    gamepads::ButtonPrompts buttonPrompts = gamepads::ButtonPrompts::Automatic;
    bool controllerLayer = true;
    std::map<std::string, std::string> controllerMappings;
    std::vector<gamepads::StoredLayout> buttonLayouts;
    // A match this PC only watches is recorded too, like one it plays
    // (sf4e__UserApp.cxx: StartMatchFromLobby).
    bool recordWatched = true;
    // Export video's caption parts and Frame meter as the player last set them,
    // so each export starts from their choice (ReplaysPanel::OpenExport).
    // Player names and Set score still start off for a replay whose names or
    // set Ember does not know.
    bool exportNames = true, exportLine = true, exportSet = true, exportMark = true, exportMeter = false;
    // Games played outside a tournament go to the public replay archive
    // (docs/design/REPLAY_ARCHIVE.md). A tournament set's games always do.
    bool shareReplays = true;
    // When sharing came on (unix seconds), 0 while it is off: only games saved
    // since go to the archive. Set only where preferences are loaded and
    // accepted (ShareReplaysSince), never by the sending (SendSetReplays).
    std::uint64_t shareReplaysSince = 0;
    // Room members can open this player's Steam profile from the room's member
    // screen. Sent when they join a room; nothing is sent when it is off.
    bool shareSteamProfile = true;
    // The flag beside this player's name in rooms and on the player card:
    // Windows' region (Automatic), a country they picked, or Hidden. Sent when
    // they join a room; nothing is sent while it is Hidden or Windows names none.
    CountryPreference country;
    // Where this player plays from, beside the flag: Windows' time zone (Automatic),
    // an area they picked, or Hidden. Their card's Region chip and the public rooms
    // they create show it, and the rooms list calls the rooms in and next to it near.
    AreaPreference area;
    bool discordPresence = true, discordInvites = true;
    // The launcher sends a crash's report without asking, with the small dump
    // and at most three a day (platform/ReportWorkflow.hxx). Off until the
    // player turns it on in Settings, Problem reports, or chooses Always send
    // after a crash. Saved as sendProblemReportsWithDump: the setting saved
    // before reports carried the dump, under sendProblemReports, is not read,
    // so every player is asked again.
    bool sendProblemReports = false;
    float interfaceScale = 1.f;
    // Takes `from`'s settings a room leaves open, as they change nothing about
    // play: the button layouts, the room board's layout, the chat filter, fight
    // chat and the watched game's picture, which the board's grips, Hide and Show, More… and
    // Settings › Interface › Room layout change in a room
    // (commands::RoomSettings). The shell sends these alone while a room
    // locks the rest (OnlyRoomSettingsChanged), and the runtime saves these
    // alone then (SaveRoomSettings), both while netplay::RoomSettingsOpen holds.
    void CopyRoomSettings(const PlayerPreferences& from) {
        buttonLayouts = from.buttonLayouts;
        roomColumn = from.roomColumn; roomSplit = from.roomSplit;
        roomShowMembers = from.roomShowMembers; roomShowChat = from.roomShowChat; roomTableGrid = from.roomTableGrid;
        roomCharacterPictures = from.roomCharacterPictures; chatFilter = from.chatFilter; fightChat = from.fightChat;
        pictureMode = from.pictureMode; pictureSpot = from.pictureSpot;
    }
    SpeechPreferences speech;
    FightChatPreferences fightChat;
    // Which rooms the Public rooms list shows (Region, Type, Open seats,
    // Connection); the default shows every room.
    publicrooms::RoomFilter roomFilter;
    // Whether Quick join takes any class instead of players near the player's own
    // (netplay/QuickJoinFit.hxx). It hides no room, so it is not part of the filter.
    bool quickJoinAnyClass = false;
    LobbySettings lobby;
    std::string roomName = "Private room";
    int roomCapacity = 16;
    // Whether Create opens a public room on the Ember ID service instead of a private one.
    bool roomPublic = false;
    // Whose input delay a room created here plays at (room::Snapshot::delayPolicy):
    // each fighter their own unless the player chose Shared.
    room::DelayPolicy roomDelayPolicy = room::DelayPolicy::Own;
    // How many tables a private Classic room created here opens with (room::Snapshot::tableCount).
    int roomTableCount = static_cast<int>(room::ClassicTableCount);
    // Whether a room created here, public or private, is for wired players only (room::Snapshot::wiredOnly).
    bool roomWiredOnly = false;
    // The Max ping of a room created here, public or private, 0 for off (room::Snapshot::maxPingMs).
    int roomMaxPingMs = 0;
    // Whether a private room created here is hidden from its members' friends instead of joinable by them (room::Snapshot::friendsHidden).
    bool roomFriendsHidden = false;
    // Who plays a Classic room created here, public or private (room::Snapshot::teams), in a game that plays pairs:
    // Create opens 1v1 wherever the room could not be one of pairs (ApplicationShell::CreateTeams). Changed only
    // through WithRoomTeams, which keeps both sets of table rules to it.
    room::Teams roomTeams = room::Teams::Singles;
    room::Rules tableRules;
    // The rules a public room is created with. Its tables open at the public
    // default; the creator, once in as host, sets these.
    room::Rules publicTableRules = room::PublicRoomRules();
    std::vector<RoomTemplate> roomTemplates;
    // The last public room created here, which a stream PC (--host-public-room)
    // opens again: its type, an Arcade or King room's table count, and the
    // template it was made from (none if empty).
    room::RoomType publicRoomType = room::RoomType::Classic;
    int publicArcadeTables = static_cast<int>(room::TableCount);
    std::string publicRoomTemplate;
    // The saved settings this run did not read faithfully, which no save writes
    // over (SettingsGuard.hxx). The runtime owns it: an edited copy is taken
    // with the guard it started from, and AcceptedPreferences keeps the runtime's.
    SettingsGuard guard;
    static std::string HexOf(std::uint32_t value) { char text[9]; std::snprintf(text, sizeof text, "%X", static_cast<unsigned>(value)); return text; }
    // The first check that fails, named for the log; empty when every one passes.
    std::string InvalidPart() const {
        if (roomTemplates.size() > MaxRoomTemplates || !std::all_of(roomTemplates.begin(), roomTemplates.end(), [](const RoomTemplate& saved) { return saved.Valid(); })) return "room templates";
        if (buttonLayouts.size() > 32) return "button layouts: more than 32";
        for (std::size_t i = 0; i < buttonLayouts.size(); ++i) {
            const auto& layout = buttonLayouts[i];
            const auto bad = gamepads::ForeignButton(layout.buttons);
            if (bad != layout.buttons.size()) return "button layout " + std::to_string(i) + ": button " + std::to_string(bad) + " holds mask 0x" + HexOf(layout.buttons[bad]);
            if (!gamepads::ValidBoundButtons(layout.bound)) return "button layout " + std::to_string(i) + ": bound buttons";
            if (!gamepads::ValidExtraCopies(layout.extras)) return "button layout " + std::to_string(i) + ": extra copies";
        }
        if (!gamepads::Valid(buttonPrompts)) return "button prompts";
        if (displayName.empty() || displayName.size() >= 32) return "display name length";
        if (!ember::ValidMain(mainFighter) || inputDelay < MinimumInputDelay || inputDelay > MaximumInputDelay || autoDelayStyle < 0 || autoDelayStyle >= AutoDelayStyles) return "main fighter or delay";
        if (matchHudSize < 0 || matchHudSize > 2 || matchHudAnchor < 0 || matchHudAnchor > MaxMatchHudAnchor || matchHudLayout < 0 || matchHudLayout > 1 || pictureSpot < 0 || pictureSpot > 11 || pictureMode < PictureSmall || pictureMode > PictureOff || !choices::Holds(backdrop::Modes, backdropMode) || roomColumn < MinRoomColumn || roomColumn > MaxRoomColumn || roomSplit < MinRoomSplit || roomSplit > MaxRoomSplit || matchHudNameOffset < -MaxMatchHudNameOffset || matchHudNameOffset > MaxMatchHudNameOffset || readySoundVolume < 10 || readySoundVolume > 100 || !(interfaceScale >= MinInterfaceScale && interfaceScale <= MaxInterfaceScale)) return "interface or match HUD setting";
        if (!lobby.Valid()) return "lobby settings";
        if (roomName.empty() || roomName.size() > 64 || roomCapacity < 2 || roomCapacity > static_cast<int>(room::MaxMembers) ||
            roomTableCount < 1 || roomTableCount > static_cast<int>(room::TableCount) || !room::MaxPingValid(roomMaxPingMs) || !room::ValidTeams(static_cast<int>(roomTeams)) || publicRoomType > room::RoomType::King || publicArcadeTables < 1 || publicArcadeTables > static_cast<int>(room::TableCount) || publicRoomTemplate.size() > 32) return "room defaults";
        for (unsigned char c : displayName) if (c < 32 || c == 127) return "display name characters";
        for (unsigned char c : roomName) if (c < 32 || c == 127) return "room name characters";
        if (cardDevice < 0 || cardDevice > 5 || (cardLooking & ~profiles::LookingBitsAll) != 0 || profiles::LookingCount(cardLooking) > profiles::MaxLooking ||
            cardPins.size() > profiles::MaxPins) return "player card";
        for (std::size_t i = 0; i < cardPins.size(); ++i)
            if (!profiles::FamilyIdShaped(cardPins[i]) || std::find(cardPins.begin(), cardPins.begin() + i, cardPins[i]) != cardPins.begin() + i) return "player card pins";
        if (!country.Valid()) return "country";
        if (!area.Valid()) return "area";
        if (!speech.Valid()) return "speech";
        if (!fightChat.Valid()) return "fight chat";
        if (!music.Valid()) return "music";
        if (!roomFilter.Valid()) return "room filter";
        if (!tableRules.Valid() || !publicTableRules.Valid() || room::PrivatePairPlay(publicTableRules.pairPlay) ||
            (roomTeams != room::Teams::Pairs && room::PrivatePairPlay(tableRules.pairPlay))) return "table rules";
        return {};
    }
    bool Valid() const { return InvalidPart().empty(); }
};

// `preferences` with `teams` as the room defaults' Teams: the one switch of it (Create's Teams, a template). Both sets
// of table rules switch with it (room::RulesSwitchedTo): 1v1 keeps no pair play, and 2v2 newly chosen starts at Tag.
inline PlayerPreferences WithRoomTeams(PlayerPreferences preferences, room::Teams teams) {
    if (teams == preferences.roomTeams) return preferences;
    preferences.roomTeams = teams;
    preferences.tableRules = room::RulesSwitchedTo(preferences.tableRules, teams);
    preferences.publicTableRules = room::RulesSwitchedTo(preferences.publicTableRules, teams);
    return preferences;
}

// `preferences` with a saved template's room settings as its room defaults (Create › Template): the one copy of a
// template's fields into the defaults. Its first table's rules become the defaults of its kind (public or private);
// all its tables' rules and names stay the template's (ApplicationShell::CreateTables). Saving a room as a template
// (ApplicationShell::SaveRoomTemplate) is the way back.
inline PlayerPreferences WithRoomTemplate(PlayerPreferences preferences, const RoomTemplate& saved) {
    preferences = WithRoomTeams(std::move(preferences), saved.teams);
    preferences.roomName = saved.roomName;
    preferences.roomCapacity = saved.capacity;
    preferences.roomPublic = saved.isPublic;
    preferences.roomDelayPolicy = saved.delayPolicy;
    preferences.roomTableCount = saved.tableCount;
    preferences.roomWiredOnly = saved.wiredOnly;
    preferences.roomMaxPingMs = saved.maxPingMs;
    preferences.roomFriendsHidden = saved.friendsHidden;
    (saved.isPublic ? preferences.publicTableRules : preferences.tableRules) = saved.tables.rules[0];
    return preferences;
}

// Share my replays' cutoff once `sharing` is taken over a cutoff of `since`
// (0 while it was off): off clears it; on keeps the one it has, or starts one
// `now`: just turned on, or on at load with none (the default-on first run,
// or settings saved before there was a cutoff).
inline std::uint64_t ShareReplaysSince(bool sharing, std::uint64_t since, std::uint64_t now) {
    return !sharing ? 0 : since ? since : now;
}

// `edited` with `current`'s parts that only the game thread changes: the match
// record, the music choices, the sharing cutoff and the settings guard.
inline PlayerPreferences WithGameThreadParts(PlayerPreferences edited, const PlayerPreferences& current) {
    edited.record = current.record;
    edited.music = current.music;
    edited.shareReplaysSince = current.shareReplaysSince;
    edited.guard = current.guard;
    return edited;
}

// The player's edited preferences as the game thread takes them over
// `current`, in one step: the match record, the music choices and the
// settings guard stay the game thread's, and the sharing cutoff follows Share
// my replays, never the edited copy's.
inline PlayerPreferences AcceptedPreferences(const PlayerPreferences& current, PlayerPreferences wanted, std::uint64_t now) {
    PlayerPreferences accepted = WithGameThreadParts(std::move(wanted), current);
    accepted.shareReplaysSince = ShareReplaysSince(accepted.shareReplays, current.shareReplays ? current.shareReplaysSince : 0, now);
    return accepted;
}

} }
