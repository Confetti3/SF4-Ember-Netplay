// The bridge requests the runtime waits on (netplay/BridgeFlights.hxx): an
// answer finds its request by id and is handled once; a request nobody
// answers is ended after its give-up, and one the helper could not take at
// once, both with the reason every feature maps the same way; a request
// forgotten never reaches its handler. A watcher's asks and a match's requests
// go as flights, so an answer lost on its way never stops them for good.
#include "../netplay/BridgeFlights.hxx"
#include "../netplay/WatchPlay.hxx"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "test_support.hxx"

using sf4e::netplay::BridgeFlights;
using sf4e::session::TournamentAnswer;
using namespace sf4e::netplay::tournament;
using Kind = Output::Kind;

namespace {
TournamentAnswer Answer(std::uint64_t id, bool ok, const std::string& reason = {}) {
	TournamentAnswer answer;
	answer.requestId = id;
	answer.ok = ok;
	answer.reason = reason;
	return answer;
}

// What each handler saw, as "name:ok" or "name:reason".
struct Seen {
	std::vector<std::string> log;
	BridgeFlights::Handler Handler(const std::string& name) {
		return [this, name](const TournamentAnswer& answer) { log.push_back(name + ":" + (answer.ok ? "ok" : BridgeFlights::Reason(answer))); };
	}
};

void RoutesById() {
	BridgeFlights flights;
	Seen seen;
	EXPECT(flights.Begin(7, seen.Handler("a"), 100) == 7 && flights.Begin(8, seen.Handler("b"), 100) == 8);
	EXPECT(flights.Awaiting(7) && flights.Awaiting(8) && !flights.Awaiting(9) && !flights.Awaiting(0) && flights.Count() == 2);
	EXPECT(flights.Take(Answer(8, true)) && seen.log == std::vector<std::string>{"b:ok"});
	// Once: the same answer again, and one nobody sent, are nobody's.
	EXPECT(!flights.Take(Answer(8, true)) && !flights.Take(Answer(9, true)) && !flights.Take(Answer(0, true)));
	EXPECT(flights.Take(Answer(7, false, "room_full")) && seen.log.back() == "a:room_full" && flights.Count() == 0);
}

// A refusal that names no reason is "unavailable", written once.
void EmptyReason() {
	BridgeFlights flights;
	Seen seen;
	flights.Begin(1, seen.Handler("a"), 0);
	flights.Take(Answer(1, false));
	EXPECT(seen.log == std::vector<std::string>{"a:unavailable"});
	EXPECT(BridgeFlights::Reason(Answer(1, false, "banned")) == "banned");
}

// A request the helper could not take ends before Begin returns; one it never answers ends after a minute.
void LostAndRefused() {
	BridgeFlights flights;
	Seen seen;
	EXPECT(flights.Begin(0, seen.Handler("none"), 0) == 0 && seen.log == std::vector<std::string>{"none:helper_unavailable"} && flights.Count() == 0);
	flights.Begin(5, seen.Handler("early"), 1000);
	flights.Begin(6, seen.Handler("late"), 30000);
	flights.Expire(1000 + BridgeFlights::GiveUpMs - 1);
	EXPECT(seen.log.size() == 1 && flights.Awaiting(5));
	flights.Expire(1000 + BridgeFlights::GiveUpMs);
	EXPECT(seen.log.size() == 2 && seen.log[1] == "early:unavailable" && !flights.Awaiting(5) && flights.Awaiting(6));
	// Its answer, coming late, is nobody's.
	EXPECT(!flights.Take(Answer(5, true)));
	flights.Expire(30000 + BridgeFlights::GiveUpMs);
	EXPECT(seen.log.size() == 3 && seen.log[2] == "late:unavailable" && flights.Count() == 0);
}

// A handler may send the next request, from inside the answer or the give-up.
void HandlerSends() {
	BridgeFlights flights;
	Seen seen;
	flights.Begin(1, [&](const TournamentAnswer&) { flights.Begin(2, seen.Handler("next"), 10); }, 0);
	EXPECT(flights.Take(Answer(1, true)) && flights.Awaiting(2));
	flights.Begin(3, [&](const TournamentAnswer&) { flights.Begin(4, seen.Handler("again"), 99); }, 0);
	flights.Expire(BridgeFlights::GiveUpMs);
	EXPECT(flights.Awaiting(4) && !flights.Awaiting(3));
}

// A sender may give up sooner than GiveUpMs (a watcher's ask must).
void ShorterGiveUp() {
	BridgeFlights flights;
	Seen seen;
	flights.Begin(1, seen.Handler("ask"), 1000, 25000);
	flights.Begin(2, seen.Handler("claim"), 1000);
	flights.Expire(1000 + 25000 - 1);
	EXPECT(seen.log.empty());
	flights.Expire(1000 + 25000);
	EXPECT(seen.log == std::vector<std::string>{"ask:unavailable"} && flights.Awaiting(2));
}

void Forgetting() {
	BridgeFlights flights;
	Seen seen;
	flights.Begin(1, seen.Handler("a"), 0);
	flights.Forget(1);
	flights.Forget(2);
	EXPECT(!flights.Take(Answer(1, true)) && seen.log.empty());
	flights.Begin(3, seen.Handler("b"), 0);
	flights.Forget(3);
	flights.Expire(BridgeFlights::GiveUpMs * 2);
	EXPECT(seen.log.empty() && flights.Count() == 0);
}

// A watcher's ask whose answer is lost ends after WatchAskGiveUpMs and goes
// again WatchRetryMs later, soon enough that the bridge, which drops a
// watcher it has not heard from in BridgeWatcherLiveMs, keeps it; the asking
// goes on from the new ask's answer.
void LostWatchAskIsAskedAgain() {
	BridgeFlights flights;
	WatchPlay watch;
	std::uint64_t now = 0, nextId = 1;
	std::vector<std::uint64_t> asked;  // when each ask went; its flight id is its place + 1
	const auto tick = [&] {
		flights.Expire(now);
		for (const auto& output : watch.Tick(now, RoomView{})) {
			if (output.kind != WatchOutput::Kind::Watch) continue;
			asked.push_back(now);
			flights.Begin(nextId++, [&](const TournamentAnswer& answer) {
				if (answer.ok) watch.OnReply(WatchReply{}, now);  // waiting: ask again in WatchIntervalMs
				else watch.OnFailure(BridgeFlights::Reason(answer), now);
			}, now, WatchAskGiveUpMs);
		}
	};
	watch.Start("brg_1", "emt_1", 0);
	tick();
	now = 100;
	EXPECT(flights.Take(Answer(1, true)));
	// The second ask's answer never comes.
	for (; now <= 100 + WatchIntervalMs + WatchAskGiveUpMs + WatchRetryMs; now += 100) tick();
	EXPECT(asked.size() == 3 && asked[1] == 100 + WatchIntervalMs && asked[2] == asked[1] + WatchAskGiveUpMs + WatchRetryMs);
	// The bridge last heard the first ask; the third reaches it in time, however long the helper takes to send it.
	EXPECT(asked[2] + HelperRequestMs < asked[0] + BridgeWatcherLiveMs);
	// The lost answer, coming late, is nobody's; the third ask's answer paces the next.
	EXPECT(!flights.Take(Answer(2, true)) && flights.Take(Answer(3, true)));
	const auto answeredAt = now;
	for (; now <= answeredAt + WatchIntervalMs; now += 100) tick();
	EXPECT(asked.size() == 4 && asked[3] == answeredAt + WatchIntervalMs);
}

// A match's claims, publishes and prepares as the runtime sends them: each a
// flight whose refusal or give-up is the state machine's failure. An answer
// that lands is the test's to hand over (Answered).
struct PlayFlights {
	BridgeFlights flights;
	TournamentPlay play;
	std::uint64_t now = 0;
	// Each request and when it went; its flight id is its place + 1.
	std::vector<std::pair<Kind, std::uint64_t>> sent;

