#pragma once
// IrohRoom's connection check over one peer pair. The helper's probe_request
// starts it; probe_result or a probe-scoped failure settles it, and its
// deadline times it out. The room card and Auto read the figure it keeps (see
// docs/design/MEMBER_LATENCY.md).

#include <cstdint>
#include <string>
#include <nlohmann/json_fwd.hpp>
#include "../common/InputDelay.hxx"

namespace sf4e { namespace session {

struct ProbeSnapshot {
    std::uint64_t request=0, pairRevision=0, p95RttUs=0, p50RttUs=0, p99RttUs=0, jitterUs=0, deadlineMs=0;
    bool benchmark=false;
    std::string peer, route, status;
    unsigned samples=0, lost=0, sent=0, expected=0, packetBytes=0;
    // The check measured the path: enough replies, and the helper's
    // recommendation (SF4's bands, InputDelay.hxx) says it measured. A
    // game recommends from Rtt() with its own bands.
    bool measured=false;
    sf4e::RoundTrip Rtt() const { return {sf4e::RoundTripMs(p50RttUs), sf4e::RoundTripMs(p95RttUs)}; }
    unsigned failureReason=0;
};

// One room epoch's connection check. Its only writers are the helper's
// probe_result and probe-scoped failure, the check's timeout and the room's
// own resets; a result for another request, peer or revision is ignored.
class RoomProbe {
public:
    const ProbeSnapshot& Snapshot() const { return snapshot_; }
    // This check is not the room's any more (a term change, a lost writable
    // control or a new room): forget it, so a late result cannot colour the
    // next one.
    void Clear() { snapshot_ = ProbeSnapshot{}; }
    // The helper took the request; the check runs over this peer pair.
    void Begin(std::uint64_t request, const std::string& peer, std::uint64_t pairRevision,
        bool benchmark, std::uint64_t nowMs);
    // One helper probe_result, as the room's coordination event carried it.
    void Result(const nlohmann::json& event);
    // The check's deadline has passed: mark it timed out and log it once.
    void Expire(std::uint64_t nowMs);
    // The helper reported a failure scoped to the check.
    void Failed(unsigned failureReason);
private:
    ProbeSnapshot snapshot_;
};

} }
