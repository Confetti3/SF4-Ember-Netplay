// The ledger of committed effects the applied journal has let go
// (EvictedEffects.hxx), on its own: what an activation leaves owed, what a
// copy that comes after its envelope left the journal is, and the bound.
#include "../session/EvictedEffects.hxx"
#include "test_support.hxx"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using sf4e::room::ConnectionRef;
using sf4e::session::EffectEnvelope;
using sf4e::session::EvictedEffects;
using Journal = std::vector<EffectEnvelope>;

namespace {

constexpr sf4e::room::MemberId Mine = 7, Other = 8;

ConnectionRef EndpointOf(sf4e::room::MemberId member) { return {"relay", "member-" + std::to_string(member)}; }

// An effect of term 1 committed at `revision` for `recipient`.
EffectEnvelope Effect(std::uint64_t revision, std::uint64_t sequence, const char* type,
	sf4e::room::MemberId recipient = Mine) {
	EffectEnvelope effect;
	effect.sequence = sequence; effect.roomEpoch = 9; effect.term = 1; effect.revision = revision;
	effect.recipient = recipient; effect.endpoint = EndpointOf(recipient);
	effect.type = type; effect.payloadDigest = std::string(64, 'a');
	effect.privatePayload = effect.type == "game_prepare";
	return effect;
}

const EvictedEffects::Recipients Ours{{Mine, EndpointOf(Mine)}};

} // namespace

// Of the commits up to the first one applied here, only that journal's
// effects were ever seen: a copy of any other is lost, a copy of one it held
// or of a later commit is late. Nothing is owed by a first activation.
static void TestFirstJournalDecidesLateOrLost() {
	EvictedEffects ledger;
	const auto held = Effect(9, 30, "room_result");
	CHECK(!ledger.Journaled(held));
	CHECK(ledger.Activate({}, {held}, 10, Ours, {}));
	CHECK(ledger.Owed() == 0);
	CHECK(ledger.Journaled(held));
	CHECK(!ledger.Journaled(Effect(9, 29, "room_result")));
	CHECK(!ledger.Journaled(Effect(10, 31, "room_event")));
	CHECK(ledger.Journaled(Effect(11, 32, "room_event")));
	// A later activation does not move where the first journal ends.
	CHECK(ledger.Activate({held}, {}, 11, Ours, {}));
	CHECK(!ledger.Journaled(Effect(10, 31, "room_event")) && ledger.Journaled(held));
}

// An effect of this PC's that leaves the journal before a copy of it was
// delivered is owed until a copy settles it. One delivered already, one for
// another member and one for another endpoint of this member are not.
static void TestUndeliveredEffectsAreOwed() {
	EvictedEffects ledger;
	const auto grant = Effect(2, 4, "game_prepare");
	const auto reply = Effect(2, 5, "room_result");
	const auto others = Effect(2, 6, "room_result", Other);
	auto moved = Effect(2, 7, "room_event"); moved.endpoint = EndpointOf(Other);
	const Journal first{grant, reply, others, moved};
	CHECK(ledger.Activate({}, first, 2, Ours, {}));
	CHECK(ledger.Activate(first, {}, 3, Ours, {{1, 5}}));
	CHECK(ledger.Owed() == 1 && ledger.Owes(grant));
	CHECK(!ledger.Owes(reply) && !ledger.Owes(others) && !ledger.Owes(moved));
	// Identity, not payload: a token without the replay copy matches.
	auto token = grant; token.publicPayload = nullptr;
	CHECK(ledger.Owes(token));
	ledger.Settle(token);
	CHECK(ledger.Owed() == 0 && !ledger.Owes(grant));
	// Settled once: a later copy is a late one.
	CHECK(ledger.Journaled(grant));
}

// An effect still in the next journal is not owed yet, and room state the
// next journal holds a newer one of is never owed.
static void TestKeptAndReplacedEffectsAreNotOwed() {
	EvictedEffects ledger;
	const auto event = Effect(2, 4, "room_event");
	const auto snapshot = Effect(2, 5, "room_snapshot");
	const auto newer = Effect(3, 6, "room_snapshot");
	CHECK(ledger.Activate({}, {event, snapshot}, 2, Ours, {}));
	CHECK(ledger.Activate({event, snapshot}, {event, newer}, 3, Ours, {}));
	CHECK(ledger.Owed() == 0);
}

// What is owed goes once it no longer can be delivered: room state the
// journal now holds a newer one of, and an effect for an identity this PC no
// longer holds.
static void TestOwedEffectsGoWhenMoot() {
	EvictedEffects ledger;
	auto chat = Effect(2, 4, "room_snapshot"); chat.chat = true;
	const auto grant = Effect(2, 5, "game_prepare");
	CHECK(ledger.Activate({}, {chat, grant}, 2, Ours, {}));
	CHECK(ledger.Activate({chat, grant}, {}, 3, Ours, {}));
	CHECK(ledger.Owed() == 2 && ledger.Owes(chat) && ledger.Owes(grant));
	// A newer snapshot without the chat does not replace one with it.
	const auto plain = Effect(4, 6, "room_snapshot");
	CHECK(ledger.Activate({}, {plain}, 4, Ours, {}));
	CHECK(ledger.Owes(chat));
	auto newerChat = Effect(5, 7, "room_snapshot"); newerChat.chat = true;
	CHECK(ledger.Activate({plain}, {plain, newerChat}, 5, Ours, {}));
	CHECK(ledger.Owed() == 1 && !ledger.Owes(chat) && ledger.Owes(grant));
	CHECK(ledger.Activate({plain, newerChat}, {plain, newerChat}, 6, {}, {}));
	CHECK(ledger.Owed() == 0);
}

// One journal's worth may be owed; one more is a stream that is not catching
// up.
static void TestOwedBound() {
	EvictedEffects ledger;
	Journal grants;
	for (std::uint64_t sequence = 1; sequence <= EvictedEffects::MaximumOwed; ++sequence)
		grants.push_back(Effect(2, sequence, "game_prepare"));
	CHECK(ledger.Activate({}, grants, 2, Ours, {}));
	CHECK(ledger.Activate(grants, {}, 3, Ours, {}));
	CHECK(ledger.Owed() == EvictedEffects::MaximumOwed);
	const auto one = Effect(4, EvictedEffects::MaximumOwed + 1, "game_prepare");
	CHECK(ledger.Activate({}, {one}, 4, Ours, {}));
	CHECK(!ledger.Activate({one}, {}, 5, Ours, {}));
	CHECK(ledger.Owed() == EvictedEffects::MaximumOwed + 1);
}

int main() {
	TestFirstJournalDecidesLateOrLost();
	TestUndeliveredEffectsAreOwed();
	TestKeptAndReplacedEffectsAreNotOwed();
	TestOwedEffectsGoWhenMoot();
	TestOwedBound();
	std::cout << "Evicted effects tests passed\n";
}