	void Tick(const RoomView& room) {
		flights.Expire(now);
		for (const auto& output : play.Tick(now, room)) {
			if (output.kind != Kind::Claim && output.kind != Kind::Publish && output.kind != Kind::Prepare) continue;
			sent.emplace_back(output.kind, now);
			flights.Begin(sent.size(), [this, kind = output.kind](const TournamentAnswer& answer) {
				play.OnFailure(kind, BridgeFlights::Reason(answer), now);
			}, now);
		}
	}
	// Ticks every 100 ms from the last tick up to `until`.
	void RunTo(std::uint64_t until, const RoomView& room = {}) {
		while (now < until) {
			now = (std::min)(now + 100, until);
			Tick(room);
		}
	}
	std::size_t Sent(Kind kind) const {
		return static_cast<std::size_t>(std::count_if(sent.begin(), sent.end(), [kind](const auto& request) { return request.first == kind; }));
	}
	std::uint64_t LastSent(Kind kind) const {
		const auto last = std::find_if(sent.rbegin(), sent.rend(), [kind](const auto& request) { return request.first == kind; });
		return last == sent.rend() ? 0 : last->second;
	}
	// The last request of `kind` was answered.
	void Answered(Kind kind) {
		const auto last = std::find_if(sent.rbegin(), sent.rend(), [kind](const auto& request) { return request.first == kind; });
		flights.Forget(static_cast<std::uint64_t>(sent.rend() - last));
	}
};

RoomView InRoom(const std::string& roomId, const sf4e::room::Snapshot* snapshot) {
	RoomView view;
	view.joined = true;
	view.roomId = roomId;
	view.invitation = "sf4e3:" + roomId;
	view.snapshot = snapshot;
	return view;
}

// A claim, publish or prepare whose answer is lost ends after GiveUpMs, which
// frees the request: it goes again RetryMs later instead of never.
void LostPlayAnswersAreSentAgain() {
	constexpr std::uint64_t again = BridgeFlights::GiveUpMs + RetryMs;
	const std::string roomA(32, 'a');

	PlayFlights claim;
	claim.play.Start("brg_x", "emt_x", 0);
	claim.Tick({});
	claim.RunTo(again - 100);
	EXPECT(claim.Sent(Kind::Claim) == 1);
	claim.RunTo(again);
	EXPECT(claim.Sent(Kind::Claim) == 2 && claim.LastSent(Kind::Claim) == again);

	// The host's publish of its room.
	PlayFlights publish;
	publish.play.Start("brg_x", "emt_x", 0);
	publish.Tick({});
	ClaimReply lease;
	lease.role = ClaimReply::Role::Host;
	lease.leaseId = "lse_1";
	lease.fence = "1";
	publish.Answered(Kind::Claim);
	publish.play.OnRoom(Kind::Claim, lease, 0);
	publish.RunTo(100);
	sf4e::room::Snapshot hosted;
	publish.RunTo(200, InRoom(roomA, &hosted));
	EXPECT(publish.Sent(Kind::Publish) == 1 && publish.LastSent(Kind::Publish) == 200);
	publish.RunTo(200 + again - 100, InRoom(roomA, &hosted));
	EXPECT(publish.Sent(Kind::Publish) == 1);
	publish.RunTo(200 + again, InRoom(roomA, &hosted));
	EXPECT(publish.Sent(Kind::Publish) == 2);

	// A seated fighter's prepare for its game's permit.
	Binding binding;
	binding.roomId = roomA;
	binding.localSlot = 1;
	binding.room.matchId = "emt_x";
	binding.room.assignmentGeneration = 1;
	binding.room.bindingRevision = 1;
	binding.room.gamesToWin = 2;
	binding.room.fighters[0] = {std::string(64, 'a'), "emb1_aaaa"};
	binding.room.fighters[1] = {std::string(64, 'b'), "emb1_bbbb"};
	ClaimReply named;
	named.role = ClaimReply::Role::Room;
	named.roomId = roomA;
	named.invitation = "sf4e3:" + roomA;
	named.binding = binding;
	PlayFlights prepare;
	prepare.play.Start("brg_x", "emt_x", 0);
	prepare.Tick({});
	prepare.Answered(Kind::Claim);
	prepare.play.OnRoom(Kind::Claim, named, 0);
	prepare.RunTo(100);
	sf4e::room::Snapshot seated;
	seated.tournament = binding.room;
	seated.tables[sf4e::room::TournamentTable].phase = sf4e::room::TablePhase::Ready;
	seated.tables[sf4e::room::TournamentTable].permitGeneration = 7;
	prepare.RunTo(200, InRoom(roomA, &seated));
	EXPECT(prepare.Sent(Kind::Prepare) == 1 && prepare.LastSent(Kind::Prepare) == 200);
	prepare.RunTo(200 + again - 100, InRoom(roomA, &seated));
	EXPECT(prepare.Sent(Kind::Prepare) == 1);
	prepare.RunTo(200 + again, InRoom(roomA, &seated));
	EXPECT(prepare.Sent(Kind::Prepare) == 2);
}

}

int main() {
	RoutesById();
	EmptyReason();
	LostAndRefused();
	HandlerSends();
	ShorterGiveUp();
	Forgetting();
	LostWatchAskIsAskedAgain();
	LostPlayAnswersAreSentAgain();
	if (TEST_FAILURES()) std::printf("%d failure(s)\n", TEST_FAILURES());
	return TEST_EXIT_CODE();
}
