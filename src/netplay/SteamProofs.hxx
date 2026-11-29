#pragma once
// The Steam proof (docs/design/STEAM_PROOF.md, "The game"): when the game hands
// a bridge the account's Steam ticket, and what each answer does. The runtime
// asks Steam and the helper (sf4e/sf4e__NetplayRuntime__SteamProof.cxx); this
// decides, so the rules are tested without either (steam_proofs_test.cxx).
//
// - A proof goes once each run to a bridge, for the Ember ID its session
//   player is, ahead of the first public room request to that bridge. The
//   helper sends it on only when the bridge lists steam.proof.
// - Without Steam (a ticket of no bytes) nothing goes, to any bridge.
// - A create or ticket for that bridge waits while its proof is in flight, so
//   the door never refuses one for a proof still on its way.
// - The bridge's answer settles it for the run: the account it holds, that it
//   takes none, or a refused ticket. Any other end (no answer, a bridge that
//   could not be reached, a locked Ember ID) holds it for HoldMs, after which
//   the next room request to that bridge sends it again.
#include "../common/SteamId.hxx"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace sf4e { namespace netplay { namespace steamproof {

// The helper's code for a ticket the bridge would not take
// (ember_protocol::steam::TICKET_REFUSED).
inline constexpr const char* TicketRefused = "steam_ticket_refused";

// What a bridge answered a proof (the helper's steam_proof answer): the
// account it now holds and when the proof lapses (Unix seconds), or that it
// takes none.
struct Answer {
	enum class Kind { Held, NotTaken } kind = Kind::NotTaken;
	SteamId account;
	std::uint64_t expiresAt = 0;
};

// How a proof ended: the account held, none taken, the ticket refused, or
// anything else (`failure` the helper's code, or an answer that did not decode).
enum class End { Held, NotTaken, Refused, Failed };
inline End EndOf(const std::string& failure, const std::optional<Answer>& answer) {
	if (failure == TicketRefused) return End::Refused;
	if (!failure.empty() || !answer) return End::Failed;
	return answer->kind == Answer::Kind::Held ? End::Held : End::NotTaken;
}

// Whom a proof is for: the bridge, and the Ember ID its session player is.
struct Key {
	std::string bridge, emberId;
	bool operator<(const Key& other) const { return std::tie(bridge, emberId) < std::tie(other.bridge, other.emberId); }
	bool operator==(const Key& other) const { return bridge == other.bridge && emberId == other.emberId; }
};

class Proofs {
public:
	// Where the proof to one key stands: not asked this run, in flight, settled
	// by the bridge's answer, held until a time after another end, or refused.
	enum class Step { NotAsked, Sending, Sent, HeldUntil, Refused };
	static constexpr std::uint64_t HoldMs = 60000;
	using Then = std::function<void()>;

	Step StepOf(const Key& key) const {
		const auto found = steps_.find(key);
		return found == steps_.end() ? Step::NotAsked : found->second.step;
	}

	// A proof is to go to `key` now: Steam has not been found without a
	// ticket, and it was not asked this run or its hold is over.
	bool Due(const Key& key, std::uint64_t nowMs) const {
		if (noTicket_) return false;
		const auto found = steps_.find(key);
		if (found == steps_.end()) return true;
		return found->second.step == Step::HeldUntil && nowMs >= found->second.until;
	}

	// Steam gave no ticket: this run is without Steam, and nothing goes.
	void NoTicket() { noTicket_ = true; }

	// The proof to `key` went to the helper.
	void Sending(const Key& key) { steps_[key] = {Step::Sending, 0}; }

	// The helper's answer to the proof to `key`, and what waited on it runs.
	void Answered(const Key& key, End end, std::uint64_t nowMs) {
		auto& entry = steps_[key];
		switch (end) {
		case End::Held:
		case End::NotTaken: entry = {Step::Sent, 0}; break;
		case End::Refused: entry = {Step::Refused, 0}; break;
		case End::Failed: entry = {Step::HeldUntil, nowMs + HoldMs}; break;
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

	// `then` runs now, or once the proof to `key` in flight is answered.
	void After(const Key& key, Then then) {
		if (StepOf(key) == Step::Sending) waiting_.emplace_back(key, std::move(then));
		else then();
	}

private:
	struct Entry {
		Step step = Step::NotAsked;
		std::uint64_t until = 0;
	};
	std::map<Key, Entry> steps_;
	std::vector<std::pair<Key, Then>> waiting_;
	bool noTicket_ = false;
};

} } }
