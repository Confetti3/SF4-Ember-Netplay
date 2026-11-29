// The Steam proof's rules (netplay/SteamProofs.hxx): the first proof to a
// bridge for an Ember ID, nothing without Steam, a wait after a failure, a
// refused ticket kept refused, a held proof sent again before it lapses and
// after the door refuses a room request for want of an account, and the room
// requests that wait for a proof in flight; and how the helper's steam_proof
// answer reads (session/TournamentAnswers).
#include "../netplay/SteamProofs.hxx"
#include "../session/TournamentAnswers.hxx"

#include <cstdio>
#include <string>
#include <vector>

#include "test_support.hxx"

using namespace sf4e;
using namespace sf4e::netplay::steamproof;
using Step = Proofs::Step;
using nlohmann::json;

namespace {
const Key First{"brg_1", "emb1_player1"};
const Key Other{"brg_2", "emb1_player1"};
// The bridge's clock when an answer comes, and a proof lasting a day from then.
constexpr std::uint64_t UnixNow = 1900000000;
constexpr std::uint64_t DayMs = 24 * 3600 * 1000ull;
const Ending HeldForADay{End::Held, UnixNow + 24 * 3600};

session::TournamentAnswer Answer(bool ok, const char* reason, json data = nullptr) {
	session::TournamentAnswer answer;
	answer.requestId = 7;
	answer.op = "steam_proof";
	answer.ok = ok;
	answer.reason = reason;
	answer.data = std::move(data);
	return answer;
}

// Each bridge and Ember ID is asked on its own; a bridge that takes no
// account is not asked again, and one that holds it not before it lapses.
void FirstProofs() {
	Proofs proofs;
	EXPECT(proofs.StepOf(First) == Step::NotAsked && proofs.Due(First, 0));
	proofs.Sending(First);
	EXPECT(proofs.StepOf(First) == Step::Sending && !proofs.Due(First, 0));
	proofs.Answered(First, HeldForADay, 5, UnixNow);
	EXPECT(proofs.StepOf(First) == Step::Proved && !proofs.Due(First, 5 + DayMs / 2));
	EXPECT(proofs.Due(Other, 5) && proofs.Due(Key{"brg_1", "emb1_player2"}, 5));
	proofs.Sending(Other);
	proofs.Answered(Other, {End::NotTaken}, 6, UnixNow);
	EXPECT(proofs.StepOf(Other) == Step::NotTaken && !proofs.Due(Other, 100 * DayMs));
}

// A held proof is due again LapseMarginMs before the bridge's expiry, on the
// model's own clock; one already past it, or as good as, is due at once, and a
// far-off expiry does not overflow the clock.
void HeldProofsLapse() {
	Proofs proofs;
	proofs.Sending(First);
	proofs.Answered(First, HeldForADay, 1000, UnixNow);
	const std::uint64_t lapse = 1000 + DayMs - Proofs::LapseMarginMs;
	EXPECT(!proofs.Due(First, lapse - 1) && proofs.Due(First, lapse));
	proofs.Sending(First);
	proofs.Answered(First, {End::Held, UnixNow + 30}, lapse, UnixNow);
	EXPECT(proofs.StepOf(First) == Step::Proved && proofs.Due(First, lapse));
	proofs.Sending(First);
	proofs.Answered(First, {End::Held, UnixNow - 5}, lapse, UnixNow);
	EXPECT(proofs.Due(First, lapse));
	proofs.Sending(Other);
	proofs.Answered(Other, {End::Held, ~std::uint64_t(0)}, 7, UnixNow);
	EXPECT(!proofs.Due(Other, 7 + 29 * DayMs) && proofs.Due(Other, 7 + 30 * DayMs));
}

// A proof that did not settle waits HoldMs; a refused ticket is never sent
// again this run.
void FailedAndRefused() {
	Proofs proofs;
	proofs.Sending(First);
	proofs.Answered(First, {End::Failed}, 1000, UnixNow);
	EXPECT(proofs.StepOf(First) == Step::Retrying);
	EXPECT(!proofs.Due(First, 1000 + Proofs::HoldMs - 1) && proofs.Due(First, 1000 + Proofs::HoldMs));
	proofs.Sending(First);
	proofs.Answered(First, {End::Refused}, 2000 + Proofs::HoldMs, UnixNow);
	EXPECT(proofs.StepOf(First) == Step::Refused && !proofs.Due(First, 100 * DayMs));
}

// Without Steam nothing is due anywhere, waiting and lapsed proofs included.
void WithoutSteam() {
	Proofs proofs;
	proofs.Sending(First);
	proofs.Answered(First, {End::Failed}, 0, UnixNow);
	proofs.Sending(Other);
	proofs.Answered(Other, {End::Held, UnixNow}, 0, UnixNow);
	proofs.NoTicket();
	EXPECT(!proofs.Due(First, 10 * Proofs::HoldMs) && !proofs.Due(Other, 10 * DayMs) && !proofs.Due(Key{"brg_3", "x"}, 0));
}

// The door refusing a room request for want of an account makes a held
// proof, or a bridge that took none, due again: once for each refusal, never
// in a loop, and not for any other refusal, a refused ticket, a proof on its
// way, a wait after a failure or a run without Steam.
void DoorRefusalsAskAgain() {
	Proofs proofs;
	proofs.Sending(First);
	proofs.Answered(First, HeldForADay, 0, UnixNow);
	for (const char* other : {"room_full", "conduct_required", "discord_required", "discord_too_new", ""}) proofs.RoomRefused(First, other, 10);
	EXPECT(!proofs.Due(First, 10));
	proofs.RoomRefused(First, "steam_required", 10);
	EXPECT(proofs.Due(First, 10));
	// The proof that refusal called for goes; until it is answered, more refusals add none.
	proofs.Sending(First);
	proofs.RoomRefused(First, "account_required", 11);
	EXPECT(!proofs.Due(First, 11) && proofs.StepOf(First) == Step::Sending);
	proofs.Answered(First, HeldForADay, 12, UnixNow);
	EXPECT(!proofs.Due(First, 13));
	proofs.RoomRefused(First, "account_required", 13);
	EXPECT(proofs.Due(First, 13));
	// A bridge that took none is asked again too.
	proofs.Sending(Other);
	proofs.Answered(Other, {End::NotTaken}, 0, UnixNow);
	proofs.RoomRefused(Other, "steam_required", 20);
	EXPECT(proofs.Due(Other, 20));
	// A refused ticket, a failure's wait and a bridge never asked stay as they are.
	Proofs settled;
	const Key refused{"brg_r", "emb1_player1"}, waiting{"brg_w", "emb1_player1"}, unasked{"brg_u", "emb1_player1"};
	settled.Sending(refused);
	settled.Answered(refused, {End::Refused}, 0, UnixNow);
	settled.Sending(waiting);
	settled.Answered(waiting, {End::Failed}, 0, UnixNow);
	for (const auto& key : {refused, waiting, unasked}) settled.RoomRefused(key, "steam_required", 5);
	EXPECT(!settled.Due(refused, 5) && !settled.Due(waiting, 5) && settled.StepOf(unasked) == Step::NotAsked);
	// Without Steam a refusal asks for nothing.
	proofs.NoTicket();
	proofs.RoomRefused(First, "steam_required", 30);
	EXPECT(!proofs.Due(First, 30));
}

// A request after the proof runs at once unless that bridge's proof is in
// flight; then it runs once the proof is answered, however it ended.
void RequestsWaitForAProofInFlight() {
	Proofs proofs;
	std::vector<std::string> ran;
	proofs.After(First, [&] { ran.push_back("before"); });
	EXPECT(ran == std::vector<std::string>{"before"});
	proofs.Sending(First);
	proofs.Sending(Other);
	proofs.After(First, [&] { ran.push_back("create"); });
	proofs.After(First, [&] { ran.push_back("visit"); });
	proofs.After(Other, [&] { ran.push_back("other"); });
	EXPECT(ran.size() == 1);
	// A request that runs may ask for the next one; the proof is no longer in flight, so it runs too.
	proofs.After(First, [&] { ran.push_back("ticket"); proofs.After(First, [&] { ran.push_back("again"); }); });
	proofs.Answered(First, {End::Failed}, 0, UnixNow);
	EXPECT((ran == std::vector<std::string>{"before", "create", "visit", "ticket", "again"}));
	proofs.Answered(Other, HeldForADay, 0, UnixNow);
	EXPECT(ran.back() == "other" && ran.size() == 6);
	// Nothing is left to run twice.
	proofs.Answered(First, HeldForADay, 0, UnixNow);
	EXPECT(ran.size() == 6);
}

// How the helper's answer ends a proof: its two answers (a held one with its
// expiry), the refused ticket, and everything else, an answer that does not
// read included.
void HowAnswersEnd() {
	EXPECT(session::IsTournamentPlayOp("steam_proof"));
	const json account = {{"steam_id", "76561197960265729"}, {"expires_at", UnixNow}};
	const auto held = session::SteamProofEnding(Answer(true, "", {{"proof", "held"}, {"account", account}}));
	EXPECT(held.end == End::Held && held.expiresAt == UnixNow);
	EXPECT(session::SteamProofEnding(Answer(true, "", {{"proof", "not_taken"}})).end == End::NotTaken);
	// A member a later helper adds is ignored.
	EXPECT(session::SteamProofEnding(Answer(true, "", {{"proof", "not_taken"}, {"since", 1u}})).end == End::NotTaken);
	EXPECT(session::SteamProofEnding(Answer(false, TicketRefused)).end == End::Refused);
	for (const char* reason : {"bridge_unreachable", "identity_unavailable", "helper_unavailable", "unavailable", "rate_limited", "not_found"})
		EXPECT_MSG(session::SteamProofEnding(Answer(false, reason)).end == End::Failed, "%s", reason);
	for (const auto& unread : {json{{"proof", "taken"}}, json{{"proof", 1}}, json{{"proof", "held"}},
		json{{"proof", "held"}, {"account", {{"steam_id", "76561197960265729"}}}},
		json{{"proof", "held"}, {"account", {{"steam_id", "76561197960265729"}, {"expires_at", -1}}}},
		json::object(), json::array(), json(nullptr)})
		EXPECT_MSG(session::SteamProofEnding(Answer(true, "", unread)).end == End::Failed, "%s", unread.dump().c_str());
}
}

int main() {
	FirstProofs();
	HeldProofsLapse();
	FailedAndRefused();
	WithoutSteam();
	DoorRefusalsAskAgain();
	RequestsWaitForAProofInFlight();
	HowAnswersEnd();
	if (TEST_FAILURES()) std::printf("%d failure(s)\n", TEST_FAILURES());
	return TEST_EXIT_CODE();
}
