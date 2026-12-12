#pragma once

// When P1 drops a spectator from its GGPO session. Pure and game-free so it
// can be unit tested; fSystem feeds it GGPO events and network stats and
// performs the ggpo_disconnect_player calls outside GGPO callbacks.
//
// Two rules, both bounded so a spectator can never hold the fighters:
//  - initial sync: GGPO withholds RUNNING until every spectator has
//    synchronized. A spectator not synchronized SyncDeadlineMs after the
//    first fighter synchronized is dropped, which releases RUNNING. The
//    deadline is measured from the moment the fighters are synchronized,
//    because before that the fight cannot start anyway and a spectator's
//    late load costs the fighters nothing. If no fighter ever synchronizes,
//    the match's start bound ends the session (GGPO's disconnect tolerance
//    runs only once a link is RUNNING; IrohMatchSession::StartTimeoutMs), so
//    no spectator drop is needed.
//    At a tournament match's bound table the deadline is BoundSyncDeadlineMs,
//    kept as its own constant so it can differ from SyncDeadlineMs.
//  - backlog: send_queue_len is the spectator's count of unacknowledged
//    frames. P1 keeps them and resends them (GGPO's pending-output ring,
//    about 17 s), and the spectator plays a late burst out faster
//    (SpectatorCatchUp), so a spectator whose link goes quiet loses nothing
//    as long as it comes back. It gets the time a fighter's link gets
//    (BehindToleranceMs): a path that fails over to a relay, or a hitch on
//    the spectator's PC, costs it a catch-up and not the game. Sampling
//    starts SyncDeadlineMs after RUNNING: each end of a GGPO link
//    synchronizes on its own, so a far spectator can still be finishing its
//    end, acknowledging nothing, while P1 already streams. From then on a
//    spectator sampled at SlowFrames or more SlowSamples times in a row
//    without gaining is dropped: it is not coming back, and P1 stops
//    resending to it. It gains when an acknowledgement leaves it nearer than
//    the acknowledgement before did. P1 resends one packet of frames for
//    each acknowledgement, so a long backlog takes several round trips to
//    clear, and that time is the recovery, not the outage. Between two
//    acknowledgements the backlog only grows, which is why samples are not
//    compared with each other: a round trip can be longer than a sample.
//    The threshold grows with the measured round trip, since a healthy
//    spectator always has a round trip of frames unacknowledged, and never
//    goes below SlowQueueFrames. A spectator that answers and stays
//    behind, now a little nearer and now a little further, keeps
//    restarting the count and is not dropped. That takes a link that
//    carries the stream and nothing more; it loses no frame, and if its
//    backlog grows GGPO disconnects it when the ring is full.

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

namespace sf4e {

class SpectatorPolicy {
public:
	static constexpr std::uint64_t SyncDeadlineMs = 5000;
	// A watcher of a tournament match's bound table: the fighters' set waits at
	// most this long for it to synchronize, so a slow or hostile watcher costs a
	// game start no more.
	// This was 2 s until 2026-10-23. A watcher joining a BluMint match through a
	// relay loaded the battle about 4 s after the fighters had synchronized and
	// was dropped before it entered the fight; in a first to 1 set there is no
	// next game to watch. 5 s matches every other table.
	static constexpr std::uint64_t BoundSyncDeadlineMs = 5000;
	static constexpr std::uint64_t SyncDeadlineFor(bool boundTable) { return boundTable ? BoundSyncDeadlineMs : SyncDeadlineMs; }
	static constexpr std::uint64_t SampleIntervalMs = 200;
	static constexpr int SlowQueueFrames = 32;
	// How long a spectator may be behind without gaining before P1 gives it
	// up: the silence GGPO allows a fighter's link
	// (GgpoDisconnectTolerance::TimeoutMs; fSystem checks this is no shorter).
	// It was one second until 2026-12-12, shorter than a path's failover to
	// its relay, which ended the view of that game.
	static constexpr std::uint64_t BehindToleranceMs = 8000;
	static constexpr int SlowSamples = static_cast<int>(BehindToleranceMs / SampleIntervalMs);
	static constexpr int FramesPerSample = static_cast<int>(SampleIntervalMs * 60 / 1000);

