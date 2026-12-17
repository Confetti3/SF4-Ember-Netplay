// A busy room's commits reaching a member whose checkpoint has not applied yet
// (issue 231): the burst no longer fails the room, the member ends where
// applying every commit would have left it, with its events and chat, each
// checkpoint shows that commit's room in commit order, the journal of a busy
// 16-member room still vouches for the effects a member waits on, an effect
// it no longer holds fails the room by name, a live copy that comes after its
// envelope left the journal is delivered once when it is owed and dropped
// when the game has it, a checkpoint applied past skipped commits loses only
// what its journal dropped, another peer's tokens decide nothing, a stream that
// never applies still fails as it did, the verification frames of a fight
// never wait for a checkpoint, and a member in a fight imports a burst of
// commits one a tick unless one carries it more than room state.
#include "parked_effect_room.hxx"

#include <set>
#include <vector>

using session::EffectEnvelope;

namespace {

// What one commit holds. This member gets the reply to its action when
// `reply`, its room snapshot (with the chat only when `chat`), a table event
// when `event`, its table's data_update, and a private match grant when
// `grant`, sent live in that order unless their type is `withheld` (a control
// gap). `others` more members get theirs, and `replies` actions' replies go to
// them: room_results that carry the whole room. Those are in the journal only.
// `pad` sizes a snapshot and a reply as a busy room's.
struct CommitSpec {
	bool reply = false, chat = false, event = false, grant = false;
	std::size_t others = 0, replies = 0, pad = 0;
	std::set<std::string> withheld;
};

// The leader's side of a run of commits, and the checkpoint the helper
// exports for one of them: the journal of every earlier commit, compacted as
// the leader keeps it, and that commit's own effects.
struct CommitStream {
	ParkedEffectRoom& member;
	std::map<std::uint64_t, std::vector<EffectEnvelope>> commits;
	std::vector<json> sent;
	std::uint64_t sequence = 0;

