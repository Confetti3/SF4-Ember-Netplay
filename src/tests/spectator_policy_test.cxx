#include "../common/SpectatorPolicy.hxx"
#include <cstdio>
#include <cstdlib>

#include "test_support.hxx"
using sf4e::SpectatorPolicy;
using sf4e::SpectatorStreamWatch;

int main() {
	{
		// Initial sync: only unsynchronized spectators are dropped, and only
		// once the deadline, measured from the fighters' sync, has passed
		// without RUNNING.
		SpectatorPolicy policy;
		policy.Start(0, {1000, 1001, 1002}, SpectatorPolicy::SyncDeadlineMs);
		policy.OnFighterSynchronized(1000);
		policy.OnFighterSynchronized(1500); // only the first fighter sync counts
		policy.OnSynchronized(1001);
		CHECK(policy.SyncOverdue(1000 + SpectatorPolicy::SyncDeadlineMs - 1).empty());
		const auto overdue = policy.SyncOverdue(1000 + SpectatorPolicy::SyncDeadlineMs);
		CHECK((overdue == std::vector<int>{1000, 1002}));
		CHECK(policy.SyncOverdue(1000 + SpectatorPolicy::SyncDeadlineMs + 1).empty()); // each handle once
		CHECK((policy.Handles() == std::vector<int>{1001}));
	}
	{
		// At a tournament match's bound table the deadline is five seconds, as
		// at any other table (it was two until 2026-10-23): a watcher that has
		// not synchronized then is dropped, and one that has is kept.
		CHECK(SpectatorPolicy::SyncDeadlineFor(false) == SpectatorPolicy::SyncDeadlineMs && SpectatorPolicy::SyncDeadlineMs == 5000);
		CHECK(SpectatorPolicy::SyncDeadlineFor(true) == SpectatorPolicy::BoundSyncDeadlineMs && SpectatorPolicy::BoundSyncDeadlineMs == 5000);
		SpectatorPolicy policy;
		policy.Start(0, {1000, 1001}, SpectatorPolicy::SyncDeadlineFor(true));
		policy.OnFighterSynchronized(1000);
		policy.OnSynchronized(1001);
		CHECK(policy.SyncOverdue(1000 + SpectatorPolicy::BoundSyncDeadlineMs - 1).empty());
		CHECK((policy.SyncOverdue(1000 + SpectatorPolicy::BoundSyncDeadlineMs) == std::vector<int>{1000}));
		CHECK((policy.Handles() == std::vector<int>{1001}));
		// The next session, at an ordinary table, waits the whole five.
		policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineFor(false));
		policy.OnFighterSynchronized(1000);
		CHECK(policy.SyncOverdue(1000 + SpectatorPolicy::SyncDeadlineMs - 1).empty());
		CHECK((policy.SyncOverdue(1000 + SpectatorPolicy::SyncDeadlineMs) == std::vector<int>{1000}));
	}
	{
		// No fighter has synchronized yet: the fight cannot start, so a
		// spectator that is still loading is never dropped for sync.
		SpectatorPolicy policy;
		policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineMs);
		CHECK(policy.SyncOverdue(3000).empty());
		CHECK(policy.SyncOverdue(SpectatorPolicy::SyncDeadlineMs).empty());
		CHECK(policy.SyncOverdue(SpectatorPolicy::SyncDeadlineMs * 10).empty());
		CHECK((policy.Handles() == std::vector<int>{1000}));
	}
	{
		// The fighters sync late and the spectator syncs within the deadline
		// after them: it is kept, although it synchronized long after the
		// session started.
		SpectatorPolicy policy;
		policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineMs);
		CHECK(policy.SyncOverdue(7999).empty());
		policy.OnFighterSynchronized(8000);
		CHECK(policy.SyncOverdue(11999).empty());
		policy.OnSynchronized(1000);
		CHECK(policy.SyncOverdue(12000).empty());
		CHECK(policy.SyncOverdue(8000 + SpectatorPolicy::SyncDeadlineMs * 10).empty());
		CHECK((policy.Handles() == std::vector<int>{1000}));
	}
	{
		// A spectator that never synchronizes is dropped exactly at the
		// deadline after the fighters' sync, and only once.
		SpectatorPolicy policy;
		policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineMs);
		policy.OnFighterSynchronized(1000);
		CHECK(policy.SyncOverdue(1000 + SpectatorPolicy::SyncDeadlineMs - 1).empty());
		CHECK((policy.SyncOverdue(1000 + SpectatorPolicy::SyncDeadlineMs) == std::vector<int>{1000}));
		CHECK(policy.SyncOverdue(1000 + SpectatorPolicy::SyncDeadlineMs + 1).empty());
		CHECK(policy.Handles().empty());
	}
	{
		// A new session forgets the previous session's fighter sync time.
		SpectatorPolicy policy;
		policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineMs);
		policy.OnFighterSynchronized(1000);
		policy.Start(20000, {1001}, SpectatorPolicy::SyncDeadlineMs);
		CHECK(policy.SyncOverdue(20000 + SpectatorPolicy::SyncDeadlineMs * 2).empty());
		CHECK((policy.Handles() == std::vector<int>{1001}));
		policy.OnFighterSynchronized(30000);
		CHECK(policy.SyncOverdue(30000 + SpectatorPolicy::SyncDeadlineMs - 1).empty());
		CHECK((policy.SyncOverdue(30000 + SpectatorPolicy::SyncDeadlineMs) == std::vector<int>{1001}));
	}
	{
		// RUNNING before the deadline means nobody is dropped for sync.
		SpectatorPolicy policy;
		policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineMs);
		policy.OnFighterSynchronized(100);
		policy.OnRunning(200);
		CHECK(policy.SyncOverdue(SpectatorPolicy::SyncDeadlineMs * 10).empty());
	}
	{
		// Backlog: SlowSamples samples behind in a row without gaining, which
		// span BehindToleranceMs, drop a spectator; a sample in which it has
		// caught up resets the count. Samples happen once per interval, only
		// once SyncDeadlineMs has passed since RUNNING.
		CHECK(SpectatorPolicy::SlowSamples * SpectatorPolicy::SampleIntervalMs == SpectatorPolicy::BehindToleranceMs);
		SpectatorPolicy policy;
		policy.Start(0, {1000, 1001}, SpectatorPolicy::SyncDeadlineMs);
		CHECK(!policy.SampleDue(5000)); // not running yet
		policy.OnSynchronized(1000); policy.OnSynchronized(1001); policy.OnRunning(1000);
		const auto due = 1000 + SpectatorPolicy::SyncDeadlineMs;
		CHECK(!policy.SampleDue(due - 1));
		CHECK(policy.SampleDue(due));
		CHECK(!policy.SampleDue(due + SpectatorPolicy::SampleIntervalMs - 1));
		CHECK(policy.SampleDue(due + SpectatorPolicy::SampleIntervalMs));
		const auto slowUntilLast = [&](int handle) {
			for (int i = 1; i < SpectatorPolicy::SlowSamples; ++i) CHECK(!policy.Sample(handle, SpectatorPolicy::SlowQueueFrames, 0));
		};
		slowUntilLast(1000);
		slowUntilLast(1001);
		CHECK(!policy.Sample(1001, SpectatorPolicy::SlowQueueFrames - 1, 0)); // caught up
		CHECK(policy.Sample(1000, SpectatorPolicy::SlowQueueFrames + 5, 0));
		CHECK(!policy.Sample(1000, 60, 0)); // already dropped
		slowUntilLast(1001);
		CHECK(policy.Sample(1001, SpectatorPolicy::SlowQueueFrames, 0));
		CHECK(policy.Handles().empty());
		CHECK(!policy.SampleDue(due + SpectatorPolicy::SampleIntervalMs * 5)); // nothing left to watch
	}
	{
		// A far spectator still finishing its end of the sync acknowledges
		// nothing while P1 streams. Inside the window after RUNNING no sample
		// is taken, so that backlog never drops it; GGPO's ring is the bound.
		SpectatorPolicy policy;
		policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineMs);
		policy.OnSynchronized(1000); policy.OnRunning(1000);
		for (std::uint64_t now = 1000; now < 1000 + SpectatorPolicy::SyncDeadlineMs; now += 16)
			CHECK(!policy.SampleDue(now));
		CHECK((policy.Handles() == std::vector<int>{1000}));
	}
	{
		// The threshold keeps its floor up to the round trip that fills it,
		// then follows it: a round trip of frames plus one sample of growth.
		CHECK(SpectatorPolicy::FramesPerSample == 12);
		CHECK(SpectatorPolicy::InFlightFrames(-1) == 0); // not measured yet
		CHECK(SpectatorPolicy::SlowFrames(0) == SpectatorPolicy::SlowQueueFrames);
		CHECK(SpectatorPolicy::SlowFrames(215) == SpectatorPolicy::SlowQueueFrames);
		CHECK(SpectatorPolicy::InFlightFrames(650) == 39);
		CHECK(SpectatorPolicy::SlowFrames(650) == 51);
		// A 650 ms round trip keeps a healthy spectator 39 frames behind, which
		// the floor alone would drop after SlowSamples samples.
		SpectatorPolicy policy;
		policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineMs);
		policy.OnRunning(1);
		for (int i = 0; i < SpectatorPolicy::SlowSamples * 4; ++i) CHECK(!policy.Sample(1000, 45, 650));
		policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineMs);
		policy.OnRunning(1);
		for (int i = 1; i < SpectatorPolicy::SlowSamples; ++i) CHECK(!policy.Sample(1000, 45, 215));
		CHECK(policy.Sample(1000, 45, 215));
	}
	{
		// A spectator's link goes silent for `silentMs` of a 60 frames per
		// second stream, on the real sample cadence. When it answers again
		// each round trip acknowledges `packetFrames`: what P1 fits in one
		// packet. Says whether P1 dropped it (when, and how far behind it
		// was) or it caught up.
		struct Outcome { bool dropped; bool caughtUp; std::uint64_t ms; int backlog; };
		const auto outage = [](int pingMs, std::uint64_t silentMs, int packetFrames) -> Outcome {
			SpectatorPolicy policy;
			policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineMs);
			policy.OnSynchronized(1000); policy.OnRunning(1000);
			const auto stalledMs = 1000 + SpectatorPolicy::SyncDeadlineMs + 3000;
			const int inFlight = SpectatorPolicy::InFlightFrames(pingMs);
			const int roundTripFrames = std::max(1, (pingMs + 16) * 60 / 1000);
			const int silentFrames = static_cast<int>(silentMs * 60 / 1000);
			int backlog = inFlight;
			bool caughtUp = false;
			for (int frame = 0; frame < silentFrames + 60 * 60; ++frame) {
				if (!caughtUp) ++backlog;
				if (!caughtUp && frame >= silentFrames && (frame - silentFrames) % roundTripFrames == roundTripFrames - 1) {
					backlog = std::max(inFlight, backlog - packetFrames);
					caughtUp = backlog == inFlight;
				}
				const std::uint64_t ms = static_cast<std::uint64_t>(frame) * 1000 / 60;
				if (policy.SampleDue(stalledMs + ms) && policy.Sample(1000, backlog, pingMs)) return Outcome{true, caughtUp, ms, backlog};
			}
			return Outcome{false, caughtUp, 0, backlog};
		};
		// The fewest frames one packet carries: 16 bytes a frame, every byte
		// changed. Ordinary play fits hundreds.
		const int FewestPacketFrames = 31;
		for (const int pingMs : {0, 215, 400}) {
			// A path that fails over to its relay is silent for about 3 s. The
			// spectator is kept through that and through a silence a second
			// short of the tolerance, however many round trips its backlog
			// then takes to clear.
			CHECK(outage(pingMs, 3000, FewestPacketFrames).caughtUp);
			CHECK(outage(pingMs, SpectatorPolicy::BehindToleranceMs - 1000, FewestPacketFrames).caughtUp);
			CHECK(outage(pingMs, SpectatorPolicy::BehindToleranceMs - 1000, 300).caughtUp);
			// One that does not come back is dropped about when the tolerance
			// is up, with its backlog far inside GGPO's 1,023-frame ring.
			const auto gone = outage(pingMs, 60000, FewestPacketFrames);
			CHECK(gone.dropped && gone.ms + SpectatorPolicy::SampleIntervalMs >= SpectatorPolicy::BehindToleranceMs);
			CHECK(gone.dropped && gone.ms <= SpectatorPolicy::BehindToleranceMs + 1000);
			CHECK(gone.dropped && gone.backlog >= 440 && gone.backlog < 600);
		}
		// One that comes back on a link that carries fewer frames a round trip
		// than P1 sends in it never gains, and is dropped as if it had not:
		// what counts is gaining, not answering.
		const auto starved = outage(215, SpectatorPolicy::BehindToleranceMs - 1000, 11);
		CHECK(starved.dropped && starved.ms <= SpectatorPolicy::BehindToleranceMs + 1000 && starved.backlog < 600);
	}
	{
		// Between acknowledgements the backlog grows, and a round trip can
		// span several samples. A spectator is gaining when each
		// acknowledgement leaves it nearer than the one before, and is not
		// dropped however long that takes; one whose acknowledgements leave it
		// no nearer is.
		for (const int ackedFrames : {20, 40}) {
			SpectatorPolicy policy;
			policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineMs);
			policy.OnRunning(1);
			int backlog = 400;
			bool dropped = false;
			for (int sample = 0; sample < SpectatorPolicy::SlowSamples * 3 && !dropped; ++sample) {
				backlog += SpectatorPolicy::FramesPerSample;
				if (sample % 3 == 2) backlog -= ackedFrames; // one acknowledgement in three samples: 36 frames sent
				dropped = policy.Sample(1000, backlog, 0);
			}
			CHECK(dropped == (ackedFrames < 3 * SpectatorPolicy::FramesPerSample));
		}
	}
	{
		// A second outage starts its own count: two short ones do not add up.
		SpectatorPolicy policy;
		policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineMs);
		policy.OnRunning(1);
		for (int outage = 0; outage < 2; ++outage) {
			for (int i = 1; i < SpectatorPolicy::SlowSamples; ++i) CHECK(!policy.Sample(1000, 12 * i + 32, 0));
			CHECK(!policy.Sample(1000, 0, 0)); // caught up
		}
	}
	{
		// A spectator GGPO dropped on its own is forgotten.
		SpectatorPolicy policy;
		policy.Start(0, {1000}, SpectatorPolicy::SyncDeadlineMs);
		policy.OnFighterSynchronized(100);
		policy.OnDisconnected(1000);
		CHECK(policy.SyncOverdue(100 + SpectatorPolicy::SyncDeadlineMs).empty());
	}
	{
		// A player enters a started match only from the main menu. A spectator
		// elsewhere waits until P1's sync window has passed, then sits the game
		// out; a fighter keeps waiting, and anyone at the menu enters.
		using Step = SpectatorPolicy::EntryStep;
		const auto open = SpectatorPolicy::SyncDeadlineMs, bound = SpectatorPolicy::BoundSyncDeadlineMs;
		CHECK(SpectatorPolicy::EntryGate(true, true, 0, open) == Step::Enter);
		CHECK(SpectatorPolicy::EntryGate(true, false, open * 10, open) == Step::Enter);
		CHECK(SpectatorPolicy::EntryGate(false, true, 0, open) == Step::Wait);
		CHECK(SpectatorPolicy::EntryGate(false, true, open - 1, open) == Step::Wait);
		CHECK(SpectatorPolicy::EntryGate(false, true, open, open) == Step::SitOut);
		CHECK(SpectatorPolicy::EntryGate(false, false, 0, open) == Step::Wait);
		CHECK(SpectatorPolicy::EntryGate(false, false, open * 10, open) == Step::Wait);
		// At a tournament match's bound table the watcher gives up when P1 does.
		CHECK(SpectatorPolicy::EntryGate(false, true, bound - 1, SpectatorPolicy::SyncDeadlineFor(true)) == Step::Wait);
		CHECK(SpectatorPolicy::EntryGate(false, true, bound, SpectatorPolicy::SyncDeadlineFor(true)) == Step::SitOut);
	}
	{
		// A spectator client's own link: the stream ends once, exactly
		// StreamSyncTimeoutMs after its session started, as a lost stream.
		using Step = SpectatorStreamWatch::Step;
		const auto timeout = SpectatorPolicy::StreamSyncTimeoutMs;
		CHECK(timeout == 30000);
		SpectatorStreamWatch watch;
		CHECK(watch.Poll(timeout * 2, false) == Step::Wait); // no session yet
		watch.Start(1000, true);
		CHECK(watch.Poll(1000 + timeout - 1, false) == Step::Wait);
		CHECK(watch.Poll(1000 + timeout, false) == Step::EndLost);
		CHECK(watch.Poll(1000 + timeout + 1, false) == Step::Wait); // only once
		// A fresh session after that carries none of its time.
		watch.Start(50000, true);
		CHECK(watch.Poll(50000 + timeout - 1, false) == Step::Wait);
		CHECK(watch.Poll(50000 + timeout, false) == Step::EndLost);
		// RUNNING before the deadline ends the watch for the session.
		watch.Start(100000, true);
		watch.OnRunning();
		CHECK(watch.Poll(100000 + timeout * 10, false) == Step::Wait);
		// A known match result ends the stream without a notice.
		watch.Start(200000, true);
		CHECK(watch.Poll(200000 + timeout, true) == Step::EndQuietly);
		// A fighter's session is never watched, and starting one forgets a
		// spectator session that was still waiting.
		watch.Start(300000, true);
		watch.Start(300500, false);
		CHECK(watch.Poll(300000 + timeout * 10, false) == Step::Wait);
	}
	{
		// P1's drops name the slot each spectator watches from: here slot 2 had
		// no port and sits out, so handle 1000 watches from slot 3. A handle
		// dropped by the policy and then reported by GGPO's own event is
		// ended once; an unknown handle (a fighter's) is ignored.
		sf4e::SpectatorLinks links;
		links.Start({{1000, 3}, {1001, 4}});
		CHECK(links.Take().empty());
		links.Dropped(1000);
		links.Dropped(1000);
		links.Dropped(0);
		auto taken = links.Take();
		CHECK(taken.size() == 1 && taken[0] == 3);
		CHECK(links.Take().empty());
		links.Dropped(1000);
		CHECK(links.Take().empty());
		// A session started or retired forgets the drops not yet taken and the
		// last session's handles, so the next match's links stay up.
		links.Dropped(1001);
		links.Start();
		CHECK(links.Take().empty());
		links.Dropped(1001);
		CHECK(links.Take().empty());
		links.Start({{1000, 2}});
		links.Dropped(1000);
		taken = links.Take();
		CHECK(taken.size() == 1 && taken[0] == 2);
	}
	std::printf("Spectator policy passed\n");
	return 0;
}
