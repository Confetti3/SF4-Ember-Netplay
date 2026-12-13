#pragma once
// A player's report of another member of a public room (docs/design/MODERATION.md,
// "Who was in a room, finding a player, reports"): who can be reported, the
// reasons a report gives, the one report in flight and what its answer means.
// The member's Report page asks and says (ui/ApplicationShell__Report.cxx); this
// decides, so the rules are tested without a shell (player_reports_test.cxx).
//
// - Only another member of a public room whose bridge takes reports can be
//   reported, by the card token their ticket carried.
// - A reason is asked about before anything goes. One report is in flight at
//   a time; one that is not answered in AnswerSeconds could not be sent.
// - A report the bridge took is kept for the rest of the run: the same member
//   in the same room is already reported, and nothing goes again.
#include "Moderation.hxx"
#include "TournamentStatus.hxx"
#include "../session/RoomTypes.hxx"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <utility>

namespace sf4e { namespace netplay { namespace reports {
using moderation::ReportReason;

// Each reason in the order the page lists it: the word the bridge reads
// (ember_protocol::moderation::ReasonCode), the row's label, and the question
// that asks before the report goes ("Report {0} for hate speech?").
struct ReasonWords {
	ReportReason reason;
	const char* wire;
	const char* label;
	const char* question;
};
inline constexpr ReasonWords Reasons[] = {
	{ReportReason::Hate, "hate", "report.reason.hate", "report.confirm.hate"},
	{ReportReason::Harassment, "harassment", "report.reason.harassment", "report.confirm.harassment"},
	{ReportReason::Name, "name", "report.reason.name", "report.confirm.name"},
	{ReportReason::Spam, "spam", "report.reason.spam", "report.confirm.spam"},
	{ReportReason::Cheating, "cheating", "report.reason.cheating", "report.confirm.cheating"},
	{ReportReason::Other, "other", "report.reason.other", "report.confirm.other"},
};
// The table lists the reasons in their enum's order, so a reason is its index.
constexpr bool ReasonsInOrder() {
	for (std::size_t i = 0; i < std::size(Reasons); ++i)
		if (static_cast<std::size_t>(Reasons[i].reason) != i) return false;
	return std::size(Reasons) == static_cast<std::size_t>(ReportReason::Other) + 1;
}
static_assert(ReasonsInOrder(), "reports::Reasons must list every ReportReason in its order");
inline const ReasonWords& WordsOf(ReportReason reason) { return Reasons[static_cast<std::size_t>(reason)]; }

// The helper's codes a report's answer is told apart by: the room did not admit
// both players in the last two hours (ember_protocol::moderation_people::NOT_TOGETHER),
// and the reporter's ten a day are spent.
inline constexpr const char* NotTogether = "not_together";
inline constexpr const char* RateLimited = "rate_limited";

// How a report ended, as the player is told: sent, or already sent this run;
// refused because the two did not share the room lately, or for today's limit;
// or not sent for any other reason (a bridge without the route, a card it
// cannot name a player by, no answer).
enum class Outcome { Sent, Already, NotTogether, Limited, Failed };
struct OutcomeWords {
	Outcome outcome;
	const char* text;
	// The bridge has the report: said as done, not as a failure.
	bool taken;
};
inline constexpr OutcomeWords Outcomes[] = {
	{Outcome::Sent, "report.sent", true},
	{Outcome::Already, "report.already", true},
	{Outcome::NotTogether, "report.not_together", false},
	{Outcome::Limited, "report.limited", false},
	{Outcome::Failed, "report.failed", false},
};
constexpr bool OutcomesInOrder() {
	for (std::size_t i = 0; i < std::size(Outcomes); ++i)
		if (static_cast<std::size_t>(Outcomes[i].outcome) != i) return false;
	return std::size(Outcomes) == static_cast<std::size_t>(Outcome::Failed) + 1;
}
static_assert(OutcomesInOrder(), "reports::Outcomes must list every Outcome in its order");
inline const OutcomeWords& WordsOf(Outcome outcome) { return Outcomes[static_cast<std::size_t>(outcome)]; }

// What an answer's failure means; empty is a report the bridge took.
inline Outcome OutcomeOf(const std::string& failure) {
	if (failure.empty()) return Outcome::Sent;
	if (failure == NotTogether) return Outcome::NotTogether;
	if (failure == RateLimited) return Outcome::Limited;
	return Outcome::Failed;
}

// The public room a report names: the service it came from and its id.
struct Room {
	std::string bridge, roomId;
};

// Who a report is about: the room, the member's card token as their ticket
// carried it, and their room name, which the page and its question show.
struct Target {
	Room room;
	CardToken card;
	std::string name;
};

// `member` of `snapshot`, the room this PC is in, as a report names them. None
// for this player, for a member whose ticket carried no card, and in a room that
// is not a public one whose bridge takes reports (`listed` none).
inline std::optional<Target> TargetOf(const std::optional<Room>& listed, const room::Snapshot& snapshot, const room::Member& member) {
	if (!listed || !snapshot.serverOwned || member.id == snapshot.localMember || !member.card.Present()) return std::nullopt;
	return Target{*listed, member.card, member.name};
}

class Reporter {
public:
	using Send = std::function<bool(tournament::Command)>;
	// As long as ModerationGate waits for its answers.
	static constexpr double AnswerSeconds = 65;

