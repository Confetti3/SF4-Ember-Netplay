// IrohRoom: the helper's coordination events. Room control, rebinding, the
// checkpoint transfer handshake that stages and activates committed state, and
// the connection check's result each have one place here.
#include "IrohRoom.hxx"
#include "../common/JsonDump.hxx"
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace sf4e { namespace session {
using nlohmann::json;

bool IrohRoom::ConsumeCoordinationEvent(const json& event, const std::string& type,
    std::optional<std::string_view> body) {
    if (type!="coordination_state" && type!="control_rebound" && type!="checkpoint_begin" &&
        type!="checkpoint_chunk" && type!="checkpoint_end" && type!="checkpoint_ack" &&
        type!="checkpoint_committed" && type!="checkpoint_committed_local" && type!="probe_result") return false;
    const auto room=event.at("room").get<std::array<std::uint8_t,16>>();
    if (room_.id==std::array<std::uint8_t,16>{}) room_.id=room;
    if (room!=room_.id) return true;
    const auto acknowledgeCheckpoint=[&](std::size_t offset) {
        const auto& transfer=replica_.checkpointReceiver.Identity();
        replica_.pendingCheckpointAck=json{{"type","checkpoint_ack"},{"epoch",epoch_},{"room",room_.id},
            {"transfer",transfer.transfer},{"offset",offset}};
        if (helper_.Send(DumpJson(replica_.pendingCheckpointAck))) replica_.pendingCheckpointAck=nullptr;
    };
    if (type=="coordination_state") {
        const auto term=event.at("term").get<std::uint64_t>();
        const auto revision=event.at("revision").get<std::uint64_t>();
        if (term<room_.coordination.term || (term==room_.coordination.term && revision<room_.coordination.revision)) return true;
        if (term!=room_.coordination.term || event.at("writable").get<bool>()!=room_.coordination.writable ||
            event.at("leader_local").get<bool>()!=room_.coordination.leaderLocal)
            spdlog::info("Room: coordination term {} revision {} writable {} leader_local {} voters {}", term, revision,
                event.at("writable").get<bool>(), event.at("leader_local").get<bool>(), event.value("voter_count",std::size_t(0)));
        if (term!=room_.coordination.term) {
            if(!sender_.bytes.empty()) sender_.status="term_changed";
            sender_.bytes.clear(); room_.coordination.rebound=false;
            room_.probe.Clear();
            if(room_.coordination.term) {room_.invitation.clear(); room_.discordInvitation.clear();}
        }
        room_.coordination.term=term; room_.coordination.revision=revision;
        room_.coordination.incarnation=event.at("incarnation"); room_.coordination.leader=event.at("leader");
        room_.coordination.writable=event.at("writable"); room_.coordination.leaderLocal=event.at("leader_local");
        room_.coordination.voterCount=event.value("voter_count",std::size_t(0));
        room_.coordination.learnerCount=event.value("learner_count",std::size_t(0));
        const auto readDeadline=event.value("read_deadline_ms",std::uint32_t(0)), readRtt=event.value("read_rtt_ms",std::uint32_t(0));
        if (readDeadline!=room_.coordination.readDeadlineMs)
            spdlog::info("Room: coordination read deadline {} ms from a worst route rtt of {} ms", readDeadline, readRtt);
        room_.coordination.readDeadlineMs=readDeadline; room_.coordination.readRttMs=readRtt;
        if (room_.coordination.writable && !IsEndpointIdentity(room_.coordination.leader)) {
            room_.coordination.writable=false; room_.error="invalid_coordination_leader";
        }
        if (!room_.coordination.writable && room_.state==State::Ready) { room_.state=State::Degraded; room_.probe.Clear(); }
        if (room_.coordination.writable && room_.coordination.rebound) { room_.hosting=room_.coordination.leaderLocal; room_.state=State::Ready; room_.error.clear(); }
        return true;
    }
    if (type=="control_rebound") {
        if (event.at("leader")!=room_.coordination.leader) return true;
        const auto incarnations=event.at("member_incarnations").get<std::map<std::string,std::uint64_t>>();
        // A server-owned room's host is a coordination node but not a member.
        if(incarnations.size()>room::MaxMembers+(ServerOwned()?1:0)) return true;
        for(const auto& member:incarnations)
            if(!IsEndpointIdentity(member.first) || !member.second) return true;
        for(const auto& member:event.at("members"))
            if(!incarnations.count(member.get<std::string>())) return true;
        room_.memberIncarnations=incarnations;
        if (!ApplyControlRebound(incarnations, event.at("members").get<std::set<std::string>>())) return true;
        room_.hosting=room_.coordination.leaderLocal; room_.coordination.rebound=true;
        if (room_.coordination.writable) { room_.state=State::Ready; room_.error.clear(); }
        return true;
    }
    if (type=="checkpoint_ack") {
        if (event.at("transfer")!=sender_.identity.transfer || sender_.bytes.empty()) return true;
        const auto offset=event.at("offset").get<std::size_t>();
        if (offset>=sender_.acknowledged && offset<=sender_.sent) sender_.acknowledged=offset;
        return true;
    }
    if (type=="checkpoint_begin") {
        // A newly elected leader initially retains the last committed state
        // from an older term. The helper's local commit marker authenticates
        // that snapshot; a remote term claim never authorizes its import.
        if (replica_.checkpointReceiver.Active()) {
            bool exact=false;
            try {
                exact=replica_.checkpointReceiver.Identity().Matches(event) &&
                    event.at("length")==replica_.checkpointReceiver.Identity().length &&
                    event.at("digest")==replica_.checkpointReceiver.Identity().digest;
            } catch(const json::exception&) {}
            if(!exact) return true;
            // Any unsent ACK belongs to the sender's previous credit window.
            // A retry Begin resets that window even though the immutable
            // transfer identity is unchanged.
            replica_.pendingCheckpointAck=nullptr;
            // A completed body may be waiting behind the bounded committed
            // staging queue or its final ACK may have been delayed. Keep it
            // pinned and make the sender's retry idempotent.
            // The sender's retry starts with a fresh four-chunk credit window.
            // Do not acknowledge the retained full length at Begin: it is not
            // an in-flight boundary in that retry. Exact replayed chunks below
            // prove their own retained byte ranges and advance credit normally.
            if(replica_.checkpointReceiver.Complete()) return true;
            ++replica_.checkpointRestarts;
        }
        if (!replica_.checkpointReceiver.Begin(event,GetTickCount64())) {
            ++replica_.checkpointTransferErrors;
            room_.error="invalid_checkpoint_begin";
        }
        return true;
    }
    if (type=="checkpoint_chunk" || type=="checkpoint_end") {
        if(replica_.checkpointReceiver.Complete()) {
            const auto acknowledged=replica_.checkpointReceiver.CompleteReplayAcknowledgment(event,type,body);
            if(acknowledged) acknowledgeCheckpoint(*acknowledged);
            else ++replica_.checkpointTransferErrors;
            return true;
        }
        const bool accepted=type=="checkpoint_chunk" ? replica_.checkpointReceiver.Chunk(event,body) : replica_.checkpointReceiver.End(event);
        if (!accepted) {
            ++replica_.checkpointTransferErrors;
            replica_.checkpointReceiver.Reset(); room_.error="invalid_checkpoint_transfer"; return true;
        }
        // An acknowledgment is tiny and bounded. Temporary backpressure must
        // never enter Command(), whose failure is terminal for normal control.
        acknowledgeCheckpoint(replica_.checkpointReceiver.Offset());
        return true;
    }
    if (type=="checkpoint_committed_local") {
        // The helper committed this room's own proposal and did not send it
        // back. The copy proposed here becomes the received body, and the
        // answer is the full length; without that exact copy (a term change,
        // a checkpoint-scope error or the proposal timeout cleared it) the
        // answer 0 asks for the full transfer instead.
        const auto transfer=event.at("transfer").get<std::uint64_t>();
        const bool own=!sender_.bytes.empty() && !replica_.checkpointReceiver.Active() &&
            sender_.identity.Matches(event) && event.at("length")==sender_.identity.length &&
            event.at("digest")==sender_.identity.digest &&
            replica_.checkpointReceiver.Adopt(sender_.identity,sender_.bytes,GetTickCount64());
        replica_.pendingCheckpointAck=json{{"type","checkpoint_ack"},{"epoch",epoch_},{"room",room_.id},
            {"transfer",transfer},{"offset",own ? sender_.identity.length : std::size_t(0)}};
        if (helper_.Send(DumpJson(replica_.pendingCheckpointAck))) replica_.pendingCheckpointAck=nullptr;
        if (!own) return true;
        // From here it is a received transfer whose committed marker arrived.
        return ConsumeCoordinationEvent(event,"checkpoint_committed");
    }
    if (type=="checkpoint_committed") {
        if (!replica_.checkpointReceiver.Complete() || !replica_.checkpointReceiver.Identity().Matches(event) ||
            event.at("digest")!=replica_.checkpointReceiver.Identity().digest) return true;
        if(replica_.checkpointReceiver.Identity().revision<=replica_.receivedRevision) {replica_.checkpointReceiver.Reset(); return true;}
        if (StagingFull()) {
            if (replica_.pendingCommittedMarker.is_null()) replica_.pendingCommittedMarker=event;
            return true;
        }
        SubmitCommittedCheckpoint(replica_.checkpointReceiver.Identity());
        return true;
    }
    if (type=="probe_result") {
        room_.probe.Result(event);
        return true;
    }
    return true;
}

} }