	// Frames a healthy spectator leaves unacknowledged: one round trip of the
	// 60 frames per second stream. Zero until GGPO has measured the round trip.
	static int InFlightFrames(int pingMs) { return pingMs > 0 ? pingMs * 60 / 1000 : 0; }
	// The round trip plus one sample of growth.
	static int SlowFrames(int pingMs) { return std::max(SlowQueueFrames, InFlightFrames(pingMs) + FramesPerSample); }

	// A spectator client gives up a stream whose own GGPO link has not reached
	// RUNNING this long after its session started. P1's session starts only
	// once P1 has loaded the battle, which on a slow disk or behind a slow
	// opponent can take well over SyncDeadlineMs, so this is generous: giving
	// up on a stream that would have come up is worse than a late notice. P1
	// ends the link of a spectator it drops, which ends that spectator's wait
	// within its peer-close grace; this bounds the wait when that end never
	// arrives. Without either, a spectator P1 dropped before it synchronized
	// would wait forever: P1 answers sync requests for 5 s after the drop,
	// then goes silent.
	static constexpr std::uint64_t StreamSyncTimeoutMs = 30000;

	// A player enters a started match only from the main menu. A spectator that
	// is elsewhere (Training, Options) for `deadlineMs` (SyncDeadlineFor, the
	// same one P1 waits by) has missed the window in which P1 waits for it, and
	// sits that game out instead of entering a stream P1 dropped. A fighter
	// keeps waiting: the match's start bound (IrohMatchSession::StartTimeoutMs)
	// ends a wait that runs on, for both fighters.
	enum class EntryStep { Enter, Wait, SitOut };
	static EntryStep EntryGate(bool atMainMenu, bool spectator, std::uint64_t waitedMs, std::uint64_t deadlineMs) {
		if (atMainMenu) return EntryStep::Enter;
		return spectator && waitedMs >= deadlineMs ? EntryStep::SitOut : EntryStep::Wait;
	}

	// `syncDeadlineMs`: SyncDeadlineFor this game's table (SessionClient::SpectatorSyncDeadlineMs).
	void Start(std::uint64_t nowMs, const std::vector<int>& spectators, std::uint64_t syncDeadlineMs) {
		lastSampleMs_ = nowMs; fightersSyncedMs_ = 0; runningMs_ = 0; syncDeadlineMs_ = syncDeadlineMs;
		spectators_.clear();
		for (const auto handle : spectators) spectators_[handle] = State{};
	}
	void OnSynchronized(int handle) {
		const auto found = spectators_.find(handle);
		if (found != spectators_.end()) found->second.synchronized = true;
	}
	// The first fighter handle to synchronize starts the spectator deadline.
	void OnFighterSynchronized(std::uint64_t nowMs) {
		if (fightersSyncedMs_ == 0) fightersSyncedMs_ = nowMs;
	}
	void OnRunning(std::uint64_t nowMs) { runningMs_ = nowMs; }
	void OnDisconnected(int handle) { spectators_.erase(handle); }

	// Spectators to drop now because initial sync overran its deadline.
	std::vector<int> SyncOverdue(std::uint64_t nowMs) {
		std::vector<int> drop;
		if (runningMs_ || fightersSyncedMs_ == 0 || nowMs < fightersSyncedMs_ + syncDeadlineMs_) return drop;
		for (const auto& entry : spectators_) if (!entry.second.synchronized) drop.push_back(entry.first);
		for (const auto handle : drop) spectators_.erase(handle);
		return drop;
	}