	// The page opens on `target`, which it reports until it opens on another.
	// A question still open about someone else is dropped.
	void Open(Target target) {
		target_ = std::move(target);
		asked_.reset();
	}
	const Target* Opened() const { return target_ ? &*target_ : nullptr; }
	// A report waits to go or for its answer: no reason can be chosen.
	bool Sending() const { return flight_.has_value(); }
	// The reason last asked about, until it is confirmed or the page opens on someone.
	std::optional<ReportReason> Asked() const { return asked_ ? std::optional<ReportReason>(asked_->reason) : std::nullopt; }
	bool Reported(const Target& target) const { return reported_.count(KeyOf(target)) != 0; }

	// The player chose `reason` for the member the page is on: true when it is
	// to be asked about (Asked). A member already reported in this room is said
	// so instead (TakeOutcome); nothing is asked while a report is in flight.
	// A question declined (its Cancel, or Back) sends nothing and is replaced
	// by the next one.
	bool Choose(ReportReason reason) {
		if (!target_ || flight_) return false;
		if (Reported(*target_)) { Say(Outcome::Already); return false; }
		asked_ = Flight{*target_, reason};
		return true;
	}
	// The question's Report: the report asked about goes on the next Update.
	void Confirm() {
		if (!asked_ || flight_) return;
		flight_ = std::move(asked_);
		asked_.reset();
	}

	// Every frame: sends the report confirmed, under an identity past every one
	// `answer` was given, so no earlier answer passes for its own; takes its
	// answer; and gives up on one left unanswered for AnswerSeconds.
	void Update(const moderation::ReportAnswer& answer, double now, const Send& send) {
		if (!flight_) return;
		if (!flight_->request) {
			tournament::Command command;
			command.op = tournament::Command::Op::PlayerReport;
			command.bridgeId = flight_->target.room.bridge;
			command.roomId = flight_->target.room.roomId;
			command.card = flight_->target.card.ToString();
			command.reason = flight_->reason;
			lastRequest_ = (std::max)(lastRequest_, answer.request) + 1;
			command.request = lastRequest_;
			if (!send(std::move(command))) { Finish(Outcome::Failed); return; }
			flight_->request = lastRequest_;
			flight_->sentAt = now;
			return;
		}
		if (answer.request != flight_->request) {
			if (now - flight_->sentAt > AnswerSeconds) Finish(Outcome::Failed);
			return;
		}
		Finish(OutcomeOf(answer.failure));
	}
	// How the last report ended, once.
	std::optional<Outcome> TakeOutcome() {
		auto outcome = outcome_;
		outcome_.reset();
		return outcome;
	}

private:
	// A report asked about or confirmed: whom, why, and once sent its identity and when it went.
	struct Flight {
		Target target;
		ReportReason reason = ReportReason::Other;
		std::uint64_t request = 0;
		double sentAt = 0;
	};
	using Key = std::pair<std::string, std::string>;
	static Key KeyOf(const Target& target) { return {target.room.roomId, target.card.ToString()}; }
	void Say(Outcome outcome) { outcome_ = outcome; }
	void Finish(Outcome outcome) {
		if (outcome == Outcome::Sent) reported_.insert(KeyOf(flight_->target));
		flight_.reset();
		Say(outcome);
	}

	std::optional<Target> target_;
	std::optional<Flight> asked_, flight_;
	std::optional<Outcome> outcome_;
	// The members reported this run: the room's id and their card token.
	std::set<Key> reported_;
	std::uint64_t lastRequest_ = 0;
};

} } }
