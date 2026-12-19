#include "../netplay/PlayerPreferencesLoad.hxx"
#include "../netplay/InputDelayPreference.hxx"
#include "test_support.hxx"
#include <iterator>

using Json = nlohmann::json;
using sf4e::netplay::LoadPlayerPreferences;
using sf4e::netplay::PlayerPreferences;

// Each saved preference changed on its own is a change to save
// (SamePreferences), either way round; what the player does not edit (the game
// thread's own parts and the lobby's copy of the table rules) is not.
static void EveryPreferenceCompared() {
    using namespace sf4e::netplay;
    using Edit = void (*)(PlayerPreferences&);
    struct Change { const char* name; Edit edit; };
    const Change changes[] = {
        {"displayName", [](PlayerPreferences& p) { p.displayName = "Player 1"; }},
        {"mainFighter", [](PlayerPreferences& p) { p.mainFighter = 1; }},
        {"inputDelay", [](PlayerPreferences& p) { p.inputDelay += 1; }},
        {"autoInputDelay", [](PlayerPreferences& p) { p.autoInputDelay = false; }},
        {"autoDelayStyle", [](PlayerPreferences& p) { p.autoDelayStyle = 1; }},
        {"opponentDelay", [](PlayerPreferences& p) { p.opponentDelay = 12; }},
        {"buttonPrompts", [](PlayerPreferences& p) { p.buttonPrompts = decltype(p.buttonPrompts)::Nintendo; }},
        {"controllerMappings", [](PlayerPreferences& p) { p.controllerMappings["guid"] = "mapping"; }},
        {"buttonLayouts", [](PlayerPreferences& p) { sf4e::gamepads::StoredLayout layout; layout.identity.guid = "guid"; p.buttonLayouts.push_back(layout); }},
        {"matchHudSize", [](PlayerPreferences& p) { p.matchHudSize = 2; }},
        {"matchHudAnchor", [](PlayerPreferences& p) { p.matchHudAnchor = 1; }},
        {"pictureSpot", [](PlayerPreferences& p) { p.pictureSpot = 1; }},
        {"pictureMode", [](PlayerPreferences& p) { p.pictureMode = PictureOff; }},
        {"wornTitle", [](PlayerPreferences& p) { p.wornTitle = "family"; }},
        {"wornIcon", [](PlayerPreferences& p) { p.wornIcon = "family"; }},
        {"roomColumn", [](PlayerPreferences& p) { p.roomColumn = MaxRoomColumn; }},
        {"roomSplit", [](PlayerPreferences& p) { p.roomSplit = MaxRoomSplit; }},
        {"matchHudLayout", [](PlayerPreferences& p) { p.matchHudLayout = 0; }},
        {"matchHudNameOffset", [](PlayerPreferences& p) { p.matchHudNameOffset = 10; }},
        {"readySoundVolume", [](PlayerPreferences& p) { p.readySoundVolume = 50; }},
        {"interfaceScale", [](PlayerPreferences& p) { p.interfaceScale = MaxInterfaceScale; }},
        {"speech", [](PlayerPreferences& p) { p.speech.enabled = !p.speech.enabled; }},
        {"country", [](PlayerPreferences& p) { p.country = decltype(p.country)::Hidden(); }},
        {"area", [](PlayerPreferences& p) { p.area = decltype(p.area)::Hidden(); }},
        {"fightChat scope", [](PlayerPreferences& p) { p.fightChat.scope = FightChatPreferences::Scope::Everyone; }},
        {"fightChat key", [](PlayerPreferences& p) { p.fightChat.key = FightChatPreferences::Key::Y; }},
        {"cardDevice", [](PlayerPreferences& p) { p.cardDevice = 1; }},
        {"cardShowLink", [](PlayerPreferences& p) { p.cardShowLink = !p.cardShowLink; }},
        {"cardLooking", [](PlayerPreferences& p) { p.cardLooking = 1; }},
        {"cardPins", [](PlayerPreferences& p) { p.cardPins = {"family"}; }},
        {"roomFilter", [](PlayerPreferences& p) { p.roomFilter.openSeats = !p.roomFilter.openSeats; }},
        {"roomName", [](PlayerPreferences& p) { p.roomName = "Room"; }},
        {"roomCapacity", [](PlayerPreferences& p) { p.roomCapacity = 8; }},
        {"roomPublic", [](PlayerPreferences& p) { p.roomPublic = !p.roomPublic; }},
        {"roomDelayPolicy", [](PlayerPreferences& p) { p.roomDelayPolicy = decltype(p.roomDelayPolicy)::Shared; }},
        {"roomTableCount", [](PlayerPreferences& p) { p.roomTableCount = 2; }},
        {"roomWiredOnly", [](PlayerPreferences& p) { p.roomWiredOnly = !p.roomWiredOnly; }},
        {"roomMaxPingMs", [](PlayerPreferences& p) { p.roomMaxPingMs = 120; }},
        {"roomFriendsHidden", [](PlayerPreferences& p) { p.roomFriendsHidden = !p.roomFriendsHidden; }},
        {"tableRules", [](PlayerPreferences& p) { p.tableRules.instantRematch = !p.tableRules.instantRematch; }},
        {"publicTableRules", [](PlayerPreferences& p) { p.publicTableRules.instantRematch = !p.publicTableRules.instantRematch; }},
        {"roomTemplates", [](PlayerPreferences& p) { RoomTemplate saved; saved.name = "Stream"; p.roomTemplates.push_back(saved); }},
        {"publicRoomType", [](PlayerPreferences& p) { p.publicRoomType = decltype(p.publicRoomType)::King; }},
        {"publicArcadeTables", [](PlayerPreferences& p) { p.publicArcadeTables = 1; }},
        {"publicRoomTemplate", [](PlayerPreferences& p) { p.publicRoomTemplate = "Stream"; }},
    };
    const PlayerPreferences base;
    CHECK(SamePreferences(base, base));
    const auto differs = [&](const PlayerPreferences& changed) { return !SamePreferences(changed, base) && !SamePreferences(base, changed); };
    for (const auto& change : changes) {
        PlayerPreferences changed = base;
        change.edit(changed);
        CHECK_MSG(differs(changed), "%s", change.name);
    }
    for (const auto& boolean : BoolPreferences) {
        PlayerPreferences changed = base;
        changed.*boolean.member = !(base.*boolean.member);
        CHECK_MSG(differs(changed), "%s", boolean.key);
    }
    for (int part = 0; part < GameThemePartCount; ++part) {
        PlayerPreferences changed = base;
        changed.gameThemes[part] = "theme";
        CHECK_MSG(differs(changed), "%s", GameThemeKeys[part]);
    }
    PlayerPreferences unedited = base;
    unedited.record.wins = 3;
    unedited.music.folder = "music";
    unedited.shareReplaysSince = 5;
    unedited.lobby.roundCount = 5;
    CHECK(SamePreferences(unedited, base) && SamePreferences(base, unedited));
}