	EffectEnvelope Add(std::uint64_t revision, json payload, room::MemberId recipient = 0) {
		auto effect = member.Committed(revision, ++sequence, std::move(payload), recipient);
		commits[revision].push_back(effect);
		return effect;
	}
	static json Snapshot(std::uint64_t revision, bool chat, std::size_t pad) {
		json body{{"marker", revision}, {"members", std::string(pad, 'm')}};
		if (chat) body["chat"] = json::array({revision});
		else body["chat_unchanged"] = true;
		return json{{"type", "room_snapshot"}, {"snapshot", body}};
	}
	// A private grant for this member, a game_prepare. Its payload goes live
	// only: a private effect's journal entry never carries it (to_json).
	EffectEnvelope Grant(std::uint64_t revision) {
		auto effect = Add(revision, json{{"type", "game_prepare"}, {"marker", revision}});
		effect.privatePayload = commits[revision].back().privatePayload = true;
		return effect;
	}
	void Commit(std::uint64_t revision, const CommitSpec& spec = {}) {
		for (std::size_t reply = 0; reply < spec.replies; ++reply)
			Add(revision, json{{"type", "room_result"}, {"snapshot", std::string(spec.pad, 'r')}}, 101 + (revision + reply) % spec.others);
		std::vector<EffectEnvelope> mine;
		if (spec.reply) mine.push_back(Add(revision, json{{"type", "room_result"}, {"marker", revision}}));
		mine.push_back(Add(revision, Snapshot(revision, spec.chat, spec.pad)));
		if (spec.event) mine.push_back(Add(revision, json{{"type", "room_event"}, {"marker", revision}}));
		mine.push_back(Add(revision, json{{"type", "data_update"}, {"marker", revision}}));
		if (spec.grant) mine.push_back(Grant(revision));
		for (std::size_t other = 0; other < spec.others; ++other) {
			Add(revision, Snapshot(revision, spec.chat, spec.pad), 101 + other);
			Add(revision, json{{"type", "data_update"}, {"marker", revision}}, 101 + other);
		}
		for (const auto& effect : mine) {
			sent.push_back(effect.publicPayload);
			if (!spec.withheld.count(effect.type)) member.SendLive(session::CommittedEffectWire(effect, effect.publicPayload.dump()));
		}
	}
	EffectEnvelope Mine(std::uint64_t revision, const char* type) const {
		for (const auto& effect : commits.at(revision)) if (effect.type == type && effect.recipient == member.local.member) return effect;
		CHECK(false);
		return {};
	}
	// The journal of every commit before `revision`, compacted as the leader
	// keeps it.
	std::vector<EffectEnvelope> Journal(std::uint64_t revision) const {
		std::vector<EffectEnvelope> journal;
		for (const auto& commit : commits)
			if (commit.first < revision) journal.insert(journal.end(), commit.second.begin(), commit.second.end());
		session::CompactEffectJournal(journal);
		return journal;
	}
	// Whether checkpoint `revision`'s journal holds `effect` once it applies:
	// Journal(revision) and that commit's own, compacted (CheckpointDecodeWorker).
	bool Applies(std::uint64_t revision, const EffectEnvelope& effect) const {
		auto journal = Journal(revision);
		journal.insert(journal.end(), commits.at(revision).begin(), commits.at(revision).end());
		session::CompactEffectJournal(journal);
		return std::find(journal.begin(), journal.end(), effect) != journal.end();
	}
	// `shed`: effects whose replay copy the journal no longer carries, as the
	// leader's byte budget sheds copies before envelopes.
	void Checkpoint(std::uint64_t revision, const std::vector<EffectEnvelope>& shed = {}) {
		auto journal = Journal(revision);
		for (auto& effect : journal)
			if (std::find(shed.begin(), shed.end(), effect) != shed.end()) effect.publicPayload = nullptr;
		member.Transfer(revision, member.Proposal(revision, journal, commits.at(revision)));
	}
};

// What SessionClient keeps of the room state it is given: the newest snapshot
// (an older one is ignored), the chat of the last one that carried it, the
// last data_update, and every event in order.
struct ClientRoom {
	std::uint64_t snapshot = 0, data = 0;
	json chat;
	std::vector<std::uint64_t> events;
	void Apply(const json& message) {
		const auto type = message.at("type").get<std::string>();
		if (type == "room_snapshot") {
			const auto& body = message.at("snapshot");
			if (body.at("marker").get<std::uint64_t>() < snapshot) return;
			snapshot = body.at("marker").get<std::uint64_t>();
			if (!body.value("chat_unchanged", false)) chat = body.at("chat");
		} else if (type == "data_update") data = message.at("marker").get<std::uint64_t>();
		else if (type == "room_event") events.push_back(message.at("marker").get<std::uint64_t>());
	}
};

// The room payloads delivered, without verification frames.
std::vector<json> RoomPayloads(const std::vector<session::Message>& received) {
	std::vector<json> payloads;
	for (const auto& message : received) {
		auto payload = json::parse(message.payload);
		CHECK(!payload.contains("_commit"));
		if (!session::IsVerificationType(payload.value("type", std::string()))) payloads.push_back(std::move(payload));
	}
	return payloads;
}
// A fighter's verification frame as the leader relays it: no commit token.
std::string Frame(int index) { return json{{"type", "battle_hash"}, {"frameIdx", index}}.dump(); }
// The frame numbers of the verification frames delivered, in order.
std::vector<int> FrameIndices(const std::vector<session::Message>& received) {
	std::vector<int> frames;
	for (const auto& message : received) {
		const auto payload = json::parse(message.payload);
		if (session::IsVerificationType(payload.value("type", std::string()))) frames.push_back(payload.at("frameIdx").get<int>());
	}
	return frames;
}
std::string Kinds(const std::vector<json>& payloads) {
	std::string kinds;
	for (const auto& payload : payloads) {
		const auto type = payload.at("type").get<std::string>();
		kinds += type == "room_snapshot" ? 's' : type == "room_event" ? 'e' : type == "data_update" ? 'd' :
			type == "room_result" ? 'r' : type == "game_prepare" ? 'g' : '?';
	}
	return kinds;
}

// Stages the checkpoint sent last.
void Stage(ParkedEffectRoom& member, std::uint64_t revision) {
	session::IrohRoom::CommittedCheckpoint staged;
	for (int tick = 0; tick < 5000 && !member.room->TakeCommittedCheckpoint(staged); ++tick) {
		member.room->Poll();
		member.pipe.Drain();
		Sleep(1);
	}
	CHECK(member.room->TakeCommittedCheckpoint(staged) && staged.identity.revision == revision);
}

// Stages the checkpoint sent last, then applies it as the runtime does.
void Apply(ParkedEffectRoom& member, SessionServer& replica, session::RoomRecoveryRuntime& recovery, std::uint64_t revision) {
	Stage(member, revision);
	CHECK(recovery.Tick(replica, *member.room));
	CHECK(recovery.AppliedRevision() == revision && recovery.Error().empty() && !member.room->CheckpointPending());
}

// Stages every checkpoint sent so far, `count` of them (two or more), and
// imports none.
void StageAll(ParkedEffectRoom& member, std::size_t count) {
	for (int tick = 0; tick < 5000 && member.room->CommittedCheckpointsBehindHead() + 1 < count; ++tick) {
		member.room->Poll();
		member.pipe.Drain();
		Sleep(1);
	}
	CHECK(member.room->CommittedCheckpointsBehindHead() + 1 == count);
}

// Polls the client until the room fails, for a test that expects it to.
void PollUntilFailed(ParkedEffectRoom& member, std::vector<session::Message>& received) {
	for (int tick = 0; tick < 100 && member.room->GetState() != session::IrohRoom::State::Failed; ++tick) {
		member.PollOnce(received);
		Sleep(1);
	}
}

// Lets the room take in every helper event sent so far while the game does
// not poll its client queue.
void TakeIn(ParkedEffectRoom& member) {
	for (int tick = 0; tick < 50; ++tick) {
		member.room->Poll();
		member.pipe.Drain();
		Sleep(1);
	}
}

// The leader's live copies and its checkpoints travel apart, so a live copy
// can come after its envelope has left the journal applied here. Commit 1
// holds this member's effects as `first` says, and checkpoint 1 applies;
// then 45 commits of six replies to other members each, more envelopes than
// the journal keeps, push commit 1 out of it before checkpoint 46 applies, with
// no checkpoint of commits 2 to 45 in between. Commit `eventAt`, when set, also
// holds a room_event for this member. The game takes what the room delivers as
// it comes when `polls`, and never otherwise.
struct EvictedCommitOne {
	ParkedEffectRoom member;
	CommitStream leader{member};
	std::unique_ptr<SessionServer> replica = member.fixture.Replica();
	session::RoomRecoveryRuntime recovery;
	std::vector<session::Message> received;
	bool gamePolls;

