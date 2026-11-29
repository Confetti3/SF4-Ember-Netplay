// The Steam proof's rules (netplay/SteamProofs.hxx): once each run to a bridge
// for an Ember ID, nothing without Steam, a hold after a failure, a refused
// ticket kept refused, and the room requests that wait for a proof in flight;
// and how the helper's steam_proof answer reads (session/TournamentAnswers).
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

session::TournamentAnswer Answered(bool ok, const char* reason, json data = nullptr) {
	session::TournamentAnswer answer;
	answer.requestId = 7;
	answer.op = "steam_proof";
	answer.ok = ok;
	answer.reason = reason;
	answer.data = std::move(data);
	return answer;
}

// Each bridge is asked once a run, whatever the bridge answered.
void OncePerRun() {
	Proofs proofs;
	EXPECT(proofs.StepOf(First) == Step::NotAsked && proofs.Due(First, 0));
	proofs.Sending(First);
	EXPECT(proofs.StepOf(First) == Step::Sending && !proofs.Due(First, 0));
	proofs.Answered(First, End::Held, 5);
	EXPECT(proofs.StepOf(First) == Step::Sent && !proofs.Due(First, 10 * Proofs::HoldMs));
	// Another bridge, and another Ember ID on the same bridge, are asked on their own.
	EXPECT(proofs.Due(Other, 5) && proofs.Due(Key{"brg_1", "emb1_player2"}, 5));
	proofs.Sending(Other);
	proofs.Answered(Other, End::NotTaken, 6);
	EXPECT(proofs.StepOf(Other) == Step::Sent && !proofs.Due(Other, 10 * Proofs::HoldMs));
}

// A proof that did not settle is held for HoldMs and then due again; a refused
// ticket is never sent again this run.
void HeldAndRefused() {
	Proofs proofs;
	proofs.Sending(First);
	proofs.Answered(First, End::Failed, 1000);
	EXPECT(proofs.StepOf(First) == Step::HeldUntil);
	EXPECT(!proofs.Due(First, 1000 + Proofs::HoldMs - 1) && proofs.Due(First, 1000 + Proofs::HoldMs));
	proofs.Sending(First);
	proofs.Answered(First, End::Refused, 2000 + Proofs::HoldMs);
	EXPECT(proofs.StepOf(First) == Step::Refused && !proofs.Due(First, 100 * Proofs::HoldMs));
}

// Without Steam nothing is due anywhere, held proofs included.
void WithoutSteam() {
	Proofs proofs;
	proofs.Sending(First);
	proofs.Answered(First, End::Failed, 0);
	proofs.NoTicket();
	EXPECT(!proofs.Due(First, 10 * Proofs::HoldMs) && !proofs.Due(Other, 0));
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
	proofs.Answered(First, End::Failed, 0);
	EXPECT((ran == std::vector<std::string>{"before", "create", "visit", "ticket", "again"}));
	proofs.Answered(Other, End::Held, 0);
	EXPECT(ran.back() == "other" && ran.size() == 6);
	// Nothing is left to run twice.
	proofs.Answered(First, End::Held, 0);
	EXPECT(ran.size() == 6);
}

// How the helper's answer ends a proof: its two answers, the refused ticket,
// and everything else, an answer that does not read included.
void HowAnswersEnd() {
	EXPECT(session::IsTournamentPlayOp("steam_proof"));
	const json account = {{"steam_id", "76561197960265729"}, {"expires_at", 1900000000u}};
	EXPECT(session::SteamProofEnd(Answered(true, "", {{"proof", "held"}, {"account", account}})) == End::Held);
	EXPECT(session::SteamProofEnd(Answered(true, "", {{"proof", "not_taken"}})) == End::NotTaken);
	// A member a later helper adds is ignored.
	EXPECT(session::SteamProofEnd(Answered(true, "", {{"proof", "not_taken"}, {"since", 1u}})) == End::NotTaken);
	EXPECT(session::SteamProofEnd(Answered(false, TicketRefused)) == End::Refused);
	for (const char* reason : {"bridge_unreachable", "identity_unavailable", "helper_unavailable", "unavailable", "forbidden"})
		EXPECT_MSG(session::SteamProofEnd(Answered(false, reason)) == End::Failed, "%s", reason);
	for (const auto& unread : {json{{"proof", "taken"}}, json{{"proof", 1}}, json::object(), json::array(), json(nullptr)})
		EXPECT_MSG(session::SteamProofEnd(Answered(true, "", unread)) == End::Failed, "%s", unread.dump().c_str());
}
}

int main() {
	OncePerRun();
	HeldAndRefused();
	WithoutSteam();
	RequestsWaitForAProofInFlight();
	HowAnswersEnd();
	if (TEST_FAILURES()) std::printf("%d failure(s)\n", TEST_FAILURES());
	return TEST_EXIT_CODE();
}
