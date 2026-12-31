#include "RoomControls.hxx"
#include "ArcadeFloor.hxx"
#include "RoomFeedback.hxx"
#include "../session/MemberLatency.hxx"
#include "../session/RoomQueries.hxx"
#include "Theme.hxx"
#include "Lineup.hxx"
#include "SelectionLabels.hxx"
#include "../common/GameCatalog.hxx"
#include "MenuRows.hxx"
#include "../common/Localization.hxx"
#include <algorithm>
#include <cctype>

namespace sf4e { namespace ui { namespace room_controls {
namespace {
const char* ChangeBlockerKey(room::SeatHold hold) {
    switch (hold) {
    case room::SeatHold::UnreadyFirst: return "room.change_fighter.unready";
    case room::SeatHold::Unresolved: return "room.result_unresolved.detail";
    case room::SeatHold::AwaitingResult: return "room.awaiting_result";
    default: return "room.match_active";
    }
}
constexpr SeatOption SeatOptionList[] = {
    {"sit-p1", room::ActionKind::Queue, 0, "room.take_p1_seat", "room.take_p1_seat"},
    {"sit-p2", room::ActionKind::Queue, 1, "room.take_p2_seat", "room.take_p2_seat"},
    // A table of pairs' partner seats (room::TableSeats): beside P1, beside P2.
    {"sit-p3", room::ActionKind::Queue, 2, "room.take_p1_partner_seat", "room.take_p1_partner_seat"},
    {"sit-p4", room::ActionKind::Queue, 3, "room.take_p2_partner_seat", "room.take_p2_partner_seat"},
    {"queue", room::ActionKind::Queue, -1, "room.join_queue", "room.join_queue"},
    {"watch", room::ActionKind::Watch, -1, "room.choice.watch", "room.watch_next"},
    {"unwatch", room::ActionKind::Unwatch, -1, "room.choice.unwatch", "room.stop_watching"},
};
// Why a seated fighter cannot ready at this table now, or empty. Everything
// the room is still finishing (draining, checkpoint, receipt, result) stays
// behind the runtime, which parks the press and reports only a real failure.
std::string ReadyBlocker(const ShellView& v, const room::Table& t) {
    using room::TablePhase;
    const bool finishedGame = t.phase == TablePhase::Playing && v.session.match == netplay::MatchState::PostMatch;
    if (!RoomActionsAvailable(v) && !RoomCheckpointPending(v)) return RoomWaitReason(v);
    if (t.phase == TablePhase::Paused) return loc::T("room.result_unresolved.detail");
    if (t.phase == TablePhase::Ready) return loc::T("room.both_ready");
    if (t.phase == TablePhase::Playing && !finishedGame) return loc::T("room.match_in_progress.detail");
    if (!room::SeatsFilled(t)) return loc::T("room.waiting_other_seat");
    if (!v.controllerReady) return loc::T("room.controller_required");
    return v.selectionError;
}
// The deciding pair's Rematch for `seat`: open until chosen, while the room
// takes actions now. The bar's Ready and every other view of it ask this.
bool ArcadeRematchOpen(const ShellView& v, const room::Table& t, int seat) {
    return t.deciding && seat >= 0 && seat < 2 && !t.rematch[seat] && RoomActionsAvailable(v);
}
}
const char* PhaseName(const room::Table& table) {
    switch (table.phase) {
    case room::TablePhase::Waiting: return loc::T("room.phase.waiting");
    case room::TablePhase::Ready: return loc::T(table.spectatorHold ? "room.phase.holding" : "room.phase.preparing");
    case room::TablePhase::Playing: return loc::T("room.phase.in_game");
    case room::TablePhase::Paused: return loc::T("room.phase.unresolved");
    case room::TablePhase::Closed: return loc::T("room.phase.closed");
    default: return loc::T("room.phase.open");
    }
}
std::string CabinetState(const room::Snapshot& s, std::size_t cabinet) {
    const auto* m = room::FindMember(s, s.cabinets[cabinet]);
    if (!m || m->table < 0) return {};
    const auto& t = s.tables[m->table];
    const int side = t.p2 == m->id ? 1 : 0;
    const auto* other = room::FindMember(s, side ? t.p1 : t.p2);
    std::string text = other ? loc::Tf("room.arcade_vs", other->name) : std::string(loc::T("room.arcade_waiting"));
    if (other && t.deciding) text += std::string(" \xC2\xB7 ") + loc::T(ArcadeAnswerKey(t, side));
    else if (other && !SetScoreText(t.score).empty()) text += " \xC2\xB7 " + SetScoreText(t.score);
    if (s.streaks[cabinet]) text += " \xC2\xB7 " + loc::Tf("room.streak", s.streaks[cabinet]);
    return text;
}
const char* ArcadeAnswerKey(const room::Table& table, int seat) {
    return table.wantsNew[seat] ? "room.new_opponent_chosen" : table.rematch[seat] ? "room.rematch_chosen" : "room.rematch_ask";
}
ArcadeChoice DescribeArcadeChoice(const ShellView& v, std::size_t table, int seat) {
    ArcadeChoice choice;
    if (table >= v.room.tables.size() || seat < 0 || seat > 1) return choice;
    const auto& t = v.room.tables[table];
    // A swap with the one waiting elsewhere is a new opponent now, as parting is.
    const char* next = room::ArcadeNewOpponentFor(v.room, table) == room::ArcadeNewOpponent::Wait ? "room.new_opponent_wait" : "room.new_opponent_detail";
    // A room busy elsewhere (recovering, closing, catching up) takes neither
    // answer yet, and both say why, as Ready does.
    const bool takes = RoomActionsAvailable(v);
    choice.rematchOpen = ArcadeRematchOpen(v, t, seat);
    choice.newOpponentOpen = takes && t.deciding && !t.wantsNew[seat];
    choice.rematchDetail = takes ? std::string(loc::T("room.rematch_detail")) : std::string(RoomWaitReason(v));
    choice.newOpponentDetail = takes ? std::string(loc::T(next)) : std::string(RoomWaitReason(v));
    return choice;
}
std::string StreakText(const room::Table& t, room::MemberId member) {
    return member && t.streakHolder == member && t.streak >= 2 ? loc::Tf("room.streak", t.streak) : std::string();
}
std::string IdleText(const room::Member& member, std::uint64_t elapsedMs) {
    const bool waiting = member.status == room::MemberStatus::Idle || member.status == room::MemberStatus::Queued ||
        member.status == room::MemberStatus::Seated;
    if (waiting && member.training) return loc::T("room.in_training");
    const auto idleSeconds = RoomIdleSeconds(member, elapsedMs);
    if (!waiting || idleSeconds < 60) return {};
    const unsigned minutes = idleSeconds / 60;
    return minutes < 60 ? loc::Tf("room.idle_minutes", minutes) : loc::Tf("room.idle_hours", minutes / 60, minutes % 60);
}
bool GameLive(const ShellView& v) { return netplay::Fighting(v.session.match); }
bool PostMatch(const ShellView& v) { return v.session.match == netplay::MatchState::PostMatch; }
const char* LeaveBlockerKey(room::SeatHold hold) {
    switch (hold) {
    case room::SeatHold::UnreadyFirst: return "room.leave_seat.unready_first";
    case room::SeatHold::Unresolved: return "room.leave_seat.abandon_first";
    case room::SeatHold::AwaitingResult: return "room.awaiting_result";
    default: return "room.leave_seat.finish_first";
    }
}
bool TerminalFenced(const ShellView& v, room::ActionKind kind, std::size_t table) {
    if (kind != room::ActionKind::Queue && kind != room::ActionKind::Watch &&
        kind != room::ActionKind::Ready && kind != room::ActionKind::Unready) return false;
    // Unready of a press the runtime still holds is withdrawn there and never
    // reaches the room, so it does not wait for the last game to close.
    if (kind == room::ActionKind::Unready && v.readyPress == netplay::ReadyPress::Held) return false;
    return v.room.localTerminalPending ||
        (table < v.room.terminalPending.size() && v.room.terminalPending[table]);
}
const char* TerminalPendingReason() {
    return loc::T("room.terminal_pending");
}
std::string SeatFence(const ShellView& v, room::ActionKind kind, std::size_t table) {
    if (kind != room::ActionKind::Queue) return {};
    const auto* local = room::FindMember(v.room, v.room.localMember);
    if (!local || room::PlaceOf(v.room, local->id).kind == room::Place::Kind::Seat) return {};
    if (!room::LinkMaySit(v.room, local->link)) return loc::T("room.reject.wired_only");
    if (!v.room.maxPingMs) return {};
    const auto opponents = room::PingOpponents(v.room, local->id, table);
    if (const auto over = room::PingOverLimit(v.room, opponents, session::MeasuredPings(v.memberLatency, v.knownPings, v.room)); over.Over()) {
        const auto* opponent = room::FindMember(v.room, over.opponent);
        return loc::Tf("room.max_ping.over", opponent ? opponent->name : std::string(loc::T("room.player")), over.ms, v.room.maxPingMs);
    }
    // A watcher's helper measures nobody until the watched game is left.
    const bool inGame = v.watchedGame.Active() || room::InGame(v.room, local->id);
    switch (session::PendingPing(v.memberLatency, v.knownPings, v.room, opponents, inGame)) {
    case session::PingPending::Measuring: return loc::T("room.max_ping.measuring");
    case session::PingPending::AfterGame: return loc::T("room.max_ping.after_watching");
    case session::PingPending::None: break;
    }
    return {};
}
std::string LeaveRoomDetail(const ShellView& v) {
    std::string detail = loc::T("room.leave.detail");
    const auto* local = room::FindMember(v.room, v.room.localMember);
    const auto place = room::PlaceOf(v.room, v.room.localMember);
    if (place.kind == room::Place::Kind::Seat) {
        const auto& table = v.room.tables[place.table];
        if (table.phase == room::TablePhase::Paused) detail += loc::T("room.leave.unresolved");
        else if (table.phase == room::TablePhase::Playing || (table.phase == room::TablePhase::Ready && !table.spectatorHold))
            detail += loc::T("room.leave.active");
        else detail += loc::T("room.leave.seat");
    } else if (place.kind == room::Place::Kind::Queue) detail += loc::T("room.leave.queue");
    if (v.watchedGame.Active()) detail += loc::T("room.leave.watching");
    if (local && local->id == room::ActingHost(v.room) && v.room.members.size() > 1) detail += loc::T("room.leave.host");
    return detail;
}
const SeatOption* FindSeatOption(const std::string& id) {
    for (const auto& option : SeatOptionList) if (id == option.id) return &option;
    return nullptr;
}
std::vector<MenuChoice> SeatChoices(const ShellView& v, const room::Table& t) {
    const auto& s = v.room;
    if (s.tournament.Active() || !room::FindMember(s, s.localMember) || room::PlaceOf(s, s.localMember).kind != room::Place::Kind::None) return {};
    static const char* const seatIds[] = {"sit-p1", "sit-p2", "sit-p3", "sit-p4"};
    // The layout's walk order: P1, P2 for singles; each side's lead then its
    // partner (0, 2, 1, 3); DuoVsSolo's left pair then its right solo (0, 2, 1).
    const auto layout = room::LayoutOf(t);
    std::vector<const char*> ids;
    for (int k = 0; k < layout.Seats(); ++k) {
        const int seat = layout.Walk(k);
        if (room::SeatOpenNow(t, seat)) ids.push_back(seatIds[seat]);
    }
    if (ids.empty()) ids.push_back("queue");
    // Anyone at the table is someone to watch, where anyone may watch.
    if ((t.p1 || t.p2) && room::Watchable(t)) ids.push_back(room::WatchesByChoice(t, s.localMember) ? "unwatch" : "watch");
    std::vector<MenuChoice> offers;
    for (const char* id : ids) {
        const auto* option = FindSeatOption(id);
        if (WatchingClosed(v, option->kind, option->seat)) continue;
        MenuChoice offer{id, loc::T(option->label), loc::T(option->detail) + WatchingNote(v, option->kind)};
        if (!RoomTakesNow(v, option->kind, t.id)) { offer.enabled = false; offer.detail = RoomWaitReason(v); }
        else if (TerminalFenced(v, option->kind, t.id)) { offer.enabled = false; offer.detail = TerminalPendingReason(); }
        else if (auto fence = SeatFence(v, option->kind, t.id); !fence.empty()) { offer.enabled = false; offer.detail = std::move(fence); }
        offers.push_back(std::move(offer));
    }
    return offers;
}
std::string TableRulesText(const ShellView& v, const room::Table& t) {
    const std::string text = v.room.practice && ember::Catalog().unlimitedPractice
        ? loc::Tf("room.rules_summary_practice_no_edition", t.rules.roundCount, room::PracticeRoundTime)
        : t.rules.format == room::SetFormat::Unlimited ? loc::Tf("room.table_rules_line", t.rules.roundCount, room::MatchRoundTime(v.room, t)) :
        SetSummaryText(t.rules);
    if (t.teams == room::Teams::Pairs && room::PrivatePairPlay(t.rules.pairPlay))
        return std::string(PairPlayName(t.rules.pairPlay)) + (text.empty() ? "" : " \xC2\xB7 ") + text;
    return text;
}
std::string RoomRulesText(const ShellView& v, const room::Table& t) {
    std::string text;
    const auto add = [&](const std::string& part) { text += (text.empty() ? "" : " \xC2\xB7 ") + part; };
    if (v.room.practice) add(loc::T("room.table_footer_practice"));
    if (v.room.delayPolicy == room::DelayPolicy::Own) add(loc::T("room.table_footer_own_delay"));
    if (v.room.wiredOnly) add(loc::T("room.table_footer_wired_only"));
    if (v.room.maxPingMs) add(loc::Tf("room.max_ping.rule", v.room.maxPingMs));
    add(TableRulesText(v, t));
    return text;
}
std::string TableCountsText(const room::Table& t) {
    const auto watching = t.spectators.size() + t.watchingNext.size();
    std::string text = t.queue.empty() ? std::string() : loc::Tf("room.table_queue", t.queue.size());
    if (watching) text += (text.empty() ? "" : " \xC2\xB7 ") + loc::Tf("room.table_watching", watching);
    return text;
}
PlaceExit ExitFromPlace(const ShellView& v) {
    PlaceExit exit;
    const auto place = room::PlaceOf(v.room, v.room.localMember);
    if (place.kind == room::Place::Kind::Seat) {
        const auto& t = v.room.tables[place.table];
        exit.table = place.table; exit.seat = true; exit.label = loc::T("room.leave_seat");
        if (const auto* floor = ArcadeFloorOf(v.room)) exit.row = floor->OwnRow(v.room);
        const auto hold = room::LeavingSeatHold(t, place.seat, GameLive(v), PostMatch(v));
        if (hold == room::SeatHold::None) { exit.allowed = true; exit.cost = room::CostOfLeavingSeat(t); }
        else if (hold == room::SeatHold::UnreadyFirst) {
            exit.allowed = true; exit.unready = true; exit.seatIndex = place.seat; exit.label = loc::T("room.cancel_start");
        }
        else exit.blocker = loc::T(LeaveBlockerKey(hold));
        // A tournament fighter's seat is the match's: it is given up only by
        // leaving the room, so there is nothing to leave here but a held start.
        if (v.room.tournament.Active() && place.table == room::TournamentTable && !exit.unready) return PlaceExit{};
    } else if (place.kind == room::Place::Kind::Queue) {
        exit.table = place.table; exit.allowed = true; exit.label = loc::T("room.leave_queue");
    } else if (place.kind == room::Place::Kind::Line) {
        // Standing up from the cabinet, which Unqueue names as Queue does.
        const int cabinet = room::CabinetOf(v.room, v.room.localMember);
        exit.table = cabinet % static_cast<int>(room::TableCount); exit.allowed = true; exit.label = loc::T("room.leave_seat");
        exit.row = ArcadeFloorOf(v.room)->OwnRow(v.room);
    }
    return exit;
}
bool OnOwnPlace(const PlaceExit& place, const std::string& focus) {
    return place.table >= 0 && focus == (place.row.empty() ? "table-" + std::to_string(place.table) : place.row);
}
AbandonableGame AbandonableAt(const ShellView& v, const room::Table& t) {
    const auto place = room::PlaceOf(v.room, v.room.localMember);
    if (place.kind != room::Place::Kind::Seat || place.table != static_cast<int>(t.id)) return AbandonableGame::None;
    if (t.phase == room::TablePhase::Paused) return AbandonableGame::Unresolved;
    return t.phase == room::TablePhase::Playing && v.practiceFight ? AbandonableGame::Practice : AbandonableGame::None;
}
bool LeavesWatchedGame(const ShellView& v, std::size_t table) {
    const auto leave = netplay::LeaveOfWatchedGame(v.room, v.watchedGame);
    return (leave == netplay::WatchedLeave::Unwatch || leave == netplay::WatchedLeave::LeaveGame) &&
        table == static_cast<std::size_t>(v.watchedGame.table);
}
bool RoomTakesNow(const ShellView& v, room::ActionKind kind, std::size_t table) {
    return RoomActionsAvailable(v) ||
        (RoomCheckpointPending(v) && kind == room::ActionKind::Unwatch && LeavesWatchedGame(v, table));
}
bool WatchingClosed(const ShellView& v, room::ActionKind kind, int seat) {
    return !v.canWatch && (kind == room::ActionKind::Watch || (kind == room::ActionKind::Queue && seat < 0 && !room::RulesOf(v.room).cabinets));
}
bool EndsWatchedView(const ShellView& v, room::ActionKind kind) {
    return v.watchedGame.Active() && (kind == room::ActionKind::Queue || kind == room::ActionKind::Watch);
}
std::string WatchingNote(const ShellView& v, room::ActionKind kind) {
    if (!v.watchedGame.Active()) return {};
    if (EndsWatchedView(v, kind)) return loc::T("room.watching_ends");
    return kind == room::ActionKind::Unqueue ? loc::T("room.leave_queue.watching") : "";
}
bool LeaveBlocked(const ShellView& v) {
    const auto exit = ExitFromPlace(v);
    return exit.table >= 0 && !exit.allowed;
}
std::string LeavingCostText(const room::LeavingCost& cost, const room::Table& t) {
    std::string text;
    if (cost.score) text = loc::Tf("room.leave_seat.costs_score", SetScoreText(t.score));
    if (cost.handsOver) text += std::string(text.empty() ? "" : " ") + loc::T("room.leave_seat.hands_over");
    return text;
}
ReadyControl DescribeReady(const ShellView& v, const room::Table& t, int seat) {
    using room::TablePhase;
    ReadyControl control;
    // A Ready the runtime still holds is taken back the same way.
    if (seat >= 0 && seat < room::SeatCount(t) && (room::ReadyCancellable(t, seat) || v.readyPress == netplay::ReadyPress::Held)) {
        control.label = loc::T("room.unready");
        control.detail = t.spectatorHold ? HoldText(v, t) + " " + loc::T("room.hold.cancel_detail") :
            std::string(loc::T(room::Seat(t, seat).ready ? "room.ready.cancel_detail" : "room.ready.locking"));
        if (RoomActionsAvailable(v)) control.kind = ReadyControl::Unready;
        else control.refusal = RoomWaitReason(v);
        return control;
    }
    // An in-flight Ready already says so on the control, so a second press
    // needs no refusal of its own.
    if (v.readyPress == netplay::ReadyPress::Sent) { control.label = loc::T("room.readying"); control.detail = loc::T("room.ready.locking"); return control; }
    const bool postMatch = v.session.match == netplay::MatchState::PostMatch;
    const bool finishedGame = t.phase == TablePhase::Playing && postMatch;
    control.label = loc::T(t.phase == TablePhase::Paused ? "room.phase.unresolved" : t.phase == TablePhase::Ready ? "room.preparing_match" :
        t.phase == TablePhase::Playing && !finishedGame ? "room.match_in_progress" : postMatch ? "room.ready_rematch" : "room.ready_up");
    // An Arcade pair readies again once both chose Rematch. Until then Ready
    // is the table's Rematch (ToggleReady), which needs no controller or pick.
    if (t.deciding && seat >= 0 && seat < 2) {
        control.label = loc::T("room.rematch");
        control.detail = loc::T("room.rematch_detail");
        if (!RoomActionsAvailable(v)) control.refusal = RoomWaitReason(v);
        else if (!ArcadeRematchOpen(v, t, seat)) control.refusal = control.detail;
        else control.kind = ReadyControl::Rematch;
        return control;
    }
    control.detail = control.refusal = ReadyBlocker(v, t);
    if (control.detail.empty()) {
        control.kind = postMatch ? ReadyControl::Rematch : ReadyControl::Ready;
        control.detail = ReadyWithText(v, t, seat) + "\n" + loc::T("room.ready.lock_detail") + "\n" + v.selectionSummary;
        if (v.opponentChangedFighter >= 0) control.detail = OpponentChangedText(v.opponentChangedFighter) + "\n" + control.detail;
    }
    return control;
}
BarButton ReadyButtonOf(const ReadyControl& control) {
    return {control.kind == ReadyControl::Unready ? std::string(loc::T("room.unready.short")) : std::string(control.label),
        control.refusal.empty() ? control.detail : control.refusal, control.kind != ReadyControl::None};
}
BarButton TableOptionsButton(const ShellView& v, int selected) {
    return {loc::T("room.table_options"), loc::Tf("room.table_options.detail", OptionsTable(v, selected) + 1), true};
}
std::vector<MenuChoice> OwnPlaceChoices(const ShellView& v, const room::Table& t, const PlaceExit& place) {
    std::vector<MenuChoice> choices;
    if (place.seat) {
        const auto ready = ReadyButtonOf(DescribeReady(v, t, room::PlaceOf(v.room, v.room.localMember).seat));
        choices.push_back({OwnPlace::Ready, ready.label, ready.detail, ready.enabled});
    }
    choices.push_back({OwnPlace::Leave, place.label, place.blocker, place.allowed});
    const auto options = TableOptionsButton(v, place.table);
    choices.push_back({OwnPlace::Options, options.label, options.detail, options.enabled});
    return choices;
}
std::string ReadyWithText(const ShellView& v, const room::Table& t, int seat) {
    const auto* opponent = seat >= 0 && seat < room::SeatCount(t) ? room::SeatOpponent(v.room, t.id, room::Seat(t, seat).member) : nullptr;
    const bool against = opponent && ember::ValidFighter(opponent->fighter);
    // The opponent's whole pick: a team by both names.
    const std::string opponentName = against ? LineupName(SharedLook(*opponent).lineup) : std::string();
    // A game with one Ultra choice has no Ultra to name, and a team names its partner with its point (fighterName).
    if (!NamesUltra(ember::LineupOf(v.selectedPick)))
        return against ? loc::Tf("room.ready.fighter_against", v.fighterName, opponentName) : loc::Tf("room.ready.fighter", v.fighterName);
    const auto ultra = UltraMove(v.selectedPick.fighter, v.selectedPick.ultra);
    return against ? loc::Tf("room.ready.with_against", v.fighterName, ultra, opponentName) :
        loc::Tf("room.ready.with", v.fighterName, ultra);
}
std::string TableStatusText(const ShellView& v, const room::Table& t, bool finishedGame) {
    const auto layout = room::LayoutOf(t);
    const auto state = [&](int seat) {
        const auto id = room::Seat(t, seat).member;
        if (!id) return std::string(loc::T("room.waiting_opponent"));
        const auto* member = room::FindMember(v.room, id);
        const bool local = id == v.room.localMember;
        if (member) NoteUserText(member->name);
        return (local ? std::string(loc::T("room.you")) : !member ? std::string(loc::T("room.player")) : member->name) +
            (room::Seat(t, seat).ready && !finishedGame ? loc::T("room.ready_suffix") :
             local && v.readyPress != netplay::ReadyPress::None ? loc::T("room.readying_suffix") : loc::T("room.not_ready_suffix"));
    };
    std::string status;
    int previousSide = -1;
    for (int row = 0; row < layout.Seats(); ++row) {
        const int seat = layout.Walk(row);
        if (seat < 0) continue;
        if (!status.empty()) status += layout.Side(seat) == previousSide ? " & " : " | ";
        status += state(seat);
        previousSide = layout.Side(seat);
    }
    return status;
}
std::string OpponentChangedText(int fighter) {
    return loc::Tf("room.opponent_changed_fighter", ember::FighterNameOr(fighter, "?"));
}
bool HoldingStart(const ShellView& v, const room::Table& t) {
    const auto* local = room::FindMember(v.room, v.room.localMember);
    return t.spectatorHold && local && local->spectatorLocked && v.room.localTerminalPending &&
        std::find(t.spectators.begin(), t.spectators.end(), local->id) != t.spectators.end();
}
std::string HoldText(const ShellView& v, const room::Table& t) {
    if (!t.spectatorHold || t.phase != room::TablePhase::Ready) return {};
    // An older host sends no time left: say how long it can last.
    const auto holdMs = RoomRemainingMs(t.holdRemainingMs, v.roomElapsedMs);
    if (!holdMs) return loc::Tf("room.waiting_spectators", room::SpectatorStartHoldMs / 1000);
    const unsigned seconds = (std::max)(1u, (holdMs + 999) / 1000);
    if (HoldingStart(v, t)) return loc::Tf("room.hold.waiting_you", seconds);
    // The room knows which locked-in spectators are still returning; the
    // snapshot names who is locked in, which is who the start can wait for.
    std::string names;
    for (const auto id : t.spectators) {
        const auto* member = room::FindMember(v.room, id);
        if (!member || !member->spectatorLocked || id == v.room.localMember) continue;
        names += (names.empty() ? "" : ", ") + member->name;
    }
    return names.empty() ? loc::Tf("room.hold.waiting_some", seconds) : loc::Tf("room.hold.waiting_for", names, seconds);
}
std::string HoldStatus(const ShellView& v, const room::Table& t) {
    if (!t.spectatorHold || t.phase != room::TablePhase::Ready) return {};
    const auto holdMs = RoomRemainingMs(t.holdRemainingMs, v.roomElapsedMs);
    if (!holdMs) return loc::T("room.phase.holding");
    const unsigned seconds = (std::max)(1u, (holdMs + 999) / 1000);
    return HoldingStart(v, t) ? loc::Tf("room.hold.waiting_you", seconds) : loc::Tf("room.hold.status", seconds);
}
ReadyDeadline DescribeReadyDeadline(const ShellView& v, const room::Table& t) {
    ReadyDeadline deadline;
    if (v.room.closed || !room::SeatsFilled(t) || (t.phase != room::TablePhase::Idle && t.phase != room::TablePhase::Waiting)) return deadline;
    const auto readyMs = RoomRemainingMs(t.readyRemainingMs, v.roomElapsedMs);
    // The room's clock runs for the one seat every other waits for (RoomAuthority::WaitingForReady).
    if (t.phase == room::TablePhase::Waiting && readyMs && readyMs <= 30000)
        for (int seat = 0; seat < room::SeatCount(t); ++seat)
            if (!room::Seat(t, seat).ready && room::OthersReady(t, seat)) { deadline.seat = seat; deadline.seconds = (readyMs + 999) / 1000; }
    const auto place = room::PlaceOf(v.room, v.room.localMember);
    const auto window = static_cast<unsigned>((std::max)(v.trainingReadySeconds, 0));
    if (window && place.kind == room::Place::Kind::Seat && place.table == static_cast<int>(t.id) && !room::Seat(t, place.seat).ready &&
        (!deadline.seconds || window < deadline.seconds)) {
        deadline.seat = place.seat; deadline.seconds = window; deadline.training = true;
    }
    if (!deadline.seconds) return deadline;
    const auto member = room::Seat(t, deadline.seat).member;
    const auto* fighter = room::FindMember(v.room, member);
    deadline.text = deadline.training ? TrainingReadyText(static_cast<int>(deadline.seconds)) :
        member == v.room.localMember ? loc::Tf("room.ready_timeout.you", deadline.seconds) :
        loc::Tf("room.ready_timeout.other", deadline.seconds, fighter ? fighter->name : loc::T("room.player"));
    return deadline;
}
TableBanner DescribeTableBanner(const ShellView& v, const room::Table& t) {
    TableBanner banner;
    banner.text = HoldText(v, t);
    if (!banner.text.empty()) return banner;
    // The room's own Ready deadline comes before why a fighter is away: it
    // takes the seat whatever the reason. The local player's Training window
    // is theirs alone and shows on the Ready row and the status line.
    const auto deadline = DescribeReadyDeadline(v, t);
    if (deadline.seconds && !deadline.training) { banner.text = deadline.text; banner.seat = deadline.seat; return banner; }
    // A fighter waiting in Training is being called back to an opponent who
    // sat down (TrainingCall's rule): everyone at the table can see why the
    // game has not started. The trainee is not told about themselves.
    if (room::SeatsFilled(t) && (t.phase == room::TablePhase::Idle || t.phase == room::TablePhase::Waiting)) {
        for (int seat = 0; seat < room::SeatCount(t); ++seat) {
            const auto* trainee = room::FindMember(v.room, room::Seat(t, seat).member);
            if (!trainee || !trainee->training || room::Seat(t, seat).ready || trainee->id == v.room.localMember) continue;
            banner.text = loc::Tf("room.training_call.calling", trainee->name);
            banner.seat = seat;
            return banner;
        }
    }
    const auto place = room::PlaceOf(v.room, v.room.localMember);
    // OpponentFighterWatch keeps the fighter only while the local player sits
    // at this matchup unready, so the seat is the other one at their table.
    if (v.opponentChangedFighter >= 0 && place.kind == room::Place::Kind::Seat && place.table == static_cast<int>(t.id)) {
        const int opponent = room::LayoutOf(t).Opponent(place.seat);
        if (opponent >= 0) {
            banner.text = OpponentChangedText(v.opponentChangedFighter);
            banner.seat = opponent;
        }
    }
    return banner;
}
std::string SelectionBlocker(const ShellView& v) {
    using room::TablePhase;
    const auto& s = v.room;
    if (s.localTerminalPending) return TerminalPendingReason();
    const bool mutableRoom = RoomActionsAvailable(v);
    if (mutableRoom && v.canEditSelection) return {};
    const auto place = room::PlaceOf(s, s.localMember);
    if (place.kind == room::Place::Kind::Seat) {
        const auto& t = s.tables[place.table];
        const bool active = t.phase == TablePhase::Ready || t.phase == TablePhase::Playing || t.phase == TablePhase::Paused;
        const auto hold = room::ChangingFighterHold(t, place.seat, PostMatch(v));
        if (active && !mutableRoom && !RoomCheckpointPending(v)) return RoomWaitReason(v);
        if (hold == room::SeatHold::UnreadyFirst) return loc::T(ChangeBlockerKey(hold));
        if (active && TerminalFenced(v, room::ActionKind::Ready, place.table)) return TerminalPendingReason();
        if (hold != room::SeatHold::None) return loc::T(ChangeBlockerKey(hold));
    }
    if (!mutableRoom) return RoomWaitReason(v);
    return !v.selectionLockReason.empty() ? v.selectionLockReason : std::string(loc::T("room.change_fighter.waiting"));
}
int OptionsTable(const ShellView& v, int selected) {
    const auto place = room::PlaceOf(v.room, v.room.localMember);
    const bool own = place.kind == room::Place::Kind::Seat || place.kind == room::Place::Kind::Queue;
    return own && place.table >= 0 && place.table < static_cast<int>(v.room.tables.size()) ? place.table : selected;
}
} } }