	explicit EvictedCommitOne(const CommitSpec& first, bool polls = true, std::uint64_t eventAt = 0) : gamePolls(polls) {
		leader.Commit(1, first);
		Take();
		leader.Checkpoint(1);
		Apply(member, *replica, recovery, 1);
		Take();
		for (std::uint64_t revision = 2; revision <= 46; ++revision) {
			CommitSpec busy; busy.others = 15; busy.replies = 6; busy.event = revision == eventAt;
			leader.Commit(revision, busy);
			if (revision % 4 == 0) Take();
		}
		Take();
		CHECK(member.room->GetState() == session::IrohRoom::State::Ready);
		leader.Checkpoint(46);
	}
	void Take() { if (gamePolls) member.Settle(received); else TakeIn(member); }
	// Commit 1's effect of `type` for this member: checkpoint 1's journal held
	// it, checkpoint 46's does not.
	EffectEnvelope Evicted(const char* type) const {
		const auto effect = leader.Mine(1, type);
		CHECK(leader.Applies(1, effect) && !leader.Applies(46, effect));
		return effect;
	}
	// The leader's live copy of commit 1's effect of `type`, sent now.
	void SendLate(const char* type) {
		const auto effect = Evicted(type);
		member.SendLive(session::CommittedEffectWire(effect, effect.publicPayload.dump()));
		Take();
	}
	// How many room messages of `type` the game was given for commit `revision`.
	std::size_t Delivered(const char* type, std::uint64_t revision) const {
		std::size_t count = 0;
		for (const auto& payload : RoomPayloads(received)) {
			if (payload.value("type", std::string()) != type) continue;
			const auto& body = payload.contains("snapshot") ? payload.at("snapshot") : payload;
			if (body.at("marker") == revision) ++count;
		}
		return count;
	}
};

} // namespace

// 40 commits, a verification frame every other one as in a fight, while this
// member's checkpoint has not applied: 81 room messages behind a parked head,
// where 64 used to fail the room. It keeps six of them, and once the newest
// checkpoint applies it shows the same room, chat and events as applying every
// commit in turn would. The 20 frames reach the game as they come.
static void TestBurstBehindParkedCheckpoint() {
	ParkedEffectRoom member;
	CommitStream leader{member};
	std::vector<session::Message> received;
	std::vector<int> frames;
	for (std::uint64_t revision = 1; revision <= 40; ++revision) {
		CommitSpec spec; spec.chat = revision == 15; spec.event = revision == 30;
		leader.Commit(revision, spec);
		if (revision % 2 == 0) {
			frames.push_back(static_cast<int>(revision));
			member.SendLive(Frame(frames.back()));
		}
		if (revision % 8 == 0) member.Settle(received, 4);
	}
	member.Settle(received);
	CHECK(FrameIndices(received) == frames && RoomPayloads(received).empty());
	CHECK(member.room->GetState() != session::IrohRoom::State::Failed);
	// The snapshot with the chat, the run up to the event, the event, and the
	// newest snapshot and data_update after it; the head is the oldest of them.
	const auto parked = member.room->RecoveryState();
	CHECK(parked.clientQueueMessages == 6);
	CHECK(parked.clientHeadCommitted && parked.clientHeadRevision == 15 && parked.clientHeadType == "room_snapshot");
	received.clear();

	const auto replica = member.fixture.Replica();
	session::RoomRecoveryRuntime recovery;
	leader.Checkpoint(40);
	Apply(member, *replica, recovery, 40);
	member.Settle(received);
	const auto delivered = RoomPayloads(received);
	// What the gate lets through: the snapshot with the chat, the event, and
	// the newest state; replaced state the journal no longer holds is dropped.
	CHECK(Kinds(delivered) == "sesd");
	ClientRoom client, reference;
	for (const auto& payload : delivered) client.Apply(payload);
	for (const auto& payload : leader.sent) reference.Apply(payload);
	CHECK(client.snapshot == 40 && client.data == 40 && client.chat == json::array({15}));
	CHECK(client.snapshot == reference.snapshot && client.data == reference.data && client.chat == reference.chat);
	CHECK(client.events == reference.events && client.events == std::vector<std::uint64_t>{30});
	CHECK(member.room->RecoveryState().clientQueueMessages == 0);
}

