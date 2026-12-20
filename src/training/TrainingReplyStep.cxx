#include "TrainingReplyStep.hxx"
#include "../sf4e/sf4e__InputLag.hxx"
#include <cstdlib>
#include <spdlog/spdlog.h>

namespace sf4e { namespace training {
bool ReplyTraceOn() {
    static const bool on = [] { const char* env = std::getenv("SF4E_TRAINING_TRACE"); return env && env[0] == '1'; }();
    return on;
}
// The dummy is free again: it may reply, and it may change its stance. Its
// stun is timed, so the reply's motion can go in before the free frame and
// its button land on it; a stun not seen before is replied to as it ends.
// Typed or recorded, the reply is played for the way the dummy faces on each
// frame (Session::Prepare), from the next update.
bool StepReply(const ReplyFrame& frame, const DummyPlan& plan, ReplyParts parts, Session& session, std::minstd_rand& random) {
    const ReplyStep step = parts.replies.Observe(plan, frame.seen, session, random());
    parts.quickStand.Observe(frame.dummy, frame.quick, random);
    if (step.none) spdlog::info("Training: no reply, no recording that is on can be one");
    if (ReplyTraceOn()) {
        const std::string line = ReplyFrameTrace(frame.frame, frame.dummy, frame.seen, step, parts.replies.Pending() != nullptr, session.Replying());
        if (!line.empty()) spdlog::info("Training: reply trace {}", line);
    }
    // Where the reply's button met the dummy, once per reply, to check timing 0 in the game:
    // a reversal's move starts on the free frame, the update its button is acted on
    // (ReplyTiming::Acted), so both differences are timing.
    ReplyTiming timing;
    if (parts.trace.Observe(session.Replies(), session.Replying(), frame.pressed, frame.seen, frame.dummy.valid && frame.dummy.status == ActorStatus::Skill,
            session.Schedule().timing, timing))
        spdlog::info("Training: reply trace, frames after the reply was decided: button sent {}, dummy free {}, in its move {}; "
            "Lower input lag {}, timing {}; move {} after free, {} after the button was acted on",
            SeenAt(timing.sent), SeenAt(timing.freed), SeenAt(timing.move), sf4e::InputLag::BattleInputLowered() ? "on" : "off", timing.timing,
            FramesBetween(timing.freed, timing.move), FramesBetween(timing.Acted(), timing.move));
    return frame.seen.freed && plan.varyStance;
}
} }
