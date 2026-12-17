#include "sf4e__NetplayRuntime.hxx"
#include "../session/TableSeats.hxx"

namespace sf4e { namespace NetplayFacade {
namespace {
// The room has finished this generation at the table: it committed the end of
// this very generation, or the table's phase has already left the game. Not
// IsRuntimeMatchEndCommitted: that is the last game this PC set up successfully,
// and a later one whose setup failed would pass for it.
bool GenerationFinished(const room::Table& table, std::uint64_t generation) {
	return (generation && runtime->teardown.committedEndGeneration == generation) || netplay::GenerationEnded(table, generation);
}

// What the player reads when this PC's match session fails (IrohMatchSession::Error).
// A spectator in the game, or one whose view never started, lost its one link,
// to P1: its stream, not a seat. A fighter whose game never started called it
// off for the table; any other failure lost the connection.
const char* MatchFailureNotice(const std::string& failure, bool spectator, bool entered) {
	const bool startTimedOut = failure == "match_start_timeout";
	if (spectator && (entered || startTimedOut)) return "runtime.spectator_stream_lost";
	return startTimedOut ? "runtime.match_start_timeout" : "runtime.match_connection_lost";
}

// Records the lock release a spectator owes the room after its own setup or
// stream failure of the admitted generation. It reads only the room projection
// and does not depend on a battle having been entered, so it covers a failure
// that happens before GGPO exists, and it runs apart from the generation-scoped
// action that retires the live link. A failure of a game whose end is known
// (checkFinished) owes nothing. Recording the same generation again keeps the
// release already pending, with its queued copy.
bool ArmSpectatorLockRelease(std::uint64_t generation, bool checkFinished) {
	if (!runtime || !RuntimeSession::netplay || !generation) return false;
	const auto& snapshot = RuntimeSession::netplay->client.GetRoomSnapshot();
	const auto member = std::find_if(snapshot.members.begin(), snapshot.members.end(),
		[&](const room::Member& item) { return item.id == snapshot.localMember; });
	if (member == snapshot.members.end() || member->table < 0 || member->table >= static_cast<std::int8_t>(room::TableCount)) return false;
	const auto table = static_cast<std::uint8_t>(member->table);
	const bool finished = checkFinished && GenerationFinished(snapshot.tables[table], generation);
	if (!netplay::SpectatorFailureOwesLockRelease(member->seat < 0, generation, finished)) return false;
	if (runtime->spectatorLockRelease.Pending() && runtime->spectatorLockRelease.Generation() == generation) return true;
	runtime->spectatorLockRelease.Arm(table, generation, snapshot.roomEpoch, GetTickCount64());
	// The one place that knows a lock-in ends because the view failed, not by the player's choice.
	if (member->spectatorLocked) ++runtime->lockInDrops;
	spdlog::info("Room: spectator failed generation={} table={} locked={}; lock release armed", generation, table, member->spectatorLocked);
	return true;
}

void ReportMatchAbort() {
	if (!runtime->attached || !runtime->match || !RuntimeSession::netplay) return;
	auto& client = RuntimeSession::netplay->client;
	const auto& snapshot = client.GetRoomSnapshot();
	const auto member = std::find_if(snapshot.members.begin(), snapshot.members.end(),
		[&](const room::Member& item) { return item.id == snapshot.localMember; });
	if (member == snapshot.members.end() || member->table < 0 || member->table >= room::TableCount) return;
	room::Action action;
	action.kind = member->seat >= 0 ? room::ActionKind::AbortMatch : room::ActionKind::Unwatch;
	// A spectator whose own stream or setup failed leaves this game only: it
	// keeps its place at the table but not its lock-in, so a spectator that
	// keeps failing cannot hold the next start. A player's own Stop watching
	// leaves the table.
	action.keepWatching = member->seat < 0;
	action.roomEpoch = snapshot.roomEpoch; action.revision = snapshot.revision;
	action.table = static_cast<std::uint8_t>(member->table);
	action.tableRevision = snapshot.tables[action.table].revision;
	// The generation whose grant this PC took up, also when its setup failed
	// before the session recorded it as its own.
	action.matchGeneration = runtime->match->AttemptedGeneration();
	// A game whose end is known needs no abort; the authority would only
	// answer WrongGeneration.
	if (GenerationFinished(snapshot.tables[action.table], action.matchGeneration)) {
		spdlog::info("Room: not reporting the abort of finished generation {} table={}", action.matchGeneration, action.table);
		return;
	}
	if (client.SendRoomAction(action) != session::SendResult::Queued) {
		if (!runtime->teardown.pendingAbort || runtime->teardown.pendingAbort->matchGeneration == action.matchGeneration)
			runtime->teardown.pendingAbort.reset(new room::Action(action));
		if (!runtime->teardown.pendingAbortDeadline) runtime->teardown.pendingAbortDeadline = GetTickCount64() + 30000;
	}
}

// This fighter's own game at the tournament table lost its connection. The
// room may never end it, so the bridge is owed the abort too (OwedAbort).
void OweTournamentAbort(std::uint64_t generation) {
	const auto& snapshot = RuntimeSession::netplay->client.GetRoomSnapshot();
	const auto* local = room::FindMember(snapshot, snapshot.localMember);
	if (!generation || !local || local->seat < 0 || local->table != static_cast<std::int8_t>(room::TournamentTable) ||
		!snapshot.tournament.Active()) return;
	runtime->tournament.OnConnectionLost(generation);
	runtime->owedAbort.Owe(generation, GetTickCount64());
}

// The battle the runtime entered closed after its GGPO session was retired, so
// no match-ended notice came with it (see SessionlessCloseAction).
static void HandleSessionlessClose(std::uint64_t closedGeneration) {
	const auto matchState = runtime->controller.GetSnapshot().match;
	const bool inProgress = matchState == netplay::MatchState::Playing || matchState == netplay::MatchState::Preparing;
	// The runtime tears these down itself and then waits for the session to retire.
	if (runtime->leave.leaveRequested || runtime->replacementPending) return;
	const auto action = netplay::SessionlessCloseAction(runtime->entry.matchEntered, runtime->entry.enteredGeneration, closedGeneration,
		runtime->match->Generation(), runtime->recoveringMatch, inProgress, LocalIsSpectator(), IsRuntimeMatchEndCommitted(),
		runtime->entry.spectatorStreamFailedGeneration == closedGeneration);
	if (action == netplay::SessionlessClose::Ignore) return;
	spdlog::info("Netplay: battle for generation {} closed without its session spectator={} action={}",
		closedGeneration, LocalIsSpectator(), action == netplay::SessionlessClose::Abort ? "abort" :
		action == netplay::SessionlessClose::LeaveGame ? "leave_game" : "end_view");
	if (action != netplay::SessionlessClose::Abort) {
		// The view ends locally rather than through the recovery path. A
		// spectator's own stream failure already queued its lock release when it
		// was recorded (RetrySpectatorLockRelease), so nothing is sent here.
		runtime->match->End();
		Apply(netplay::EventKind::MatchEnded);
		return;
	}
	ReportMatchAbort();
	runtime->readyIntent.Withdraw(); runtime->lobbyEditIntent.Clear();
	// The battle already closed its session, so there is nothing to abort but the match.
	internal::AbortLocalMatch("");
}

// The room's match is one the game cannot take, for the reason it gave, and
// nothing of it was written. Leave this game as a failed setup does: the room
// hears of it, the session is retired, and the next game enters as usual.
// The player is told why (EntryRefusalNotice): a stage this copy lacks is
// told as a warning, a match the game does not play as an error.
static void RejectMatchEntry(game::EntryRefusal refusal) {
	const char* notice = EntryRefusalNotice(refusal);
	const auto severity = refusal == game::EntryRefusal::StageNotInstalled ? NoticeSeverity::Warning : NoticeSeverity::Error;
	spdlog::warn("Netplay: leaving generation {}: the game cannot take its match: {}", runtime->match->Generation(), notice);
	PushAlert(notice, severity);
	if (LocalIsSpectator()) ArmSpectatorLockRelease(runtime->match->Generation(), true);
	ReportMatchAbort();
	runtime->readyIntent.Withdraw(); runtime->lobbyEditIntent.Clear();
	internal::AbortLocalMatch(notice, severity);
}

// The game offers no spectating (Capabilities::spectators), so a game this PC
// would only watch, queued for the table or watching it, is sat out at once,
// as one it missed is (ObserveDeferredEntry): its battle and its spectator
// session never start, and the room still lists this PC for the next game.
static void SitOutUnwatchableGame() {
	spdlog::info("Match: spectator sits out generation {} (the game offers no spectating)", runtime->match->Generation());
	runtime->match->End();
}

// The entry into a started match waits for the main menu. Say so once, and
// have a spectator that misses P1's window sit the game out.
static void ObserveDeferredEntry() {
	const auto generation = runtime->match->Generation();
	const auto now = GetTickCount64();
	if (runtime->entry.entryDeferredGeneration != generation) {
		runtime->entry.entryDeferredGeneration = generation;
		runtime->entry.entryDeferredSinceMs = now;
		spdlog::info("Match: entry deferred, not at the main menu generation={} spectator={}", generation, LocalIsSpectator());
	}
	// The same deadline P1 waits by (a shorter one at a tournament match's bound table).
	const auto deadline = RuntimeSession::netplay ? RuntimeSession::netplay->client.SpectatorSyncDeadlineMs() : SpectatorPolicy::SyncDeadlineMs;
	if (SpectatorPolicy::EntryGate(false, LocalIsSpectator(), now - runtime->entry.entryDeferredSinceMs, deadline) !=
		SpectatorPolicy::EntryStep::SitOut) return;
	// P1 has stopped waiting for this spectator, and entering later would join
	// a stream it no longer serves. The room still lists it for the next game.
	spdlog::info("Match: spectator sits out generation {} (not at the main menu within {} ms)", generation, deadline);
	runtime->match->End();
	PushAlert(loc::T("runtime.spectator_sat_out"), NoticeSeverity::Info);
}
}

// The room has committed the end of the current match (any result).
bool IsRuntimeMatchEndCommitted() {
	return runtime && runtime->match && runtime->match->Generation() &&
		runtime->teardown.committedEndGeneration == runtime->match->Generation();
}

// A match is being prepared or played, or its GGPO session is live for the
// match (not only draining spectators).
bool IsRuntimeMatchLive() {
	if (Game().battle.Live() && !DrainingSpectators()) return true;
	if (!runtime || !runtime->match) return false;
	return runtime->match->Live();
}

void NotifyRuntimeBattleClosedWithoutSession() {
	// Called from battle teardown: only record it. TickMatch acts on it.
	if (!runtime || !runtime->match || !runtime->entry.matchEntered) return;
	runtime->entry.sessionlessCloseGeneration = runtime->entry.enteredGeneration;
}

void NotifyRuntimeSpectatorStreamFailed() {
	if (!runtime || !runtime->match || !runtime->entry.matchEntered) return;
	runtime->entry.spectatorStreamFailedGeneration = runtime->entry.enteredGeneration;
	// The spectator keeps watching later games but loses its lock-in, and that
	// is owed however the rest of this generation goes: a result committed
	// before the battle closes must not cancel it. Arm it now for the tick.
	ArmSpectatorLockRelease(runtime->entry.enteredGeneration, false);
}

void EndRuntimeSpectatorStream(std::size_t slot) {
	if (!runtime || !runtime->match) return;
	const bool ended = runtime->match->EndSpectatorStream(slot);
	// Not ending: the link was already gone (the spectator left first, or the
	// match is no longer started). A refusal or a full helper queue is logged
	// by the match session.
	spdlog::info("Room: {} spectator slot {} generation={}", ended ? "ending the link of" : "no live link to end for",
		slot, runtime->match->Generation());
}

bool IsRuntimeSpectator() { return LocalIsSpectator(); }

void NotifyRuntimeMatchEnded() {
	// Called from battle teardown: defer owning-object changes until TickRuntime.
	if (!runtime || !runtime->match) return;
	runtime->teardown.matchEnded = true;
	// Retiring the session next resets the telemetry the ping and the rollbacks
	// come from. The opponent is the match's own, not whoever the table seats
	// by the time the tick takes this.
	runtime->finishedGame = netplay::PlayedGame{runtime->match->Generation(), runtime->match->OpponentPeer(),
		Game().battle.PingSummary(), Game().battle.RollbackTotals()};
	if (!RuntimeSession::netplay || runtime->match->Generation() == 0) return;
	const auto& snapshot = RuntimeSession::netplay->client.GetRoomSnapshot();
	if (!snapshot.roomEpoch || !snapshot.localMember) return;
	const auto member = std::find_if(snapshot.members.begin(), snapshot.members.end(),
		[&](const room::Member& item) { return item.id == snapshot.localMember; });
	if (member == snapshot.members.end() || !room::SeatTable(snapshot, *member)) return;
	const auto table = static_cast<std::uint8_t>(member->table);
	const auto generation = runtime->match->Generation();
	// The retry loop in TickRuntime revalidates the table's generation and
	// drops the notice once the table has moved on. Do not also gate on the
	// phase here: a projection that is one checkpoint behind (Ready, or not
	// yet Playing) used to swallow the only MatchFinished this client sends,
	// and a table where both clients hit that never armed its result timer.
	if (snapshot.tables[table].matchGeneration != generation) {
		spdlog::warn("Match finished: table {} projection generation {} != local {}; not reporting",
			table, snapshot.tables[table].matchGeneration, generation);
		return;
	}
	// Keep a native-finish notice separate from resultPending: a successful
	// result callback may already be waiting for its peer confirmation.
	runtime->teardown.matchFinishedPending = true;
	runtime->teardown.finishActionId=runtime->teardown.finishRetryAt=0;
	runtime->teardown.matchFinishedAction.reset();
		runtime->teardown.matchFinishedGeneration = generation;
	runtime->matchFinishedTable = table;
}

// The spectator cannot reach its terminal acknowledgement (ReleaseFinishedMatch)
// while it still owns GGPO, so once the room committed the end of the match it
// watches, the exit is bounded from that point. Releasing GGPO also re-arms the
// helper deadline in IrohMatchSession, which cannot age while native GGPO owns
// the socket. Called after the outer tick's GGPO poll, so every datagram P1
// sent before its link closed has reached GGPO when the backlog is read. The
// match is over either way, so the exit sends nothing to the room: the table
// already left this generation.
void PollSpectatorExit() {
	if (!runtime || !runtime->match) return;
	if (!runtime->teardown.terminalAckPending || !Game().battle.Live() || !LocalIsSpectator() ||
		runtime->teardown.terminalAckGeneration != runtime->match->Generation()) {
		runtime->match->ClearSpectatorExit();
		return;
	}
	runtime->match->ArmSpectatorExit(Game().caps.spectatorOutroMs);
	int backlog = 0;
	const bool drained = Game().battle.SpectatorBacklog(backlog) && backlog == 0;
	const auto step = runtime->match->SpectatorExitStep(drained);
	if (step == session::MatchTeardownTiming::SpectatorExit::Wait) return;
	spdlog::info("Room: closing the spectator view of finished generation {} source_closed={} backlog={} cut_short={}",
		runtime->match->Generation(), runtime->match->StreamSourceClosed(), backlog,
		step == session::MatchTeardownTiming::SpectatorExit::RetireCutShort);
	RetireFinishedMatch("spectator_finished");
	// Retiring the session clears a transient notice, so this comes after it.
	if (step == session::MatchTeardownTiming::SpectatorExit::RetireCutShort)
		PushAlert(loc::T("runtime.spectator_close_timeout"), NoticeSeverity::Warning);
}

void NotifyRuntimeMatchResult(room::MatchResult result, std::uint64_t captureFrame, std::uint64_t confirmedFrame,
	unsigned game, bool continued) {
	// Native observer calls on the outer game tick, never while resimulating.
	if (!runtime || !runtime->match || !RuntimeSession::netplay || LocalIsSpectator() ||
		(result != room::MatchResult::P1Win && result != room::MatchResult::P2Win && result != room::MatchResult::Draw)) return;
	const auto& snapshot = RuntimeSession::netplay->client.GetRoomSnapshot();
	const auto member = std::find_if(snapshot.members.begin(), snapshot.members.end(),
		[&](const room::Member& item) { return item.id == snapshot.localMember; });
	if (member == snapshot.members.end() || member->table < 0 || member->table >= room::TableCount) return;
	const auto& table = snapshot.tables[static_cast<std::size_t>(member->table)];
	const auto layout = room::LayoutOf(table);
	const int side = layout.Side(static_cast<int>(runtime->match->LocalSlot()));
	if (side < 0) return;
	const auto generation = runtime->match->Generation();
	// The player fought is remembered for Find a player's Recent opponents (a public room only).
	internal::NoteOpponent(snapshot, member->table, member->seat);
	netplay::MatchResultCapture capture;
	capture.roomId = runtime->room->RoomId();
	capture.roomEpoch = snapshot.roomEpoch;
	capture.generation = generation;
	capture.table = static_cast<std::uint8_t>(member->table);
	// The side this fighter plays (a partner's is its lead's): what its record
	// counts as a win or a loss. A Co-opTraining seat is on side 0, and its
	// result is not recorded as a personal win or loss below.
	capture.slot = static_cast<unsigned>(side);
	capture.result = result;
	capture.captureFrame = captureFrame;
	capture.confirmedFrame = confirmedFrame;
	capture.game = game;
	capture.continued = continued;
	capture.scored = layout.Scored();
	if (runtime->resultOutbox.Capture(capture)) {
		internal::NotePrivateGame(capture, snapshot, GetTickCount64());
		spdlog::info("Match result: captured table={} generation={} game={} continued={} slot={} outcome={}",
			capture.table, generation, game, continued, capture.slot, static_cast<int>(result));
	}
	if (!continued) return;
	// The rematch both chose has started: their Rematch is spent, and the
	// prompt waits for this game's WIN. The room never sends a game of a
	// running match a terminal receipt, so the profile counts it here.
	runtime->readyIntent.Clear();
	runtime->promptOverBattle = false;
	if (capture.scored && runtime->EditPreferences().record.Record(capture.roomId, capture.table, generation, capture.slot, result, game))
		Game().preferences.Queue(runtime->preferences);
}

void NotifyRuntimeWatchedGame(room::MatchResult result) {
	if (!RuntimeSession::netplay || !LocalIsSpectator() || !RuntimeSession::netplay->watchedScoreKnown) return;
	const int winner = result == room::MatchResult::P1Win ? 0 : result == room::MatchResult::P2Win ? 1 : -1;
	CountWatchedGame(winner, RuntimeSession::netplay->watchedScore);
	spdlog::info("Spectator: game ended in place (outcome={}), HUD score {}-{}", static_cast<int>(result),
		RuntimeSession::netplay->watchedScore[0], RuntimeSession::netplay->watchedScore[1]);
}

bool GetRuntimeMatchEndpoints(RuntimeMatchEndpoints& endpoints) {
	if (!runtime || !runtime->match || !RuntimeSession::netplay || runtime->match->GetPhase() != session::IrohMatchSession::Phase::Started) return false;
	endpoints.localPort = RuntimeSession::netplay->client._ggpoPort;
	endpoints.localSlot = runtime->match->LocalSlot();
	const auto& roster = runtime->match->Roster();
	if (roster.size() > endpoints.remotePorts.size()) return false;
	endpoints.participantCount = roster.size();
	for (std::size_t slot = 0; slot < roster.size(); ++slot) endpoints.remotePorts[slot] = runtime->match->RemotePort(roster[slot]);
	return endpoints.localPort != 0;
}

void NoteRuntimeMatchStart(const RuntimeMatchEndpoints& endpoints) {
	auto& netplay = RuntimeSession::netplay;
	if (!netplay) return;
	// Each fighter's name, link and class, for fighters and spectators alike
	// (CaptureMatchSeats): the table's seats, four at a table of pairs. The
	// class comes from the room as the runtime shows it (ShownRoomOf); the
	// client's own snapshot keeps whatever a private room's host wrote.
	const auto& room = netplay->client.GetRoomSnapshot();
	const auto shown = GetRuntimeSnapshotShared();
	const room::Snapshot* shownRoom = shown ? shown->room.get() : nullptr;
	const auto* table = room::LocalTable(room);
	const std::size_t seats = table ? static_cast<std::size_t>(room::SeatCount(*table)) : 2;
	CaptureMatchSeats(netplay->client._lobbyData.members, seats, room.members, shownRoom ? &shownRoom->members : nullptr, netplay->matchSeats);
	netplay->spectating = runtime->match->LocalSpectating();
	LogMatchDelay(endpoints.localSlot);
	netplay->watchedScore[0] = netplay->watchedScore[1] = 0;
	netplay->watchedScoreKnown = table != nullptr;
	if (table)
		for (int side = 0; side < 2; ++side) netplay->watchedScore[side] = table->score[side];
}

void ReleaseRuntimePortToGgpo() {
	if (runtime && runtime->match) runtime->match->ReleasePortToGgpo();
}

namespace internal {
// Retire this client from the current game. The room-facing half of leaving a
// match is ReportMatchAbort; this is the local half, and every caller needs
// both deferral state and the session torn down in the same order.
void CancelLocalMatch(GgpoEnd end) {
	// A game this PC left before its battle was prepared gives that battle,
	// or any later one, nothing of the match.
	Game().battle.DropNextBattle();
	CancelDeferredGgpoClose();
	if (end.how == GgpoEnd::How::Retire) Game().battle.Retire(end.text);
	else if (Game().battle.Live()) Game().battle.Abort(end.text, end.severity, end.how == GgpoEnd::How::Leave);
	if (runtime->match) runtime->match->Abort();
}

void AbortLocalMatch(GgpoEnd end) {
	CancelLocalMatch(end);
	runtime->recoveringMatch = true;
}

void AbortLocalMatch(const char* reason, NoticeSeverity severity) {
	AbortLocalMatch(GgpoEnd::Abort(reason, severity));
}

// The room ended the game this PC is in with no result (Abort or Cancel). The
// notice follows from that outcome, not from the session: whatever is left of
// the session is retired first, quietly, and the notice is published after,
// also when no session was left (its setup never reached GGPO, or the battle
// already closed it). A PC that had already left the game said why then.
void EndUnscoredMatch(room::MatchResult result) {
	const bool alreadyLeft = runtime->recoveringMatch;
	AbortLocalMatch("");
	if (alreadyLeft) return;
	// A Practice room's game has no result to lose: a fighter ending it (End
	// practice), or losing the link, only ends the practice.
	if (result == room::MatchResult::Abort && RuntimeSession::netplay && RuntimeSession::netplay->client.GetRoomSnapshot().practice)
		PushAlert(loc::T("runtime.practice_ended"), NoticeSeverity::Info);
	else PushAlert(loc::T("runtime.table_game_cancelled"), NoticeSeverity::Error);
}

// The counterpart for a game that is already over: end it, and any spectator
// drain, so a parked intent is sent once the helper mappings have closed.
void RetireFinishedMatch(const char* label) {
	CancelDeferredGgpoClose();
	Game().battle.Retire(label);
	runtime->match->End();
}

netplay::DispatchOutcome LeaveWatchedGame(const netplay::WatchedGame& asked) {
	const auto game = WatchedGameNow();
	// The stream ended before the press was taken (the spectator drain, a
	// failure, an earlier press): nothing is left to leave or to tell the room.
	if (!RuntimeSession::netplay || !(game == asked)) {
		spdlog::info("Room: Stop watching generation {} table={} found no live view", asked.generation, asked.table);
		return netplay::DispatchOutcome::Dropped;
	}
	auto& client = RuntimeSession::netplay->client;
	const auto& room = client.GetRoomSnapshot();
	auto leave = netplay::LeaveOfWatchedGame(room, game);
	// The game's end event can come before the snapshot shows it.
	if (leave != netplay::WatchedLeave::None && runtime->teardown.committedEndGeneration == game.generation) leave = netplay::WatchedLeave::EndView;
	if (leave == netplay::WatchedLeave::None) return netplay::DispatchOutcome::Dropped;
	if (leave == netplay::WatchedLeave::EndView) {
		// The room needs nothing: the rest of the stream ends the way the
		// spectator drain ends it (PollSpectatorExit).
		spdlog::info("Room: closing the spectator view of generation {} table={}; the room needs no leave", game.generation, game.table);
		RetireFinishedMatch("spectator_left");
		// Retiring the session clears a transient notice, so this comes after it.
		PushAlert(loc::T("runtime.leaving_spectator"), NoticeSeverity::Info);
		return netplay::DispatchOutcome::Dispatched;
	}
	room::Action unwatch;
	unwatch.kind = room::ActionKind::Unwatch;
	unwatch.table = static_cast<std::uint8_t>(game.table);
	unwatch.matchGeneration = game.generation;
	unwatch.keepWatching = leave == netplay::WatchedLeave::LeaveGame;
	unwatch.roomEpoch = room.roomEpoch; unwatch.revision = room.revision;
	unwatch.tableRevision = room.tables[game.table].revision;
	// Sent before the stream retires, so P1 receives game_peer_end while the
	// generation is still current.
	if (client.SendRoomAction(unwatch) != session::SendResult::Queued) {
		runtime->error = loc::T("runtime.spectator_action_retrying");
		return netplay::DispatchOutcome::Deferred;
	}
	// The player chose to leave: a passing note, not an error, and no stream
	// failure, whose lock release would race the Unwatch that already ends the
	// lock-in.
	AbortLocalMatch(GgpoEnd::Leave(loc::T("runtime.leaving_spectator")));
	return netplay::DispatchOutcome::Dispatched;
}

void RetryPendingAbort() {
	if (runtime->teardown.pendingAbort && runtime->attached && RuntimeSession::netplay) {
		const auto& snapshot = RuntimeSession::netplay->client.GetRoomSnapshot();
		const auto& action = *runtime->teardown.pendingAbort;
		// Kept while the projection lags the generation; its deadline bounds that.
		const bool current = runtime->match && runtime->match->AttemptedGeneration() == action.matchGeneration &&
			action.table < room::TableCount && snapshot.roomEpoch == action.roomEpoch &&
			!GenerationFinished(snapshot.tables[action.table], action.matchGeneration);
		if (!current) {
			runtime->teardown.pendingAbort.reset();
			runtime->teardown.pendingAbortDeadline = 0;
		} else if (runtime->controller.GetSnapshot().control == netplay::Health::Healthy &&
			[&]() {
				// A room snapshot may advance its table revision while this exact
				// generation is recovering. Refresh the revision on retry while
				// retaining the immutable room epoch and match-generation fence.
				auto retry = action;
				retry.tableRevision = snapshot.tables[retry.table].revision;
				return RuntimeSession::netplay->client.SendRoomAction(retry);
			}() == session::SendResult::Queued) {
			runtime->teardown.pendingAbort.reset();
			runtime->teardown.pendingAbortDeadline = 0;
		} else if (runtime->teardown.pendingAbortDeadline && GetTickCount64() >= runtime->teardown.pendingAbortDeadline) {
			runtime->error = loc::T("runtime.teardown_report_failed");
			runtime->teardown.pendingAbort.reset();
			runtime->teardown.pendingAbortDeadline = 0;
			const auto matchState = runtime->controller.GetSnapshot().match;
			Apply(matchState == netplay::MatchState::Playing || matchState == netplay::MatchState::Preparing ?
				netplay::EventKind::GameplayLost : netplay::EventKind::ControlLost, runtime->error);
		}
	}
}

// The tournament abort this fighter owes the bridge, once the room has plainly
// not ended the game (OwedAbort). An end the room commits, queued abort or
// not, decides the game instead, and so does a result this PC confirmed.
void SettleOwedAbort() {
	auto& owed = runtime->owedAbort;
	const auto generation = owed.Generation();
	if (!generation) return;
	netplay::tournament::OwedAbort::View view;
	view.ended = runtime->teardown.committedEndGeneration == generation || (RuntimeSession::netplay &&
		GenerationFinished(RuntimeSession::netplay->client.GetRoomSnapshot().tables[room::TournamentTable], generation));
	const auto* capture = runtime->resultOutbox.Captured();
	view.captured = capture && capture->generation == generation && capture->table == room::TournamentTable;
	view.healthy = runtime->controller.GetSnapshot().control == netplay::Health::Healthy;
	view.playing = netplay::tournament::PlayUnderWay(runtime->tournament.GetPhase());
	if (owed.Next(view, GetTickCount64()) != netplay::tournament::OwedAbort::Step::Report) return;
	spdlog::info("Tournament: the room has not ended generation {}; reporting its abort to the bridge", generation);
	runtime->tournament.OnTerminal(generation, room::MatchResult::Abort, 0, 0);
}

// Sends the lock release a spectator's stream failure armed. It reads only the
// room projection, so it does not depend on the battle or on whether the
// generation's result was committed since. A queued release is not finished:
// it is sent again until the authority accepts it (DrainActionReplies) or the
// projection shows the member unlocked.
void RetrySpectatorLockRelease() {
	if (!runtime->spectatorLockRelease.Pending() || !runtime->attached || !RuntimeSession::netplay) return;
	auto& client = RuntimeSession::netplay->client;
	room::Action action;
	switch (runtime->spectatorLockRelease.Next(client.GetRoomSnapshot(), GetTickCount64(), &action)) {
	case netplay::SpectatorLockRelease::Step::Drop:
		spdlog::info("Room: spectator lock release for generation {} lapsed unconfirmed", runtime->spectatorLockRelease.Generation());
		runtime->spectatorLockRelease.Cancel();
		break;
	case netplay::SpectatorLockRelease::Step::Done:
		spdlog::info("Room: spectator lock release for generation {} confirmed by the room", runtime->spectatorLockRelease.Generation());
		runtime->spectatorLockRelease.Cancel();
		break;
	case netplay::SpectatorLockRelease::Step::Send: {
		if (runtime->controller.GetSnapshot().control != netplay::Health::Healthy) break;
		std::uint64_t actionId = 0;
		if (client.SendRoomAction(action, &actionId) == session::SendResult::Queued) {
			spdlog::info("Room: spectator lock release queued generation={} table={} action={}", action.matchGeneration, action.table, actionId);
			runtime->spectatorLockRelease.Queued(actionId, GetTickCount64());
		}
		break;
	}
	default: break;
	}
}

void RetryMatchFinished() {
	if (runtime->teardown.matchFinishedPending && runtime->attached && RuntimeSession::netplay) {
		const auto& snapshot = RuntimeSession::netplay->client.GetRoomSnapshot();
		// A table that already left play (the result reports ended it) would
		// reject the finish with WrongGeneration, so there is nothing to send.
		const auto* table = runtime->matchFinishedTable < room::TableCount ?
			&snapshot.tables[runtime->matchFinishedTable] : nullptr;
		const bool current = runtime->match && runtime->match->Generation() == runtime->teardown.matchFinishedGeneration &&
			table && snapshot.roomEpoch && table->matchGeneration == runtime->teardown.matchFinishedGeneration &&
			(table->phase == room::TablePhase::Playing || table->phase == room::TablePhase::Paused);
		if (!current) {
			runtime->teardown.matchFinishedPending = false;
			runtime->teardown.matchFinishedGeneration = 0;
			runtime->teardown.finishActionId=runtime->teardown.finishRetryAt=0;
			runtime->teardown.matchFinishedAction.reset();
		} else if (runtime->controller.GetSnapshot().control == netplay::Health::Healthy && GetTickCount64()>=runtime->teardown.finishRetryAt) {
			const auto now=GetTickCount64();
			room::Action action;
			if(runtime->teardown.matchFinishedAction) action=*runtime->teardown.matchFinishedAction;
			else {
				action.kind = room::ActionKind::MatchFinished;
				action.roomEpoch = snapshot.roomEpoch; action.revision = snapshot.revision;
				action.table = runtime->matchFinishedTable;
				action.tableRevision = snapshot.tables[action.table].revision;
				action.matchGeneration = runtime->teardown.matchFinishedGeneration;
			}
			auto actionId=runtime->teardown.finishActionId;
			const auto sent=actionId ? RuntimeSession::netplay->client.RetryMatchFinished(action,actionId) :
				RuntimeSession::netplay->client.SendRoomAction(action,&actionId);
			if(sent==session::SendResult::Queued) {
				if(!runtime->teardown.finishActionId) {
					runtime->teardown.finishActionId=actionId;
					runtime->teardown.matchFinishedAction=action;
				}
				runtime->teardown.finishRetryAt=now+netplay::MatchResultOutbox::RetryDelayMs;
			} else if(sent==session::SendResult::NotConnected || sent==session::SendResult::QueueFull)
				runtime->teardown.finishRetryAt=now+netplay::MatchResultOutbox::UnsentRetryDelayMs;
		}
	}
}

void PumpResultOutbox() {
	if (runtime->resultOutbox.Pending() && runtime->attached && RuntimeSession::netplay) {
		const auto& snapshot = RuntimeSession::netplay->client.GetRoomSnapshot();
		const auto* capture = runtime->resultOutbox.Captured();
		netplay::MatchResultRoomView roomView;
		roomView.roomId = runtime->room ? runtime->room->RoomId() : netplay::RandomRoomId{};
		roomView.roomEpoch = snapshot.roomEpoch;
		roomView.revision = snapshot.revision;
		roomView.liveGeneration = runtime->match ? runtime->match->Generation() : 0;
		roomView.healthy = runtime->controller.GetSnapshot().control == netplay::Health::Healthy;
		if (capture && capture->table < room::TableCount) {
			roomView.tableRevision = snapshot.tables[capture->table].revision;
			roomView.matchGeneration = snapshot.tables[capture->table].matchGeneration;
		}
			netplay::MatchResultSubmission submission;
			const auto now = GetTickCount64();
			const auto poll = runtime->resultOutbox.Poll(roomView, now, submission);
			if (poll == netplay::MatchResultOutbox::PollResult::Invalidated) {
				// The captured win no longer matches the room's table. It was
				// discarded with no trace before; say so and log it.
				spdlog::warn("Match result: captured outcome invalidated table={} generation={} live_generation={} table_generation={}",
					capture ? capture->table : -1, capture ? capture->generation : 0, roomView.liveGeneration, roomView.matchGeneration);
				PushAlert(loc::T("runtime.result_not_recorded"), NoticeSeverity::Warning);
			}
			if (poll == netplay::MatchResultOutbox::PollResult::Ready) {
			room::Action action; action.kind = room::ActionKind::RecordResult;
			action.roomEpoch = submission.roomEpoch; action.revision = submission.revision;
			action.table = submission.table; action.tableRevision = submission.tableRevision;
			action.matchGeneration = submission.generation; action.result = submission.result;
			action.game = submission.game; action.continued = submission.continued;
			std::uint64_t actionId = submission.actionId;
			const auto sent = actionId ? RuntimeSession::netplay->client.RetryRoomResult(action, actionId) :
				RuntimeSession::netplay->client.SendRoomAction(action, &actionId);
			if (sent == session::SendResult::Queued) {
				if (!submission.actionId) spdlog::info("Match result: report queued table={} generation={} action={}",
					submission.table, submission.generation, actionId);
				runtime->resultOutbox.MarkQueued(actionId, now);
			}
			else if (sent == session::SendResult::NotConnected || sent == session::SendResult::QueueFull)
				runtime->resultOutbox.MarkUnsent(now);
		}
	}
}

void TickMatch() {
	if (runtime->match) {
		diag::ScopedTimer lifecycleTimer(diag::OP_MATCH_LIFECYCLE);
		if (runtime->teardown.matchEnded) {
			runtime->teardown.matchEnded = false; runtime->match->End();
			Apply(netplay::EventKind::MatchEnded);
		}
		if (runtime->entry.sessionlessCloseGeneration) {
			const auto closedGeneration = runtime->entry.sessionlessCloseGeneration;
			runtime->entry.sessionlessCloseGeneration = 0;
			HandleSessionlessClose(closedGeneration);
		}
		// This generation's GGPO session runs: its start is over (IrohMatchSession::StartTimeoutMs).
		// An earlier game's session is retired before the next is granted, so its phase is never read for this one.
		if (runtime->match && Game().battle.Live() && GetGgpoSyncPhase() == GgpoSyncPhase::Running) runtime->match->GameRunning();
		if (runtime->match && !runtime->match->Tick(Game().battle.Live())) {
			runtime->error = loc::T(MatchFailureNotice(runtime->match->Error(), LocalIsSpectator(), runtime->entry.matchEntered));
			// A spectator has no seat to lose: a control reconnect that briefly
			// empties the projection must not turn its stream failure into a room exit.
			if (RuntimeSession::netplay && (LocalIsSpectator() || RuntimeSession::netplay->client.GetRoomSnapshot().roomEpoch)) {
				const bool teardownTimedOut = runtime->match->Error() == "match_teardown_timeout";
				if (!runtime->recoveringMatch) {
					// A spectator's setup can fail before GGPO exists, when no stream
					// failure is ever recorded. Its lock release is owed for the
					// admitted generation all the same, and is not the action that
					// retires the link: that one is sent once and lost with the control.
					if (LocalIsSpectator()) ArmSpectatorLockRelease(runtime->match->AttemptedGeneration(), true);
					else if (!teardownTimedOut) OweTournamentAbort(runtime->match->AttemptedGeneration());
					ReportMatchAbort();
				}
				runtime->readyIntent.Withdraw(); runtime->lobbyEditIntent.Clear();
				if (teardownTimedOut) {
					CancelLocalMatch(GgpoEnd::Abort(runtime->error.c_str()));
					runtime->error = loc::T("runtime.teardown_timeout");
                    LeaveRoomNow(commands::CloseCause::TeardownTimeout);
				} else AbortLocalMatch(runtime->error.c_str());
			} else {
				const auto matchState = runtime->controller.GetSnapshot().match;
				Apply(matchState == netplay::MatchState::Playing || matchState == netplay::MatchState::Preparing ?
					netplay::EventKind::GameplayLost : netplay::EventKind::ControlLost, runtime->error);
			}
		} else if (runtime->match) {
			const auto phase = runtime->match->GetPhase();
			const bool sessionLive = runtime->match->Live();
			// The entry of an older generation whose battle is gone would make the
			// controller refuse this grant, and nothing else would ever release it.
			if (netplay::StaleMatchEntry(sessionLive, runtime->entry.matchEntered, runtime->entry.enteredGeneration,
				runtime->match->Generation(), Game().battle.Live())) {
				const auto stale = runtime->controller.GetSnapshot().match;
				if (stale == netplay::MatchState::Playing || stale == netplay::MatchState::Preparing) {
					spdlog::warn("Netplay: generation {} never closed locally (match={}); releasing it for generation {}",
						runtime->entry.enteredGeneration, static_cast<int>(stale), runtime->match->Generation());
					Apply(netplay::EventKind::MatchEnded);
				}
				ResetMatchEntry();
				runtime->recoveringMatch = false;
			}
			const auto state = runtime->controller.GetSnapshot();
			if (sessionLive && (state.match == netplay::MatchState::None || state.match == netplay::MatchState::PostMatch)) {
				Apply(netplay::EventKind::MatchPreparing); ResetMatchEntry();
			}
			// A grant withdrawn before the battle was entered (a spectator whose
			// link came up after the start) has no battle to close; this ends
			// Preparing so the shell reopens.
			if (!sessionLive && !runtime->entry.matchEntered && state.match == netplay::MatchState::Preparing)
				Apply(netplay::EventKind::MatchEnded);
			if (phase == session::IrohMatchSession::Phase::Started && !runtime->entry.matchEntered) {
				Apply(netplay::EventKind::GameplayReady);
				if (LocalIsSpectator() && !CurrentGates().canWatch) SitOutUnwatchableGame();
				else {
					const auto entry = Game().battle.Enter();
					using Outcome = game::Battle::Entry::Outcome;
					runtime->entry.matchEntered = entry.outcome == Outcome::Entered;
					if (runtime->entry.matchEntered) {
						runtime->entry.enteredGeneration = runtime->match->Generation();
						runtime->promptOverBattle = false;
						const auto& room = RuntimeSession::netplay->client.GetRoomSnapshot();
						const auto* local = room::FindMember(room, room.localMember);
						runtime->entry.enteredTable = local ? local->table : -1;
					}
					else if (entry.outcome == Outcome::Rejected) RejectMatchEntry(entry.refusal);
					else if (!AtMainMenu()) ObserveDeferredEntry();
				}
			}
			if (runtime->entry.matchEntered && GetGgpoSyncPhase() == GgpoSyncPhase::Running) Apply(netplay::EventKind::MatchStarted);
			if (runtime->match && runtime->controller.GetSnapshot().room == netplay::RoomState::Joined &&
				runtime->controller.GetSnapshot().match == netplay::MatchState::Playing) {
				const auto& roster = runtime->match->Roster();
				const auto& members = RuntimeSession::netplay->client._lobbyData.members;
				const bool missing = std::any_of(roster.begin(), roster.end(), [&](const SessionProtocol::ConnectionID& id) {
					return std::none_of(members.begin(), members.end(), [&](const SessionProtocol::MemberData& member) { return member.connId == id; });
				});
				if (missing && !RuntimeSession::netplay->client.GetRoomSnapshot().roomEpoch) Apply(netplay::EventKind::ControlLost, loc::T("runtime.participant_left_room"));
				else if (missing && runtime->teardown.participantLeftGeneration != runtime->match->Generation() &&
					runtime->teardown.committedEndGeneration != runtime->match->Generation()) {
					// Custom rooms: the authority ends the game itself (MatchEnded/
					// Abort). The survivor was never told why, only that GGPO
					// timed out. Say it once per game.
					runtime->teardown.participantLeftGeneration = runtime->match->Generation();
					PushAlert(loc::T("runtime.participant_left"), NoticeSeverity::Warning);
				}
			}
		}
	}
}

void ReleaseFinishedMatch() {
	// IrohMatchSession reaches Idle only after its bounded helper teardown.
	// Keep the custom-room table projection frozen until native GGPO has also
	// released ownership of the game socket; this prevents a late room update
	// from being mistaken for the next local match roster.
	if (runtime->match && RuntimeSession::netplay && !Game().battle.Live() &&
		runtime->match->GetPhase() == session::IrohMatchSession::Phase::Idle)
		RuntimeSession::netplay->client.ReleaseRoomProjection();
	// Queue the receipt acknowledgement only after both durable boundaries
	// have passed. SessionClient retains the authenticated action until its
	// accepted reply, so a control reconnect cannot release the table early.
	if (runtime->teardown.terminalAckPending && runtime->teardown.terminalOutcomeConsumed && RuntimeSession::netplay &&
		runtime->match && !Game().battle.Live() &&
		runtime->match->GetPhase() == session::IrohMatchSession::Phase::Idle) {
		if (RuntimeSession::netplay->client.AcknowledgeTerminal(runtime->teardown.terminalAckTable,
			runtime->teardown.terminalAckGeneration) == session::SendResult::Queued) {
			runtime->teardown.terminalAckPending = false;
		}
	}
	if (runtime->recoveringMatch && runtime->match && runtime->match->GetPhase() == session::IrohMatchSession::Phase::Idle && AtMainMenu()) {
		runtime->recoveringMatch = false; ResetMatchEntry();
		Apply(netplay::EventKind::MatchRecovered, runtime->error);
	}
}
} // namespace internal
} } // namespace sf4e::NetplayFacade