// The helper sends a member that is behind the newest commit it has, so a
// checkpoint can apply while later commits are still arriving. Commit 20 then
// shows commit 20's room, from its replay, although its live state was
// replaced in the queue by commit 45's, which waits for its own checkpoint.
static void TestEachCheckpointShowsItsRoom() {
	ParkedEffectRoom member;
	CommitStream leader{member};
	std::vector<session::Message> received;
	for (std::uint64_t revision = 1; revision <= 45; ++revision) {
		leader.Commit(revision);
		if (revision % 8 == 0) member.Settle(received, 4);
	}
	member.Settle(received);
	CHECK(received.empty() && member.room->RecoveryState().clientQueueMessages == 2);

	const auto replica = member.fixture.Replica();
	session::RoomRecoveryRuntime recovery;
	leader.Checkpoint(20);
	Apply(member, *replica, recovery, 20);
	member.Settle(received);
	auto delivered = RoomPayloads(received);
	CHECK(Kinds(delivered) == "sd");
	if (delivered.size() == 2) CHECK(delivered[0].at("snapshot").at("marker") == 20 && delivered[1].at("marker") == 20);
	const auto waiting = member.room->RecoveryState();
	CHECK(waiting.clientQueueMessages == 2 && waiting.clientHeadRevision == 45);

	received.clear();
	leader.Checkpoint(45);
	Apply(member, *replica, recovery, 45);
	member.Settle(received);
	delivered = RoomPayloads(received);
	CHECK(Kinds(delivered) == "sd");
	if (delivered.size() == 2) CHECK(delivered[0].at("snapshot").at("marker") == 45 && delivered[1].at("marker") == 45);
}

// Commit 21's snapshot replaced commit 20's in the queue before commit 20
// applied, while commit 20's data_update was still queued. The replay of the
// snapshot goes before that data_update, as the commit sent them.
static void TestReplayKeepsCommitOrder() {
	ParkedEffectRoom member;
	CommitStream leader{member};
	std::vector<session::Message> received;
	for (std::uint64_t revision = 1; revision <= 20; ++revision) leader.Commit(revision);
	CommitSpec snapshotOnly; snapshotOnly.withheld = {"data_update"};
	leader.Commit(21, snapshotOnly);
	member.Settle(received);
	CHECK(received.empty() && member.room->RecoveryState().clientQueueMessages == 2);
	const auto replica = member.fixture.Replica();
	session::RoomRecoveryRuntime recovery;
	leader.Checkpoint(20);
	Apply(member, *replica, recovery, 20);
	member.Settle(received);
	const auto delivered = RoomPayloads(received);
	CHECK(Kinds(delivered) == "sd");
	if (delivered.size() == 2) CHECK(delivered[0].at("snapshot").at("marker") == 20 && delivered[1].at("marker") == 20);
}

// A busy 16-member room: every commit gives each member a snapshot of about
// 4 KB and a data_update, and carries an action's reply of the whole room for
// another member, which used to push this member's parked event out of the
// journal's 256 KB after a couple of dozen commits. 45 commits behind, the
// event, the snapshot with the chat and the newest state all still arrive.
static void TestBusyJournalKeepsParkedEffects() {
	ParkedEffectRoom member;
	CommitStream leader{member};
	std::vector<session::Message> received;
	for (std::uint64_t revision = 1; revision <= 45; ++revision) {
		CommitSpec spec; spec.others = 15; spec.replies = 1; spec.pad = 4096;
		spec.chat = revision % 10 == 0; spec.event = revision == 5;
		leader.Commit(revision, spec);
		if (revision % 4 == 0) member.Settle(received, 4);
	}
	member.Settle(received);
	CHECK(received.empty() && member.room->GetState() != session::IrohRoom::State::Failed);

	const auto replica = member.fixture.Replica();
	session::RoomRecoveryRuntime recovery;
	leader.Checkpoint(45);
	Apply(member, *replica, recovery, 45);
	member.Settle(received);
	const auto delivered = RoomPayloads(received);
	CHECK(member.room->GetState() != session::IrohRoom::State::Failed);
	CHECK(Kinds(delivered) == "essd");
	ClientRoom client;
	for (const auto& payload : delivered) client.Apply(payload);
	CHECK(client.events == std::vector<std::uint64_t>{5} && client.chat == json::array({40}));
	CHECK(client.snapshot == 45 && client.data == 45);
}

