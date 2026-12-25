#pragma once
#include "DummyReply.hxx"
#include <random>

// The dummy's reply step, each observed frame of a Training battle: the
// decision (ReplyDecision), Quick stand under a reply and the reply trace.
// TrainingRuntime.cxx runs it from AfterUpdate; it touches no game memory.
namespace sf4e { namespace training {
// The reply trace, one log line per frame a reply waits or the dummy is held
// (ReplyFrameTrace): off unless SF4E_TRAINING_TRACE=1 is in the game's
// environment, read once.
bool ReplyTraceOn();
// What one observed frame gives the step. frame: the battle's simulated
// frame; quick: the game's recovery option; pressed: the reply's first
// attack button went to the dummy this frame.
struct ReplyFrame {
    const DummySeen& seen; const FighterSample& dummy; int frame; QuickStandOption quick; bool pressed;
};
struct ReplyParts { ReplyDecision& replies; QuickStand& quickStand; ReplyTrace& trace; };
// One frame of the reply. True when the dummy should take a new stance
// (Vary stance, VaryStance) as it is freed.
bool StepReply(const ReplyFrame& frame, const ReplyPlans& plans, ReplyParts parts, Session& session, std::minstd_rand& random);
} }
