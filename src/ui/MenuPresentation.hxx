#pragma once
#include "MenuNavigation.hxx"
#include "../common/Localization.hxx"
#include <cctype>

namespace sf4e { namespace ui {
// Presentation names stay independent of stable navigation identities.
// nullptr for a screen with no name of its own.
inline const char* MenuScreenName(const std::string& screen) {
    // Every screen the shell, the fighter selector, training and recovery can
    // push. ScreenNames in controller_navigation_test checks the screens it
    // lists, so add a new screen there too.
    const std::pair<const char*,const char*> names[]={
        {"home",loc::T("screen.home")},{"welcome",loc::T("welcome.title")},{"online",loc::T("screen.online")},{"selection",loc::T("screen.selection")},
        {"button-layout",loc::T("player.button_layout")},{"button-layout-button",loc::T("button_layout.edit_button")},{"button-layout-list",loc::T("button_layout.layout")},
        {"player",loc::T("screen.player")},{"controllers",loc::T("player.controllers")},
        {"main-character",loc::T("screen.main_character")},{"about",loc::T("screen.about")},
        {"profile",loc::T("home.profile")},{"card",loc::T("profile.tab.card")},{"card-edit",loc::T("card.edit")},{"fighters",loc::T("profile.tab.fighters")},{"friends",loc::T("profile.tab.friends")},{"awards",loc::T("screen.awards")},
        {"sets",loc::T("profile.tab.sets")},{"player-card",loc::T("profile.tab.card")},{"player-fighters",loc::T("profile.tab.fighters")},{"player-sets",loc::T("profile.tab.sets")},{"player-awards",loc::T("screen.awards")},
        {"player-pick",loc::T("profile.pick_screen")},{"player-sets-filter",loc::T("archive.filters")},{"player-sets-fighter",loc::T("archive.f_fighter")},{"player-sets-set",loc::T("profile.tab.sets")},
        {"training",loc::T("training_select.title")},{"sent-reports",loc::T("reports.sent_list")},{"discord-invitation",loc::T("screen.room_invitation")},
        {"public-rooms",loc::T("screen.public_rooms")},{"rankings",loc::T("screen.rankings")},{"rankings-board",loc::T("rankings.players")},{"rankings-points",loc::T("rankings.points_title")},{"identity",loc::T("screen.identity")},{"identity-backup",loc::T("screen.identity_backup")},
        {"public-conduct",loc::T("conduct.title")},{"public-case",loc::T("moderation.title")},
        {"linked-accounts",loc::T("screen.linked_accounts")},{"tournament-matches",loc::T("screen.tournament_matches")},{"tournament-desk",loc::T("screen.tournament_desk")},{"desk-event",loc::T("desk.view.queue")},{"desk-set",loc::T("tournament.match")},{"desk-draft",loc::T("desk.draft.new")},{"discord-connect",loc::T("screen.connect_discord")},
        {"assignment",loc::T("screen.assignment")},{"create",loc::T("online.create")},{"join",loc::T("online.join")},
        {"room",loc::T("screen.room")},{"room-table",loc::T("screen.table")},
        {"room-members",loc::T("screen.members")},{"room-member",loc::T("screen.member")},{"room-report",loc::T("report.action")},{"room-chat",loc::T("screen.chat")},
        {"room-admin",loc::T("screen.room_settings")},
        {"card-pins",loc::T("card.pins_row")},{"card-looking",loc::T("card.looking_row")},
        {"stage",loc::T("selection.stage")},{"options",loc::T("selection.additional_options")},
        {"basic",loc::T("training.menu.tab.basic")},{"dummy",loc::T("training.menu.tab.dummy")},{"recording",loc::T("training.menu.tab.recording")},
        {"reply",loc::T("training.menu.tab.reversal")},{"display",loc::T("training.menu.tab.display")},{"check",loc::T("training.combo_check")},
        {"shortcuts",loc::T("training.menu.basic.shortcuts")},{"reply-slots",loc::T("training.menu.rev.slots")},{"reply-slot",loc::T("training.reply.moves")},
        {"classic",loc::T("training.meter.classic")},{"hitboxes",loc::T("training.hitboxes")},{"data",loc::T("training.data")},{"parts",loc::T("training.hud")},
        {"input-history",loc::T("training.input_history")},{"last-move",loc::T("training.frame_data")},{"check-fighters",loc::T("training.combo_check.fighters")},
        {"developer","Developer"},
        {"recovery",loc::T("screen.recovery")},{"updates",loc::T("screen.updates")},{"replays",loc::T("replays.title")},{"news",loc::T("home.news")},{"notifications",loc::T("home.news")},{"news-updates",loc::T("home.news")},{"news-changelog",loc::T("home.news")},{"replay-sets",loc::T("replays.title")},{"replay-set",loc::T("replays.title")},{"replay-archive",loc::T("replays.title")},{"replay-archive-filter",loc::T("archive.filters")},{"replay-archive-fighter",loc::T("archive.f_fighter")},{"replay-archive-set",loc::T("replays.title")},{"replay-filter",loc::T("replays.filter")},{"replay-inputs",loc::T("replays.inputs")},{"replay-export",loc::T("export.title")},
        {"report",loc::T("reports.title")}};
    for(const auto& name:names)if(screen==name.first)return name.second;
    return nullptr;
}
inline std::string MenuScreenLabel(const std::string& screen) {
    if(const char* name=MenuScreenName(screen))return name;
    std::string label=screen;bool word=true;
    for(auto& c:label){if(c=='-')c=' ';if(word)c=static_cast<char>(std::toupper(static_cast<unsigned char>(c)));word=c==' ';}
    return label;
}
inline const char* MenuPrimaryHint(const MenuEntry* entry) {
    if(!entry)return nullptr;
    const auto opens=MenuSelectOpens(*entry);
    if(opens==SelectOpens::Nothing)return nullptr;
    if(!entry->hint.empty())return entry->hint.c_str();
    // A row of places names what Select takes, or nothing while it would take none.
    if(entry->segmentKind==SegmentKind::Places)return nullptr;
    switch(opens){
    case SelectOpens::Reader:return loc::T("menu.read");
    case SelectOpens::Edit:return loc::T("menu.edit");
    case SelectOpens::Choice:return loc::T("menu.choose");
    case SelectOpens::Confirm:return loc::T("menu.review");
    default:return loc::T("menu.select");
    }
}
} }
