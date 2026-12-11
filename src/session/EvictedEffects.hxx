#pragma once
// What this PC knows of the committed effects its applied journal has let go.
// The effect gate authenticates a copy of a committed effect against the
// journal of the checkpoint applied here (IrohRoom::CommitGate), and that
// journal is bounded (SessionRecovery.hxx). The leader's live copies and the
// checkpoints travel apart, so a live copy can reach this PC long after its
// envelope left the journal. Each activation hands this ledger the journal it
// replaces and the one it applies, and the ledger answers for such a copy:
//  - Owed: an envelope for this PC that an activation let go before any copy
//    of it was delivered here (a private grant, or an effect whose live copy or
//    replay was still queued). Its first copy is delivered; then it is settled.
//  - Late: an effect a journal applied here held, not owed: delivered here
//    already, live or by its replay, or never this PC's. Its copy is dropped.
//  - Lost: an effect no journal applied here held. This PC never had its
//    envelope and cannot authenticate the copy, so the room fails by name.
//
// Which commits' effects a journal applied here held. An activation one commit
// past the last applied holds that commit's effects (compaction does not take a
// commit's own non-state effects with it). An activation that jumps, the first
// one, or one past commits that were skipped (RoomRecoveryRuntime discards
// commits from before this member's admission, and ones a server-owned room has
// moved past) or never sent, holds of the commits it jumps over only what its
// journal still has: the ledger keeps those ids, for the last MaximumJumps
// jumps. An effect of a commit before the oldest jump kept is Lost, as it was
// before the ledger kept anything (the parked copies of a member whose first
// checkpoint came too late, GuaranteedEffectEnvelopes).
//
// Owed room state goes once the journal holds a newer one (Replaceable), and an
// owed effect for an identity this PC no longer holds goes with that identity:
// neither copy would be delivered. An owed effect whose copy never comes (a
// grant the leader never sent live) stays; past MaximumOwed the oldest go, and
// a copy that comes for one after that is Late.
#include "SessionRecovery.hxx"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace sf4e { namespace session {

// This PC's recipients in an applied commit: member and authenticated endpoint.
using EffectRecipients = std::map<room::MemberId, room::ConnectionRef>;

// Whether `effect` is addressed to one of `recipients`: its member, at the
// endpoint this PC holds for it.
inline bool AddressedTo(const EffectRecipients& recipients, const EffectEnvelope& effect) {
	const auto recipient = recipients.find(effect.recipient);
	return recipient != recipients.end() && recipient->second == effect.endpoint;
}

class EvictedEffects {
public:
	// Effects by term and sequence, as IrohRoom keeps the ones delivered here.
	using EffectIds = std::set<std::pair<std::uint64_t, std::uint64_t>>;
	// One applied journal's worth.
	static constexpr std::size_t MaximumOwed = MaxEffectJournalEntries;
	// Jumps happen at admission and at the rare skipped commit.
	static constexpr std::size_t MaximumJumps = 8;

	// An activation: `next`, the journal of commit `revision`, replaces
	// `previous`. `recipients` are this PC's in that commit and `delivered` the
	// effects delivered here so far. Returns how many of the oldest owed effects
	// went past MaximumOwed.
	std::size_t Activate(const std::vector<EffectEnvelope>& previous, const std::vector<EffectEnvelope>& next,
		std::uint64_t revision, const EffectRecipients& recipients, const EffectIds& delivered) {
		if (revision > applied_ + 1) RememberJump(next, revision);
		applied_ = (std::max)(applied_, revision);
		owed_.erase(std::remove_if(owed_.begin(), owed_.end(), [&](const EffectEnvelope& effect) {
			return !AddressedTo(recipients, effect) || Replaceable(effect, next);
		}), owed_.end());
		for (const auto& effect : previous) {
			if (!AddressedTo(recipients, effect) || delivered.count({effect.term, effect.sequence}) ||
				std::find(next.begin(), next.end(), effect) != next.end() || Replaceable(effect, next)) continue;
			// The envelope is all a copy is checked against.
			owed_.push_back(effect);
			owed_.back().publicPayload = nullptr;
		}
		const auto over = owed_.size() > MaximumOwed ? owed_.size() - MaximumOwed : 0;
		owed_.erase(owed_.begin(), owed_.begin() + static_cast<std::ptrdiff_t>(over));
		return over;
	}

	// Whether `token`'s effect is owed here: the gate delivers its copy.
	bool Owes(const EffectEnvelope& token) const {
		return std::find(owed_.begin(), owed_.end(), token) != owed_.end();
	}

	// For a copy of a committed effect that neither the applied journal nor the
	// owed set holds: true when a journal applied here held it (Late), false
	// when none did (Lost).
	bool Late(const EffectEnvelope& token) const {
		if (token.revision > applied_ || token.revision <= forgotten_) return false;
		for (const auto& jump : jumps_)
			if (token.revision > jump.from && token.revision <= jump.to) return jump.held.count({token.term, token.sequence}) > 0;
		return true;
	}

	// A copy of `token`'s effect reached delivery, whether it was delivered or
	// not: nothing more is owed of it.
	void Settle(const EffectEnvelope& token) {
		owed_.erase(std::remove(owed_.begin(), owed_.end(), token), owed_.end());
	}

	std::size_t Owed() const { return owed_.size(); }

private:
	// Commits from+1 to `to`, applied at once by the activation of `to`: the
	// ones of their effects its journal held.
	struct Jump {
		std::uint64_t from = 0, to = 0;
		EffectIds held;
	};

	void RememberJump(const std::vector<EffectEnvelope>& next, std::uint64_t revision) {
		Jump jump{applied_, revision, {}};
		for (const auto& effect : next)
			if (effect.revision > jump.from && effect.revision <= jump.to) jump.held.insert({effect.term, effect.sequence});
		jumps_.push_back(std::move(jump));
		if (jumps_.size() <= MaximumJumps) return;
		forgotten_ = jumps_.front().to;
		jumps_.pop_front();
	}

	std::vector<EffectEnvelope> owed_;
	// The newest commit applied here; 0 before the first activation.
	std::uint64_t applied_ = 0;
	std::deque<Jump> jumps_;
	// Commits up to this one are older than the oldest jump kept.
	std::uint64_t forgotten_ = 0;
};

} }
