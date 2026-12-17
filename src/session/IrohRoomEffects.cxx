// IrohRoom committed-effect authentication, ordering, admission and delivery.

#include "IrohRoom.hxx"
#include "../common/JsonDump.hxx"
#include "RoomMessageQueue.hxx"
#include <spdlog/spdlog.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <utility>

namespace sf4e { namespace session {
using nlohmann::json;

IrohRoom::EffectVerdict IrohRoom::CommitGate(const EffectEnvelope& token) const {
    // An effect in the activated journal, or owed here since it left it
    // (EvictedEffects), is committed whatever its term. That is how a
    // successor's replay reaches this client after a handoff: the replay keeps
    // the term it was committed in, by then older than the coordination term.
    const bool activated=token.revision<=replica_.effectsRevision &&
        (std::find(replica_.appliedEffects.begin(),replica_.appliedEffects.end(),token)!=replica_.appliedEffects.end() ||
         replica_.evictedEffects.Owes(token));
    if(activated) return EffectVerdict::Deliver;
    // An older term's effect that is not in the activated journal may
    // never commit; drop it rather than park it at the queue head. If it
    // did commit, activation replays its public form.
    if(token.term<room_.coordination.term) return EffectVerdict::Drop;
    // The helper's committed effect stream and its coordination watch are
    // independent.  A private grant can therefore beat the watch which
    // announces the checkpoint that activates its recipient mapping. Keep
    // the bounded client queue parked until that activation either makes
    // the token deliverable or rejects the staged checkpoint; dropping it
    // here strands a valid native grant permanently.
    if(token.term>room_.coordination.term || token.revision>replica_.effectsRevision) return EffectVerdict::Park;
    // This term's commit, applied, gone from the journal and not owed here.
    return EffectVerdict::Missing;
}

IrohRoom::EffectVerdict IrohRoom::HeadGate(const Message& message, const EffectEnvelope& token) {
    const auto verdict=CommitGate(token);
    // A later commit of this term comes only on its leader's stream: another
    // connection's token for one never applies, so it does not wait at the head.
    if(verdict==EffectVerdict::Park && token.term==room_.coordination.term && !room_.coordination.leader.empty() &&
        !FromLeader(message.connection)) return EffectVerdict::Drop;
    if(verdict!=EffectVerdict::Missing) return verdict;
    // Room state the journal holds a newer one of comes live or as a replay,
    // and verification is best effort (Replaceable); a token from any other
    // connection than the leader's is not the room's to vouch for. The token
    // does not say whether a snapshot carries the chat; its payload does.
    auto effect=token;
    effect.chat=message.tag.projection==RoomProjection::SnapshotWithChat;
    if(Replaceable(effect,replica_.appliedEffects) || !FromLeader(message.connection)) return EffectVerdict::Drop;
    // A late copy: a journal applied here held its effect and nothing is owed
    // of it, so it was delivered here already or was never this PC's.
    if(replica_.evictedEffects.Late(token)) {
        spdlog::info("Room: late copy of an effect gone from the applied journal dropped type={} term={} revision={} sequence={} applied={}",
            token.type,token.term,token.revision,token.sequence,replica_.effectsRevision);
        return EffectVerdict::Drop;
    }
    // No journal applied here held it: a reply, an event, a grant or the chat
    // would be lost without a word (GuaranteedEffectEnvelopes). Fail instead,
    // so the player rejoins a room they can see whole.
    spdlog::warn("Room: committed effect gone from the applied journal type={} term={} revision={} sequence={} applied={}",
        token.type,token.term,token.revision,token.sequence,replica_.effectsRevision);
    Fail("room_effect_evicted");
    return EffectVerdict::Missing;
}

IrohRoom::EffectVerdict IrohRoom::DeliverCommitted(Message& message, const EffectEnvelope& token, json& payload) {
    // The first copy that gets here settles an owed effect, delivered or not.
    replica_.evictedEffects.Settle(token);
    if(!AddressedTo(replica_.effectRecipients,token) ||
        !replica_.deliveredEffects.insert({token.term,token.sequence}).second) return EffectVerdict::Drop;
    message.payload=DumpJson(payload);
    message.body=std::make_shared<json>(std::move(payload));
    return EffectVerdict::Deliver;
}

IrohRoom::EffectVerdict IrohRoom::AuthorizedEffect(Message& message) {
    try {
        // Parked on an earlier poll: its token was decoded and its digest
        // checked against these same bytes on first sight. Only the
        // activation gate can have changed since; the payload is parsed
        // again once, to deliver it.
        if(message.checkedCommit) {
            const auto token=message.checkedCommit;
            const auto verdict=HeadGate(message,*token);
            if(verdict!=EffectVerdict::Deliver) return verdict;
            auto payload=json::parse(message.payload);
            payload.erase("_commit");
            return DeliverCommitted(message,*token,payload);
        }
        auto payload=json::parse(message.payload);
        // Receipt-derived terminal notifications are a local replay namespace.
        // They are created only while activating an authenticated checkpoint,
        // so they must not consume replicated sequence numbers or inherit an
        // old control term.  The marker is removed before ClientAdapter sees
        // the application event, and every field is checked against the
        // in-flight proof retained by this room.
        if(payload.contains("_terminal_replay")) {
            const auto marker=payload.at("_terminal_replay");
            const auto key=TerminalReplayKey{
                marker.at("table").get<std::uint8_t>(), marker.at("generation").get<std::uint64_t>(),
                marker.at("member").get<room::MemberId>(), marker.at("endpoint").get<room::ConnectionRef>(),
                marker.at("incarnation").get<std::uint64_t>(), marker.at("type").get<std::string>()};
            const auto queued=replica_.terminalReplayInFlight.find(key);
            auto deliveredPayload=payload;
            deliveredPayload.erase("_terminal_replay");
            if(queued==replica_.terminalReplayInFlight.end()) return EffectVerdict::Drop;
            if(!room_.coordination.rebound) return EffectVerdict::Park;
            if(
                marker.value("room_epoch",std::uint64_t(0))!=queued->second.roomEpoch ||
                marker.value("activation_revision",std::uint64_t(0))!=queued->second.activationRevision ||
                marker.value("payload_digest",std::string())!=queued->second.payloadDigest ||
                PayloadDigest(deliveredPayload)!=queued->second.payloadDigest)
                return EffectVerdict::Drop;
            if(queued->second.recipient!=key.member || !(queued->second.endpoint==key.endpoint) ||
                queued->second.type!=key.type || !replica_.deliveredTerminalReplays.insert(key).second) return EffectVerdict::Drop;
            payload.erase("_terminal_replay");
            replica_.terminalReplayInFlight.erase(queued);
            message.payload=DumpJson(payload);
            message.body=std::make_shared<json>(std::move(payload));
            return EffectVerdict::Deliver;
        }
        if(!payload.contains("_commit")) {
            const auto messageType=payload.value("type",std::string());
            const bool fromLeader=room_.coordination.writable && FromLeader(message.connection);
            if(!(fromLeader && ((room_.pendingAdmission && (messageType=="hello_resp" || messageType=="join_rej")) ||
                IsVerificationType(messageType)))) return EffectVerdict::Drop;
            message.body=std::make_shared<json>(std::move(payload));
            return EffectVerdict::Deliver;
        }
        const auto token=payload.at("_commit").get<EffectEnvelope>();
        payload.erase("_commit");
        // The digest is checked on first sight, before the gate, so a corrupt
        // or forged token claiming a future term or revision is dropped now
        // instead of parking the queue. It stays SHA-256 over the canonical
        // dump of the parsed payload without its token.
        if(PayloadDigest(payload)!=token.payloadDigest) return EffectVerdict::Drop;
        const auto verdict=HeadGate(message,token);
        if(verdict==EffectVerdict::Park) message.checkedCommit=std::make_shared<EffectEnvelope>(token);
        if(verdict!=EffectVerdict::Deliver) return verdict;
        return DeliverCommitted(message,token,payload);
    } catch(const std::exception&) { return EffectVerdict::Drop; }
}

bool IrohRoom::QueueIntent(Message message) {
	// A committed proposal is immutable, so SessionServer temporarily stops
	// draining client intents while the helper obtains quorum. Terminal receipt
	// acknowledgements deliberately retry the same action ID during that wait.
	// Keep one authenticated copy in the server queue instead of allowing exact
	// retries to consume the entire bounded transport queue. Distinct actions
	// and senders retain their original ordering.
	if (std::any_of(room_.serverMessages.begin(), room_.serverMessages.end(), [&](const Message& queued) {
		return SameQueuedRoomRetry(queued, message);
	})) return true;
	const auto queued = QueueRoomMessage(room_.serverMessages, room_.serverBytes, std::move(message),
		MaximumQueuedBytes - room_.clientEffects.Bytes());
	if (queued == RoomQueueResult::Queued) return true;
	FailQueue(queued, true);
	return false;
}

bool IrohRoom::QueueEffect(Message message) {
	const bool leader = FromLeader(message.connection);
	const auto queued = room_.clientEffects.Admit(std::move(message), leader, replica_.effectsRevision,
		MaximumQueuedBytes - room_.serverBytes);
	if (queued == RoomQueueResult::Queued) return true;
	FailQueue(queued, false);
	return false;
}

// Once, before Fail clears both queues: the bound hit, and whether the client
// queue's head waited on a checkpoint that had not arrived (nothing staged,
// applied behind the room's revision) or on one staged but not yet applied.
void IrohRoom::FailQueue(RoomQueueResult limit, bool serverQueue) {
	if (room_.state != State::Failed) {
		const auto state = RecoveryState();
		spdlog::warn("Room: queue full queue={} limit={} client={} server={} bytes={} head={} head_term={} head_revision={} "
			"parked_since={} term={} revision={} applied={} staged={} replays={} terminal_replays={}", serverQueue ? "server" : "client",
			limit == RoomQueueResult::BytesFull ? "bytes" : limit == RoomQueueResult::CommitsBehind ? "commits" : "messages",
			state.clientQueueMessages, state.serverQueueMessages, state.queuedBytes,
			state.clientHeadType.empty() ? std::string("-") : state.clientHeadType, state.clientHeadTerm, state.clientHeadRevision,
			room_.clientEffects.ParkedSince(replica_.effectsRevision), room_.coordination.term, room_.coordination.revision,
			replica_.effectsRevision, state.stagedCheckpoints, state.pendingPublicEffects,
			state.pendingTerminalReplays + state.terminalReplaysInFlight);
	}
	Fail(limit == RoomQueueResult::BytesFull ? "room_receive_bytes"
		: serverQueue ? "room_server_receive_queue" : "room_client_receive_queue");
}

} }
