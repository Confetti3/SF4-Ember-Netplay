#pragma once

#include <stdint.h>

namespace sf4e {
namespace netplay {

// Scheduling only: GGPO still owns input history, framing and acknowledgments.
// While this PC's newest input is unacknowledged and it has sent nothing for
// RetryMs, the host may send its pending input again. The host calls
// OnInputSent for normal sends as well as repairs, so a healthy 60 Hz stream
// never repairs. A stalled game adds no input and so sends none at all; its
// repairs then go out at half the healthy rate at most. The period is the
// only bound: a link that carries the healthy stream carries this. Times use
// unsigned millisecond deltas, matching GGPO's wrapping timeGetTime clock
// (not wall time).
class InputRepair {
public:
    // Two frames: a stalled game still polls once a frame.
    static constexpr uint32_t RetryMs = 33;

    InputRepair()
        : enabled_(false), newest_(-1), acknowledged_(-1), last_send_ms_(0), repairs_(0) {}

    void SetEnabled(bool enabled) { enabled_ = enabled; }
    uint32_t Repairs() const { return repairs_; }

    void OnInputSent(uint32_t now_ms, int newest_frame) {
        if (newest_frame > newest_) newest_ = newest_frame;
        last_send_ms_ = now_ms;
    }

    void OnAck(int frame) {
        // A stale or impossible ACK cannot invent progress.
        if (frame > acknowledged_ && frame <= newest_) acknowledged_ = frame;
    }

    bool TryRepair(uint32_t now_ms, bool transport_idle) {
        // Nothing sent yet means newest_ == acknowledged_ == -1.
        if (!enabled_ || !transport_idle || newest_ <= acknowledged_ ||
            uint32_t(now_ms - last_send_ms_) < RetryMs) {
            return false;
        }
        ++repairs_;
        last_send_ms_ = now_ms;
        return true;
    }

private:
    bool enabled_;
    int newest_;
    int acknowledged_;
    uint32_t last_send_ms_;
    uint32_t repairs_;
};

} // namespace netplay
} // namespace sf4e
