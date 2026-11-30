// A player's report of another member of a public room (netplay/PlayerReports.hxx):
// who can be reported, the one table of reasons, the report in flight and its
// identity, how each answer reads, the wait that gives up, and a member already
// reported in the room.
#include "../netplay/PlayerReports.hxx"

#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "test_support.hxx"

using namespace sf4e;
using namespace sf4e::netplay::reports;
using sf4e::netplay::moderation::ReportAnswer;
using Command = sf4e::netplay::tournament::Command;

namespace {
const Room Listed{"brg_1", "0123456789abcdef0123456789abcdef"};

room::Member MemberOf(room::MemberId id, const char* card) {
	room::Member member;
	member.id = id;
	member.name = "Player " + std::to_string(id);
	if (*card) member.card = CardToken::Parsed(card);
	return member;
}

// A public room this player (member 1) is in, with Player 2, who has a card, and Player 3, who has none.
room::Snapshot PublicRoom() {
	room::Snapshot snapshot;
	snapshot.serverOwned = true;
	snapshot.localMember = 1;
	snapshot.members = {MemberOf(1, "c1.player_1"), MemberOf(2, "c1.player_2"), MemberOf(3, "")};
	return snapshot;
}

// What a reporter sent: every command, and whether the next one is taken.
struct Sent {
	std::vector<Command> commands;
	bool take = true;
	Reporter::Send send() {
		return [this](Command command) {
			if (!take) return false;
			commands.push_back(std::move(command));
			return true;
		};
	}
};

Reporter OpenOn(const room::Snapshot& snapshot, room::MemberId member) {
	Reporter reporter;
	const auto target = TargetOf(Listed, snapshot, snapshot.members[member - 1]);
	CHECK(target.has_value());
	reporter.Open(*target);
	return reporter;
}

// Only another member of a public room whose bridge takes reports, with a card.
void WhoCanBeReported() {
	const auto snapshot = PublicRoom();
	const auto other = TargetOf(Listed, snapshot, snapshot.members[1]);
	EXPECT(other && other->card.ToString() == "c1.player_2" && other->name == "Player 2" &&
		other->room.bridge == "brg_1" && other->room.roomId == Listed.roomId);
	EXPECT(!TargetOf(Listed, snapshot, snapshot.members[0]));
	EXPECT(!TargetOf(Listed, snapshot, snapshot.members[2]));
	EXPECT(!TargetOf(std::nullopt, snapshot, snapshot.members[1]));
	auto privateRoom = snapshot;
	privateRoom.serverOwned = false;
	EXPECT(!TargetOf(Listed, privateRoom, privateRoom.members[1]));
}

// One table: every reason once, in the page's order, with the bridge's word and its own words.
void ReasonTable() {
	const char* const words[] = {"hate", "harassment", "name", "spam", "cheating", "other"};
	EXPECT(std::size(Reasons) == std::size(words));
	std::set<std::string> labels, questions;
	for (std::size_t i = 0; i < std::size(Reasons); ++i) {
		const auto& reason = Reasons[i];
		EXPECT(std::strcmp(reason.wire, words[i]) == 0);
		EXPECT(&WordsOf(reason.reason) == &reason);
		EXPECT(std::string(reason.label).compare(0, 14, "report.reason.") == 0);
		EXPECT(std::string(reason.question).compare(0, 15, "report.confirm.") == 0);
		labels.insert(reason.label);
		questions.insert(reason.question);
	}
	EXPECT(labels.size() == std::size(Reasons) && questions.size() == std::size(Reasons));
}

// Each answer reads as the player is told it; only a report the bridge has is taken.
void HowReportsEnd() {
	EXPECT(OutcomeOf("") == Outcome::Sent);
	EXPECT(OutcomeOf("not_together") == Outcome::NotTogether);
	EXPECT(OutcomeOf("rate_limited") == Outcome::Limited);
	for (const char* failure : {"moderation_unavailable", "invalid_request", "unavailable", "helper_unavailable", "http_502", "forbidden"})
		EXPECT(OutcomeOf(failure) == Outcome::Failed);
	EXPECT(WordsOf(Outcome::Sent).taken && WordsOf(Outcome::Already).taken);
	EXPECT(!WordsOf(Outcome::NotTogether).taken && !WordsOf(Outcome::Limited).taken && !WordsOf(Outcome::Failed).taken);
	EXPECT(std::strcmp(WordsOf(Outcome::Sent).text, "report.sent") == 0 && std::strcmp(WordsOf(Outcome::Failed).text, "report.failed") == 0);
}

// A reason is asked about and goes only once confirmed, as the member's card token, the room and the
// reason's word, under an identity past every one answered; while it is in flight nothing else is asked.
void OneReportInFlight() {
	const auto snapshot = PublicRoom();
	auto reporter = OpenOn(snapshot, 2);
	Sent sent;
	ReportAnswer answer{41, {}};
	EXPECT(reporter.Choose(netplay::moderation::ReportReason::Spam) && reporter.Asked() == netplay::moderation::ReportReason::Spam);
	reporter.Update(answer, 0, sent.send());
	EXPECT(sent.commands.empty() && !reporter.Sending());
	reporter.Confirm();
	EXPECT(reporter.Sending());
	reporter.Update(answer, 1, sent.send());
	EXPECT(sent.commands.size() == 1);
	const auto& command = sent.commands.back();
	EXPECT(command.op == Command::Op::PlayerReport && command.bridgeId == "brg_1" && command.roomId == Listed.roomId &&
		command.card == "c1.player_2" && command.reason == netplay::moderation::ReportReason::Spam && command.request == 42);
	EXPECT(!reporter.Choose(netplay::moderation::ReportReason::Hate));
	// An answer to another request is not this one's.
	reporter.Update(ReportAnswer{41, "not_together"}, 2, sent.send());
	EXPECT(reporter.Sending() && !reporter.TakeOutcome());
	reporter.Update(ReportAnswer{42, "not_together"}, 3, sent.send());
	EXPECT(!reporter.Sending() && reporter.TakeOutcome() == Outcome::NotTogether && !reporter.TakeOutcome());
	// Refused, the member can be reported again, under a newer identity.
	EXPECT(reporter.Choose(netplay::moderation::ReportReason::Hate));
	reporter.Confirm();
	reporter.Update(ReportAnswer{42, "not_together"}, 4, sent.send());
	EXPECT(sent.commands.size() == 2 && sent.commands.back().request == 43 && sent.commands.back().reason == netplay::moderation::ReportReason::Hate);
	reporter.Update(ReportAnswer{43, "rate_limited"}, 5, sent.send());
	EXPECT(reporter.TakeOutcome() == Outcome::Limited);
	// Confirming with nothing asked sends nothing.
	reporter.Confirm();
	reporter.Update(ReportAnswer{43, {}}, 6, sent.send());
	EXPECT(sent.commands.size() == 2 && !reporter.Sending());
}

// A report the queue would not take, or one nobody answered in AnswerSeconds, could not be sent.
void NotSent() {
	const auto snapshot = PublicRoom();
	auto reporter = OpenOn(snapshot, 2);
	Sent sent;
	sent.take = false;
	reporter.Choose(netplay::moderation::ReportReason::Cheating);
	reporter.Confirm();
	reporter.Update({}, 0, sent.send());
	EXPECT(!reporter.Sending() && reporter.TakeOutcome() == Outcome::Failed);
	sent.take = true;
	reporter.Choose(netplay::moderation::ReportReason::Cheating);
	reporter.Confirm();
	reporter.Update({}, 10, sent.send());
	reporter.Update({}, 10 + Reporter::AnswerSeconds, sent.send());
	EXPECT(reporter.Sending() && !reporter.TakeOutcome());
	reporter.Update({}, 10.5 + Reporter::AnswerSeconds, sent.send());
	EXPECT(!reporter.Sending() && reporter.TakeOutcome() == Outcome::Failed);
	// The answer that comes after it gave up is nobody's.
	reporter.Update(ReportAnswer{sent.commands.back().request, {}}, 80, sent.send());
	EXPECT(!reporter.TakeOutcome() && !reporter.Reported(*reporter.Opened()));
}

// Taken, the member is reported in this room: choosing again says so and sends nothing. Another
// member, or the same card in another room, is not.
void AlreadyReported() {
	const auto snapshot = PublicRoom();
	auto reporter = OpenOn(snapshot, 2);
	Sent sent;
	reporter.Choose(netplay::moderation::ReportReason::Name);
	reporter.Confirm();
	reporter.Update({}, 0, sent.send());
	reporter.Update(ReportAnswer{sent.commands.back().request, {}}, 1, sent.send());
	EXPECT(reporter.TakeOutcome() == Outcome::Sent && reporter.Reported(*reporter.Opened()));
	EXPECT(!reporter.Choose(netplay::moderation::ReportReason::Other) && reporter.TakeOutcome() == Outcome::Already);
	reporter.Update(ReportAnswer{sent.commands.back().request, {}}, 2, sent.send());
	EXPECT(sent.commands.size() == 1);
	auto otherRoom = *TargetOf(Room{"brg_1", "fedcba9876543210fedcba9876543210"}, snapshot, snapshot.members[1]);
	EXPECT(!reporter.Reported(otherRoom));
	reporter.Open(otherRoom);
	EXPECT(reporter.Choose(netplay::moderation::ReportReason::Other));
	// Opening the page on someone drops the question it had.
	reporter.Open(*TargetOf(Listed, snapshot, snapshot.members[1]));
	EXPECT(!reporter.Asked());
	reporter.Confirm();
	reporter.Update({}, 3, sent.send());
	EXPECT(sent.commands.size() == 1 && !reporter.Sending());
}
}

int main() {
	WhoCanBeReported();
	ReasonTable();
	HowReportsEnd();
	OneReportInFlight();
	NotSent();
	AlreadyReported();
	if (TEST_FAILURES()) std::printf("%d failure(s)\n", TEST_FAILURES());
	return TEST_EXIT_CODE();
}