int main() {
    EveryPreferenceCompared();
    // The opponent's least delay is saved and read back as chosen (the game
    // reads the delays apart, NetplayRuntime: ReadInputDelayPreference).
    for (const int asked : {sf4e::SafeOpponentDelayChoice, 0, 12, sf4e::MaximumInputDelay}) {
        PlayerPreferences saved; saved.opponentDelay = asked;
        PlayerPreferences again; again.opponentDelay = 3;
        sf4e::netplay::ReadInputDelayPreference(sf4e::netplay::PlayerPreferencesJson(saved), again);
        CHECK(again.opponentDelay == asked);
    }
    // A profile of readable settings loads without complaint.
    {
        PlayerPreferences value;
        CHECK(LoadPlayerPreferences({{"readySound", false}, {"matchHudSize", 2}, {"readySoundVolume", 50}, {"mainFighter", 5}, {"interfaceScale", 1.5}}, value));
        CHECK(!value.readySound && value.matchHudSize == 2 && value.readySoundVolume == 50 && value.mainFighter == 5 && value.interfaceScale == 1.5f);
    }
    // A setting of the wrong type keeps its own default; every setting after it still loads.
    {
        const PlayerPreferences defaults;
        PlayerPreferences value;
        const Json saved = {{"readySound", 1}, {"discordInvites", false}, {"matchHudSize", "big"}, {"matchHudAnchor", 3},
            {"readySoundVolume", "loud"}, {"mainFighter", 7}, {"interfaceScale", "wide"}};
        CHECK(!LoadPlayerPreferences(saved, value));
        CHECK(value.readySound == defaults.readySound);
        CHECK(!value.discordInvites);
        CHECK(value.matchHudAnchor == 3);
        CHECK(value.readySoundVolume == 100);
        CHECK(value.mainFighter == 7);
        CHECK(value.interfaceScale == defaults.interfaceScale);
    }
    return 0;
}
