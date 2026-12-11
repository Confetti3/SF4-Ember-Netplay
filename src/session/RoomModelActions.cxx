// Room model rules: RoomAuthority::Apply and one method per action kind.
#include "RoomModel.hxx"
#include "RoomModelDetail.hxx"
#include "../common/GameCatalog.hxx"

namespace sf4e { namespace room {
using namespace detail;

Result RoomAuthority::ApplyClose(MemberId member) {
	if (!IsHost(member)) return Reject(RejectReason::NotHost);
	snapshot_.closed = true; snapshot_.locked = true;
	for (auto& table : snapshot_.tables) { table.phase = TablePhase::Closed; Touch(table); }
	TouchRoom();
	return Accept({Event{Event::Kind::RoomClosed, 0, 0, member, MatchResult::Abort}});
}

Result RoomAuthority::ApplySetCapacity(MemberId member, const Action& action) {
	if (!IsHost(member)) return Reject(RejectReason::NotHost);
	if (!InRange<std::uint8_t>(action.capacity, 2, static_cast<std::uint8_t>(MaximumMembers)) || action.capacity < snapshot_.members.size()) return Reject(RejectReason::InvalidCapacity);
	snapshot_.capacity = action.capacity; TouchRoom(); return Accept();
}

// Any room but a tournament's (TableCountChangeable) grows to any count up to
// TableCount. It shrinks only past tables nobody is at and whose last game is
// wholly over: every recipient of its terminal receipt, an ending spectator as
// much as a fighter, has acknowledged it. So no place, game or result is lost
// with them. A table taken away keeps its rules and name, which it has again
// if the room grows back.
Result RoomAuthority::ApplySetTableCount(MemberId member, const Action& action) {
	if (!IsHost(member)) return Reject(RejectReason::NotHost);
	if (!TableCountChangeable(snapshot_)) return Reject(RejectReason::Unauthorized);
	if (action.tableCount < 1 || action.tableCount > TableLimit(snapshot_)) return Reject(RejectReason::InvalidCapacity);
	if (!TableCountAllowed(snapshot_, action.tableCount)) return Reject(RejectReason::WrongPhase);
	for (const auto& receipt : terminalReceipts_) {
		if (receipt.table < action.tableCount || receipt.table >= TablesInPlay(snapshot_) || receipt.acknowledged) continue;
		if (std::any_of(receipt.recipients.begin(), receipt.recipients.end(), [](const TerminalRecipient& recipient) { return !recipient.acknowledged; }))
			return Reject(RejectReason::TerminalLedgerFull);
	}
	if (snapshot_.tableCount != action.tableCount) {
		snapshot_.tableCount = action.tableCount;
		// An Arcade room's new tables seat its line.
		if (RulesOf(snapshot_).cabinets) SeatLine(0, 0);
		TouchRoom();
	}
	return Accept();
}

Result RoomAuthority::ApplyLock(MemberId member, const Action& action) {
	if (!IsHost(member)) return Reject(RejectReason::NotHost);
	snapshot_.locked = action.locked; TouchRoom(); return Accept();
}

// The rule binds the next seat taken (LinkMaySit): nobody seated is moved, and
// a game under way plays on. A member on Wi-Fi still queued is passed over
// when their turn comes (FillVacancy).
Result RoomAuthority::ApplySetWiredOnly(MemberId member, const Action& action) {
	if (!IsHost(member)) return Reject(RejectReason::NotHost);
	if (snapshot_.wiredOnly != action.wiredOnly) { snapshot_.wiredOnly = action.wiredOnly; TouchRoom(); }
	return Accept();
}

// A look-only rule: it gates no seat and moves nobody, and a pick already
// readied keeps the size it was readied with. A private room's rule only: a
// server-owned (public) room has none to set.
Result RoomAuthority::ApplySetTinyFighters(MemberId member, const Action& action) {
	if (!IsHost(member)) return Reject(RejectReason::NotHost);
	if (snapshot_.serverOwned) return Reject(RejectReason::Unauthorized);
	if (snapshot_.tinyFighters != action.tinyFighters) { snapshot_.tinyFighters = action.tinyFighters; TouchRoom(); }
	return Accept();
}

// A rule of what each copy asks of its game: it gates no seat and moves nobody,
// and a game under way keeps the value it started with. A private room's rule
// only: a server-owned (public) room keeps the default, on.
Result RoomAuthority::ApplySetSkipScenes(MemberId member, const Action& action) {
	if (!IsHost(member)) return Reject(RejectReason::NotHost);
	if (snapshot_.serverOwned) return Reject(RejectReason::Unauthorized);
	if (snapshot_.skipScenes != action.skipScenes) { snapshot_.skipScenes = action.skipScenes; TouchRoom(); }
	return Accept();
}

// The stages P1's Ready may not send. It gates no seat and moves nobody, and a
// game under way keeps the stage it started on. A private room's rule only: a
// server-owned (public) room keeps it empty. What is kept is the list as the
// game's catalog reads it (BannedStagesFrom).
Result RoomAuthority::ApplySetBannedStages(MemberId member, const Action& action) {
	if (!IsHost(member)) return Reject(RejectReason::NotHost);
	if (snapshot_.serverOwned) return Reject(RejectReason::Unauthorized);
	auto stages = BannedStagesFrom(action.bannedStages);
	if (snapshot_.bannedStages != stages) { snapshot_.bannedStages = std::move(stages); TouchRoom(); }
	return Accept();
}

// Like Wired players only, the limit binds the next seat taken (SeatRefusal):
// nobody seated or queued is moved, and a game under way plays on.
Result RoomAuthority::ApplySetMaxPing(MemberId member, const Action& action) {
	if (!IsHost(member)) return Reject(RejectReason::NotHost);
	if (!MaxPingValid(action.maxPingMs)) return Reject(RejectReason::InvalidRules);
	if (snapshot_.maxPingMs != action.maxPingMs) { snapshot_.maxPingMs = action.maxPingMs; TouchRoom(); }
	return Accept();
}

// Only a room its players own, and that is not a match room, has friends to
// hide it from. The setting changes what the friends of its members are shown
// and nothing about play.
Result RoomAuthority::ApplySetFriendsHidden(MemberId member, const Action& action) {
	if (!IsHost(member)) return Reject(RejectReason::NotHost);
	if (snapshot_.serverOwned || snapshot_.tournament.Active()) return Reject(RejectReason::Unauthorized);
	if (snapshot_.friendsHidden != action.friendsHidden) { snapshot_.friendsHidden = action.friendsHidden; TouchRoom(); }
	return Accept();
}

Result RoomAuthority::ApplyKick(MemberId member, const Action& action) {
	if (!IsHost(member) || action.target == 0 || action.target == snapshot_.host) return Reject(RejectReason::Unauthorized);
	const auto* targetMember = Find(action.target);
	if (!targetMember) return Reject(RejectReason::UnknownMember);
	// A server-owned room bans the player's identity, not this connection.
	// The kick that would exceed the ban cap removes the member, bans nobody and
	// closes the room, so every member sees the room closed.
	// The ban is recorded only after the member is gone: Leave can refuse (a full
	// terminal ledger), and a refused kick must leave the member and the ban set
	// unchanged. Leave forgets the account, so it is read first.
	bool closeRoom = false;
	std::string bannedAccount;
	if (snapshot_.serverOwned) {
		const auto account = memberAccounts_.find(action.target);
		if (account != memberAccounts_.end()) {
			bannedAccount = account->second;
			closeRoom = BanWouldExceedCap(bannedAccount);
		}
	}
	const auto connection = targetMember->connection;
	auto result = Leave(action.target);
	if (result.accepted) {
		if (!snapshot_.serverOwned) kicked_.insert(connection);
		else if (!bannedAccount.empty() && !closeRoom) BanAccount(bannedAccount);
	}
	if (result.accepted && closeRoom) {
		auto closed = CloseServerOwned();
		if (closed.accepted) {
			result.snapshot = std::move(closed.snapshot);
			result.events.insert(result.events.end(), closed.events.begin(), closed.events.end());
		}
		return result;
	}
	if (result.accepted && !snapshot_.closed) result.events.push_back(Event{Event::Kind::MemberRemoved, 0, 0, action.target, MatchResult::Abort});
	return result;
}

Result RoomAuthority::ApplyChat(MemberId member, const Action& action) {
	if (action.text.empty() || action.text.size() > MaximumChatBytes || !IsValidUtf8(action.text) || !IsSingleLineText(action.text) ||
		(lastChatMs_.count(member) && nowMs_ >= lastChatMs_[member] && nowMs_ - lastChatMs_[member] < 1000)) return Reject(RejectReason::InvalidChat);
	if (action.quick != QuickLine::None) {
		const auto* row = quickchat::FindRow(action.quick);
		if (!row || action.text != row->english) return Reject(RejectReason::InvalidChat);
	}
	ChatMessage chat;
	chat.sequence = nextChatSequence_++;
	chat.sender = member;
	chat.text = action.text;
	chat.quick = action.quick;
	snapshot_.chat.push_back(chat);
	if (snapshot_.chat.size() > MaximumChatMessages) snapshot_.chat.erase(snapshot_.chat.begin());
	lastChatMs_[member] = nowMs_;
	// The message is what they were typing.
	const auto typing = typing_.find(member);
	if (typing != typing_.end()) typing->second.second = false;
	TouchRoom();
	return Accept({Event{Event::Kind::ChatMessage, 0, 0, member, MatchResult::Abort}});
}

Result RoomAuthority::ApplyNameTable(MemberId member, const Action& action, Table* table) {
	if (!IsHost(member) || action.text.size() > MaximumTableNameBytes || !IsValidUtf8(action.text) || !IsSingleLineText(action.text)) return Reject(RejectReason::Unauthorized);
	table->name = action.text; TouchRoom(); return Accept();
}

Result RoomAuthority::ApplyRename(MemberId member, const Action& action) {
	if (!IsHost(member) || action.text.empty() || action.text.size() > MaximumRoomNameBytes || !IsValidUtf8(action.text) || !IsSingleLineText(action.text)) return Reject(RejectReason::Unauthorized);
	snapshot_.name = action.text; TouchRoom(); return Accept();
}

// The action carries the wanted value rather than a toggle, as LockSpectating
// does, and the member's action watermark already refuses an older copy. It
// is the member's alone to say and binds nobody: no seat, queue or start
// depends on it.
Result RoomAuthority::ApplySetTraining(MemberId member, const Action& action) {
	Member* item = Find(member);
	if (!item) return Reject(RejectReason::UnknownMember);
	if (item->training != action.inTraining) { item->training = action.inTraining; TouchRoom(); }
	return Accept();
}

// Every accepted Typing goes to every member, so a start comes at most once a
// second and a stop only for a member shown as typing. It moves no revision:
// it is only shown, and must not make a host's room action stale.
Result RoomAuthority::ApplyTyping(MemberId member, const Action& action) {
	if (!Find(member)) return Reject(RejectReason::UnknownMember);
	const auto said = typing_.find(member);
	const bool recent = said != typing_.end() && nowMs_ >= said->second.first && nowMs_ - said->second.first < 1000;
	if (action.typing ? recent : !TypingLeftMs(member)) return Reject(RejectReason::InvalidChat);
	if (action.typing) typing_[member] = {nowMs_, true};
	else said->second.second = false;
	return Accept();
}

// A fighter's answer to the prompt over the WIN of one game, kept for the
// others to show while that game's prompt is open. It names the game it
// answers (the match's generation and its place in the battle) and a seated
// fighter of that match alone may say it. It binds nobody, and, like Typing,
// it moves no room revision: it is presence, shown to the others in the
// snapshot that follows every accepted action, and it must not make a host's
// room action (Lock, Kick, capacity, rename) stale. The runtime says it again
// until the snapshot shows it (SayPostMatch); a word replaces the last, and
// the member's action watermark refuses an older copy of one.
Result RoomAuthority::ApplyPostMatchAnswer(MemberId member, const Action& action) {
	Member* item = Find(member);
	if (!item) return Reject(RejectReason::UnknownMember);
	const Table* table = FindTable(static_cast<std::uint8_t>(item->table >= 0 ? item->table : TableCount));
	if (!table || !SeatedAt(*table, member)) return Reject(RejectReason::NotSeated);
	if (!action.matchGeneration || action.matchGeneration != table->matchGeneration) return Reject(RejectReason::WrongGeneration);
	const auto game = action.postMatch == PostMatchWord::None ? 0 : action.game;
	const auto generation = action.postMatch == PostMatchWord::None ? 0 : action.matchGeneration;
	item->postMatch = action.postMatch; item->postMatchGeneration = generation; item->postMatchGame = game;
	return Accept();
}

Result RoomAuthority::ApplyAcknowledgeTerminal(MemberId member, const Action& action) {
	if (!action.matchGeneration) return Reject(RejectReason::WrongGeneration);
	for (auto& receipt : terminalReceipts_) {
		if (receipt.table != action.table || receipt.generation != action.matchGeneration) continue;
		for (auto& recipient : receipt.recipients) {
			if (recipient.member != member) continue;
			const auto* current = Find(member);
			if (!current || current->incarnation != recipient.incarnation) return Reject(RejectReason::Unauthorized);
			if (recipient.acknowledged) return Accept();
			recipient.acknowledged = true;
			RememberTerminalAck(receipt, recipient);
			receipt.acknowledged = std::all_of(receipt.recipients.begin(), receipt.recipients.end(),
				[](const TerminalRecipient& value) { return value.acknowledged; });
			// An ACK is a durable room mutation. Advance the room revision so
			// checkpoint/rebind consumers observe the release and local action
			// IDs cannot collide with a subsequent Ready/Queue command.
			TouchRoom();
			return Accept();
		}
		return Reject(RejectReason::Unauthorized);
	}
	for (const auto& tombstone : terminalAckTombstones_) {
		if (tombstone.table != action.table || tombstone.generation != action.matchGeneration || tombstone.member != member) continue;
		const auto* current = Find(member);
		if (!current || !(current->connection == tombstone.endpoint) || current->incarnation != tombstone.incarnation)
			return Reject(RejectReason::Unauthorized);
		// The original receipt was already acknowledged by this exact
		// authenticated incarnation. Re-accepting the lost ACK is idempotent,
		// but no unknown generation can reach this path.
		return Accept();
	}
	return Reject(RejectReason::WrongGeneration);
}

Result RoomAuthority::ApplySetRules(MemberId member, const Action& action, Table* table) {
	// An Arcade room's rules are the room's, chosen when it was created.
	if (RulesOf(snapshot_).rulesFixed) return Reject(RejectReason::Unauthorized);
	if (!CanEditRules(member)) return Reject(RejectReason::NotHost);
	if (GameUnderWay(*table) || !ember::PlayableRules(action.rules, table->teams)) return Reject(RejectReason::InvalidRules);
	// A different set length or rotation starts a new set. Round count, time and
	// edition apply from the next game and keep the score.
	const bool newSet = action.rules.format != table->rules.format || action.rules.rotation != table->rules.rotation;
	table->rules = action.rules;
	if (newSet) { table->streakHolder = 0; table->streak = 0; }
	ResetTable(*table, newSet); return Accept();
}

// The room becomes one of pairs only where pairs are offered (PairsOffered),
// with no game under way and nobody watching (Watchable); it keeps half its
// tables (TableLimit bounds them), the ones it gives up empty. It becomes one
// of singles again only once every partner seat is empty, so nobody loses a
// seat, with twice the tables. Every table plays the new rule (a table of
// singles has no pair play: RulesAt); a table of pairs seats its queue in the
// seats it gained, and starts a new set.
Result RoomAuthority::ApplySetTeams(MemberId member, const Action& action) {
	if (!IsHost(member)) return Reject(RejectReason::NotHost);
	if (action.teams == snapshot_.teams) return Accept();
	if (action.teams == Teams::Pairs && !PairsOffered(snapshot_)) return Reject(RejectReason::Unauthorized);
	// A table of pairs takes two tables' room on the board: a room of pairs keeps half its tables (at least one), and
	// one of singles again twice as many, so the board is never taller than the room's singles board.
	const std::size_t count = snapshot_.tableCount;
	const auto inPlay = action.teams == Teams::Pairs ? (std::min)((count + 1) / 2, TableLimitFor(Teams::Pairs)) : (std::min)(2 * count, TableCount);
	for (std::size_t i = 0; i < TableCount; ++i) {
		const Table& table = snapshot_.tables[i];
		if (GameUnderWay(table)) return Reject(RejectReason::WrongPhase);
		if (action.teams == Teams::Singles ? !PartnerSeatsEmpty(table) :
			!table.spectators.empty() || !table.watchingNext.empty() || (i >= inPlay && !TableEmpty(table)))
			return Reject(RejectReason::InvalidRules);
	}
	snapshot_.teams = action.teams;
	snapshot_.tableCount = static_cast<std::uint8_t>(inPlay);
	for (auto& table : snapshot_.tables) {
		ClearReadiness(table);
		table.teams = action.teams;
		table.rules = RulesAt(table.rules, action.teams);
		table.streakHolder = 0; table.streak = 0;
		ResetTable(table, true);
		SeatQueued(table);
		NormalizeTableMembers(table);
	}
	TouchRoom();
	return Accept();
}

Result RoomAuthority::ApplyQueue(MemberId member, const Action& action, Table* table) {
	if (HasOutstandingTerminalReceiptForMember(member)) return Reject(RejectReason::TerminalLedgerFull);
	const bool asked = action.seat >= 0;
	for (const auto& other : snapshot_.tables) {
		if (SeatedAt(other, member)) return Reject(RejectReason::AlreadySeated);
		if (std::find(other.queue.begin(), other.queue.end(), member) != other.queue.end()) return Reject(RejectReason::AlreadyQueued);
	}
	const auto refused = SeatRefusal(member, action);
	if (refused != RejectReason::None) return Reject(refused);
	// A named seat is that seat or nothing: it must be open, with nobody
	// queued first. A Queue with no seat takes the first open one, or waits.
	if (asked && !SeatOpenNow(*table, action.seat)) return Reject(RejectReason::InvalidSeat);
	// Watching is not a seat: a watcher who sits down stops watching.
	StopWatching(member);
	table->queue.push_back(member);
	if (asked) FillVacancy(*table, action.seat);
	SeatQueued(*table); Touch(*table);
	NormalizeMemberStatus(member); NormalizeTableMembers(*table);
	return Accept();
}

Result RoomAuthority::ApplyUnqueue(MemberId member, Table* table) {
	auto found = std::find(table->queue.begin(), table->queue.end(), member);
	if (found != table->queue.end()) {
		table->queue.erase(found);
		// BeginMatch lists a queued member as a spectator of the game it waits
		// out. While that game is live the entry carries the stream being watched,
		// so it stays until the game ends. Otherwise the grant is spent, and
		// leaving the queue leaves the table. A queued member never chose to watch:
		// Queue stops watching and Watch refuses the queued.
		const auto listed = std::find(table->spectators.begin(), table->spectators.end(), member);
		if (listed != table->spectators.end()) {
			const auto roster = MatchRoster(table->id);
			const bool watchingNow = (table->phase == TablePhase::Playing || table->phase == TablePhase::Paused) &&
				std::find(roster.begin(), roster.end(), member) != roster.end();
			if (watchingNow) table->endingWatchers.push_back(member);
			else table->spectators.erase(listed);
		}
		Touch(*table); NormalizeMemberStatus(member); return Accept();
	}
	// The same action is also the explicit way for a seated fighter to
	// leave a waiting table. Never mutate a frozen match: the match
	// authority owns teardown and the result/abort action must win the
	// race with a UI unseat request.
	const int seat = SeatOfMember(*table, member);
	if (seat < 0) return Reject(RejectReason::NotQueued);
	if (table->phase == TablePhase::Playing || table->phase == TablePhase::Paused) return Reject(RejectReason::WrongPhase);
	SeatAt(*table, seat).member = 0;
	if (auto* standing = Find(member)) standing->delayLocked = false;
	ClearReadiness(*table);
	table->score[0] = table->score[1] = 0;
	table->resultPending = false;
	table->phase = TablePhase::Idle;
	Touch(*table);
	NormalizeMemberStatus(member);
	SeatQueued(*table);
	KeepStreak(*table);
	NormalizeTableMembers(*table);
	return Accept();
}

Result RoomAuthority::ApplyWatch(MemberId member, Table* table) {
	if (HasOutstandingTerminalReceiptForMember(member)) return Reject(RejectReason::TerminalLedgerFull);
	// A member whose place ends with the live game asks to keep watching: the
	// watch is then its own choice.
	const auto ending = std::find(table->endingWatchers.begin(), table->endingWatchers.end(), member);
	if (ending != table->endingWatchers.end()) {
		table->endingWatchers.erase(ending);
		Touch(*table); NormalizeMemberStatus(member); return Accept();
	}
	if (IsTableMember(*table, member)) return Reject(RejectReason::AlreadySeated);
	if (!Watchable(*table)) return Reject(RejectReason::NotWatchable);
	for (const auto& other : snapshot_.tables) {
		if (std::find(other.queue.begin(), other.queue.end(), member) != other.queue.end()) return Reject(RejectReason::AlreadyQueued);
		if (SeatedAt(other, member)) return Reject(RejectReason::AlreadySeated);
	}
	if (table->spectators.size() + table->watchingNext.size() >= MaxSpectators) return Reject(RejectReason::WrongPhase);
	StopWatching(member);
	AddSpectator(*table, member);
	Touch(*table); NormalizeMemberStatus(member); return Accept();
}

void RoomAuthority::StopWatching(MemberId member) {
	for (auto& table : snapshot_.tables) {
		const auto oldSpectatorSize = table.spectators.size();
		const auto oldNextSize = table.watchingNext.size();
		table.spectators.erase(std::remove(table.spectators.begin(), table.spectators.end(), member), table.spectators.end());
		table.watchingNext.erase(std::remove(table.watchingNext.begin(), table.watchingNext.end(), member), table.watchingNext.end());
		table.endingWatchers.erase(std::remove(table.endingWatchers.begin(), table.endingWatchers.end(), member), table.endingWatchers.end());
		if (oldSpectatorSize != table.spectators.size() || oldNextSize != table.watchingNext.size()) Touch(table);
	}
	// A lock-in holds the table it was made at.
	if (auto* item = Find(member)) item->spectatorLocked = false;
}

Result RoomAuthority::ApplyUnwatch(MemberId member, Table* table) {
	auto found = std::find(table->spectators.begin(), table->spectators.end(), member);
	if (found != table->spectators.end()) {
		table->spectators.erase(found);
		table->endingWatchers.erase(std::remove(table->endingWatchers.begin(), table->endingWatchers.end(), member), table->endingWatchers.end());
	} else {
		auto next = std::find(table->watchingNext.begin(), table->watchingNext.end(), member);
		if (next == table->watchingNext.end()) return Reject(RejectReason::NotWatching);
		table->watchingNext.erase(next);
	}
	if (auto* watcher = Find(member)) watcher->spectatorLocked = false;
	Touch(*table); NormalizeMemberStatus(member); return Accept();
}

// The spectator's own stream or setup failed in the live game. It leaves that
// game (the native side retires it) but keeps its place for later ones; its
// lock-in ends, so a spectator that keeps failing cannot hold the fighters'
// next start.
Result RoomAuthority::ApplyLeaveGame(MemberId member, Table* table) {
	const auto roster = MatchRoster(table->id);
	if (SeatedAt(*table, member) || std::find(roster.begin(), roster.end(), member) == roster.end()) return Reject(RejectReason::NotWatching);
	auto* item = Find(member);
	if (item && item->spectatorLocked) { item->spectatorLocked = false; Touch(*table); }
	return Accept();
}

Result RoomAuthority::ApplyReadiness(MemberId member, const Action& action, Table* table, Member* item) {
	if (!IsParticipant(*table, member)) return Reject(RejectReason::NotSeated);
	if (action.kind == ActionKind::Ready && HasOutstandingTerminalReceiptForMember(member)) return Reject(RejectReason::TerminalLedgerFull);
	if (table->phase != TablePhase::Waiting && table->phase != TablePhase::Ready) return Reject(RejectReason::WrongPhase);
	// An Arcade pair readies again only once both chose Rematch.
	if (table->deciding) return Reject(RejectReason::WrongPhase);
	const int seat = SeatOfMember(*table, member);
	const SeatRef held = SeatAt(*table, seat);
	if (action.inputDelay > InputDelayWireCeiling) return Reject(RejectReason::Unauthorized);
	// What an earlier build could choose above the limit plays at the limit.
	const auto delay = static_cast<std::uint8_t>((std::min)(static_cast<int>(action.inputDelay), MaximumInputDelay));
	// Once Ready has captured a value, a second Ready cannot replace it.
	// Unready is the explicit unlock operation.
	if (action.kind == ActionKind::Ready && held.ready) return Reject(RejectReason::WrongPhase);
	// A side of a table of pairs never fields a pair the game refuses: the
	// Ready that would complete it is refused, and its player picks again.
	if (action.kind == ActionKind::Ready && SeatCount(*table) == 4 && !SidePairAllowed(*table, seat)) return Reject(RejectReason::PairNotAllowed);
	// A bound table reserves a generation when both are ready; refuse before
	// anything changes if none is left.
	if (action.kind == ActionKind::Ready && BoundTable(*table) &&
		nextMatchGeneration_ == (std::numeric_limits<std::uint64_t>::max)()) return Reject(RejectReason::WrongGeneration);
	// The native match may have ended before this room event reached one of
	// its frozen recipients. Keep the table in Waiting until every retained
	// recipient has acknowledged outcome persistence and socket/helper
	// retirement. This is the table-start backpressure boundary; it is
	// independent of the generic effect journal and therefore survives
	// compaction.
	if (action.kind == ActionKind::Ready && table->phase == TablePhase::Waiting &&
		OthersReady(*table, seat) && HasOutstandingTerminalReceipt(table->id))
		return Reject(RejectReason::TerminalLedgerFull);
	if (action.kind == ActionKind::Ready) {
		held.ready = true;
		item->selectedDelay = delay;
		item->frozenDelay = delay;
		item->delayLocked = true;
		held.inputDelay = delay;
		held.lowerLag = action.lowerLag;
	} else {
		ReleaseReady(*table, seat, *item);
	}
	return SettleReadiness(*table, member);
}

void RoomAuthority::ReleaseReady(Table& table, int seat, Member& item) {
	ClearSeatReadiness(table, seat);
	SeatAt(table, seat).inputDelay = item.selectedDelay;
}

// The pair `seat`'s side would field, with `seat`'s member's shown pick, is one
// the game allows; true while the other seat of the side has not readied (its
// own Ready is judged then).
bool RoomAuthority::SidePairAllowed(const Table& table, int seat) const {
	const SeatView pair = Seat(table, PairSeatOf(seat));
	const Member* own = Find(Seat(table, seat).member);
	const Member* other = Find(pair.member);
	if (!pair.ready || !own || !other) return true;
	return PairAllowed(ShownPick(*own), ShownPick(*other));
}

Result RoomAuthority::SettleReadiness(Table& table, MemberId member) {
	table.phase = AllSeatsReady(table) ? TablePhase::Ready : TablePhase::Waiting;
	// A locked-in spectator still retiring the last game gets a bounded wait
	// before the start; ReleaseHeldStarts ends it.
	table.spectatorHold = table.phase == TablePhase::Ready && LockedSpectatorReturning(table);
	startHeldSince_[table.id] = table.spectatorHold ? nowMs_ : 0;
	// A bound table's ready fighters wait for the bridge's permit for the
	// game reserved now; taking Ready back calls that game off.
	if (BoundTable(table) && table.phase == TablePhase::Ready && !table.permitGeneration) ReservePermit(table);
	if (table.phase != TablePhase::Ready) ClearPermit(table);
	Touch(table); NormalizeMemberStatus(member);
	if (table.phase == TablePhase::Ready && !table.spectatorHold && !PermitPending(table))
		return Accept({Event{Event::Kind::MatchReady, table.id, table.matchGeneration, 0, MatchResult::Abort}});
	return Accept();
}

// The action carries the wanted value rather than a toggle, and the member's
// action watermark already refuses an older copy, so it skips the table
// revision check a seat change needs.
Result RoomAuthority::ApplyLockSpectating(MemberId member, const Action& action, Table* table, Member* item) {
	if (!WatchesByChoice(*table, member)) return Reject(RejectReason::NotWatching);
	if (item->spectatorLocked != action.locked) { item->spectatorLocked = action.locked; Touch(*table); }
	return Accept();
}

Result RoomAuthority::ApplyRecordResult(MemberId member, const Action& action, Table* table) {
	if (table->phase != TablePhase::Playing || !IsParticipant(*table, member)) return Reject(RejectReason::WrongPhase);
	if (action.matchGeneration != table->matchGeneration) return Reject(RejectReason::WrongGeneration);
	if (action.result != MatchResult::P1Win && action.result != MatchResult::P2Win && action.result != MatchResult::Draw) return Reject(RejectReason::WrongPhase);
	const auto id = table->id;
	if (action.game < gamesScored_[id]) return Reject(RejectReason::DuplicateResult);
	// A report for a later game than the pending one replaces it.
	const bool sameGame = table->resultPending && pendingGame_[id] == action.game;
	if (resultReporter_[id] == member && sameGame)
		return pendingResult_[id] == action.result ? Reject(RejectReason::DuplicateResult) :
			Reject(RejectReason::WrongPhase);
	const auto open = [&] {
		resultReporter_[id] = member;
		pendingResult_[id] = action.result;
		pendingGame_[id] = action.game;
		pendingContinued_[id] = action.continued;
		table->resultPending = true;
		resultPendingSince_[id] = nowMs_;
		Touch(*table);
		return Accept();
	};
	if (!table->resultPending || (resultReporter_[id] == 0 && pendingResult_[id] == MatchResult::Abort) ||
		pendingGame_[id] < action.game) return open();
	if (!sameGame) return Reject(RejectReason::DuplicateResult);
	if (pendingResult_[id] != action.result) {
		table->phase = TablePhase::Paused; Touch(*table);
		return Accept({Event{Event::Kind::ResultDisputed, id, table->matchGeneration, member, action.result}});
	}
	if (!action.continued || !pendingContinued_[id]) return EndMatch(id, table->matchGeneration, action.result, action.game);
	// Both fighters went on to a rematch in the same battle: the game counts,
	// and the match, its spectators and its stream go on.
	RecordWonGame(id, *table, action.result, action.game);
	if (action.result == MatchResult::P1Win) ++table->score[0];
	else if (action.result == MatchResult::P2Win) ++table->score[1];
	gamesScored_[id] = action.game + 1;
	table->resultPending = false;
	resultReporter_[id] = 0;
	resultPendingSince_[id] = 0;
	Touch(*table);
	return Accept();
}

Result RoomAuthority::ApplyMatchFinished(MemberId member, const Action& action, Table* table) {
	if (!IsParticipant(*table, member) || (table->phase != TablePhase::Playing && table->phase != TablePhase::Paused) ||
		action.matchGeneration != table->matchGeneration) return Reject(RejectReason::WrongGeneration);
	if (table->resultPending) return Accept();
	// Native teardown is authoritative about the end of the fight, but it
	// does not invent a winner. Keep the frozen roster in place while the
	// two peers reconcile their result, and let the normal 30 second
	// deadline move the table to Paused if neither report arrives.
	table->resultPending = true;
	resultReporter_[table->id] = 0;
	pendingResult_[table->id] = MatchResult::Abort;
	resultPendingSince_[table->id] = nowMs_;
	Touch(*table);
	return Accept();
}

Result RoomAuthority::ApplyCancelResult(MemberId member, const Action& action, Table* table) {
	if (!IsHost(member) || (table->phase != TablePhase::Paused && table->phase != TablePhase::Playing) ||
		action.matchGeneration != table->matchGeneration) return Reject(RejectReason::Unauthorized);
	return EndMatch(table->id, table->matchGeneration, MatchResult::Cancel);
}

Result RoomAuthority::ApplyAbortMatch(MemberId member, const Action& action, Table* table) {
	if (!IsParticipant(*table, member) || (table->phase != TablePhase::Playing && table->phase != TablePhase::Paused) || action.matchGeneration != table->matchGeneration) return Reject(RejectReason::Unauthorized);
	return EndMatch(table->id, table->matchGeneration, MatchResult::Abort);
}

Result RoomAuthority::Apply(MemberId member, const Action& action) {
	Result result = ApplyAction(member, action);
	if (result.accepted) NoteActive(member);
	// Any accepted action can be the one a start hold waits for: the
	// spectator's receipt acknowledgement, its Unwatch or unlock, an Unready.
	if (result.accepted && ReleaseHeldStarts(result.events)) result.snapshot = snapshot_;
	return result;
}

Result RoomAuthority::ApplyAction(MemberId member, const Action& action) {
	if (!Find(member)) return Reject(RejectReason::UnknownMember);
	const auto prior = lastAcceptedActions_.find(member);
	const bool receiptScopedAction = action.kind == ActionKind::AcknowledgeTerminal ||
		action.kind == ActionKind::RecordResult || action.kind == ActionKind::MatchFinished;
	if (action.actionId != 0 && prior != lastAcceptedActions_.end()) {
		if (prior->second == action.actionId && !receiptScopedAction) {
			Result repeat;
			repeat.accepted = true;
			repeat.snapshot = snapshot_;
			return repeat;
		}
		// Terminal acknowledgements and match-lifecycle reports carry exact
		// authenticated table/generation identity. A lost reply may be retried
		// after another action advanced this generic watermark; only the exact
		// validation path below can accept it, and Accept() never lowers the newer
		// watermark.
		if (action.actionId < prior->second && !receiptScopedAction)
			return Reject(RejectReason::StaleRoom);
	}
	activeActionMember_ = member;
	activeActionId_ = action.actionId;
	if (action.protocolVersion != ProtocolVersion) return Reject(RejectReason::StaleRoom);
	if (snapshot_.closed && action.kind != ActionKind::Leave) return Reject(RejectReason::Closed);
	if (action.roomEpoch != snapshot_.roomEpoch) return Reject(RejectReason::StaleRoom);
	const bool roomAction = action.kind == ActionKind::SetCapacity || action.kind == ActionKind::SetTableCount || action.kind == ActionKind::Lock ||
		action.kind == ActionKind::SetWiredOnly || action.kind == ActionKind::SetMaxPing || action.kind == ActionKind::SetFriendsHidden || action.kind == ActionKind::SetTinyFighters || action.kind == ActionKind::SetSkipScenes || action.kind == ActionKind::SetBannedStages || action.kind == ActionKind::SetTeams || action.kind == ActionKind::Kick || action.kind == ActionKind::Close || action.kind == ActionKind::Rename ||
		action.kind == ActionKind::TransferHost;
	if (roomAction && action.revision != snapshot_.revision) return Reject(RejectReason::StaleRoom);
	const bool generationScopedUnwatch = action.kind == ActionKind::Unwatch && action.matchGeneration != 0;
	// The action names a game that is not the one live at its table.
	const auto staleGame = [&action](const Table& at) {
		return (at.phase != TablePhase::Playing && at.phase != TablePhase::Paused) || action.matchGeneration != at.matchGeneration;
	};
	// A spectator's own stream or setup failed in the live game: it leaves that
	// game only, whoever it is and at whichever table. This is not seating.
	if (generationScopedUnwatch && action.keepWatching) {
		Table* game = FindTable(action.table);
		if (!game) return Reject(RejectReason::UnknownTable);
		if (staleGame(*game)) return Reject(RejectReason::WrongGeneration);
		return ApplyLeaveGame(member, game);
	}
	// A bound match's watchers read the room and say nothing: every kind, room
	// actions included, is refused to them unless WatcherMay lists it.
	if (IsWatcher(snapshot_, member) && !WatcherMay(action.kind)) return Reject(RejectReason::Unauthorized);
	// An Arcade room's Queue and Unqueue name a cabinet, not a table: sitting
	// down there, perhaps into the line, and standing up. Its table can be
	// out of play, where FindTable finds nothing; the revision still counts.
	if (NamesCabinet(snapshot_, action.kind)) {
		if (action.table >= TableCount) return Reject(RejectReason::UnknownTable);
		if (action.tableRevision != snapshot_.tables[action.table].revision) return Reject(RejectReason::StaleTable);
		return action.kind == ActionKind::Queue ? ApplyArcadeSit(member, action) : ApplyArcadeStand(member);
	}
	// PermitReady names its reserved generation, so the other fighter's
	// permit arriving first does not make it stale.
	if (IsTableAction(action.kind) && action.kind != ActionKind::RecordResult && action.kind != ActionKind::MatchFinished && action.kind != ActionKind::CancelResult && action.kind != ActionKind::AbortMatch && action.kind != ActionKind::AcknowledgeTerminal && action.kind != ActionKind::PermitReady && !generationScopedUnwatch) {
		const Table* table = FindTable(action.table);
		if (!table) return Reject(RejectReason::UnknownTable);
		if (action.tableRevision != table->revision) return Reject(RejectReason::StaleTable);
	}
	if (IsTableAction(action.kind) && (action.kind == ActionKind::RecordResult || action.kind == ActionKind::CancelResult)) {
		if (!FindTable(action.table)) return Reject(RejectReason::UnknownTable);
	}
	if (action.kind == ActionKind::Leave) return Leave(member);
	if (action.kind == ActionKind::Close) return ApplyClose(member);
	if (action.kind == ActionKind::TransferHost) return TransferHost(member, action.target);
	if (action.kind == ActionKind::SetCapacity) return ApplySetCapacity(member, action);
	if (action.kind == ActionKind::SetTableCount) return ApplySetTableCount(member, action);
	if (action.kind == ActionKind::Lock) return ApplyLock(member, action);
	if (action.kind == ActionKind::SetWiredOnly) return ApplySetWiredOnly(member, action);
	if (action.kind == ActionKind::SetMaxPing) return ApplySetMaxPing(member, action);
	if (action.kind == ActionKind::SetFriendsHidden) return ApplySetFriendsHidden(member, action);
	if (action.kind == ActionKind::SetTinyFighters) return ApplySetTinyFighters(member, action);
	if (action.kind == ActionKind::SetSkipScenes) return ApplySetSkipScenes(member, action);
	if (action.kind == ActionKind::SetTeams) return ApplySetTeams(member, action);
	if (action.kind == ActionKind::SetBannedStages) return ApplySetBannedStages(member, action);
	// The bound fighters keep their seats; nobody is kicked from a match room.
	if (action.kind == ActionKind::Kick && snapshot_.tournament.Active()) return Reject(RejectReason::Unauthorized);
	if (action.kind == ActionKind::Kick) return ApplyKick(member, action);
	if (action.kind == ActionKind::Chat) return ApplyChat(member, action);
	if (action.kind == ActionKind::Rename) return ApplyRename(member, action);
	if (action.kind == ActionKind::SetTraining) return ApplySetTraining(member, action);
	if (action.kind == ActionKind::Typing) return ApplyTyping(member, action);
	if (action.kind == ActionKind::PostMatchAnswer) return ApplyPostMatchAnswer(member, action);
	if (action.kind == ActionKind::SetRoomType) return ApplySetRoomType(member, action);
	// An acknowledgement names its receipt, which outlives the game and can
	// outlive the table being in play (SetTableCount), so it is matched against
	// the receipt alone.
	if (action.kind == ActionKind::AcknowledgeTerminal) return ApplyAcknowledgeTerminal(member, action);
	Table* table = FindTable(action.table);
	if (!table) return Reject(RejectReason::UnknownTable);
	if (action.kind == ActionKind::NameTable) return ApplyNameTable(member, action, table);
	Member* item = Find(member);
	// Generic room effects may compact away the original MatchEnded/result
	// action. A retry from either frozen fighter is still authenticated by the
	// terminal receipt and must replay the committed outcome exactly once,
	// without rescoring or requiring the mutable table to remain Playing.
	if (action.matchGeneration != 0 &&
		(action.kind == ActionKind::RecordResult || action.kind == ActionKind::CancelResult || action.kind == ActionKind::AbortMatch)) {
		const bool validResult = action.kind != ActionKind::RecordResult ||
			(action.result == MatchResult::P1Win || action.result == MatchResult::P2Win || action.result == MatchResult::Draw);
		const MatchResult expected = action.kind == ActionKind::CancelResult ? MatchResult::Cancel :
			action.kind == ActionKind::AbortMatch ? MatchResult::Abort : action.result;
		if (validResult) {
			TerminalReceipt* receipt = nullptr;
			for (auto& candidate : terminalReceipts_) {
				const bool fighter = candidate.Fought(member);
				const bool authorizedCancel = action.kind == ActionKind::CancelResult && IsHost(member);
				if (candidate.table == action.table && candidate.generation == action.matchGeneration &&
					candidate.result == expected && (fighter || authorizedCancel)) {
					receipt = &candidate;
					break;
				}
			}
			if (receipt) {
				Result replay = Accept({Event{Event::Kind::MatchEnded, action.table, action.matchGeneration, 0, expected, true},
					Event{Event::Kind::SnapshotChanged, action.table, action.matchGeneration, 0, expected, true}});
				replay.terminalReplay = true;
				return replay;
			}
		}
	}
	// Seating and rules at a bound table come from the binding alone.
	const bool seatingOrRules = action.kind == ActionKind::Queue || action.kind == ActionKind::Unqueue ||
		action.kind == ActionKind::Watch || action.kind == ActionKind::Unwatch || action.kind == ActionKind::SetRules;
	if (BoundTable(*table) && seatingOrRules) return Reject(RejectReason::Unauthorized);
	if (action.kind == ActionKind::PermitReady) return ApplyPermitReady(member, action, table);
	if (generationScopedUnwatch && staleGame(*table)) return Reject(RejectReason::WrongGeneration);
	if (action.kind == ActionKind::SetRules) return ApplySetRules(member, action, table);
	if (action.kind == ActionKind::Queue) return ApplyQueue(member, action, table);
	if (action.kind == ActionKind::Unqueue) return ApplyUnqueue(member, table);
	if (action.kind == ActionKind::Watch) return ApplyWatch(member, table);
	if (action.kind == ActionKind::Unwatch) return ApplyUnwatch(member, table);
	if (action.kind == ActionKind::Ready || action.kind == ActionKind::Unready) return ApplyReadiness(member, action, table, item);
	if (action.kind == ActionKind::RecordResult) return ApplyRecordResult(member, action, table);
	if (action.kind == ActionKind::MatchFinished) return ApplyMatchFinished(member, action, table);
	if (action.kind == ActionKind::CancelResult) return ApplyCancelResult(member, action, table);
	if (action.kind == ActionKind::AbortMatch) return ApplyAbortMatch(member, action, table);
	if (action.kind == ActionKind::LockSpectating) return ApplyLockSpectating(member, action, table, item);
	if (action.kind == ActionKind::Rematch || action.kind == ActionKind::NewOpponent) return ApplyRematch(member, action, table);
	return Reject(RejectReason::Unauthorized);
}

} }