// The same room with six replies a commit: more than the journal is sure to
// keep (GuaranteedEffectEnvelopes) are committed while this member waits, so
// its event is gone from the journal when its first checkpoint applies: this
// member never had the event's envelope. The room fails by name instead of
// carrying on without it.
static void TestEvictedEffectFailsTheRoom() {
	ParkedEffectRoom member;
	CommitStream leader{member};
	std::vector<session::Message> received;
	for (std::uint64_t revision = 1; revision <= 45; ++revision) {
		CommitSpec spec; spec.others = 15; spec.replies = 6; spec.pad = 1024; spec.event = revision == 5;
		leader.Commit(revision, spec);
		if (revision % 4 == 0) member.Settle(received, 4);
	}
	member.Settle(received);
	CHECK(received.empty() && member.room->GetState() != session::IrohRoom::State::Failed);
	CHECK(40u * 6u > session::GuaranteedEffectEnvelopes && 45u < session::MaximumParkedCommits);

	const auto replica = member.fixture.Replica();
	session::RoomRecoveryRuntime recovery;
	leader.Checkpoint(45);
	Apply(member, *replica, recovery, 45);
	PollUntilFailed(member, received);
	CHECK(member.room->GetState() == session::IrohRoom::State::Failed && member.room->Error() == "room_effect_evicted");
	CHECK(RoomPayloads(received).empty());
}

// The reply to this member's action missed the control stream, and its replay
// gave it to the game. Its live copy comes once the journal has let the reply
// go: a late copy of what the game has, which is dropped. The room stays
// Ready, and the game has the reply once.
static void TestLateReplyAfterReplayIsDropped() {
	CommitSpec first; first.reply = true; first.withheld = {"room_result"};
	EvictedCommitOne room(first);
	CHECK(Kinds(RoomPayloads(room.received)) == "rsd");
	Apply(room.member, *room.replica, room.recovery, 46);
	room.Take();
	room.SendLate("room_result");
	CHECK(room.member.room->GetState() == session::IrohRoom::State::Ready);
	CHECK(Kinds(RoomPayloads(room.received)) == "rsdsd" && room.Delivered("room_result", 1) == 1);
}

// The same for the snapshot with the chat: no later snapshot carries the chat,
// so nothing in the journal replaces it, and the journal lets it go as its
// oldest entry. Its live copy, late, is dropped; the game has it once.
static void TestLateChatSnapshotAfterReplayIsDropped() {
	CommitSpec first; first.chat = true; first.withheld = {"room_snapshot"};
	EvictedCommitOne room(first);
	CHECK(Kinds(RoomPayloads(room.received)) == "sd");
	Apply(room.member, *room.replica, room.recovery, 46);
	room.Take();
	room.SendLate("room_snapshot");
	CHECK(room.member.room->GetState() == session::IrohRoom::State::Ready);
	CHECK(Kinds(RoomPayloads(room.received)) == "sdsd" && room.Delivered("room_snapshot", 1) == 1);
	ClientRoom client;
	for (const auto& payload : RoomPayloads(room.received)) client.Apply(payload);
	CHECK(client.chat == json::array({1}) && client.snapshot == 46);
}

// A private grant has no replay: the journal keeps only its envelope. Its live
// copy comes after the journal let it go undelivered, so the grant is owed and
// the copy delivers it. Another copy of it after that is a late one, dropped.
static void TestLateGrantIsDeliveredOnce() {
	CommitSpec first; first.grant = true; first.withheld = {"game_prepare"};
	EvictedCommitOne room(first);
	CHECK(Kinds(RoomPayloads(room.received)) == "sd");
	Apply(room.member, *room.replica, room.recovery, 46);
	room.Take();
	room.SendLate("game_prepare");
	CHECK(room.member.room->GetState() == session::IrohRoom::State::Ready);
	CHECK(Kinds(RoomPayloads(room.received)) == "sdsdg");
	room.SendLate("game_prepare");
	CHECK(room.member.room->GetState() == session::IrohRoom::State::Ready);
	CHECK(room.Delivered("game_prepare", 1) == 1 && room.member.room->RecoveryState().clientQueueMessages == 0);
}

// Real loss still fails the room by name. The reply missed the control stream
// and its replay waits, as the game does not poll; the journal lets the reply
// go, and with it the only copy this member could have had.
static void TestLostReplyFailsTheRoom() {
	CommitSpec first; first.reply = true; first.withheld = {"room_result"};
	EvictedCommitOne room(first, false);
	Stage(room.member, 46);
	room.recovery.Tick(*room.replica, *room.member.room);
	CHECK(room.member.room->GetState() == session::IrohRoom::State::Failed);
	CHECK(room.member.room->Error() == "room_effect_evicted" && room.received.empty());
}

// The reply's live copy is queued, so it waits for that copy rather than for a
// replay; the game does not poll, and the journal lets the reply go while the
// copy is still queued. The copy is owed, so nothing is lost: once the game
// polls it has the reply once, and a later copy is a late one.
static void TestQueuedCopyOutlivesItsEnvelope() {
	CommitSpec first; first.reply = true;
	EvictedCommitOne room(first, false);
	room.Evicted("room_result");
	Apply(room.member, *room.replica, room.recovery, 46);
	CHECK(room.member.room->GetState() == session::IrohRoom::State::Ready && room.received.empty());
	room.gamePolls = true;
	room.Take();
	CHECK(Kinds(RoomPayloads(room.received)) == "rsd");
	room.SendLate("room_result");
	CHECK(room.member.room->GetState() == session::IrohRoom::State::Ready);
	CHECK(room.Delivered("room_result", 1) == 1 && Kinds(RoomPayloads(room.received)) == "rsd");
}

