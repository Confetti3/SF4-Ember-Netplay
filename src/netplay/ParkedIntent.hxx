#pragma once

#include "SessionController.hxx"

#include <cstdint>
#include <memory>
#include <utility>

namespace sf4e { namespace netplay {

// What one dispatch attempt did with a command.
enum class DispatchOutcome {
    Deferred,   // parked again: the room cannot take it yet
    Dispatched, // executed or sent
    Dropped,    // no longer applicable, or refused and reported
};

// A player press the room could not take yet. It is held until it can be
// dispatched, until its budget runs out, or until its generation ends.
//
// The budget belongs to the intent, not to each attempt: a retry that has to
// wait again keeps the time it started with (ledger H-006). A deferral without
// a budget waits on something that ends by itself, such as the match teardown
// a room action triggered, and never expires.
template <typename Command> class ParkedIntent {
public:
    // When the intent is complete. A room action or lobby edit is done once
    // dispatched. A Ready press stays armed after it is sent until its seat
    // flag commits (Commit) or it fails (Clear).
    enum class Completion { OnDispatch, OnCommit };
    enum class Budget { Timed, Untimed };

    ParkedIntent(std::uint64_t budgetMs, Completion completion) : budgetMs_(budgetMs), completion_(completion) {}

    // Starts the budget unless one is already running.
    void Arm(std::uint64_t nowMs, const Generation& generation) {
        if (deadlineMs_) return;
        deadlineMs_ = nowMs + budgetMs_;
        generation_ = generation;
    }
    // Holds the command for a later attempt, keeping a running budget.
    void Defer(Command command, const Generation& generation, std::uint64_t nowMs, Budget budget) {
        command_.reset(new Command(std::move(command)));
        generation_ = generation;
        if (budget == Budget::Timed) Arm(nowMs, generation);
    }
    // The parked command for the next attempt. Hand the attempt's outcome
    // back to Settle.
    std::unique_ptr<Command> Take() { return std::move(command_); }
    void Settle(DispatchOutcome outcome) {
        if (outcome != DispatchOutcome::Deferred && completion_ == Completion::OnDispatch) Clear();
    }
    // Drops the parked command without ending the intent: a running budget
    // still reports the press if nothing commits it.
    void Withdraw() { command_.reset(); }
    // A sent Ready's seat flag committed, or the table already moved on.
    void Commit() {
        if (AwaitingCommit()) Clear();
    }
    // A newer press supersedes this intent, or it failed or was cancelled.
    void Clear() {
        command_.reset();
        deadlineMs_ = 0;
    }

    const Command* Parked() const { return command_.get(); }
    // Sent and waiting for its commit, with nothing left to retry.
    bool AwaitingCommit() const { return deadlineMs_ && !command_; }
    bool Armed() const { return deadlineMs_ != 0; }
    bool Active() const { return command_ || deadlineMs_; }

    // An intent from an older room or match generation ends silently.
    void DropStale(const Generation& current) {
        if (Active() && !(generation_ == current)) Clear();
    }
    // True once an armed budget has run out; the caller reports it and clears.
    // A paused intent cannot be attempted at all, so its budget restarts in
    // full once the pause ends.
    bool Expired(std::uint64_t nowMs, bool paused = false) {
        if (!deadlineMs_) return false;
        if (paused) {
            deadlineMs_ = nowMs + budgetMs_;
            return false;
        }
        return nowMs >= deadlineMs_;
    }

private:
    std::unique_ptr<Command> command_;
    Generation generation_;
    std::uint64_t deadlineMs_ = 0;
    std::uint64_t budgetMs_;
    Completion completion_;
};

// Whether a parked Ready's budget waits (ParkedIntent::Expired's pause): while
// the battle whose WIN asks this PC's post-match prompt is still live. A
// Rematch pressed over that WIN waits out the other fighters' answers and the
// outro, which the room cannot shorten, so the budget (the room's time to
// finish the match) starts once that battle is over: a 1v1 whose opponent
// takes the prompt's time, or a table of pairs whose last fighter does, is not
// a room that failed to finish. Any other live battle (one being watched, which
// a Ready retires) keeps the budget running, so one that never ends is still
// reported.
inline bool ReadyBudgetWaits(bool battleLive, bool promptsWin) { return battleLive && promptsWin; }

// A Ready belongs to the seat it was pressed from, at a full table. Ends one
// that is parked or awaiting its commit once the room gives this client no
// seat, or empties another seat of its table (a Rematch held through the WIN
// when the opponent, or at a table of pairs a partner, then left): the room
// takes no Ready there, so it would only run out its budget. True if it did.
template <typename Intent, typename RoomSnapshot> bool DropReadyWithoutSeat(Intent& ready, const RoomSnapshot& room) {
    if (!ready.Active() || !room.roomEpoch) return false;
    if (!LocalLeftSeat(room) && SeatsFilled(room.tables[PlaceOf(room, room.localMember).table])) return false;
    ready.Clear();
    return true;
}

} }
