#pragma once
#include "MenuNavigation.hxx"
#include "../common/GameCatalog.hxx"
#include "../common/RoomRules.hxx"
#include "../netplay/BoolPreferences.hxx"
#include "../netplay/PlayerPreferencesJson.hxx"
#include "../common/InputDelay.hxx"
#include "../common/Localization.hxx"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>
namespace sf4e { namespace ui {
// Auto's style by name, and the delay row's line for Auto in that style.
inline const char* AutoDelayStyleName(int style) {
    static const char* const names[AutoDelayStyles] = {"settings.auto_delay_style.balanced", "settings.auto_delay_style.responsive", "settings.auto_delay_style.smooth"};
    return loc::T(names[(std::max)(0, (std::min)(AutoDelayStyles - 1, style))]);
}
inline std::string AutoDelayDetail(int style) {
    const auto range = AutoInputDelayRange(static_cast<AutoDelayStyle>((std::max)(0, (std::min)(AutoDelayStyles - 1, style))));
    return loc::Tf("room.input_delay.auto.detail", range.minimum, range.maximum);
}
// The record as the profile shows it, "12 W / 8 L · 60% wins": the share of
// games won, to the nearest percent, once there is a game.
inline std::string RecordValue(const netplay::ProfileRecord& r) {
    const auto games = r.wins + r.losses;
    std::string value = loc::Tf("profile.record_value", r.wins, r.losses);
    if (games) value += " \xC2\xB7 " + loc::Tf("profile.win_rate", (r.wins * 200 + games) / (2 * games));
    return value;
}
// The Interface size as its row shows it ("0.95x"), and every size Left and
// Right step through, least first: the value panel matches one to the other.
inline std::string InterfaceSizeText(float scale) {
    char text[16]; std::snprintf(text, sizeof(text), "%.2fx", scale); return text;
}
inline std::vector<std::string> InterfaceSizeTexts() {
    using namespace netplay;
    const long steps = std::lround((MaxInterfaceScale - MinInterfaceScale) / InterfaceScaleStep);
    std::vector<std::string> texts;
    for (long i = 0; i <= steps; ++i) texts.push_back(InterfaceSizeText(MinInterfaceScale + i * InterfaceScaleStep));
    return texts;
}
// Only what a room leaves open changed (PlayerPreferences::CopyRoomSettings):
// the button layouts, the room board's layout, the chat filter, fight chat and
// the watched game's picture.
inline bool OnlyRoomSettingsChanged(const netplay::PlayerPreferences& a, const netplay::PlayerPreferences& b) {
    auto compared = a;
    compared.CopyRoomSettings(b);
    return netplay::SamePreferences(compared, b);
}
inline MenuEntry Row(std::string id,std::string label,std::string detail,bool enabled=true) {
    return {std::move(id),std::move(label),std::move(detail),{},enabled};
}
// A choice that needs the main menu (`menu`, no match running) and no room open
// (`idle`): when it is not available its detail says which, as every
// unavailable choice does, rather than the greyed choice saying nothing.
inline MenuChoice NeedsMenu(std::string id,std::string label,std::string detail,bool idle,bool menu) {
    const bool open=idle&&menu;
    return {std::move(id),std::move(label),open?std::move(detail):std::string(loc::T(idle?"replays.not_ready":"replays.open_log_room")),open};
}
// A plain row that does what a choice does: its id, words, and whether it can be done now.
inline MenuEntry ChoiceRow(MenuChoice choice) {
    return Row(std::move(choice.id),std::move(choice.label),std::move(choice.detail),choice.enabled);
}
// A row's primary action is the first choice it lists: Watch on a replay or a set.
// Its detail pane's big button takes it (DrawPrimaryChoice), so a row must list it first.
inline const MenuChoice* PrimaryChoice(const MenuEntry& row) {
    return row.choices.empty()?nullptr:&row.choices.front();
}
inline MenuEntry Value(std::string id,std::string label,std::string value,std::string detail,bool enabled=true) {
    auto e=Row(std::move(id),std::move(label),std::move(detail),enabled); e.value=std::move(value); e.adjustable=true; return e;
}
// A switch: On or Off (MenuEntry::toggle). Right turns it On and Left Off.
inline MenuEntry Switch(std::string id,std::string label,bool on,std::string detail,bool enabled=true) {
    auto e=Value(std::move(id),std::move(label),loc::T(on?"common.on":"common.off"),std::move(detail),enabled); e.toggle=true; return e;
}
// The saved on/off preferences (netplay::BoolPreferences) as menu rows: each
// row's id and the preference it turns. Right turns a row On and Left Off.
// "game-reads-pads" is On while the game reads the pads itself, which is with
// the controller layer off. Edge spacing is a saved bool too, but its row
// reads Raised or Normal, so it is not one of these.
struct OnOffRow { const char* id; bool netplay::PlayerPreferences::* member; bool inverted; };
inline constexpr OnOffRow OnOffRows[] = {
    {"hud",&netplay::PlayerPreferences::showMatchHud,false},{"ready-sound",&netplay::PlayerPreferences::readySound,false},
    {"shortcut-hint",&netplay::PlayerPreferences::showShortcutHint,false},{"class-emblems",&netplay::PlayerPreferences::classEmblems,false},
    {"match-frame-meter",&netplay::PlayerPreferences::matchFrameMeter,false},{"training-auto-ready",&netplay::PlayerPreferences::trainingAutoReady,false},
    {"replay-save-watched",&netplay::PlayerPreferences::recordWatched,false},{"replay-share",&netplay::PlayerPreferences::shareReplays,false},
    {"presence",&netplay::PlayerPreferences::discordPresence,false},{"invites",&netplay::PlayerPreferences::discordInvites,false},
    {"share-steam",&netplay::PlayerPreferences::shareSteamProfile,false},{"send-reports",&netplay::PlayerPreferences::sendProblemReports,false},
    {"background-play",&netplay::PlayerPreferences::backgroundPlay,false},{"lower-input-lag",&netplay::PlayerPreferences::lowerInputLag,false},
    {"lower-keyboard-lag",&netplay::PlayerPreferences::lowerKeyboardLag,false},{"faster-display",&netplay::PlayerPreferences::fasterDisplay,false},
    {"borderless",&netplay::PlayerPreferences::borderless,false},{"chat-filter",&netplay::PlayerPreferences::chatFilter,false},{"game-reads-pads",&netplay::PlayerPreferences::controllerLayer,true},
};
constexpr bool SavedOnOff(bool netplay::PlayerPreferences::* member) {
    for(const auto& p:netplay::BoolPreferences) if(p.member==member) return true;
    return false;
}
constexpr bool OnOffRowsSaved() {
    for(const auto& row:OnOffRows) if(!SavedOnOff(row.member)) return false;
    return true;
}
static_assert(OnOffRowsSaved(),"An on/off row turns a preference that is not saved as one");
inline const OnOffRow* FindOnOffRow(const char* id) {
    for(const auto& row:OnOffRows) if(std::strcmp(row.id,id)==0) return &row;
    return nullptr;
}
// An on/off row; `id` is one of OnOffRows.
inline MenuEntry OnOffValue(const netplay::PlayerPreferences& p,const char* id,std::string label,std::string detail,bool enabled=true) {
    const OnOffRow& row=*FindOnOffRow(id);
    return Switch(id,std::move(label),p.*row.member!=row.inverted,std::move(detail),enabled);
}
// Left or Right on an on/off row; false for any other row.
inline bool AdjustOnOff(netplay::PlayerPreferences& p,const std::string& id,int delta) {
    const OnOffRow* row=FindOnOffRow(id.c_str());
    if(!row) return false;
    p.*row->member=row->inverted?delta<0:delta>0;
    return true;
}
// A value shown for information: it cannot be focused for adjustment.
inline MenuEntry ReadOnlyValue(std::string id,std::string label,std::string value,std::string detail) {
    auto e=Value(std::move(id),std::move(label),std::move(value),std::move(detail),false); e.adjustable=false; return e;
}
// A row that only informs: it can be focused, its value and detail read, and Select does nothing.
inline MenuEntry InfoRow(std::string id,std::string label,std::string value,std::string detail) {
    auto e=Row(std::move(id),std::move(label),std::move(detail)); e.value=std::move(value); e.info=true; return e;
}
// A value row's every value, in the order Left and Right step through
// them, as choices "#<n>", so Select opens them all in the value panel. The
// row's own value text marks where it is; a pick comes back as the steps to
// it (an Adjust, GameMenu::Finish), through the handler the arrows use.
inline void OfferSteps(MenuEntry& e,const std::vector<std::string>& labels) {
    if(!e.adjustable||!e.choices.empty()||labels.size()<2) return;
    const auto at=std::find(labels.begin(),labels.end(),e.value);
    if(at==labels.end()) return;
    for(std::size_t i=0;i<labels.size();++i) e.choices.push_back({"#"+std::to_string(i),labels[i],{},e.enabled});
    e.chosen="#"+std::to_string(at-labels.begin());
}
inline MenuEntry TextRow(std::string id,std::string label,std::string value,std::size_t limit,bool enabled=true) {
    auto e=Value(std::move(id),std::move(label),value,enabled?loc::T("menu.edit_detail"):loc::T("menu.edit_unavailable"),enabled);
    e.adjustable=false; e.text=true; e.textLimit=limit; return e;
}
inline MenuEntry ConfirmRow(std::string id,std::string label,std::string detail,bool enabled=true) {
    auto e=Row(std::move(id),std::move(label),std::move(detail),enabled); e.confirm=true; return e;
}
// The round counts and times the game plays (its catalog's), in the order
// the rules' rows step through them: a table offers no other.
inline std::vector<int> PlayableRoundCounts() {
    const auto& catalog=ember::Catalog();
    return std::vector<int>(catalog.roundCounts,catalog.roundCounts+catalog.roundCountChoices);
}
inline std::vector<int> PlayableRoundTimes() {
    const auto& catalog=ember::Catalog();
    return std::vector<int>(catalog.roundTimes,catalog.roundTimes+catalog.roundTimeChoices);
}
template<typename T> inline void Step(T& value,const std::vector<int>& choices,int delta) {
    if(choices.empty()) return;
    auto it=std::find(choices.begin(),choices.end(),static_cast<int>(value));
    int index=it==choices.end()?0:static_cast<int>(it-choices.begin());
    value=static_cast<T>(choices[(std::max)(0,(std::min)(static_cast<int>(choices.size())-1,index+delta))]);
}
// The same over a value's own choices, in their order (room::PairPlays).
template<typename T,std::size_t N> inline void Step(T& value,const T (&choices)[N],int delta) {
    std::vector<int> numbers;
    for(const T choice:choices) numbers.push_back(static_cast<int>(choice));
    Step(value,numbers,delta);
}
// The same over names; a name not in the list steps from the first.
inline void Step(std::string& value,const std::vector<std::string>& choices,int delta) {
    if(choices.empty()) return;
    auto it=std::find(choices.begin(),choices.end(),value);
    int index=it==choices.end()?0:static_cast<int>(it-choices.begin());
    value=choices[(std::max)(0,(std::min)(static_cast<int>(choices.size())-1,index+delta))];
}
inline std::string SetLengthText(room::SetFormat format) {
    return format==room::SetFormat::Unlimited?loc::T("rules.set_length.none"):loc::Tf("rules.set_length.first_to",static_cast<int>(format));
}
inline const char* RotationText(room::RotationMode rotation) {
    return loc::T(rotation==room::RotationMode::LoserStays?"rules.rotation.loser_stays":
        rotation==room::RotationMode::BothRotate?"rules.rotation.both_rotate":"rules.rotation.winner_stays");
}
inline const char* RotationDetail(room::RotationMode rotation) {
    return loc::T(rotation==room::RotationMode::LoserStays?"rules.rotation.loser_stays.detail":
        rotation==room::RotationMode::BothRotate?"rules.rotation.both_rotate.detail":"rules.rotation.winner_stays.detail");
}
// "First to 2, Winner stays", or "No set length" when nobody rotates.
inline std::string SetSummaryText(const room::Rules& rules) {
    if(rules.format==room::SetFormat::Unlimited) return SetLengthText(rules.format);
    return loc::Tf("rules.set_summary",SetLengthText(rules.format),RotationText(rules.rotation));
}
// The rule the game defines (ember::GameCatalog::gameRule), in its own words.
inline const char* GameRuleChoiceName(const ember::GameRule& game,std::uint8_t choice) {
    return game.choices[choice<game.choiceCount?choice:0];
}
// The row carries the rule's choices, so it is stepped and chosen as a list
// wherever it is shown.
inline MenuEntry GameRuleRow(const ember::GameRule& game,std::uint8_t choice,bool enabled,const char* reason) {
    auto row=Value("game-rule",game.name,GameRuleChoiceName(game,choice),enabled?game.detail:reason,enabled);
    OfferSteps(row,std::vector<std::string>(game.choices,game.choices+game.choiceCount));
    return row;
}
// The lineup is a table rule. One room can host different team sizes.
inline const char* PairPlayName(room::PairPlay play) {
    switch(play){
    case room::PairPlay::Scramble:return loc::T("rules.pair_play.scramble");
    case room::PairPlay::Tag:return loc::T("rules.pair_play.tag");
    case room::PairPlay::DuoVsSolo:return loc::T("rules.pair_play.duo");
    case room::PairPlay::CoopTraining:return loc::T("rules.pair_play.training");
    }
    return "";
}
inline const char* PairPlayDetail(room::PairPlay play) {
    if(play==room::PairPlay::DuoVsSolo)return loc::T("rules.pair_play.duo.detail");
    if(play==room::PairPlay::CoopTraining)return loc::T("rules.pair_play.training.detail");
    return loc::T("rules.pair_play.detail");
}
// The Pair play row, which only rules for a table of pairs have (`teams`): the host's to step (enabled; else `reason`
// says why not), or shown to everyone else with its own detail as the reason.
inline void PairPlayRows(std::vector<MenuEntry>& rows,room::Teams teams,room::PairPlay play,bool enabled,const char* reason) {
    if(teams!=room::Teams::Pairs) return;
    rows.push_back(Value("pair-play",loc::T("rules.pair_play"),PairPlayName(play),enabled?PairPlayDetail(play):reason,enabled));
}
// A Practice room uses its own clock
// (room::MatchRoundTime), so its rules have no round time row. A game
// without editions has no Edition select row, and one with no prompt over
// its result screen no Instant rematch row.
inline void RuleRows(std::vector<MenuEntry>& rows,const room::Rules& rules,bool enabled,const char* reason,bool practice) {
    if(ember::Catalog().editions) rows.push_back(Switch("edition",loc::T("rules.edition_select"),rules.editionSelect,reason,enabled));
    rows.push_back(Value("rounds",loc::T("rules.rounds"),std::to_string(rules.roundCount),reason,enabled));
    if(!practice) rows.push_back(Value("time",loc::T("rules.round_time"),std::to_string(rules.roundTime),reason,enabled));
    rows.push_back(Value("set-length",loc::T("rules.set_length"),SetLengthText(rules.format),enabled?loc::T("rules.set_length.detail"):reason,enabled));
    // Only a set that ends can hand a seat over.
    const bool rotates=rules.format!=room::SetFormat::Unlimited;
    rows.push_back(Value("rotation",loc::T("rules.rotation"),RotationText(rules.rotation),
        !rotates?loc::T("rules.rotation.needs_set"):enabled?RotationDetail(rules.rotation):reason,enabled&&rotates));
    if(ember::Catalog().rematchInPlace) rows.push_back(Switch("instant-rematch",loc::T("rules.instant_rematch"),rules.instantRematch,
        enabled?loc::T("rules.instant_rematch.detail"):reason,enabled));
    if(const ember::GameRule* game=ember::Catalog().gameRule) rows.push_back(GameRuleRow(*game,rules.gameRule,enabled,reason));
}
// A room's Teams (room::Snapshot::teams): one player a side (1v1), or two at every table (2v2, a room of pairs), where
// the room offers pairs (room::PairsOffered). Create's row ("teams") and the host's in Room settings ("room-teams").
// Its detail says what 2v2 is, then `needs` (what it takes of the room; Create's row says, so empty elsewhere), then
// that a 2v2 game is not ranked (room::GameCounted).
inline MenuEntry TeamsRow(const char* id,room::Teams teams,std::string_view needs,bool enabled) {
    std::string detail=loc::T("rules.teams.detail");
    if(!needs.empty()) detail.append("\n").append(needs);
    detail.append("\n").append(loc::T("rules.teams.unrated"));
    return Value(id,loc::T("rules.teams"),loc::T(teams==room::Teams::Pairs?"rules.teams.pairs":"rules.teams.singles"),detail,enabled);
}
// An Arcade or King of the hill room's option: the set's winner keeps their
// fighter (room::Rules::winnerKeepsFighter).
inline MenuEntry WinnerKeepsFighterRow(bool on,bool enabled,const char* reason) {
    return Switch("winner-keeps-fighter",loc::T("rules.winner_keeps_fighter"),on,
        enabled?loc::T("rules.winner_keeps_fighter.detail"):reason,enabled);
}
// Practice can use a native clock even if 9999 is not an ordinary round time.
inline bool PracticeRoomsOffered() {
    return ember::Catalog().unlimitedPractice || ember::PlayableRoundTime(room::PracticeRoundTime);
}
// Create's choice of a Practice room, fixed for the room's life (room::Snapshot::practice).
inline MenuEntry PracticeRoomRow(bool on,bool enabled) {
    return Switch("practice-room",loc::T("room.practice"),on,
        loc::Tf("room.practice.detail",room::PracticeRoundTime),enabled);
}
// A room type's words, the text keys of each room::RoomType: its name (Classic,
// Arcade, King of the hill) and how it plays, wherever a room's type is shown
// (Create's row, the public room list and the room's status line). Out of
// range, which no room holds, Arcade's, as any type but Classic read before.
struct RoomTypeWords { const char* name; const char* detail; };
inline const RoomTypeWords& WordsOf(room::RoomType type) {
    static const RoomTypeWords words[]={
        {"room.type.classic","room.type.classic_detail"},
        {"room.type.arcade","room.type.arcade_detail"},
        {"room.type.king","room.type.king_detail"}};
    return words[room::ValidRoomType(static_cast<int>(type))?static_cast<std::size_t>(type):static_cast<std::size_t>(room::RoomType::Arcade)];
}
inline const char* RoomTypeName(room::RoomType type) { return loc::T(WordsOf(type).name); }
inline const char* RoomTypeDetail(room::RoomType type) { return loc::T(WordsOf(type).detail); }
// Create's choice of the room's type, fixed for its life (room::Snapshot::type).
inline MenuEntry RoomTypeRow(room::RoomType type,bool enabled) {
    return Value("room-type",loc::T("room.type"),RoomTypeName(type),RoomTypeDetail(type),enabled);
}
// Create's choice of whose input delay the room plays at, fixed for the room's life (room::Snapshot::delayPolicy).
inline MenuEntry DelayPolicyRow(room::DelayPolicy policy,bool enabled) {
    return Value("delay-policy",loc::T("room.delay_policy"),
        loc::T(policy==room::DelayPolicy::Own?"room.delay_policy.own":"room.delay_policy.shared"),loc::T("room.delay_policy.detail"),enabled);
}
// The room's Wired players only rule (room::Snapshot::wiredOnly): Create's
// choice, kept with the room defaults (id "wired-only"), and the host's in
// Room settings (id "room-wired-only").
inline MenuEntry WiredOnlyRow(const char* id,bool on,const std::string& detail,bool enabled) {
    return Switch(id,loc::T("room.wired_only"),on,detail,enabled);
}
// The room's Tiny fighters allowed rule (room::Snapshot::tinyFighters): Create's
// choice for a private room (id "tiny-fighters") and the host's in Room
// settings (id "room-tiny-fighters").
inline MenuEntry TinyFightersRow(const char* id,bool on,const std::string& detail,bool enabled) {
    return Switch(id,loc::T("room.tiny_fighters"),on,detail,enabled);
}
// The room's Skip winner scenes rule (room::Snapshot::skipScenes): the host's
// in Room settings (id "room-skip-scenes"); every member sees it.
inline MenuEntry SkipScenesRow(const char* id,bool on,const std::string& detail,bool enabled) {
    return Switch(id,loc::T("room.skip_scenes"),on,detail,enabled);
}
// The room's Banned stages rule (room::Snapshot::bannedStages): the row in Room
// settings (id "room-banned-stages") that opens the page of stages, with how
// many are banned; and one stage's row on that page (id "ban-stage-<id>"),
// Banned or Allowed, which the host turns with Left/Right or Select.
inline MenuEntry BannedStagesRow(const char* id,std::size_t count,const std::string& detail) {
    auto row=Value(id,loc::T("room.banned_stages"),count?loc::Tf("room.banned_stages.count",static_cast<int>(count)):std::string(loc::T("common.none")),detail,true);
    row.adjustable=false;row.opens=true;
    return row;
}
inline MenuEntry BannedStageRow(std::int64_t id,const std::string& name,bool banned,bool enabled) {
    return Value("ban-stage-"+std::to_string(id),name,loc::T(banned?"room.banned_stages.tag":"room.banned_stages.allowed"),std::string(),enabled);
}
// The room's Max ping (room::Snapshot::maxPingMs), Off or one of
// room::MaxPingChoices, beside Wired players only: Create's choice, kept with
// the room defaults (id "max-ping"), and the host's in Room settings (id "room-max-ping").
inline MenuEntry MaxPingRow(const char* id,int ms,const std::string& detail,bool enabled) {
    return Value(id,loc::T("room.max_ping"),ms?loc::Tf("room.latency.value",ms):std::string(loc::T("common.off")),detail,enabled);
}
// A private room's Privacy (room::Snapshot::friendsHidden): Friends lets the
// friends of anyone in the room join it, Hidden shows them only that it is
// private. Create's choice, kept with the room defaults (id "privacy"), and
// the host's in Room settings (id "room-privacy").
inline MenuEntry PrivacyRow(const char* id,bool hidden,const std::string& detail,bool enabled) {
    return Value(id,loc::T("room.privacy"),loc::T(hidden?"room.privacy.hidden":"room.privacy.friends"),detail,enabled);
}
inline bool AdjustRule(room::Rules& rules,const MenuAction& a,bool offerPrivateLayouts) {
    if(a.kind!=MenuAction::Adjust) return false;
    if(a.id=="edition") rules.editionSelect=a.delta>0;
    else if(a.id=="rounds") Step(rules.roundCount,PlayableRoundCounts(),a.delta);
    else if(a.id=="time") Step(rules.roundTime,PlayableRoundTimes(),a.delta);
    else if(a.id=="set-length") {
        std::vector<int> lengths;
        for(int n=0;n<=room::MaxSetLength;++n) lengths.push_back(n);
        Step(rules.format,lengths,a.delta);
    }
    else if(a.id=="rotation"&&rules.format!=room::SetFormat::Unlimited) Step(rules.rotation,{0,1,2},a.delta);
    else if(a.id=="instant-rematch") rules.instantRematch=a.delta>0;
    else if(a.id=="winner-keeps-fighter") rules.winnerKeepsFighter=a.delta>0;
    else if(a.id=="pair-play") {
        std::vector<int> choices;
        for(const auto play:room::PairPlays)
            if(offerPrivateLayouts||!room::PrivatePairPlay(play))choices.push_back(static_cast<int>(play));
        Step(rules.pairPlay,choices,a.delta);
    }
    else if(a.id=="game-rule"&&ember::Catalog().gameRule) {
        std::vector<int> choices;
        for(int n=0;n<ember::Catalog().gameRule->choiceCount;++n) choices.push_back(n);
        Step(rules.gameRule,choices,a.delta);
    }
    else return false;
    return true;
}
} }