// Checkpoint 1 applies, then checkpoint 46: this member never applied a
// checkpoint of commits 2 to 45. An event of commit 2 waits for its checkpoint,
// and 46's journal no longer holds it: no journal applied here did, so it is
// lost and the room fails by name. An event of commit 44, which 46's journal
// holds, is delivered as before.
static void TestSkippedCommitsLoseOnlyWhatTheJournalDropped() {
	{
		EvictedCommitOne room(CommitSpec{}, true, 2);
		CHECK(!room.leader.Applies(46, room.leader.Mine(2, "room_event")));
		Apply(room.member, *room.replica, room.recovery, 46);
		PollUntilFailed(room.member, room.received);
		CHECK(room.member.room->GetState() == session::IrohRoom::State::Failed);
		CHECK(room.member.room->Error() == "room_effect_evicted" && room.Delivered("room_event", 2) == 0);
	}
	EvictedCommitOne room(CommitSpec{}, true, 44);
	CHECK(room.leader.Applies(46, room.leader.Mine(44, "room_event")));
	Apply(room.member, *room.replica, room.recovery, 46);
	room.Take();
	CHECK(room.member.room->GetState() == session::IrohRoom::State::Ready && room.Delivered("room_event", 44) == 1);
}

// An effect whose live copy was lost in a control gap is replayed once its
// commit applies, though the game has not polled and a full window of
// verification frames waits: the frames take none of the room messages'
// places, and go to the game first.
static void TestReplayPassesVerificationFrames() {
	ParkedEffectRoom member;
	CommitStream leader{member};
	std::vector<session::Message> received;
	for (std::uint64_t revision = 1; revision <= 10; ++revision) {
		CommitSpec spec; spec.event = revision == 5;
		if (revision == 5) spec.withheld = {"room_event"};
		leader.Commit(revision, spec);
	}
	for (int frame = 0; frame < 40; ++frame) member.SendLive(Frame(frame));
	TakeIn(member);
	CHECK(member.room->RecoveryState().clientQueueMessages == 2 + session::MaximumQueuedVerification);
	const auto replica = member.fixture.Replica();
	session::RoomRecoveryRuntime recovery;
	leader.Checkpoint(10);
	Apply(member, *replica, recovery, 10);
	member.Settle(received);
	std::vector<int> newest;
	for (int frame = 40 - static_cast<int>(session::MaximumQueuedVerification); frame < 40; ++frame) newest.push_back(frame);
	CHECK(FrameIndices(received) == newest);
	const auto delivered = RoomPayloads(received);
	CHECK(Kinds(delivered) == "esd");
	if (!delivered.empty()) CHECK(delivered[0].at("marker") == 5);
}

// The frame order rule on its own. A verification frame belongs to no commit,
// so it reaches the game on the next poll whether it came before a commit
// whose checkpoint has not applied here or after it, while that commit's room
// state waits at the queue head until its checkpoint applies.
static void TestFramesWaitForNoCheckpoint() {
	ParkedEffectRoom member;
	CommitStream leader{member};
	std::vector<session::Message> received;
	member.SendLive(Frame(30));
	member.Settle(received);
	CHECK(FrameIndices(received) == std::vector<int>{30});
	leader.Commit(1);
	member.SendLive(Frame(60));
	member.Settle(received);
	CHECK(FrameIndices(received) == std::vector<int>({30, 60}) && RoomPayloads(received).empty());
	const auto parked = member.room->RecoveryState();
	CHECK(parked.clientQueueMessages == 2 && parked.clientHeadRevision == 1 && parked.clientHeadType == "room_snapshot");

	received.clear();
	const auto replica = member.fixture.Replica();
	session::RoomRecoveryRuntime recovery;
	leader.Checkpoint(1);
	Apply(member, *replica, recovery, 1);
	member.Settle(received);
	CHECK(FrameIndices(received).empty() && Kinds(RoomPayloads(received)) == "sd");
}

