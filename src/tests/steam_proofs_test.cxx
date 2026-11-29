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
const char* const Account = "76561197960265729";

Answer Held() {
	Answer answer;
	answer.kind = Answer::Kind::Held;
	answer.account = SteamId::Parsed(Account);
	answer.expiresAt = 1900000000;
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

void HowAnswersEnd() {
	EXPECT(EndOf("", Held()) == End::Held);
	EXPECT(EndOf("", Answer{}) == End::NotTaken);
	EXPECT(EndOf(TicketRefused, std::nullopt) == End::Refused);
	EXPECT(EndOf("bridge_unreachable", std::nullopt) == End::Failed);
	EXPECT(EndOf("identity_unavailable", std::nullopt) == End::Failed);
	// An answer that did not decode settles nothing.
	EXPECT(EndOf("", std::nullopt) == End::Failed);
}

void Decoding() {
	EXPECT(session::IsTournamentPlayOp("steam_proof"));
	const auto held = session::DecodeSteamProof({{"proof", "held"}, {"account", {{"steam_id", Account}, {"expires_at", 1900000000u}}}});
	EXPECT(held && held->kind == Answer::Kind::Held && held->account.ToString() == Account && held->expiresAt == 1900000000u);
	const auto none = session::DecodeSteamProof({{"proof", "not_taken"}});
	EXPECT(none && none->kind == Answer::Kind::NotTaken && !none->account.Present());
	// A member a later helper adds is ignored.
	EXPECT(session::DecodeSteamProof({{"proof", "not_taken"}, {"since", 1u}}));
	for (const auto& bad : {json{{"proof", "taken"}}, json{{"proof", "held"}}, json{{"proof", 1}}, json::object(),
		json{{"proof", "held"}, {"account", {{"steam_id", "76561197960265728"}, {"expires_at", 1u}}}},
		json{{"proof", "held"}, {"account", {{"steam_id", Account}, {"expires_at", -1}}}},
		json{{"proof", "held"}, {"account", {{"steam_id", Account}}}}, json::array(), json(nullptr)})
		EXPECT_MSG(!session::DecodeSteamProof(bad), "%s", bad.dump().c_str());
}
}

int main() {
	OncePerRun();
	HeldAndRefused();
	WithoutSteam();
	RequestsWaitForAProofInFlight();
	HowAnswersEnd();
	Decoding();
	if (TEST_FAILURES()) std::printf("%d failure(s)\n", TEST_FAILURES());
	return TEST_EXIT_CODE();
}
