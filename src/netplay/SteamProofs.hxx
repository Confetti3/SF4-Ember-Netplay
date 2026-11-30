#pragma once
// The Steam proof (docs/design/STEAM_PROOF.md, "The game"): when the game hands
// a bridge the account's Steam ticket, and what each answer does. The runtime
// asks Steam and the helper (sf4e/sf4e__NetplayRuntime__SteamProof.cxx); this
// decides, so the rules are tested without either (steam_proofs_test.cxx).
//
// - A proof goes to a bridge, for the Ember ID its session player is, ahead
//   of the first public room request to that bridge in a run. The helper sends
//   it on only when the bridge lists steam.proof.
// - Without Steam (a ticket of no bytes) nothing goes, to any bridge.
// - A create or ticket for that bridge waits while its proof is in flight, so
//   the door never refuses one for a proof still on its way.
// - An account the bridge holds lasts until the proof lapses (the ticket's own
//   expiry, less LapseMarginMs); the next room request after that sends a new
//   one. A bridge that takes none is not asked again. A refused ticket is not
//   sent again that run. Any other end (no answer, a bridge that could not be
//   reached, a locked Ember ID) waits HoldMs before the next request sends it.
// - A room request the door refuses for an account (DoorRefusals) means the
//   bridge no longer holds one: an account held, or none taken, is due again,
//   once for each such refusal. A refused ticket, a run without Steam and a
//   wait after a failure stay as they are.
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace sf4e { namespace netplay { namespace steamproof {

// The helper's code for a ticket the bridge would not take
// (ember_protocol::steam::TICKET_REFUSED).
inline constexpr const char* TicketRefused = "steam_ticket_refused";
// The door's refusals of a room request for want of an account
// (ember_protocol::rooms::STEAM_REQUIRED, ACCOUNT_REQUIRED).
inline constexpr const char* DoorRefusals[] = {"steam_required", "account_required"};

// How a proof ended (session::SteamProofEnding reads it from the helper's
// answer): the bridge holds the account, takes none, refused the ticket, or
// anything else (a failure, no answer, an answer that did not read).
enum class End { Held, NotTaken, Refused, Failed };
struct Ending {
	End end = End::Failed;
	// Held: when the bridge's proof lapses, Unix seconds.
	std::uint64_t expiresAt = 0;
};

// Whom a proof is for: the bridge, and the Ember ID its session player is.
struct Key {
	std::string bridge, emberId;
	bool operator<(const Key& other) const { return std::tie(bridge, emberId) < std::tie(other.bridge, other.emberId); }
	bool operator==(const Key& other) const { return bridge == other.bridge && emberId == other.emberId; }
};

class Proofs {
public:
	// Where the proof to one key stands: not asked this run, in flight, the
	// account held until the proof lapses, none taken, refused, or waiting
	// after a failure.
	enum class Step { NotAsked, Sending, Proved, NotTaken, Refused, Retrying };
	static constexpr std::uint64_t HoldMs = 60000;
	// A held proof is sent again this long before it lapses, so a room request
	// on its way as it lapses is not refused.
	static constexpr std::uint64_t LapseMarginMs = 60000;
	static constexpr std::uint64_t MaxLastsSeconds = 30ull * 24 * 3600;
	using Then = std::function<void()>;

	Step StepOf(const Key& key) const {
		const auto found = steps_.find(key);
		return found == steps_.end() ? Step::NotAsked : found->second.step;
	}

	// A proof is to go to `key` at `nowMs`: Steam has not been found without a
	// ticket, and it was not asked this run, or its time to go again has come.
	bool Due(const Key& key, std::uint64_t nowMs) const {
		if (noTicket_) return false;
		const auto found = steps_.find(key);
		return found == steps_.end() || nowMs >= found->second.dueAt;
	}

	// Steam gave no ticket: this run is without Steam, and nothing goes.
	void NoTicket() { noTicket_ = true; }

	// The proof to `key` went to the helper.
	void Sending(const Key& key) { steps_[key] = {Step::Sending, Never}; }

	// The helper's answer to the proof to `key`, at `nowMs` on this model's
	// clock and `unixNow` on the bridge's, and what waited on it runs.
	void Answered(const Key& key, const Ending& ending, std::uint64_t nowMs, std::uint64_t unixNow) {
		auto& entry = steps_[key];
		switch (ending.end) {
		case End::Held: {
			// A ticket lasts 21 days; a longer life is cut to MaxLastsSeconds, so the sum never overflows.
			const std::uint64_t seconds = ending.expiresAt > unixNow ? ending.expiresAt - unixNow : 0;
			const std::uint64_t lastsMs = (seconds < MaxLastsSeconds ? seconds : MaxLastsSeconds) * 1000;
			entry = {Step::Proved, nowMs + (lastsMs > LapseMarginMs ? lastsMs - LapseMarginMs : 0)};
			break;
		}
		case End::NotTaken: entry = {Step::NotTaken, Never}; break;
		case End::Refused: entry = {Step::Refused, Never}; break;
		case End::Failed: entry = {Step::Retrying, nowMs + HoldMs}; break;
		}
		std::vector<Then> ready;
		for (auto waiting = waiting_.begin(); waiting != waiting_.end();) {
			if (waiting->first == key) {
				ready.push_back(std::move(waiting->second));
				waiting = waiting_.erase(waiting);
			} else {
				++waiting;
			}
		}
		for (auto& then : ready) then();
	}

	// A room request to `key`'s bridge was refused with `failure` at `nowMs`.
	void RoomRefused(const Key& key, const std::string& failure, std::uint64_t nowMs) {
		bool account = false;
		for (const char* refusal : DoorRefusals) account = account || failure == refusal;
		const auto found = steps_.find(key);
		if (!account || found == steps_.end()) return;
		auto& entry = found->second;
		if (entry.step == Step::Proved || entry.step == Step::NotTaken) entry.dueAt = nowMs;
	}

	// `then` runs now, or once the proof to `key` in flight is answered.
	void After(const Key& key, Then then) {
		if (StepOf(key) == Step::Sending) waiting_.emplace_back(key, std::move(then));
		else then();
	}

private:
	static constexpr std::uint64_t Never = (std::numeric_limits<std::uint64_t>::max)();
	struct Entry {
		Step step = Step::NotAsked;
		// When a proof is due again on this model's clock; Never for none.
		std::uint64_t dueAt = Never;
	};
	std::map<Key, Entry> steps_;
	std::vector<std::pair<Key, Then>> waiting_;
	bool noTicket_ = false;
};

} } }
