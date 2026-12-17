// Room model persistence: checkpoints and the JSON wire form of room types.
#include "RoomModel.hxx"
#include "RoomModelDetail.hxx"
#include "../common/GameCatalog.hxx"
#include "../common/JsonDump.hxx"
#include "../common/MatchWireTypes.hxx"
#include "../common/SkillBadgeJson.hxx"

namespace sf4e { namespace room {
using namespace detail;

nlohmann::json RoomAuthority::Checkpoint() const {
    std::size_t encodedBytes = 0;
    return MeasureCheckpoint(encodedBytes);
}

nlohmann::json RoomAuthority::MeasureCheckpoint(std::size_t& encodedBytes) const {
    using nlohmann::json;
    // A checkpoint is taken between actions, never halfway through Accept().
    if (activeActionMember_ || activeActionId_) throw std::logic_error("room action in progress");
    json ages = json::array();
    for (std::size_t i = 0; i < TableCount; ++i) {
        const auto& table = snapshot_.tables[i];
        ages.push_back(!table.resultPending ? std::uint64_t(0) : TimerAge(resultPendingSince_[i]));
    }
    std::map<MemberId, std::uint64_t> chatTimes = lastChatMs_;
    json terminalReceipts = json::array();
    for (const auto& receipt : terminalReceipts_) {
        json recipients = json::array();
        for (const auto& recipient : receipt.recipients)
            recipients.push_back({{"member", recipient.member}, {"endpoint", recipient.endpoint},
                {"incarnation", recipient.incarnation}, {"acknowledged", recipient.acknowledged}});
        json row = {{"table", receipt.table}, {"generation", receipt.generation},
            {"result", static_cast<int>(receipt.result)}, {"fighters", receipt.fighters},
            {"recipients", std::move(recipients)}, {"acknowledged", receipt.acknowledged}};
        if (!receipt.acknowledged) row["age"] = TimerAge(receipt.since);
        terminalReceipts.push_back(std::move(row));
    }
    json terminalAckTombstones = json::array();
    for (const auto& tombstone : terminalAckTombstones_)
        terminalAckTombstones.push_back({{"table", tombstone.table}, {"generation", tombstone.generation},
            {"member", tombstone.member}, {"endpoint", tombstone.endpoint}, {"incarnation", tombstone.incarnation}});
    json holdAges = json::array(), readyAges = json::array();
    bool readyAged = false;
    for (std::size_t i = 0; i < TableCount; ++i) {
        holdAges.push_back(!snapshot_.tables[i].spectatorHold ? std::uint64_t(0) : TimerAge(startHeldSince_[i]));
        const auto readyAge = !readyWaitingFor_[i] ? std::uint64_t(0) : TimerAge(readyWaitingSince_[i]);
        readyAges.push_back(readyAge);
        readyAged = readyAged || readyAge != 0;
    }
    // Permit timers hold ages paused or not; their samples stay on this
    // process. A begun game's timer carries its window as well, only when
    // one waits for its native start.
    json permitAges = json::array(), startWindows = json::array();
    bool permitHeld = false, startPending = false;
    for (std::size_t i = 0; i < TableCount; ++i) {
        const auto& timer = permits_.tables[i];
        const bool pending = NativeStartPending(i);
        const bool timed = snapshot_.tables[i].permitGeneration || pending;
        permitHeld = permitHeld || timed;
        startPending = startPending || pending;
        permitAges.push_back(timed ? (std::max)(timer.ageMs, timer.heldMs) : std::uint64_t(0));
        startWindows.push_back(pending ? timer.windowMs : std::uint64_t(0));
    }
    json activeRosters = json::array();
    for (const auto& roster : activeMatchRecipients_) {
        json entries = json::array();
        for (const auto& recipient : roster)
            entries.push_back({{"member", recipient.member}, {"endpoint", recipient.endpoint},
                {"incarnation", recipient.incarnation}, {"acknowledged", recipient.acknowledged}});
        activeRosters.push_back(std::move(entries));
    }
    // PauseForRecovery already converted these values to durations. An
    // imported paused replica has no source clock to subtract a second time.
    json state = {{"version", 2}, {"snapshot", snapshot_},
        {"next_member", nextMemberId_}, {"next_join", nextJoinOrder_},
        {"next_match", nextMatchGeneration_}, {"next_chat", nextChatSequence_},
        {"reporters", resultReporter_}, {"results", pendingResult_},
        {"result_games", pendingGame_}, {"result_continued", pendingContinued_}, {"games_scored", gamesScored_},
        {"result_since", recoveryPaused_ ? std::array<std::uint64_t, TableCount>{} : resultPendingSince_},
        {"result_age", ages}, {"hold_age", std::move(holdAges)}, {"permit_age", std::move(permitAges)}, {"recovery_paused", recoveryPaused_}, {"terminal_receipts", std::move(terminalReceipts)},
        {"terminal_ack_tombstones", std::move(terminalAckTombstones)},
        {"active_match_recipients", std::move(activeRosters)},
        {"chat_times", chatTimes}, {"actions", lastAcceptedActions_},
        {"kicked", kicked_}, {"time", recoveryPaused_ ? 0 : nowMs_}};
    state["snapshot"]["local_member"] = std::uint64_t(0);
    // Zero ages restore at the receiving clock; unchanged rooms retain their
    // old checkpoint form. The Waiting pair identifies whether a clock runs.
    if (readyAged) state["ready_age"] = std::move(readyAges);
    // A live room's permit ages were counted to its permit clock, which can
    // lag "time" after a resume on a lower clock. Only a held permit needs it.
    if (!recoveryPaused_ && permits_.clockKnown && permitHeld) state["permit_clock"] = permits_.clockMs;
    if (startPending) state["start_window"] = std::move(startWindows);
    if (snapshot_.serverOwned) SaveServerOwned(state);
    encodedBytes = DumpJson(state).size();
    if (encodedBytes > MaximumCheckpointBytes) throw std::length_error("room checkpoint too large");
    return state;
}

bool RoomAuthority::RestoreCheckpoint(const nlohmann::json& state) {
    return RestoreMeasuredCheckpoint(state, state.is_object() ? DumpJson(state).size() : 0);
}

bool RoomAuthority::RestoreMeasuredCheckpoint(const nlohmann::json& state, std::size_t encodedBytes) {
    try {
        using nlohmann::json;
        if (!state.is_object() || encodedBytes > MaximumCheckpointBytes) return false;
        const auto version = ReadInt(state, "version", 1, 2);
        if (version != 1 && version != 2) return false;
        RoomAuthority restored("Recovering room");
        state.at("snapshot").get_to(restored.snapshot_);
        if (restored.snapshot_.localMember) return false;
        for (auto& table : restored.snapshot_.tables) {
            table.holdRemainingMs = 0;
            table.readyRemainingMs = 0;
        }
        restored.nextMemberId_ = ReadU64(state, "next_member");
        restored.nextJoinOrder_ = ReadU64(state, "next_join");
        restored.nextMatchGeneration_ = ReadU64(state, "next_match");
        restored.nextChatSequence_ = ReadU64(state, "next_chat");
        restored.nowMs_ = ReadU64(state, "time");
        restored.recoveryPaused_ = version >= 2 && state.value("recovery_paused", false);
        if (!restored.nextMemberId_ || !restored.nextJoinOrder_ ||
            !restored.nextMatchGeneration_ || !restored.nextChatSequence_) return false;
        unsigned hosts = 0;
        for (const auto& member : restored.snapshot_.members) {
            if (member.id >= restored.nextMemberId_ || member.joinOrder >= restored.nextJoinOrder_) return false;
            if (member.host) { ++hosts; if (member.id != restored.snapshot_.host) return false; }
        }
        if (hosts != (restored.snapshot_.host ? 1u : 0u)) return false;
        for (const auto& chat : restored.snapshot_.chat) if (chat.sequence >= restored.nextChatSequence_) return false;
        for (const auto* key : {"reporters", "results", "result_since"})
            if (!state.at(key).is_array() || state.at(key).size() != TableCount) return false;
        for (std::size_t i = 0; i < TableCount; ++i) {
            const auto& table = restored.snapshot_.tables[i];
            if (table.matchGeneration >= restored.nextMatchGeneration_) return false;
            const auto reporter = state.at("reporters").at(i);
            const auto since = state.at("result_since").at(i);
            const auto result = state.at("results").at(i);
            if (!reporter.is_number_unsigned() || !since.is_number_unsigned() || !result.is_number_integer()) return false;
            restored.resultReporter_[i] = reporter.get<MemberId>();
            restored.resultPendingSince_[i] = since.get<std::uint64_t>();
            const auto parsedResult = result.get<long long>();
            if (parsedResult < 0 || parsedResult > static_cast<int>(MatchResult::Abort) ||
                restored.resultPendingSince_[i] > restored.nowMs_) return false;
            restored.pendingResult_[i] = static_cast<MatchResult>(parsedResult);
            if (version >= 2 && state.contains("result_age")) {
                const auto& age = state.at("result_age").at(i);
                if (!age.is_number_unsigned()) return false;
                if (restored.recoveryPaused_) restored.resultPendingSince_[i] = age.get<std::uint64_t>();
                else if (age.get<std::uint64_t>() > restored.nowMs_ && restored.resultPendingSince_[i] != 0) return false;
            }
            if (table.resultPending && restored.resultReporter_[i] &&
                !restored.IsParticipant(table, restored.resultReporter_[i])) return false;
            // Older checkpoints predate games played in place.
            if (state.contains("games_scored")) {
                const auto& game = state.at("result_games").at(i);
                const auto& continued = state.at("result_continued").at(i);
                const auto& scored = state.at("games_scored").at(i);
                if (!game.is_number_unsigned() || !continued.is_boolean() || !scored.is_number_unsigned()) return false;
                restored.pendingGame_[i] = game.get<std::uint32_t>();
                restored.pendingContinued_[i] = continued.get<bool>();
                restored.gamesScored_[i] = scored.get<std::uint32_t>();
            }
        }
        // Older checkpoints carry no start holds.
        const auto holdAges = state.value("hold_age", json::array());
        if (!holdAges.is_array() || (!holdAges.empty() && holdAges.size() != TableCount)) return false;
        for (std::size_t i = 0; i < holdAges.size(); ++i) {
            if (!holdAges.at(i).is_number_unsigned()) return false;
            const auto age = holdAges.at(i).get<std::uint64_t>();
            if (!restored.snapshot_.tables[i].spectatorHold) continue;
            if (!restored.recoveryPaused_ && age > restored.nowMs_) return false;
            restored.startHeldSince_[i] = restored.TimerFromAge(age);
        }
        // A live room's permit ages run on from its permit clock. Without one,
        // as in a paused room, they wait for this process's next
        // AgePermitHolds. A permit with no age (an older checkpoint) has run out.
        const auto permitAges = state.value("permit_age", json::array());
        if (!permitAges.is_array() || (!permitAges.empty() && permitAges.size() != TableCount)) return false;
        const bool permitClock = !restored.recoveryPaused_ && state.contains("permit_clock");
        restored.permits_ = {{}, permitClock ? ReadU64(state, "permit_clock") : 0, permitClock};
        // A begun game waiting for its native start keeps its window.
        const auto startWindows = state.value("start_window", json::array());
        if (!startWindows.is_array() || (!startWindows.empty() && startWindows.size() != TableCount)) return false;
        for (std::size_t i = 0; i < TableCount; ++i) {
            const auto& table = restored.snapshot_.tables[i];
            if (table.permitGeneration >= restored.nextMatchGeneration_) return false;
            if (table.permitGeneration && (!restored.snapshot_.tournament.Active() || i != TournamentTable)) return false;
            std::uint64_t window = 0;
            if (!startWindows.empty()) {
                if (!startWindows.at(i).is_number_unsigned()) return false;
                window = startWindows.at(i).get<std::uint64_t>();
                if (window && (window > MaximumPermitWindowMs || table.permitGeneration ||
                    (table.phase != TablePhase::Playing && table.phase != TablePhase::Paused) ||
                    !table.matchGeneration || !restored.snapshot_.tournament.Active() || i != TournamentTable)) return false;
            }
            const auto generation = table.permitGeneration ? table.permitGeneration : window ? table.matchGeneration : 0;
            if (!generation) continue;
            if (!permitAges.empty() && !permitAges.at(i).is_number_unsigned()) return false;
            const auto age = permitAges.empty() ? MaximumPermitWindowMs : permitAges.at(i).get<std::uint64_t>();
            restored.permits_.tables[i] = {generation, (std::min)(age, MaximumPermitWindowMs),
                restored.permits_.clockMs, permitClock, 0, window};
        }
        const auto parseRecipient = [&](const json& row, TerminalRecipient& recipient, bool allowMissingMember) {
            if (!row.is_object() || !row.contains("member") || !row.contains("endpoint") || !row.contains("incarnation") ||
                !row.at("member").is_number_unsigned() || !row.at("incarnation").is_number_unsigned() ||
                (row.contains("acknowledged") && !row.at("acknowledged").is_boolean())) return false;
            recipient.member = row.at("member").get<MemberId>();
            recipient.endpoint = row.at("endpoint").get<ConnectionRef>();
            recipient.incarnation = row.at("incarnation").get<std::uint64_t>();
            recipient.acknowledged = row.value("acknowledged", false);
            if (!recipient.member || !recipient.incarnation) return false;
            const auto* current = restored.Find(recipient.member);
            if (!allowMissingMember && !current) return false;
            if (current && (!(current->connection == recipient.endpoint) || current->incarnation != recipient.incarnation)) return false;
            return true;
        };
        restored.activeMatchRecipients_ = {};
        const auto activeRosters = state.value("active_match_recipients", json::array());
        if (!activeRosters.is_array() && !activeRosters.is_null()) return false;
        if (activeRosters.is_array() && !activeRosters.empty() && activeRosters.size() != TableCount) return false;
        if (activeRosters.is_array()) {
            for (std::size_t i = 0; i < activeRosters.size(); ++i) {
                if (!activeRosters.at(i).is_array() || activeRosters.at(i).size() > MaximumMembers) return false;
                for (const auto& row : activeRosters.at(i)) {
                    TerminalRecipient recipient;
                    if (!parseRecipient(row, recipient, true) ||
                        std::any_of(restored.activeMatchRecipients_[i].begin(), restored.activeMatchRecipients_[i].end(),
                            [&](const TerminalRecipient& prior) { return prior.member == recipient.member; })) return false;
                    restored.activeMatchRecipients_[i].push_back(std::move(recipient));
                }
            }
        }
        restored.terminalReceipts_.clear();
        const auto receipts = state.value("terminal_receipts", json::array());
        if (!receipts.is_array() || receipts.size() > MaximumTerminalReceipts) return false;
        for (const auto& row : receipts) {
            TerminalReceipt receipt;
            receipt.table = static_cast<std::uint8_t>(ReadInt(row, "table", 0, static_cast<int>(TableCount - 1)));
            receipt.generation = ReadU64(row, "generation");
            if (!receipt.generation || receipt.generation >= restored.nextMatchGeneration_ ||
                restored.snapshot_.tables[receipt.table].matchGeneration < receipt.generation) return false;
            receipt.result = static_cast<MatchResult>(ReadInt(row, "result", 0, static_cast<int>(MatchResult::Abort)));
            if (row.contains("recipients")) {
                const auto& recipients = row.at("recipients");
                if (!recipients.is_array() || recipients.size() < 2 || recipients.size() > MaximumMembers) return false;
                for (const auto& recipientRow : recipients) {
                    TerminalRecipient recipient;
                    if (!parseRecipient(recipientRow, recipient, true) ||
                        std::any_of(receipt.recipients.begin(), receipt.recipients.end(),
                            [&](const TerminalRecipient& prior) { return prior.member == recipient.member; })) return false;
                    receipt.recipients.push_back(std::move(recipient));
                }
            } else {
                if (!row.at("fighters").is_array() || row.at("fighters").size() != 2 ||
                    !row.at("endpoints").is_array() || row.at("endpoints").size() != 2) return false;
                row.at("fighters").get_to(receipt.fighters);
                const auto endpoints = row.at("endpoints");
                for (std::size_t i = 0; i < 2; ++i) {
                    TerminalRecipient recipient;
                    recipient.member = receipt.fighters[i];
                    recipient.endpoint = endpoints.at(i).get<ConnectionRef>();
                    const auto* current = restored.Find(recipient.member);
                    if (!current || !(current->connection == recipient.endpoint)) return false;
                    recipient.incarnation = current->incarnation;
                    receipt.recipients.push_back(std::move(recipient));
                }
            }
			// Two to four fighters, in seat order: the first recipients.
			const auto fighterCount = row.contains("fighters") && row.at("fighters").is_array() ? row.at("fighters").size() : 2;
			if (fighterCount < 2 || fighterCount > MaxFighterSeats || receipt.recipients.size() < fighterCount) return false;
            receipt.fighters.clear();
            for (std::size_t slot = 0; slot < fighterCount; ++slot) receipt.fighters.push_back(receipt.recipients[slot].member);
            if (std::set<MemberId>(receipt.fighters.begin(), receipt.fighters.end()).size() != fighterCount) return false;
            // A completed fighter may have explicitly retired after native
            // teardown. Its frozen endpoint/incarnation remains the only
            // valid historical identity; an absent member is acceptable only
            // when Leave/retirement already acknowledged that recipient.
            for (const auto fighter : receipt.fighters) {
                const auto* current = restored.Find(fighter);
                const auto frozen = std::find_if(receipt.recipients.begin(), receipt.recipients.end(),
                    [&](const TerminalRecipient& recipient) { return recipient.member == fighter; });
                if (frozen == receipt.recipients.end() || !frozen->incarnation || frozen->endpoint.host.empty() || frozen->endpoint.user.empty()) return false;
                if (!current && !frozen->acknowledged) return false;
            }
            if (!restored.terminalReceipts_.empty()) {
                for (const auto& prior : restored.terminalReceipts_)
                    if (prior.table == receipt.table && prior.generation == receipt.generation) return false;
            }
            if (row.contains("acknowledged") && !row.at("acknowledged").is_boolean()) return false;
            receipt.acknowledged = std::all_of(receipt.recipients.begin(), receipt.recipients.end(),
                [](const TerminalRecipient& recipient) { return recipient.acknowledged; });
            // An older checkpoint carries no age: the deadline counts from here.
            if (!receipt.acknowledged) {
                const auto age = row.contains("age") ? ReadU64(row, "age") : 0;
                if (!restored.recoveryPaused_ && age > restored.nowMs_) return false;
                receipt.since = restored.TimerFromAge(age);
            }
            restored.terminalReceipts_.push_back(std::move(receipt));
        }
        restored.terminalAckTombstones_.clear();
        const auto tombstones = state.value("terminal_ack_tombstones", json::array());
        if (!tombstones.is_array() || tombstones.size() > MaximumTerminalAckTombstones) return false;
        for (const auto& row : tombstones) {
            if (!row.is_object() || !row.contains("table") || !row.contains("generation") ||
                !row.contains("member") || !row.contains("endpoint") || !row.contains("incarnation") ||
                !row.at("table").is_number_unsigned() || !row.at("generation").is_number_unsigned() ||
                !row.at("member").is_number_unsigned() || !row.at("incarnation").is_number_unsigned()) return false;
            TerminalAckTombstone tombstone;
            const auto table = row.at("table").get<std::uint64_t>();
            tombstone.table = static_cast<std::uint8_t>(table);
            tombstone.generation = row.at("generation").get<std::uint64_t>();
            tombstone.member = row.at("member").get<MemberId>();
            tombstone.endpoint = row.at("endpoint").get<ConnectionRef>();
            tombstone.incarnation = row.at("incarnation").get<std::uint64_t>();
            if (table >= TableCount || !tombstone.generation || !tombstone.member ||
                tombstone.endpoint.host.empty() || tombstone.endpoint.user.empty() || !tombstone.incarnation ||
                std::any_of(restored.terminalAckTombstones_.begin(), restored.terminalAckTombstones_.end(),
                    [&](const TerminalAckTombstone& prior) {
                        return prior.table == tombstone.table && prior.generation == tombstone.generation &&
                            prior.member == tombstone.member && prior.endpoint == tombstone.endpoint &&
                            prior.incarnation == tombstone.incarnation;
                    })) return false;
            restored.terminalAckTombstones_.push_back(std::move(tombstone));
        }
        const auto readMap = [&](const char* key, std::map<MemberId, std::uint64_t>& values, bool time) {
            const auto& entries = state.at(key);
            // nlohmann encodes numeric-key maps as pairs, not JSON properties.
            if (!entries.is_array() || entries.size() > MaximumMembers) return false;
            for (const auto& entry : entries) {
                if (!entry.is_array() || entry.size() != 2 || !entry[0].is_number_unsigned() || !entry[1].is_number_unsigned()) return false;
                const auto member = entry[0].get<MemberId>(), value = entry[1].get<std::uint64_t>();
                if (!restored.Find(member) || (time && value > restored.nowMs_) || !values.emplace(member, value).second) return false;
            }
            return true;
        };
        if (!readMap("chat_times", restored.lastChatMs_, !restored.recoveryPaused_) || !readMap("actions", restored.lastAcceptedActions_, false)) return false;
        if (!state.at("kicked").is_array() || state.at("kicked").size() > MaximumCheckpointBytes / 8) return false;
        for (const auto& entry : state.at("kicked"))
            if (!restored.kicked_.insert(entry.get<ConnectionRef>()).second) return false;
        if (!restored.LoadServerOwned(state)) return false;
        restored.RefreshReadyTimers();
        const auto readyAges = state.value("ready_age", json::array());
        if (!readyAges.is_array() || (!readyAges.empty() && readyAges.size() != TableCount)) return false;
        for (std::size_t i = 0; i < readyAges.size(); ++i) {
            if (!readyAges.at(i).is_number_unsigned()) return false;
            const auto age = readyAges.at(i).get<std::uint64_t>();
            if (!restored.recoveryPaused_ && age > restored.nowMs_) return false;
            if (restored.readyWaitingFor_[i])
                restored.readyWaitingSince_[i] = restored.TimerFromAge(age);
        }
        *this = std::move(restored);
        return true;
    } catch (const std::exception&) { return false; }
}

void to_json(nlohmann::json& json, const Rules& value) {
	json = nlohmann::json{{"format", static_cast<int>(value.format)}, {"rotation", static_cast<int>(value.rotation)}, {"edition_select", value.editionSelect}, {"round_count", value.roundCount}, {"round_time", value.roundTime}, {"instant_rematch", value.instantRematch}};
	// Only on is written, so rules without the option keep their wire form.
	if (value.winnerKeepsFighter) json["winner_keeps_fighter"] = true;
	// Only a game's own rule other than its default, likewise (SF4 and SFV have none).
	if (value.gameRule != 0) json["game_rule"] = value.gameRule;
	// Only Tag, likewise (only a table of pairs plays it; SF4 and SFV have none).
	if (value.pairPlay != PairPlay::Scramble) json["pair_play"] = static_cast<int>(value.pairPlay);
}
void from_json(const nlohmann::json& json, Rules& value) {
	const auto format = ReadInt(json, "format", 0, MaxSetLength);
	value.format = static_cast<SetFormat>(format);
	value.rotation = static_cast<RotationMode>(ReadInt(json, "rotation", 0, 2));
	if (!json.at("edition_select").is_boolean()) throw std::invalid_argument("room edition field");
	value.editionSelect = json.at("edition_select").get<bool>();
	value.roundCount = static_cast<std::uint8_t>(ReadInt(json, "round_count", 1, 99));
	value.roundTime = static_cast<std::uint16_t>(ReadInt(json, "round_time", 30, 9999));
	// A room from before the prompt existed sends none: on, as a new table is.
	const auto instant = json.find("instant_rematch");
	if (instant != json.end() && !instant->is_boolean()) throw std::invalid_argument("room instant rematch field");
	value.instantRematch = instant == json.end() || instant->get<bool>();
	const auto keeps = json.find("winner_keeps_fighter");
	if (keeps != json.end() && !keeps->is_boolean()) throw std::invalid_argument("room winner keeps fighter field");
	value.winnerKeepsFighter = keeps != json.end() && keeps->get<bool>();
	value.gameRule = json.contains("game_rule") ? static_cast<std::uint8_t>(ReadInt(json, "game_rule", 0, MaxGameRuleChoices - 1)) : 0;
	value.pairPlay = ReadChoice(json, "pair_play", PairPlay::Scramble, ValidPairPlay);
	// "training" and "time_before_practice", from the per-table Practice match
	// the room's own flag replaced, are not read.
	if (!value.Valid()) throw std::invalid_argument("room rules");
}
std::vector<std::int64_t> MissingStagesFrom(std::vector<std::int64_t> stages) {
	const auto& catalog = ember::Catalog();
	if (!catalog.stagesCanBeMissing) return {};
	stages.erase(std::remove_if(stages.begin(), stages.end(), [&](std::int64_t stage) { return !catalog.validStage(stage); }), stages.end());
	std::sort(stages.begin(), stages.end());
	stages.erase(std::unique(stages.begin(), stages.end()), stages.end());
	if (stages.size() > MaximumMissingStages) stages.resize(MaximumMissingStages);
	return stages;
}
std::vector<std::int64_t> BannedStagesFrom(std::vector<std::int64_t> stages) {
	const auto& catalog = ember::Catalog();
	stages.erase(std::remove_if(stages.begin(), stages.end(), [&](std::int64_t stage) { return !catalog.validStage(stage); }), stages.end());
	std::sort(stages.begin(), stages.end());
	stages.erase(std::unique(stages.begin(), stages.end()), stages.end());
	if (stages.size() > MaximumBannedStages) stages.resize(MaximumBannedStages);
	return stages;
}
std::vector<std::int64_t> BannedStagesFrom(const nlohmann::json& value) {
	std::vector<std::int64_t> stages;
	if (!value.is_array()) return stages;
	for (const auto& item : value)
		if (item.is_number_integer()) stages.push_back(item.get<std::int64_t>());
	return BannedStagesFrom(std::move(stages));
}
std::vector<std::int64_t> MissingStagesFrom(const nlohmann::json& value) {
	std::vector<std::int64_t> stages;
	if (!value.is_array()) return stages;
	for (const auto& item : value)
		if (item.is_number_integer()) stages.push_back(item.get<std::int64_t>());
	return MissingStagesFrom(std::move(stages));
}
void to_json(nlohmann::json& json, const ConnectionRef& value) { json = nlohmann::json{{"host", value.host}, {"user", value.user}}; }
void from_json(const nlohmann::json& json, ConnectionRef& value) { value.host = ReadText(json, "host", 256); value.user = ReadText(json, "user", 256); }
void to_json(nlohmann::json& json, const Member& value) { json = nlohmann::json{{"id", value.id}, {"name", value.name}, {"connection", value.connection}, {"host", value.host}, {"status", static_cast<int>(value.status)}, {"table", value.table}, {"seat", value.seat}, {"join_order", value.joinOrder}, {"incarnation", value.incarnation},{"fighter",value.fighter},{"main_fighter",value.mainFighter}, {"selected_delay", value.selectedDelay}, {"frozen_delay", value.frozenDelay}, {"delay_locked", value.delayLocked}, {"spectator_locked", value.spectatorLocked}, {"link", static_cast<int>(value.link)}, {"nat", static_cast<int>(value.nat)}};
    if (value.idleSeconds) json["idle_s"] = value.idleSeconds;
    if (value.typingMs) json["typing_ms"] = value.typingMs;
    if (value.training) json["training"] = true;
    if (value.postMatch != PostMatchWord::None) {
        json["post_match"] = static_cast<int>(value.postMatch);
        json["post_match_generation"] = value.postMatchGeneration;
        if (value.postMatchGame) json["post_match_game"] = value.postMatchGame;
    }
    if (value.setsWon) json["sets_won"] = value.setsWon;
    if (value.edition >= 0) json["edition"] = value.edition;
    // The look of the shared fighter, only once shared; older readers skip the keys.
    if (value.costume >= 0) json["costume"] = value.costume;
    if (value.color >= 0) json["color"] = value.color;
    if (value.ultra >= 0) json["ultra"] = value.ultra;
    // Only a game that carries a payload beside its pick writes the key, so SF4's and SFV's rooms keep their form.
    if (!value.seatPayload.empty()) json["seat_payload"] = value.seatPayload;
    if (value.setsLost) json["sets_lost"] = value.setsLost;
    // Only a member who showed the room a profile has the key; older readers skip it.
    if (value.steamId.Present()) json["steam_id"] = value.steamId.ToString();
    if (value.country.Present()) json["country"] = value.country.ToString();
    if (value.area != Area::None) json["area"] = AreaCode(value.area);
    if (value.badge.Present()) json["badge"] = SkillBadgeJson(value.badge);
    if (value.card.Present()) json["card"] = value.card.ToString();
    // Only a member whose copy lacks stages has the key, so SF4's rooms keep their form.
    if (!value.missingStages.empty()) json["missing_stages"] = value.missingStages; }
// A member's payload (Member::seatPayload): hex of the game's size, else none, as a malformed card reads.
static selection::SeatPayload ReadSeatPayload(const nlohmann::json& json, const ember::GameCatalog& catalog) {
    selection::SeatPayload payload;
    if (!json.contains("seat_payload")) return payload;
    try { json.at("seat_payload").get_to(payload); }
    catch (const nlohmann::json::exception&) { return {}; }
    return payload.size() == static_cast<std::size_t>(catalog.seatPayloadBytes) ? payload : selection::SeatPayload{};
}
void from_json(const nlohmann::json& json, Member& value) {
	value.id = ReadU64(json, "id"); if (!value.id) throw std::invalid_argument("room member id");
	value.name = ReadText(json, "name", 32, false); json.at("connection").get_to(value.connection);
	if (!json.at("host").is_boolean()) throw std::invalid_argument("room host field"); value.host = json.at("host").get<bool>();
	value.status = static_cast<MemberStatus>(ReadInt(json, "status", 0, static_cast<int>(MemberStatus::WatchingNext)));
	value.table = static_cast<std::int8_t>(ReadInt(json, "table", -1, static_cast<int>(TableCount - 1)));
	value.seat = static_cast<std::int8_t>(ReadInt(json, "seat", -1, static_cast<int>(MaxFighterSeats) - 1));
    value.joinOrder = ReadU64(json, "join_order");
    value.incarnation = json.contains("incarnation") ? ReadU64(json, "incarnation") : 1;
    if (!value.incarnation) throw std::invalid_argument("room member incarnation");
    const int lastFighter=ember::Catalog().fighterCount-1;
    value.fighter=json.contains("fighter")?ReadInt(json,"fighter",-1,lastFighter):-1;
    value.mainFighter=json.contains("main_fighter")?ReadInt(json,"main_fighter",-1,lastFighter):-1;
    value.selectedDelay=json.contains("selected_delay")?static_cast<std::uint8_t>(ReadInt(json,"selected_delay",0,InputDelayWireCeiling)):2;
    value.frozenDelay=json.contains("frozen_delay")?static_cast<std::uint8_t>(ReadInt(json,"frozen_delay",0,InputDelayWireCeiling)):value.selectedDelay;
    value.delayLocked=json.contains("delay_locked")?json.at("delay_locked").get<bool>():false;
    if (value.delayLocked && value.frozenDelay > InputDelayWireCeiling) throw std::invalid_argument("room delay bounds");
    value.spectatorLocked = json.contains("spectator_locked") ? json.at("spectator_locked").get<bool>() : false;
    value.training = json.contains("training") ? json.at("training").get<bool>() : false;
    // An answer without its game is no answer, as a word out of range is none.
    value.postMatch = json.contains("post_match") && json.contains("post_match_generation") ?
        static_cast<PostMatchWord>(ReadInt(json, "post_match", 0, static_cast<int>(LastPostMatchWord))) : PostMatchWord::None;
    value.postMatchGeneration = value.postMatch == PostMatchWord::None ? 0 : ReadU64(json, "post_match_generation");
    value.postMatchGame = value.postMatch != PostMatchWord::None && json.contains("post_match_game") ?
        static_cast<std::uint32_t>(ReadInt(json, "post_match_game", 0, static_cast<int>(MaximumGameInBattle))) : 0;
    value.setsWon = static_cast<std::uint16_t>(json.contains("sets_won") ? ReadInt(json, "sets_won", 0, UINT16_MAX) : 0);
    value.edition = json.contains("edition") ? ReadInt(json, "edition", -1, 255) : -1;
    // A snapshot from an older room host has none of these: not shared.
    const auto& catalog = ember::Catalog();
    value.costume = json.contains("costume") ? ReadInt(json, "costume", -1, catalog.costumeLimit - 1) : -1;
    value.color = json.contains("color") ? ReadInt(json, "color", -1, catalog.colorLimit - 1) : -1;
    value.ultra = json.contains("ultra") ? ReadInt(json, "ultra", -1, catalog.ultraChoices - 1) : -1;
    value.seatPayload = ReadSeatPayload(json, catalog);
    value.setsLost = static_cast<std::uint16_t>(json.contains("sets_lost") ? ReadInt(json, "sets_lost", 0, UINT16_MAX) : 0);
    value.link = json.contains("link") ? NetworkLinkFromWire(json.at("link").get<long long>()) : NetworkLink::Unknown;
    value.nat = json.contains("nat") ? NatClassFromWire(json.at("nat").get<long long>()) : NatClass::Unknown;
    // Text that is not a SteamId reads as none, as an unknown link does.
    value.steamId = json.contains("steam_id") && json.at("steam_id").is_string() ? SteamId::Parsed(json.at("steam_id").get<std::string>()) : SteamId();
    value.country = json.contains("country") && json.at("country").is_string() ? CountryCode::Parsed(json.at("country").get<std::string>()) : CountryCode();
    // An area this build does not know reads as none, as an unknown country does.
    value.area = json.contains("area") && json.at("area").is_string() ? AreaFromCode(json.at("area").get<std::string>()) : Area::None;
    value.badge = ReadSkillBadge(json);
    // A card that is not shaped like a token reads as none, as a badge does.
    value.card = ReadCardToken(json);
    // Read as a join's list is (MissingStagesFrom): a malformed one is none.
    value.missingStages = json.contains("missing_stages") ? MissingStagesFrom(json.at("missing_stages")) : std::vector<std::int64_t>();
    value.idleSeconds = json.contains("idle_s") ? static_cast<std::uint32_t>(ReadInt(json, "idle_s", 0, static_cast<int>(MaximumIdleSeconds))) : 0;
    // Capped rather than refused, so a newer peer's longer window reads as ours.
    value.typingMs = json.contains("typing_ms") && json.at("typing_ms").is_number_unsigned() ?
        static_cast<std::uint32_t>((std::min)(json.at("typing_ms").get<std::uint64_t>(), TypingMs)) : 0;
}
void to_json(nlohmann::json& json, const Table& value) { json = nlohmann::json{{"id", value.id}, {"rules", value.rules}, {"phase", static_cast<int>(value.phase)}, {"revision", value.revision}, {"match_generation", value.matchGeneration}, {"p1", value.p1}, {"p2", value.p2}, {"queue", value.queue}, {"spectators", value.spectators}, {"watching_next", value.watchingNext}, {"ending_watchers", value.endingWatchers}, {"ready", {value.ready[0], value.ready[1]}}, {"input_delay", {value.inputDelay[0], value.inputDelay[1]}}, {"score", {value.score[0], value.score[1]}}, {"result_pending", value.resultPending}, {"spectator_hold", value.spectatorHold}, {"last_set", {{"generation", value.lastSet.generation}, {"p1", value.lastSet.p1}, {"p2", value.lastSet.p2}, {"score", {value.lastSet.score[0], value.lastSet.score[1]}}, {"winner_seat", value.lastSet.winnerSeat}}}, {"streak_holder", value.streakHolder}, {"streak", value.streak}, {"permit_generation", value.permitGeneration}, {"permits", value.permits}};
	// Only a table holding a permit has windows, so other tables keep their wire form.
	if (value.permitWindows[0] || value.permitWindows[1]) json["permit_windows"] = value.permitWindows;
	// Rules::winnerKeepsFighter's keeper, only while there is one.
	if (value.keeper) { json["keeper"] = value.keeper; json["kept_fighter"] = value.keptFighter; json["kept_edition"] = value.keptEdition; }
	if (value.lowerLag[0] || value.lowerLag[1]) json["lower_lag"] = {value.lowerLag[0], value.lowerLag[1]};
	// Only a table of pairs has teams and partner seats, so every singles table keeps its form.
	if (value.teams == Teams::Pairs) {
		json["teams"] = static_cast<int>(value.teams);
		json["partners"] = {{"members", value.partners.member}, {"ready", value.partners.ready},
			{"input_delay", value.partners.inputDelay}, {"lower_lag", value.partners.lowerLag}};
	}
	// Only in a held table's sent snapshot; older readers skip the key.
	if (value.holdRemainingMs) json["hold_ms"] = value.holdRemainingMs;
	if (value.readyRemainingMs) json["ready_ms"] = value.readyRemainingMs;
	// Only a named table carries one, so other tables keep their wire form.
	if (!value.name.empty()) json["name"] = value.name;
	// Only an Arcade room's tables have these; older readers skip the keys.
	if (value.deciding) json["rematch"] = {value.rematch[0], value.rematch[1]};
	if (value.deciding && (value.wantsNew[0] || value.wantsNew[1])) json["wants_new"] = {value.wantsNew[0], value.wantsNew[1]};
	if (value.waitingSince) json["waiting_since"] = value.waitingSince;
}
void from_json(const nlohmann::json& json, Table& value) {
	value.id = static_cast<std::uint8_t>(ReadInt(json, "id", 0, static_cast<int>(TableCount - 1)));
	json.at("rules").get_to(value.rules);
	value.name = json.contains("name") ? ReadText(json, "name", MaximumTableNameBytes) : std::string();
	value.phase = static_cast<TablePhase>(ReadInt(json, "phase", 0, static_cast<int>(TablePhase::Closed)));
	value.revision = ReadU64(json, "revision"); value.matchGeneration = ReadU64(json, "match_generation");
	value.p1 = ReadU64(json, "p1"); value.p2 = ReadU64(json, "p2");
	value.teams = ReadTeams(json);
	value.partners = value.teams == Teams::Pairs ? ReadPartnerSeats(json.at("partners")) : PartnerSeats();
	std::set<MemberId> fighters;
	for (const auto fighter : SeatedMembers(value))
		if (fighter && !fighters.insert(fighter).second) throw std::invalid_argument("room duplicate fighter");
	value.deciding = json.contains("rematch");
	if (value.deciding) {
		const auto& votes = json.at("rematch");
		if (!votes.is_array() || votes.size() != 2 || !votes.at(0).is_boolean() || !votes.at(1).is_boolean()) throw std::invalid_argument("room rematch");
		value.rematch[0] = votes.at(0).get<bool>(); value.rematch[1] = votes.at(1).get<bool>();
		if (json.contains("wants_new")) {
			const auto& asked = json.at("wants_new");
			if (!asked.is_array() || asked.size() != 2 || !asked.at(0).is_boolean() || !asked.at(1).is_boolean()) throw std::invalid_argument("room wants new");
			value.wantsNew[0] = asked.at(0).get<bool>(); value.wantsNew[1] = asked.at(1).get<bool>();
			// A fighter's answer is one or the other.
			if ((value.wantsNew[0] && value.rematch[0]) || (value.wantsNew[1] && value.rematch[1])) throw std::invalid_argument("room wants new");
		}
	}
	value.waitingSince = json.contains("waiting_since") ? ReadU64(json, "waiting_since") : 0;
	ReadMemberList(json, "queue", value.queue, MaxSpectators); ValidateMemberIds(value.queue);
	ReadMemberList(json, "spectators", value.spectators, MaxSpectators); ValidateMemberIds(value.spectators);
	ReadMemberList(json, "watching_next", value.watchingNext, MaxSpectators); ValidateMemberIds(value.watchingNext);
	if (json.contains("ending_watchers")) { ReadMemberList(json, "ending_watchers", value.endingWatchers, MaxSpectators); ValidateMemberIds(value.endingWatchers); }
	const auto ready = json.at("ready"); if (!ready.is_array() || ready.size() != 2 || !ready.at(0).is_boolean() || !ready.at(1).is_boolean()) throw std::invalid_argument("room readiness");
	value.ready[0] = ready.at(0).get<bool>(); value.ready[1] = ready.at(1).get<bool>();
	value.readyRemainingMs = json.contains("ready_ms")
		? static_cast<std::uint32_t>(ReadInt(json, "ready_ms", 0, static_cast<int>(ReadyTimeoutMs))) : 0;
	if (json.contains("input_delay")) {
		const auto delay = json.at("input_delay");
		if (!delay.is_array() || delay.size() != 2 || !delay.at(0).is_number_integer() || !delay.at(1).is_number_integer()) throw std::invalid_argument("room input delay");
		const auto first = delay.at(0).get<long long>();
		if (first < 0 || first > InputDelayWireCeiling) throw std::out_of_range("room input delay");
		value.inputDelay[0] = static_cast<std::uint8_t>(first);
		const auto second = delay.at(1).get<long long>(); if (second < 0 || second > InputDelayWireCeiling) throw std::out_of_range("room input delay");
		value.inputDelay[1] = static_cast<std::uint8_t>(second);
	}
	// Written only when a fighter readied with it, so a table without it reads as off.
	const auto lowerLag = json.find("lower_lag");
	if (lowerLag != json.end() && (!lowerLag->is_array() || lowerLag->size() != 2 || !lowerLag->at(0).is_boolean() ||
		!lowerLag->at(1).is_boolean())) throw std::invalid_argument("room lower lag");
	value.lowerLag[0] = lowerLag != json.end() && lowerLag->at(0).get<bool>();
	value.lowerLag[1] = lowerLag != json.end() && lowerLag->at(1).get<bool>();
	const auto score = json.at("score"); if (!score.is_array() || score.size() != 2) throw std::invalid_argument("room score");
	const auto readScore = [](const nlohmann::json& number) -> std::uint32_t {
		if (!number.is_number_unsigned()) throw std::invalid_argument("room score type");
		const auto scoreValue = number.get<std::uint64_t>();
		if (scoreValue > (std::numeric_limits<std::uint32_t>::max)()) throw std::out_of_range("room score bounds");
		return static_cast<std::uint32_t>(scoreValue);
	};
	value.score[0] = readScore(score.at(0)); value.score[1] = readScore(score.at(1));
	if (!json.at("result_pending").is_boolean()) throw std::invalid_argument("room result pending"); value.resultPending = json.at("result_pending").get<bool>();
	value.spectatorHold = json.contains("spectator_hold") ? json.at("spectator_hold").get<bool>() : false;
	if (value.spectatorHold && value.phase != TablePhase::Ready) throw std::invalid_argument("room spectator hold");
	value.holdRemainingMs = value.spectatorHold && json.contains("hold_ms")
		? static_cast<std::uint32_t>(ReadInt(json, "hold_ms", 0, static_cast<int>(SpectatorStartHoldMs))) : 0;
	value.lastSet = SetRecord();
	if (json.contains("last_set")) {
		const auto& set = json.at("last_set");
		if (!set.is_object()) throw std::invalid_argument("room last set");
		value.lastSet.generation = ReadU64(set, "generation");
		value.lastSet.p1 = ReadU64(set, "p1"); value.lastSet.p2 = ReadU64(set, "p2");
		const auto setScore = set.at("score"); if (!setScore.is_array() || setScore.size() != 2) throw std::invalid_argument("room last set score");
		value.lastSet.score[0] = readScore(setScore.at(0)); value.lastSet.score[1] = readScore(setScore.at(1));
		value.lastSet.winnerSeat = static_cast<std::uint8_t>(ReadInt(set, "winner_seat", 0, 1));
	}
	value.streakHolder = json.contains("streak_holder") ? ReadU64(json, "streak_holder") : 0;
	const auto streak = json.contains("streak") ? ReadU64(json, "streak") : 0;
	if (streak > (std::numeric_limits<std::uint32_t>::max)()) throw std::out_of_range("room streak");
	value.streak = static_cast<std::uint32_t>(streak);
	if (!value.streakHolder) value.streak = 0;
	value.keeper = json.contains("keeper") ? ReadU64(json, "keeper") : 0;
	value.keptFighter = value.keeper && json.contains("kept_fighter") ? ReadInt(json, "kept_fighter", -1, ember::Catalog().fighterCount - 1) : -1;
	value.keptEdition = value.keeper && json.contains("kept_edition") ? ReadInt(json, "kept_edition", -1, 255) : -1;
	value.permitGeneration = json.contains("permit_generation") ? ReadU64(json, "permit_generation") : 0;
	value.permits = {};
	if (json.contains("permits")) {
		const auto& permits = json.at("permits");
		if (!permits.is_array() || permits.size() != 2) throw std::invalid_argument("room permits");
		for (std::size_t seat = 0; seat < 2; ++seat) {
			const auto& permit = permits.at(seat);
			if (!permit.is_string()) throw std::invalid_argument("room permit");
			value.permits[seat] = permit.get<std::string>();
			if (!value.permits[seat].empty() && !ValidPermitId(value.permits[seat])) throw std::invalid_argument("room permit");
		}
	}
	value.permitWindows = {};
	if (json.contains("permit_windows")) {
		const auto& windows = json.at("permit_windows");
		if (!windows.is_array() || windows.size() != 2) throw std::invalid_argument("room permit windows");
		for (std::size_t seat = 0; seat < 2; ++seat) {
			if (!windows.at(seat).is_number_unsigned()) throw std::invalid_argument("room permit window");
			value.permitWindows[seat] = windows.at(seat).get<std::uint64_t>();
			if (value.permitWindows[seat] > MaximumPermitWindowMs || (value.permitWindows[seat] && value.permits[seat].empty()))
				throw std::invalid_argument("room permit window");
		}
	}
	if (value.permitGeneration && value.phase != TablePhase::Ready) throw std::invalid_argument("room permit hold");
}
namespace {
// A room's or a SetMaxPing's limit: absent is off, and a value no host can
// choose (MaxPingChoices) does not read.
std::uint16_t ReadMaxPing(const nlohmann::json& json) {
	const auto ms = json.contains("max_ping_ms") ? ReadInt(json, "max_ping_ms", 0, MaximumPingFigureMs) : 0;
	if (!MaxPingValid(ms)) throw std::invalid_argument("room max ping");
	return static_cast<std::uint16_t>(ms);
}
// A seat request's figures: [{"member", "ms"}...], each member once, each
// figure a measured one.
nlohmann::json PingFiguresJson(const std::vector<PingFigure>& figures) {
	auto json = nlohmann::json::array();
	for (const auto& figure : figures) json.push_back({{"member", figure.member}, {"ms", figure.ms}});
	return json;
}
std::vector<PingFigure> ReadPingFigures(const nlohmann::json& json) {
	std::vector<PingFigure> figures;
	if (!json.contains("pings")) return figures;
	const auto& list = json.at("pings");
	if (!list.is_array() || list.size() > MaximumMembers - 1) throw std::invalid_argument("room ping figures");
	for (const auto& item : list) {
		PingFigure figure;
		figure.member = ReadU64(item, "member");
		figure.ms = static_cast<std::uint16_t>(ReadInt(item, "ms", 1, MaximumPingFigureMs));
		if (!figure.member || std::any_of(figures.begin(), figures.end(), [&](const PingFigure& seen) { return seen.member == figure.member; }))
			throw std::invalid_argument("room ping figure");
		figures.push_back(figure);
	}
	return figures;
}
}
// A message's quick line: None when the key is absent or names no line this build
// knows, so a snapshot's message from a later build reads as its text.
static QuickLine ReadQuickLine(const nlohmann::json& json) {
	const auto found = json.find("quick");
	return found != json.end() && found->is_number_integer() ? quickchat::FromWire(found->get<long long>()) : QuickLine::None;
}
// An action's quick line: one the key names that this build does not know is
// refused, as any other field out of range is.
static QuickLine RequireQuickLine(const nlohmann::json& json) {
	const QuickLine line = ReadQuickLine(json);
	if (json.contains("quick") && line == QuickLine::None) throw std::invalid_argument("room chat quick line");
	return line;
}
void to_json(nlohmann::json& json, const ChatMessage& value) { json = nlohmann::json{{"sequence", value.sequence}, {"sender", value.sender}, {"text", value.text}}; if (value.quick != QuickLine::None) json["quick"] = static_cast<int>(value.quick); }
void from_json(const nlohmann::json& json, ChatMessage& value) { value.sequence = ReadU64(json, "sequence"); value.sender = ReadU64(json, "sender"); if (!value.sender) throw std::invalid_argument("room chat sender"); value.text = ReadText(json, "text", MaximumChatBytes, false); value.quick = ReadQuickLine(json); }
void to_json(nlohmann::json& json, const Snapshot& value) { json = nlohmann::json{{"protocol_version", value.protocolVersion}, {"room_epoch", value.roomEpoch}, {"revision", value.revision}, {"name", value.name}, {"capacity", value.capacity}, {"locked", value.locked}, {"closed", value.closed}, {"host", value.host}, {"local_member", value.localMember}, {"members", value.members}, {"tables", value.tables}, {"terminal_pending", value.terminalPending}, {"local_terminal_pending", value.localTerminalPending}, {"local_terminal_generations", value.localTerminalGenerations}, {"chat", value.chat}, {"tournament", value.tournament}};
	if (value.localMatchGenerationsSent) json["local_match_generations"] = value.localMatchGenerations;
	if (value.serverOwned) json["server_owned"] = true;
	if (value.practice) json["practice"] = true;
	if (value.type != RoomType::Classic) {
		json["arcade"] = static_cast<int>(value.type);
		json["cabinets"] = value.cabinets; json["streaks"] = value.streaks;
		if (value.topSlot >= 0) json["top_slot"] = value.topSlot;
		// Written only while someone waits in line, so a room with free tables reads as before.
		if (!value.line.empty()) json["line"] = value.line;
	}
	if (value.delayPolicy == DelayPolicy::Own) json["delay"] = "own";
	// Written only when on, so any other room's state is what it was.
	if (value.wiredOnly) json["wired_only"] = true;
	if (value.maxPingMs) json["max_ping_ms"] = value.maxPingMs;
	if (value.friendsHidden) json["friends_hidden"] = true;
	// Likewise written only when on; absent reads as off.
	if (value.tinyFighters) json["tiny_fighters"] = true;
	// Written only when off: the rule is on by default, so a state without the key reads as on.
	if (!value.skipScenes) json["skip_scenes"] = false;
	// Written only when something is banned, so any other room's state is what it was.
	if (!value.bannedStages.empty()) json["banned_stages"] = value.bannedStages;
	// Only a count other than the type's default is written: a room at it
	// reads as it did before there was a choice.
	if (value.tableCount != DefaultTableCount(value.type)) json["table_count"] = value.tableCount;
	// Only a room of pairs writes its Teams, so every other room keeps its form.
	if (value.teams != Teams::Singles) json["teams"] = static_cast<int>(value.teams);
}
void from_json(const nlohmann::json& json, Snapshot& value) {
	value.protocolVersion = static_cast<std::uint32_t>(ReadInt(json, "protocol_version", 0, 100));
	if (value.protocolVersion != ProtocolVersion) throw std::invalid_argument("room protocol version");
	value.roomEpoch = ReadU64(json, "room_epoch"); if (!value.roomEpoch) throw std::invalid_argument("room epoch"); value.revision = ReadU64(json, "revision");
	value.name = ReadText(json, "name", MaximumRoomNameBytes, false); const auto capacity = ReadInt(json, "capacity", 2, static_cast<int>(MaximumMembers)); value.capacity = static_cast<std::uint8_t>(capacity);
	if (!json.at("locked").is_boolean() || !json.at("closed").is_boolean()) throw std::invalid_argument("room state field"); value.locked = json.at("locked").get<bool>(); value.closed = json.at("closed").get<bool>();
	value.host = ReadU64(json, "host"); value.localMember = ReadU64(json, "local_member");
		if (json.contains("server_owned") && !json.at("server_owned").is_boolean()) throw std::invalid_argument("room server owned field");
		value.serverOwned = json.value("server_owned", false);
	if (json.contains("practice") && !json.at("practice").is_boolean()) throw std::invalid_argument("room practice field");
	value.practice = json.value("practice", false);
	// Absent, as from a room state saved before the rule, reads as off.
	if (json.contains("wired_only") && !json.at("wired_only").is_boolean()) throw std::invalid_argument("room wired only field");
	value.wiredOnly = json.value("wired_only", false);
	value.maxPingMs = ReadMaxPing(json);
	if (json.contains("friends_hidden") && !json.at("friends_hidden").is_boolean()) throw std::invalid_argument("room friends hidden field");
	value.friendsHidden = json.value("friends_hidden", false);
	if (json.contains("tiny_fighters") && !json.at("tiny_fighters").is_boolean()) throw std::invalid_argument("room tiny fighters field");
	value.tinyFighters = json.value("tiny_fighters", false);
	if (json.contains("skip_scenes") && !json.at("skip_scenes").is_boolean()) throw std::invalid_argument("room skip scenes field");
	value.skipScenes = json.value("skip_scenes", true);
	// Read as a list from the wire is (BannedStagesFrom): a malformed one bans nothing.
	value.bannedStages = json.contains("banned_stages") ? BannedStagesFrom(json.at("banned_stages")) : std::vector<std::int64_t>();
	value.type = json.contains("arcade") ? static_cast<RoomType>(ReadInt(json, "arcade", static_cast<int>(RoomType::Arcade), static_cast<int>(RoomType::King))) : RoomType::Classic;
	// Absent reads as the room type's default.
	value.tableCount = static_cast<std::uint8_t>(json.contains("table_count") ? ReadInt(json, "table_count", 1, static_cast<int>(TableCount)) : DefaultTableCount(value.type));
	value.cabinets = {}; value.streaks = {}; value.line.clear(); value.topSlot = -1;
	if (value.type != RoomType::Classic) {
		const auto& cabinets = json.at("cabinets"); const auto& streaks = json.at("streaks");
		if (!cabinets.is_array() || cabinets.size() != CabinetCount || !streaks.is_array() || streaks.size() != CabinetCount) throw std::invalid_argument("room cabinets");
		for (std::size_t i = 0; i < CabinetCount; ++i) {
			value.cabinets[i] = cabinets.at(i).get<MemberId>();
			value.streaks[i] = static_cast<std::uint16_t>(streaks.at(i).get<unsigned>() > 0xFFFF ? 0xFFFF : streaks.at(i).get<unsigned>());
		}
		value.topSlot = static_cast<std::int8_t>(json.contains("top_slot") ? ReadInt(json, "top_slot", 0, static_cast<int>(CabinetCount - 1)) : -1);
		if (json.contains("line")) {
			const auto& line = json.at("line");
			if (!line.is_array() || line.size() > CabinetCount) throw std::invalid_argument("room line");
			// Each in line once, and at a cabinet.
			for (const auto& entry : line) {
				const auto member = entry.get<MemberId>();
				if (CabinetOf(value, member) < 0 || ArcadeLinePlace(value, member)) throw std::invalid_argument("room line member");
				value.line.push_back(member);
			}
		}
	}
	// Absent reads as Shared: only an Own room says so.
	value.delayPolicy = DelayPolicy::Shared;
	if (json.contains("delay")) {
		const auto& policy = json.at("delay");
		const auto text = policy.is_string() ? policy.get<std::string>() : std::string();
		if (text != "own" && text != "shared") throw std::invalid_argument("room delay policy");
		if (text == "own") value.delayPolicy = DelayPolicy::Own;
	}
	value.terminalPending.fill(false);
	if (json.contains("terminal_pending")) {
		const auto& pending = json.at("terminal_pending");
		if (!pending.is_array() || pending.size() != TableCount) throw std::invalid_argument("room terminal pending");
		for (std::size_t i = 0; i < TableCount; ++i) {
			if (!pending.at(i).is_boolean()) throw std::invalid_argument("room terminal pending");
			value.terminalPending[i] = pending.at(i).get<bool>();
		}
	}
	if (json.contains("local_terminal_pending") && !json.at("local_terminal_pending").is_boolean()) throw std::invalid_argument("room local terminal pending");
	value.localTerminalPending = json.value("local_terminal_pending", false);
	value.localTerminalGenerations.fill(0);
	if (json.contains("local_terminal_generations")) {
		const auto& generations = json.at("local_terminal_generations");
		if (!generations.is_array() || generations.size() != TableCount) throw std::invalid_argument("room local terminal generations");
		for (std::size_t i = 0; i < TableCount; ++i) {
			if (!generations.at(i).is_number_unsigned()) throw std::invalid_argument("room local terminal generation");
			value.localTerminalGenerations[i] = generations.at(i).get<std::uint64_t>();
		}
	}
	// Absent from an older host: marked unsent, so the reader knows nothing was said.
	value.localMatchGenerationsSent = false;
	value.localMatchGenerations.fill(0);
	if (json.contains("local_match_generations")) {
		const auto& generations = json.at("local_match_generations");
		if (!generations.is_array() || generations.size() != TableCount) throw std::invalid_argument("room local match generations");
		for (std::size_t i = 0; i < TableCount; ++i) {
			if (!generations.at(i).is_number_unsigned()) throw std::invalid_argument("room local match generation");
			value.localMatchGenerations[i] = generations.at(i).get<std::uint64_t>();
		}
		value.localMatchGenerationsSent = true;
	}
	ReadMemberList(json, "members", value.members, MaximumMembers); std::set<MemberId> memberIds; for (const auto& member : value.members) if (!memberIds.insert(member.id).second) throw std::invalid_argument("room duplicate member");
	const auto& tables = json.at("tables"); if (!tables.is_array() || tables.size() != TableCount) throw std::invalid_argument("room table count"); tables.get_to(value.tables);
	for (std::size_t i = 0; i < TableCount; ++i) {
		const auto& table = value.tables[i];
		if (table.id != i) throw std::invalid_argument("room table id");
		const auto validMember = [&](MemberId id) { return id == 0 || memberIds.count(id) != 0; };
		for (const auto fighter : SeatedMembers(table)) if (!validMember(fighter)) throw std::invalid_argument("room fighter member");
		const auto validateList = [&](const std::vector<MemberId>& ids) {
			std::set<MemberId> seen;
			for (const auto id : ids) {
				if (!id || !memberIds.count(id) || !seen.insert(id).second) throw std::invalid_argument("room table member");
				if (SeatedAt(table, id)) throw std::invalid_argument("room fighter spectator");
			}
		};
		validateList(table.queue); validateList(table.spectators); validateList(table.watchingNext);
		std::set<MemberId> spectators(table.spectators.begin(), table.spectators.end());
		for (const auto id : table.watchingNext) if (spectators.count(id)) throw std::invalid_argument("room duplicate watcher");
		validateList(table.endingWatchers);
		for (const auto id : table.endingWatchers) if (!spectators.count(id)) throw std::invalid_argument("room ending watcher");
		// A finished set and a streak describe the past: a member who has since
		// left is dropped from them rather than refusing the room state.
		auto& history = value.tables[i];
		if (!memberIds.count(history.lastSet.p1)) history.lastSet.p1 = 0;
		if (!memberIds.count(history.lastSet.p2)) history.lastSet.p2 = 0;
		if (!memberIds.count(history.streakHolder)) { history.streakHolder = 0; history.streak = 0; }
		if (!memberIds.count(history.keeper)) { history.keeper = 0; history.keptFighter = history.keptEdition = -1; }
	}
	ReadMemberList(json, "chat", value.chat, MaximumChatMessages);
	value.tournament = json.contains("tournament") ? json.at("tournament").get<TournamentBinding>() : TournamentBinding();
	if (!PracticeKindValid(value)) throw std::invalid_argument("room practice kind");
	if (!ArcadeKindValid(value)) throw std::invalid_argument("room arcade kind");
	// Every table plays the room's Teams, and a room of pairs has at most its limit of tables.
	value.teams = ReadTeams(json);
	for (const auto& table : value.tables) if (table.teams != value.teams) throw std::invalid_argument("room teams");
	if (value.tableCount > TableLimit(value)) throw std::invalid_argument("room table count");
	if (!PairPlayKindValid(value)) throw std::invalid_argument("room pair play");
	for (const auto id : value.cabinets) if (id && !memberIds.count(id)) throw std::invalid_argument("room cabinet member");
	if (value.host && !memberIds.count(value.host)) throw std::invalid_argument("room host member"); if (value.localMember && !memberIds.count(value.localMember)) throw std::invalid_argument("room local member");
	// Older owners kept a departed member's chat. Drop those lines rather than
	// reject the whole room state; the sender cannot be named anyway.
	value.chat.erase(std::remove_if(value.chat.begin(), value.chat.end(),
		[&](const ChatMessage& chat) { return !memberIds.count(chat.sender); }), value.chat.end());
}
void to_json(nlohmann::json& json, const Action& value) { json = nlohmann::json{{"kind", static_cast<int>(value.kind)}, {"protocol_version", value.protocolVersion}, {"room_epoch", value.roomEpoch}, {"revision", value.revision}, {"table_revision", value.tableRevision}, {"action_id", value.actionId}, {"table", value.table}, {"seat", value.seat}, {"target", value.target}, {"rules", value.rules}, {"capacity", value.capacity}, {"locked", value.kind == ActionKind::SetTraining ? value.inTraining : value.kind == ActionKind::Typing ? value.typing : value.locked}, {"result", static_cast<int>(value.result)}, {"match_generation", value.matchGeneration}, {"input_delay", value.inputDelay}, {"text", value.text}, {"keep_watching", value.keepWatching}}; if (value.startWindowMs) json["start_window_ms"] = value.startWindowMs; if (value.lowerLag) json["lower_lag"] = true; if (value.quick != QuickLine::None) json["quick"] = static_cast<int>(value.quick); if (value.game) json["game"] = value.game; if (value.continued) json["continued"] = true; if (value.roomType != RoomType::Classic) json["room_type"] = static_cast<int>(value.roomType); if (value.tableCount) json["table_count"] = value.tableCount; if (value.wiredOnly) json["wired_only"] = true; if (value.friendsHidden) json["friends_hidden"] = true; if (value.postMatch != PostMatchWord::None) json["post_match"] = static_cast<int>(value.postMatch);
	if (value.tinyFighters) json["tiny_fighters"] = true; if (!value.skipScenes) json["skip_scenes"] = false; if (!value.bannedStages.empty()) json["banned_stages"] = value.bannedStages;
	if (value.maxPingMs) json["max_ping_ms"] = value.maxPingMs;
	if (value.teams != Teams::Singles) json["teams"] = static_cast<int>(value.teams);
	if (!value.pings.empty()) json["pings"] = PingFiguresJson(value.pings);
}
  void from_json(const nlohmann::json& json, Action& value) { value.kind = static_cast<ActionKind>(ReadInt(json, "kind", 0, static_cast<int>(LastActionKind))); value.protocolVersion = static_cast<std::uint32_t>(ReadInt(json, "protocol_version", 0, 100)); value.roomEpoch = ReadU64(json, "room_epoch"); value.revision = ReadU64(json, "revision"); value.tableRevision = ReadU64(json, "table_revision"); value.actionId = ReadU64(json, "action_id"); value.table = static_cast<std::uint8_t>(ReadInt(json, "table", 0, static_cast<int>(TableCount - 1))); value.seat = static_cast<std::int8_t>(ReadInt(json, "seat", -1, static_cast<int>(MaxFighterSeats) - 1)); value.target = ReadU64(json, "target"); json.at("rules").get_to(value.rules); value.capacity = static_cast<std::uint8_t>(ReadInt(json, "capacity", 0, static_cast<int>(MaximumMembers))); if (!json.at("locked").is_boolean()) throw std::invalid_argument("room lock field"); (value.kind == ActionKind::SetTraining ? value.inTraining : value.kind == ActionKind::Typing ? value.typing : value.locked) = json.at("locked").get<bool>(); value.result = static_cast<MatchResult>(ReadInt(json, "result", 0, static_cast<int>(MatchResult::Abort))); value.matchGeneration = ReadU64(json, "match_generation"); value.inputDelay = static_cast<std::uint8_t>(json.contains("input_delay") ? ReadInt(json, "input_delay", 0, InputDelayWireCeiling) : 2); value.text = ReadText(json, "text", MaximumChatBytes); value.quick = RequireQuickLine(json); if (json.contains("keep_watching") && !json.at("keep_watching").is_boolean()) throw std::invalid_argument("room keep watching field"); value.keepWatching = json.contains("keep_watching") ? json.at("keep_watching").get<bool>() : false; value.startWindowMs = json.contains("start_window_ms") ? ReadU64(json, "start_window_ms") : 0; if (json.contains("lower_lag") && !json.at("lower_lag").is_boolean()) throw std::invalid_argument("room lower lag field"); value.lowerLag = json.contains("lower_lag") && json.at("lower_lag").get<bool>(); value.game = json.contains("game") ? static_cast<std::uint32_t>(ReadInt(json, "game", 0, static_cast<int>(MaximumGameInBattle))) : 0; if (json.contains("continued") && !json.at("continued").is_boolean()) throw std::invalid_argument("room continued field"); value.continued = json.contains("continued") && json.at("continued").get<bool>(); value.roomType = json.contains("room_type") ? static_cast<RoomType>(ReadInt(json, "room_type", static_cast<int>(RoomType::Arcade), static_cast<int>(RoomType::King))) : RoomType::Classic; value.tableCount = static_cast<std::uint8_t>(json.contains("table_count") ? ReadInt(json, "table_count", 1, static_cast<int>(TableCount)) : 0); if (json.contains("wired_only") && !json.at("wired_only").is_boolean()) throw std::invalid_argument("room wired only field"); value.wiredOnly = json.contains("wired_only") && json.at("wired_only").get<bool>(); if (json.contains("friends_hidden") && !json.at("friends_hidden").is_boolean()) throw std::invalid_argument("room friends hidden field"); value.friendsHidden = json.contains("friends_hidden") && json.at("friends_hidden").get<bool>(); value.postMatch = json.contains("post_match") ? static_cast<PostMatchWord>(ReadInt(json, "post_match", 0, static_cast<int>(LastPostMatchWord))) : PostMatchWord::None;
	if (json.contains("tiny_fighters") && !json.at("tiny_fighters").is_boolean()) throw std::invalid_argument("room tiny fighters field"); value.tinyFighters = json.contains("tiny_fighters") && json.at("tiny_fighters").get<bool>(); if (json.contains("skip_scenes") && !json.at("skip_scenes").is_boolean()) throw std::invalid_argument("room skip scenes field"); value.skipScenes = !json.contains("skip_scenes") || json.at("skip_scenes").get<bool>(); value.bannedStages = json.contains("banned_stages") ? BannedStagesFrom(json.at("banned_stages")) : std::vector<std::int64_t>();
	value.maxPingMs = ReadMaxPing(json);
	value.teams = ReadTeams(json);
	value.pings = ReadPingFigures(json);
}
  void to_json(nlohmann::json& json, const Event& value) { json = nlohmann::json{{"kind", static_cast<int>(value.kind)}, {"table", value.table}, {"match_generation", value.matchGeneration}, {"member", value.member}, {"result", static_cast<int>(value.result)}, {"terminal_replay", value.terminalReplay}}; }
  void from_json(const nlohmann::json& json, Event& value) { value.kind = static_cast<Event::Kind>(ReadInt(json, "kind", 0, static_cast<int>(Event::Kind::WatcherLacksStage))); value.table = static_cast<std::uint8_t>(ReadInt(json, "table", 0, static_cast<int>(TableCount - 1))); value.matchGeneration = ReadU64(json, "match_generation"); value.member = ReadU64(json, "member"); value.result = static_cast<MatchResult>(ReadInt(json, "result", 0, static_cast<int>(MatchResult::Abort))); value.terminalReplay = json.contains("terminal_replay") ? json.at("terminal_replay").get<bool>() : false; }
  void to_json(nlohmann::json& json, const Result& value) { json = nlohmann::json{{"accepted", value.accepted}, {"reason", static_cast<int>(value.reason)}, {"terminal_replay", value.terminalReplay}, {"snapshot", value.snapshot}, {"events", value.events}}; }
void from_json(const nlohmann::json& json, Result& value) {
	if (!json.at("accepted").is_boolean()) throw std::invalid_argument("room result accepted");
	value.accepted = json.at("accepted").get<bool>();
	value.reason = static_cast<RejectReason>(ReadInt(json, "reason", 0, static_cast<int>(LastRejectReason)));
	value.terminalReplay = json.contains("terminal_replay") ? json.at("terminal_replay").get<bool>() : false;
	json.at("snapshot").get_to(value.snapshot);
	const auto& events = json.at("events"); if (!events.is_array() || events.size() > 64) throw std::out_of_range("room result events");
	events.get_to(value.events);
}

} }