// An event this member missed in a control gap waits for its replay, but the
// game has not polled since its commit applied, and the next commit's journal
// keeps only the event's envelope: its copy was shed. The room fails by name
// rather than going on without it. A member that holds the live copy in its
// queue loses nothing when the copy is shed, and gets the event.
static void TestShedReplayCopyFailsTheRoom() {
	for (const bool liveCopy : {false, true}) {
		ParkedEffectRoom member;
		CommitStream leader{member};
		std::vector<session::Message> received;
		for (std::uint64_t revision = 1; revision <= 11; ++revision) {
			CommitSpec spec; spec.event = revision == 5;
			if (revision == 5 && !liveCopy) spec.withheld = {"room_event"};
			leader.Commit(revision, spec);
		}
		member.Settle(received);
		CHECK(received.empty() && member.room->GetState() != session::IrohRoom::State::Failed);
		const auto replica = member.fixture.Replica();
		session::RoomRecoveryRuntime recovery;
		leader.Checkpoint(10);
		Apply(member, *replica, recovery, 10);
		leader.Checkpoint(11, {leader.Mine(5, "room_event")});
		if (!liveCopy) {
			Stage(member, 11);
			recovery.Tick(*replica, *member.room);
			CHECK(member.room->GetState() == session::IrohRoom::State::Failed && member.room->Error() == "room_effect_evicted");
			continue;
		}
		Apply(member, *replica, recovery, 11);
		member.Settle(received);
		const auto delivered = RoomPayloads(received);
		CHECK(member.room->GetState() != session::IrohRoom::State::Failed && Kinds(delivered) == "esd");
		if (!delivered.empty()) CHECK(delivered[0].at("marker") == 5);
	}
}

// Another member's messages carry tokens too, but only the leader's stream
// says where a commit is: a token of this term far ahead from another
// connection neither fails the room nor waits at its queue head, and another
// connection's copy of a lost effect does not hold its replay back.
static void TestOtherPeersTokensDecideNothing() {
	ParkedEffectRoom member;
	CommitStream leader{member};
	const auto other = ParticipantRoom::IdentityOf(3);
	std::vector<session::Message> received;
	leader.Commit(1);
	auto ahead = member.Committed(1000000, 900, json{{"type", "data_update"}, {"marker", 0}});
	member.SendLive(session::CommittedEffectWire(ahead, ahead.publicPayload.dump()), other);
	member.Settle(received);
	CHECK(received.empty() && member.room->GetState() != session::IrohRoom::State::Failed);
	CHECK(member.room->RecoveryState().clientQueueMessages == 3);
	CommitSpec lost; lost.event = true; lost.withheld = {"room_event"};
	leader.Commit(2, lost);
	auto copy = leader.Mine(2, "room_event");
	member.SendLive(session::CommittedEffectWire(copy, json{{"type", "room_event"}, {"marker", 99}}.dump()), other);
	member.Settle(received);
	CHECK(received.empty() && member.room->GetState() != session::IrohRoom::State::Failed);

	const auto replica = member.fixture.Replica();
	session::RoomRecoveryRuntime recovery;
	leader.Checkpoint(2);
	Apply(member, *replica, recovery, 2);
	member.Settle(received);
	const auto delivered = RoomPayloads(received);
	CHECK(Kinds(delivered) == "sed");
	if (delivered.size() == 3) CHECK(delivered[1].at("marker") == 2);
	CHECK(member.room->RecoveryState().clientQueueMessages == 0);
}

// A stream whose checkpoints never apply still fails the room, under the same
// name, once its newest commit is MaximumParkedCommits past the oldest it has
// waited on: replaced state no longer counts towards 64 messages, so the wait
// is bounded by commits instead.
static void TestStuckStreamStillFails() {
	ParkedEffectRoom member;
	CommitStream leader{member};
	std::vector<session::Message> received;
	for (std::uint64_t revision = 1; revision <= 1 + session::MaximumParkedCommits; ++revision) {
		leader.Commit(revision);
		if (revision % 8 == 0) member.Settle(received, 4);
	}
	member.Settle(received);
	CHECK(received.empty() && member.room->GetState() != session::IrohRoom::State::Failed);
	CHECK(member.room->RecoveryState().clientQueueMessages == 2);
	leader.Commit(2 + session::MaximumParkedCommits);
	PollUntilFailed(member, received);
	CHECK(member.room->GetState() == session::IrohRoom::State::Failed);
	CHECK(member.room->Error() == "room_client_receive_queue");
	CHECK(received.empty());
}

