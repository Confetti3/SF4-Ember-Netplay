// IrohRoom: the connection check between two peers. The request goes to the
// helper; its result, timeout and probe-scoped failure settle the snapshot
// the room card and Auto read.
#include "IrohRoom.hxx"
#include "IrohRoomProbe.hxx"
#include "../common/JsonDump.hxx"
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace sf4e { namespace session {
using nlohmann::json;

namespace {
// The figure the room card shows for the opponent and Auto readies with:
// logged once as each check ends, so a field log tells a check made on the
// relay from a direct one.
void LogFinishedProbe(const ProbeSnapshot& probe) {
	spdlog::info("Connection check: request={} status={} route={} p50={} ms p95={} ms jitter={} ms samples={} lost={} measured={}",
		probe.request, probe.status, probe.route, probe.p50RttUs / 1000, probe.p95RttUs / 1000, probe.jitterUs / 1000,
		probe.samples, probe.lost, probe.measured);
}
}

void RoomProbe::Begin(std::uint64_t request, const std::string& peer, std::uint64_t pairRevision,
    bool benchmark, std::uint64_t nowMs) {
    snapshot_ = {};
    snapshot_.peer = peer; snapshot_.request = request; snapshot_.pairRevision = pairRevision;
    snapshot_.status = "checking"; snapshot_.benchmark = benchmark;
    snapshot_.deadlineMs = nowMs + (benchmark ? 50000 : 25000);
}

void RoomProbe::Result(const json& event) {
    if(snapshot_.status=="timed_out") return;
    if (event.at("request")!=snapshot_.request || event.at("peer")!=snapshot_.peer ||
        event.at("pair_revision")!=snapshot_.pairRevision) return;
    snapshot_.status=event.at("status"); snapshot_.route=event.at("route");
    snapshot_.samples=event.at("sample_count"); snapshot_.lost=event.at("loss_count"); snapshot_.p95RttUs=event.at("p95_rtt_us");
    if(event.contains("metrics")) { const auto& metrics=event.at("metrics");
        snapshot_.p50RttUs=metrics.value("p50_rtt_us",0ULL); snapshot_.p99RttUs=metrics.value("p99_rtt_us",0ULL);
        snapshot_.jitterUs=metrics.value("jitter_us",0ULL);
        snapshot_.sent=metrics.value("sent",0U); snapshot_.expected=metrics.value("expected",0U); snapshot_.packetBytes=metrics.value("packet_bytes",0U); }
    const unsigned expected=snapshot_.benchmark?600:100;
    const int recommendation=event.at("recommended_delay");
    snapshot_.measured=event.contains("metrics") && (snapshot_.status=="complete" || snapshot_.status=="ready") && snapshot_.samples>=expected*4/5 &&
        snapshot_.samples<=expected && snapshot_.samples+snapshot_.lost==expected && recommendation>=RecommendedInputDelayMinimum && recommendation<=InputDelayWireCeiling;
    LogFinishedProbe(snapshot_);
}

void RoomProbe::Expire(std::uint64_t nowMs) {
    if(snapshot_.status=="checking" && nowMs>=snapshot_.deadlineMs) { snapshot_.status="timed_out";snapshot_.measured=false; LogFinishedProbe(snapshot_); }
}

void RoomProbe::Failed(unsigned failureReason) {
    snapshot_.failureReason=failureReason;
    snapshot_.status="unavailable"; snapshot_.measured=false;
}

bool IrohRoom::RequestProbe(const std::string& peer, std::uint64_t request, std::uint64_t pairRevision, bool benchmark) {
    if (!room_.coordination.writable || !IsEndpointIdentity(peer) || peer==localIdentity_ || !request) return false;
    if (!helper_.Send(DumpJson(json{{"type","probe_request"},{"epoch",epoch_},{"room",room_.id},
        {"peer",peer},{"request",request},{"pair_revision",pairRevision},{"benchmark",benchmark}}))) return false;
    room_.probe.Begin(request, peer, pairRevision, benchmark, GetTickCount64());
    return true;
}

} }