	// True once per SampleIntervalMs from SyncDeadlineMs after RUNNING; the
	// caller then reports each spectator.
	bool SampleDue(std::uint64_t nowMs) {
		if (!runningMs_ || spectators_.empty() || nowMs < runningMs_ + SyncDeadlineMs ||
			nowMs < lastSampleMs_ + SampleIntervalMs) return false;
		lastSampleMs_ = nowMs;
		return true;
	}
	// Live spectator streams. Zero means there is nothing left to drain.
	std::size_t Count() const { return spectators_.size(); }
	std::vector<int> Handles() const {
		std::vector<int> handles;
		for (const auto& entry : spectators_) handles.push_back(entry.first);
		return handles;
	}
	// Returns true when this sample makes the spectator too long behind to keep.
	bool Sample(int handle, int sendQueueFrames, int pingMs) {
		const auto found = spectators_.find(handle);
		if (found == spectators_.end()) return false;
		auto& state = found->second;
		const bool gained = sendQueueFrames < state.acknowledgedFrames;
		// Frames are sent at a steady rate, so the backlog is smaller than at
		// the last sample only when an acknowledgement came in between.
		if (sendQueueFrames < state.queueFrames) state.acknowledgedFrames = sendQueueFrames;
		state.queueFrames = sendQueueFrames;
		state.slowSamples = sendQueueFrames < SlowFrames(pingMs) || gained ? 0 : state.slowSamples + 1;
		if (state.slowSamples < SlowSamples) return false;
		spectators_.erase(found);
		return true;
	}

private:
	// slowSamples: samples behind since the spectator last gained or caught
	// up. queueFrames: the backlog at the last sample. acknowledgedFrames: the
	// backlog at the last sample an acknowledgement had lowered.
	struct State { bool synchronized = false; int slowSamples = 0; int queueFrames = 0; int acknowledgedFrames = 0; };
	std::map<int, State> spectators_;
	// Zero until a fighter synchronizes, and until RUNNING, in this session.
	std::uint64_t fightersSyncedMs_ = 0, runningMs_ = 0, lastSampleMs_ = 0;
	std::uint64_t syncDeadlineMs_ = SyncDeadlineMs;
};

// A spectator client's watch over its own link to P1: the stream ends once,
// StreamSyncTimeoutMs after the session started, unless GGPO reached RUNNING
// first. Every session start resets it, and a fighter's session is never
// watched. fSystem ends the stream through AbortGgpoMatch.
class SpectatorStreamWatch {
public:
	enum class Step { Wait, EndQuietly, EndLost };
	void Start(std::uint64_t nowMs, bool spectator) { startedMs_ = nowMs; watching_ = spectator; }
	void OnRunning() { watching_ = false; }
	// Once the room has recorded the match's result, nothing is lost but the
	// tail of a finished match, so the stream ends without a notice.
	Step Poll(std::uint64_t nowMs, bool resultKnown) {
		if (!watching_ || nowMs < startedMs_ + SpectatorPolicy::StreamSyncTimeoutMs) return Step::Wait;
		watching_ = false;
		return resultKnown ? Step::EndQuietly : Step::EndLost;
	}

private:
	std::uint64_t startedMs_ = 0;
	bool watching_ = false;
};

// P1's spectator handles and the match slot each one watches from. A
// spectator GGPO drops, at the policy's request or on its own (its
// DISCONNECTED_FROM_PEER event, also from inside a callback), is noted here,
// and Take hands each dropped slot over once, outside callbacks, so its link
// can be ended. Start, for every session started or retired, forgets the last
// session's handles and any drop not yet taken.
class SpectatorLinks {
public:
	void Start(std::map<int, std::size_t> slots = {}) { slots_ = std::move(slots); dropped_.clear(); }
	void Dropped(int handle) {
		const auto found = slots_.find(handle);
		if (found == slots_.end()) return;
		dropped_.push_back(found->second);
		slots_.erase(found);
	}
	std::vector<std::size_t> Take() { std::vector<std::size_t> taken; taken.swap(dropped_); return taken; }

private:
	std::map<int, std::size_t> slots_;
	std::vector<std::size_t> dropped_;
};

}
