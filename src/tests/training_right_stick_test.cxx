// SFV/SF6-style right-stick dummy control (RightStickDummy.hxx):
// 8-way direction decoding with deadzone and octant gates, double-tap dash
// neutral tail, stun/reset/menu interruption, and DummyControl coordination.
#include "../training/RightStickDummy.hxx"
#include <cstdio>
#include <stdexcept>
#include <vector>

using namespace sf4e::training;

namespace {
void Require(bool pass, const char* why) {
    if (!pass) throw std::runtime_error(why);
}
}

int main() {
    try {
        constexpr unsigned U = RightStickUp, D = RightStickDown, L = LeftBit, R = RightBit;

        // Deadzone and drift rejection (including XInput's default 8689 drift zone).
        Require(RightStickDirection(0, 0) == 0, "Center did not decode as neutral");
        Require(RightStickDirection(8689, 0) == 0, "Typical right-thumb drift moved dummy");
        Require(RightStickDirection(-13999, 17999) == 0, "Just inside axial deadzones moved dummy");

        // All 8 cardinal and diagonal directions, including INT16_MIN (-32768) without overflow.
        Require(RightStickDirection(RightStickHorizontalDeadzone, 0) == R, "Threshold right failed");
        Require(RightStickDirection(32767, 0) == R, "Full right failed");
        Require(RightStickDirection(-32768, 0) == L, "Full left failed");
        Require(RightStickDirection(0, RightStickVerticalDeadzone) == U, "Threshold up failed");
        Require(RightStickDirection(0, 32767) == U, "Full up failed");
        Require(RightStickDirection(0, -32768) == D, "Full down failed");
        Require(RightStickDirection(23170, 23170) == (U | R), "Up-right diagonal failed");
        Require(RightStickDirection(-23170, 23170) == (U | L), "Up-left diagonal failed");
        Require(RightStickDirection(23170, -23170) == (D | R), "Down-right diagonal failed");
        Require(RightStickDirection(-23170, -23170) == (D | L), "Down-left diagonal failed");

        // Fast horizontal double-tap flicks with slight downward/upward thumb arc must NOT
        // half-crouch or accidentally jump (even at partial deflection).
        Require(RightStickDirection(15000, -7500) == R, "Mid-flick downward arc caused half-crouch");
        Require(RightStickDirection(-16000, -11000) == L, "Left flick downward arc caused half-crouch");
        Require(RightStickDirection(30000, -15000) == R, "Full right flick with slight downward bias caused crouch");
        Require(RightStickDirection(30000, 15000) == R, "Full right flick with slight upward bias caused jump");
        Require(RightStickDirection(10000, 30000) == U, "Slight horizontal tilt while jumping up caused diagonal");
        Require(RightStickDirection(-10000, -30000) == D, "Slight horizontal tilt while crouching caused diagonal");
        // Clearly past both axial thresholds becomes diagonal.
        Require(RightStickDirection(20000, 20000) == (U | R), "Intentional up-right diagonal was not detected");
        Require(RightStickDirection(-20000, -20000) == (D | L), "Intentional down-left diagonal was not detected");

        // RightStickAllowed gating.
        {
            View v; v.available = true; v.ready = true; v.mode = Mode::Idle;
            Require(RightStickAllowed(true, v, false, false, false, 0), "Allowed when idle in Stand");
            Require(RightStickAllowed(true, v, false, false, false, 1), "Allowed in Crouch");
            Require(RightStickAllowed(true, v, false, false, false, 2), "Allowed in Jump");
            Require(RightStickAllowed(true, v, false, false, false, 3), "Allowed in CPU");
            Require(RightStickAllowed(true, v, false, false, false, 4, false), "Allowed in Human when P2 is unassigned");
            Require(!RightStickAllowed(true, v, false, false, false, 4, true), "Disallowed in Human when P2 has a controller");
            Require(RightStickAllowed(true, v, false, false, false, -1), "Allowed before dummy options read");
            Require(!RightStickAllowed(false, v, false, false, false, 0), "Disallowed when setting is off");
            Require(!RightStickAllowed(true, v, true, false, false, 0), "Disallowed while menu is open");
            Require(!RightStickAllowed(true, v, false, true, false, 0), "Disallowed while natively paused");
            Require(!RightStickAllowed(true, v, false, false, true, 0), "Disallowed during Combo check");
            Require(!RightStickAllowed(true, v, false, false, false, 5), "Disallowed during native Record");
            Require(!RightStickAllowed(true, v, false, false, false, 6), "Disallowed during native Playback");
            v.mode = Mode::Standby;
            Require(!RightStickAllowed(true, v, false, false, false, 0), "Disallowed during Standby");
            v.mode = Mode::Recording;
            Require(!RightStickAllowed(true, v, false, false, false, 0), "Disallowed during Recording");
            v.mode = Mode::Playback;
            Require(!RightStickAllowed(true, v, false, false, false, 0), "Disallowed during Playback/Reply");
            v.mode = Mode::Idle; v.ready = false;
            Require(!RightStickAllowed(true, v, false, false, false, 0), "Disallowed when fight is not ready");
        }

        // RightStickDriver: vertical/jump release has no dash tail, horizontal release keeps
        // a neutral tail for double-tap dashes, and non-simulated updates do not consume the tail.
        {
            RightStickDriver driver;
            auto d = driver.Update(true, 0);
            Require(!d.active && d.bits == 0, "Idle stick activated driver");

            // Jump (Up) followed by neutral releases immediately (no dash tail).
            d = driver.Update(true, U);
            Require(d.active && d.bits == U, "Jump input not forwarded");
            driver.Simulated();
            d = driver.Update(true, 0);
            Require(!d.active && d.bits == 0, "Jump left a dash tail");

            // Diagonal jump (Up|Right) also has no dash tail.
            d = driver.Update(true, U | R);
            Require(d.active && d.bits == (U | R), "Forward jump not forwarded");
            driver.Simulated();
            d = driver.Update(true, 0);
            Require(!d.active, "Diagonal jump left a dash tail");

            // Horizontal tap (Right) keeps RightStickDashTailFrames neutral frames,
            // only decremented by Simulated().
            d = driver.Update(true, R);
            Require(d.active && d.bits == R, "Walk right not forwarded");
            driver.Simulated();
            for (int f = 0; f < RightStickDashTailFrames; ++f) {
                // Non-simulated frame (e.g. hitstop/pause skip) must not consume tail.
                d = driver.Update(true, 0);
                Require(d.active && d.bits == 0, "Dash neutral tail dropped early before simulation");
                d = driver.Update(true, 0);
                Require(d.active && d.bits == 0, "Repeated update dropped dash tail");
                driver.Simulated();
            }
            d = driver.Update(true, 0);
            Require(!d.active && d.bits == 0, "Dash neutral tail did not expire");

            // Double-tap dash (Right -> 4 frames Neutral -> Right) stays active continuously.
            Require(driver.Update(true, R).bits == R, "First dash tap failed"); driver.Simulated();
            for (int f = 0; f < 4; ++f) {
                d = driver.Update(true, 0);
                Require(d.active && d.bits == 0, "Neutral gap during dash dropped PC_PAD");
                driver.Simulated();
            }
            d = driver.Update(true, R);
            Require(d.active && d.bits == R, "Second dash tap failed"); driver.Simulated();

            // CancelTail() (e.g. dummy got hit/blocked/knocked down) releases neutral tail immediately.
            d = driver.Update(true, 0);
            Require(d.active && d.bits == 0, "Tail did not start after second tap");
            driver.CancelTail();
            d = driver.Update(true, 0);
            Require(!d.active, "CancelTail did not end neutral tail immediately");

            // Disallowing (menu open / mode switch) clears tail immediately.
            driver.Update(true, L); driver.Simulated();
            Require(!driver.Update(false, 0).active, "Disallowed update stayed active");
            Require(!driver.Update(true, 0).active, "Tail survived disallowed update");
        }

        // Integration with Session + DummyControl:
        // Double-tap dash keeps PC_PAD continuously, then hands control back to Dummy Action
        // cleanly after the dash tail + DummyInputLag, and pause-menu action changes reconcile cleanly.
        {
            Session session;
            DummyControl control;
            RightStickDriver driver;
            int dummyAction = 0; // Stand
            session.Enter();
            session.SetReady(true);

            const auto tick = [&](int rx, int ry, bool menu = false) {
                if (control.Reconcile(dummyAction)) {
                    driver.Reset();
                    session.Apply({Action::Stop, session.GetView().generation});
                }
                const InputPlan plan = PlanInput(session.GetView(), menu);
                const bool allowed = RightStickAllowed(true, session.GetView(), menu, false, false, dummyAction);
                const auto drive = plan.read ? driver.Update(allowed, allowed ? RightStickDirection(rx, ry) : 0u) : RightStickDriver::Drive{};
                if (!plan.read) driver.Reset();
                const auto step = control.Follow(plan.suppliesDummy || drive.active, dummyAction);
                if (plan.read) {
                    Frame physical{};
                    physical[0] = {0x10, 0x10}; // P1 pressing LP
                    auto out = session.Prepare(physical);
                    if (drive.active) out[1] = {drive.bits, drive.bits, 0, 0};
                    // P1 must remain completely untouched while right stick moves dummy.
                    if (session.GetView().mode == Mode::Idle) Require(out[0].raw == 0x10, "Right stick altered P1 input");
                    session.Commit(out);
                }
                control.Simulated();
                driver.Simulated();
                return step;
            };

            // Resting stick: DummyControl stays None.
            Require(tick(0, 0) == DummyControl::Step::None, "Resting right stick engaged DummyControl");

            // Double-tap forward dash: Right (2f) -> Neutral (3f) -> Right (2f).
            Require(tick(32767, 0) == DummyControl::Step::Begin, "First tap did not begin PC_PAD");
            Require(tick(32767, 0) == DummyControl::Step::Keep, "Held right did not keep PC_PAD");
            for (int i = 0; i < 3; ++i)
                Require(tick(0, 0) == DummyControl::Step::Keep, "Neutral gap between dash taps dropped PC_PAD");
            Require(tick(32767, 0) == DummyControl::Step::Keep, "Second tap did not keep PC_PAD");
            Require(tick(32767, 0) == DummyControl::Step::Keep, "Held second tap did not keep PC_PAD");

            // Release stick: stays on PC_PAD for RightStickDashTailFrames + DummyInputLag (1), then Step::End.
            for (int i = 0; i < RightStickDashTailFrames + DummyInputLag; ++i)
                Require(tick(0, 0) == DummyControl::Step::Keep, "PC_PAD ended before tail + DummyInputLag finished");
            Require(tick(0, 0) == DummyControl::Step::End, "PC_PAD did not return to Dummy Action after release");
            Require(tick(0, 0) == DummyControl::Step::None, "DummyControl did not settle back to None");

            // Pause-menu action change while driving reconciles cleanly.
            Require(tick(-32768, 0) == DummyControl::Step::Begin, "Left tilt did not begin PC_PAD");
            dummyAction = 1; // Pause menu changed Stand -> Crouch
            Require(tick(0, 0) == DummyControl::Step::None, "Pause menu action change did not reconcile and stop right-stick tail");
        }

        std::printf("TrainingRightStick passed\n");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "TrainingRightStick failed: %s\n", e.what());
        return 1;
    }
}
