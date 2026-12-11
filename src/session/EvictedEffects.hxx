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
//  - Lost: an effect committed up to the first checkpoint applied here that
//    that checkpoint's journal did not hold. This PC never had its envelope and
//    cannot authenticate the copy, so the room fails by name (the parked copies
//    of a member whose first checkpoint came too late, GuaranteedEffectEnvelopes).
// Every commit after the first one applied here is in the journal of its own
// activation, since activation takes one commit at a time and compaction does
// not take a commit's own non-state effects with it.
//
// Owed room state goes once the journal holds a newer one (Replaceable), and an
// owed effect for an identity this PC no longer holds goes with that identity:
// neither copy would be delivered. More than MaximumOwed owed at once is a
// stream that is not catching up, and its room fails by name.
#include "SessionRecovery.hxx"

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace sf4e { namespace session {

class EvictedEffects {
public:
	// This PC's recipients in an applied commit: member and authenticated endpoint.
	using Recipients = std::map<room::MemberId, room::ConnectionRef>;
	// Effects by term and sequence, as IrohRoom keeps the ones delivered here.
	using EffectIds = std::set<std::pair<std::uint64_t, std::uint64_t>>;
	// One applied journal's worth.
	static constexpr std::size_t MaximumOwed = MaxEffectJournalEntries;

	// An activation: `next`, the journal of commit `revision`, replaces
	// `previous`. `recipients` are this PC's in that commit and `delivered` the
	// effects delivered here so far. False once more than MaximumOwed are owed.
	bool Activate(const std::vector<EffectEnvelope>& previous, const std::vector<EffectEnvelope>& next,
		std::uint64_t revision, const Recipients& recipients, const EffectIds& delivered) {
		if (!firstRevision_) {
			firstRevision_ = revision;
			for (const auto& effect : next) firstJournal_.insert({effect.term, effect.sequence});
		}
		const auto mine = [&](const EffectEnvelope& effect) {
			const auto recipient = recipients.find(effect.recipient);
			return recipient != recipients.end() && recipient->second == effect.endpoint;
		};
		owed_.erase(std::remove_if(owed_.begin(), owed_.end(), [&](const EffectEnvelope& effect) {
			return !mine(effect) || Replaceable(effect, next);
		}), owed_.end());
		for (const auto& effect : previous) {
			if (!mine(effect) || delivered.count({effect.term, effect.sequence}) ||
				std::find(next.begin(), next.end(), effect) != next.end() || Replaceable(effect, next)) continue;
			// The envelope is all a copy is checked against.
			owed_.push_back(effect);
			owed_.back().publicPayload = nullptr;
		}
		return owed_.size() <= MaximumOwed;
	}

	// Whether `token`'s effect is owed here: the gate delivers its copy.
	bool Owes(const EffectEnvelope& token) const {
		return std::find(owed_.begin(), owed_.end(), token) != owed_.end();
	}

	// For a copy of an effect of an applied commit that neither the applied
	// journal nor the owed set holds: true when a journal applied here held it
	// (Late), false when this PC never had its envelope (Lost).
	bool Journaled(const EffectEnvelope& token) const {
		return firstRevision_ && (token.revision > *firstRevision_ || firstJournal_.count({token.term, token.sequence}));
	}

	// A copy of `token`'s effect reached delivery, whether it was delivered or
	// not: nothing more is owed of it.
	void Settle(const EffectEnvelope& token) {
		owed_.erase(std::remove(owed_.begin(), owed_.end(), token), owed_.end());
	}

	std::size_t Owed() const { return owed_.size(); }

private:
	std::vector<EffectEnvelope> owed_;
	// The first commit applied here, and its journal: of the commits up to it,
	// the only effects this PC ever had the envelopes of.
	std::optional<std::uint64_t> firstRevision_;
	EffectIds firstJournal_;
};

} }