// Three commits staged at once, each with nothing for this member but its room
// state: in a fight they are imported in order, one a tick; outside one, all in
// one tick. A reply to this member's own action in the last one makes them all
// go in one tick, in a fight too, and so does a full stage: four staged, with
// the fifth commit's marker parked behind them, all go in the fight's next
// tick, and the fifth follows without the stream stalling.
static void TestFightImportsOneCommitATick() {
	for (const auto pace : {session::ImportPace::OnePerTick, session::ImportPace::AllStaged}) {
		ParkedEffectRoom member;
		CommitStream leader{member};
		for (std::uint64_t revision = 1; revision <= 3; ++revision) {
			leader.Commit(revision);
			leader.Checkpoint(revision);
		}
		StageAll(member, 3);
		CHECK(!member.room->StagedCommitsUrgent());
		const auto replica = member.fixture.Replica();
		session::RoomRecoveryRuntime recovery;
		const std::uint64_t perTick = pace == session::ImportPace::OnePerTick ? 1 : 3;
		for (std::uint64_t applied = perTick; applied <= 3; applied += perTick) {
			CHECK(recovery.Tick(*replica, *member.room, pace));
			CHECK(recovery.AppliedRevision() == applied && recovery.Error().empty());
		}
		CHECK(!member.room->CheckpointPending());
	}
	ParkedEffectRoom member;
	CommitStream leader{member};
	CommitSpec reply; reply.reply = true;
	for (std::uint64_t revision = 1; revision <= 3; ++revision) {
		leader.Commit(revision, revision == 3 ? reply : CommitSpec{});
		leader.Checkpoint(revision);
	}
	StageAll(member, 3);
	CHECK(member.room->StagedCommitsUrgent());
	const auto replica = member.fixture.Replica();
	session::RoomRecoveryRuntime recovery;
	CHECK(recovery.Tick(*replica, *member.room, session::ImportPace::OnePerTick));
	CHECK(recovery.AppliedRevision() == 3 && recovery.Error().empty() && !member.room->CheckpointPending());

	ParkedEffectRoom full;
	CommitStream fullLeader{full};
	for (std::uint64_t revision = 1; revision <= session::IrohRoom::MaximumStagedCommits + 1; ++revision) {
		fullLeader.Commit(revision);
		fullLeader.Checkpoint(revision);
	}
	StageAll(full, session::IrohRoom::MaximumStagedCommits);
	CHECK(full.room->StagingFull() && !full.room->StagedCommitsUrgent());
	const auto fullReplica = full.fixture.Replica();
	session::RoomRecoveryRuntime fullRecovery;
	CHECK(fullRecovery.Tick(*fullReplica, *full.room, session::ImportPace::OnePerTick));
	CHECK(fullRecovery.AppliedRevision() >= session::IrohRoom::MaximumStagedCommits && fullRecovery.Error().empty());
	for (int tick = 0; tick < 5000 && fullRecovery.AppliedRevision() < session::IrohRoom::MaximumStagedCommits + 1; ++tick) {
		CHECK(fullRecovery.Tick(*fullReplica, *full.room, session::ImportPace::OnePerTick));
		full.pipe.Drain();
		Sleep(1);
	}
	CHECK(fullRecovery.AppliedRevision() == session::IrohRoom::MaximumStagedCommits + 1);
}

// The tag a committed effect is queued with: its token's place in the journal
// and, for room state, which kind it is. A token that does not read leaves the
// message unmarked, for the gate to drop.
static void TestCommitTokenTags() {
	ParkedEffectRoom member;
	const auto tagOf = [&](const json& payload, std::uint64_t revision) {
		const auto effect = member.Committed(revision, revision * 4 + 3, payload);
		return session::ClassifyRoomMessage(session::CommittedEffectWire(effect, payload.dump()));
	};
	const auto withChat = tagOf(json{{"type", "room_snapshot"}, {"snapshot", {{"chat", json::array()}}}}, 5);
	CHECK(withChat.committed && withChat.projection == session::RoomProjection::SnapshotWithChat);
	CHECK(withChat.commitTerm == 1 && withChat.commitRevision == 5 && withChat.commitSequence == 23 &&
		withChat.commitRecipient == member.local.member);
	const auto unchanged = tagOf(json{{"type", "room_snapshot"}, {"snapshot", {{"chat_unchanged", true}}}}, 6);
	CHECK(unchanged.projection == session::RoomProjection::Snapshot && unchanged.commitRevision == 6);
	CHECK(tagOf(json{{"type", "data_update"}, {"marker", 1}}, 7).projection == session::RoomProjection::TableData);
	const auto event = tagOf(json{{"type", "room_event"}}, 8);
	CHECK(event.projection == session::RoomProjection::None && event.commitRevision == 8);
	auto malformed = json::parse(session::CommittedEffectWire(member.Projection(9), member.Projection(9).publicPayload.dump()));
	malformed["_commit"]["revision"] = "nine";
	const auto unread = session::ClassifyRoomMessage(malformed);
	CHECK(unread.committed && unread.projection == session::RoomProjection::None && unread.commitRevision == 0 &&
		unread.commitSequence == 0);
	CHECK(session::ClassifyRoomMessage(json{{"type", "battle_hash"}}).commitRevision == 0);
}

int main() {
	TestCommitTokenTags();
	TestFramesWaitForNoCheckpoint();
	TestBurstBehindParkedCheckpoint();
	TestEachCheckpointShowsItsRoom();
	TestReplayKeepsCommitOrder();
	TestBusyJournalKeepsParkedEffects();
	TestEvictedEffectFailsTheRoom();
	TestLateReplyAfterReplayIsDropped();
	TestLateChatSnapshotAfterReplayIsDropped();
	TestLateGrantIsDeliveredOnce();
	TestLostReplyFailsTheRoom();
	TestQueuedCopyOutlivesItsEnvelope();
	TestSkippedCommitsLoseOnlyWhatTheJournalDropped();
	TestReplayPassesVerificationFrames();
	TestShedReplayCopyFailsTheRoom();
	TestOtherPeersTokensDecideNothing();
	TestStuckStreamStillFails();
	TestFightImportsOneCommitATick();
	std::cout << "Room effect burst tests passed\n";
}
