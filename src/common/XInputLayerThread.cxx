#include "XInputLayerThread.hxx"
#include "GamepadRumble.hxx"
#include "SdlPadSource.hxx"
#include "XInputLayer.hxx"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <exception>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace sf4e { namespace gamepads { namespace xinput_layer {

namespace {

std::atomic<bool> s_stopRequested{false};
HANDLE s_stopped = nullptr; // set when the thread has let every pad go
LayerSetup s_setup;

void Say(const std::string& line) { s_setup.log("pads: " + line); }

std::string Quoted(const std::string& name) { return "'" + name + "'"; }

std::string VidPid(const Pad& pad) {
    char text[16];
    std::snprintf(text, sizeof text, "%04X:%04X", pad.vid, pad.pid);
    return text;
}

// What the layer does with a pad, for the log.
const char* Handling(const Pad& pad) {
    switch (pad.status) {
    case Status::Slotted: return "the game reads it as XInput slot";
    case Status::GameRead: return "an XInput pad, which the game reads itself";
    case Status::SteamTwin: return "Steam gives it to the game as its virtual pad; left to Steam";
    case Status::Unmapped: return "SDL has no layout for it; the game reads it through DirectInput";
    case Status::NotInUse:
        return pad.available ? "every XInput slot is taken; it waits for one" : "SDL could not open it; the game reads it through DirectInput";
    }
    return "?";
}

// Bit i when XInput itself has a pad in slot i, for each slot of `which`.
unsigned ProbeRealSlots(unsigned which, unsigned known) {
    for (int slot = 0; slot < kSlots; slot++) {
        if (!((which >> slot) & 1u)) continue;
        if (s_setup.realPadIn(slot)) known |= 1u << slot;
        else known &= ~(1u << slot);
    }
    return known;
}

class LayerThread {
public:
    // Until the game's exit asks it to stop.
    void Run() {
        if (const std::optional<std::string> failed = source_.Start(SdlBackends::NotXInput)) {
            Say("the controller layer could not start SDL (" + *failed + "); the game reads the pads itself");
            SetLayerState(LayerState::Failed);
            return;
        }
        QueueOnlyPadChanges();
        Say("the controller layer started SDL " + SdlVersion() + " (HIDAPI and DirectInput; SDL's XInput off)");
        timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!timer_) timer_ = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
        Rebuild();
        ReadSlots();
        SetLayerState(LayerState::Placed);
        ULONGLONG nextProbe = GetTickCount64() + kProbeMs;
        while (!s_stopRequested) {
            const bool padsChanged = source_.Pump();
            const ULONGLONG now = GetTickCount64();
            if (padsChanged) {
                Rebuild();
                nextProbe = now + kProbeMs;
            } else if (now >= nextProbe) {
                // Every slot when a pad waits for one, else the layer's own.
                const unsigned real = ProbeRealSlots(Waiting() ? 0xFu : HeldSlots(), real_);
                if (real != real_) Place(inventory_.pads, real, "an XInput pad");
                nextProbe = now + kProbeMs;
            }
            ReadSlots();
            ApplyMotors(now);
            // A held slot is read every millisecond, so the game's read once a
            // frame finds the pad at most about a millisecond old; with no pad
            // held, only plugging one in is waited for.
            Wait(HeldSlots() ? 1 : 16);
        }
        Shutdown();
        Say("the controller layer stopped SDL for the game's exit");
    }

    // Lets every pad go: motors stopped, slots back to XInput, handles closed
    // and SDL quit, all on this thread.
    void Shutdown() {
        for (const Pad& pad : inventory_.pads) {
            if (SDL_Gamepad* gamepad = source_.Handle(pad.id)) SDL_RumbleGamepad(gamepad, 0, 0, 0);
        }
        ClearSlots();
        source_.Stop();
        if (timer_) CloseHandle(timer_);
        timer_ = nullptr;
    }

private:
    static constexpr ULONGLONG kProbeMs = 1000;
    // The motors are sent for SDL's 250 ms and sent again every 100 ms while held.
    static constexpr Uint32 kRumbleMs = 250;
    static constexpr ULONGLONG kRumbleRefreshMs = 100;

    // The layer reads states, never SDL's per-press events: only pads coming
    // and going are queued.
    static void QueueOnlyPadChanges() {
        for (const SDL_EventType type : {SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_JOYSTICK_BALL_MOTION, SDL_EVENT_JOYSTICK_HAT_MOTION,
                 SDL_EVENT_JOYSTICK_BUTTON_DOWN, SDL_EVENT_JOYSTICK_BUTTON_UP, SDL_EVENT_JOYSTICK_BATTERY_UPDATED,
                 SDL_EVENT_GAMEPAD_AXIS_MOTION, SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_EVENT_GAMEPAD_BUTTON_UP,
                 SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN, SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION, SDL_EVENT_GAMEPAD_TOUCHPAD_UP,
                 SDL_EVENT_GAMEPAD_SENSOR_UPDATE}) {
            SDL_SetEventEnabled(type, false);
        }
    }

    void Wait(int ms) {
        LARGE_INTEGER due;
        due.QuadPart = -10000LL * ms;
        if (timer_ && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer_, INFINITE);
        else Sleep(static_cast<DWORD>(ms));
    }

    // SDL's pads again, after one came or went: what each is, which the layer
    // opens, and which slot each takes.
    void Rebuild() {
        std::optional<std::vector<Pad>> pads = source_.List();
        if (!pads) {
            Say(std::string("SDL could not list the pads (") + SDL_GetError() + ")");
            return;
        }
        // Only the pads the layer may slot are opened: a pad the game reads
        // through XInput is never SDL's to hold.
        Classify(*pads, {}, ReadsThroughXInput);
        for (const OpenFailure& failure : source_.Hold(*pads)) {
            Say(Quoted(failure.name) + " could not be opened (SDL: " + failure.error + "); left to the game");
        }
        Place(std::move(*pads), ProbeRealSlots(0xFu, 0), nullptr);
    }

    // Which slot each pad takes, with `real` the slots XInput's own pads hold;
    // `why` names what moved the slots when SDL's pads did not.
    void Place(std::vector<Pad> pads, unsigned real, const char* why) {
        real_ = real;
        const std::vector<Pad> before = std::move(inventory_.pads);
        inventory_ = slots_.Update(std::move(pads), {}, {}, real_);
        if (slots_.Changed() && why) Say(std::string(why) + " took or left a slot; the layer's pads move");
        LogChanges(before);
    }

    unsigned HeldSlots() const {
        unsigned mask = 0;
        for (const Pad& pad : inventory_.pads) {
            if (pad.slot >= 0) mask |= 1u << pad.slot;
        }
        return mask;
    }

    // A pad the layer opened waits for a free slot.
    bool Waiting() const {
        return std::any_of(inventory_.pads.begin(), inventory_.pads.end(),
            [](const Pad& pad) { return pad.status == Status::NotInUse && pad.available; });
    }

    void LogChanges(const std::vector<Pad>& before) const {
        const auto find = [](const std::vector<Pad>& pads, Id id) {
            return std::find_if(pads.begin(), pads.end(), [&](const Pad& pad) { return pad.id == id; });
        };
        const auto inSlot = [](const Pad& pad, const char* lead) {
            return pad.slot >= 0 ? lead + std::to_string(pad.slot) : std::string();
        };
        for (const Pad& old : before) {
            if (find(inventory_.pads, old.id) != inventory_.pads.end()) continue;
            Say(Quoted(old.identity.name) + " removed" + inSlot(old, " from slot "));
        }
        for (const Pad& pad : inventory_.pads) {
            const auto old = find(before, pad.id);
            const bool added = old == before.end();
            if (!added && old->status == pad.status && old->available == pad.available && old->slot == pad.slot) continue;
            Say(Quoted(pad.identity.name) + " " + VidPid(pad) + " " + TypeName(pad.type) + (added ? " added: " : " now: ") + Handling(pad) +
                inSlot(pad, " "));
        }
    }

    // Each slot the layer holds, as its pad is now, published with the pads.
    void ReadSlots() {
        std::array<const Pad*, kSlots> inSlot{};
        for (const Pad& pad : inventory_.pads) {
            if (pad.slot >= 0) inSlot[static_cast<size_t>(pad.slot)] = &pad;
        }
        for (int slot = 0; slot < kSlots; slot++) {
            const Pad* pad = inSlot[slot];
            SDL_Gamepad* gamepad = pad ? source_.Handle(pad->id) : nullptr;
            if (!gamepad || !SDL_GamepadConnected(gamepad)) {
                Advance(published_[slot], 0, {});
                continue;
            }
            Advance(published_[slot], pad->id, MapToXInput(ReadState(gamepad)));
        }
        Publish(published_, inventory_.pads);
    }

    // The motors the game asked of each slot, on its pad: sent when they
    // change, and held motors again before SDL's duration runs out
    // (GamepadRumble.hxx's rule).
    void ApplyMotors(ULONGLONG now) {
        const std::array<Motors, kSlots> requested = RequestedMotors();
        for (int slot = 0; slot < kSlots; slot++) {
            const Motors& want = requested[slot];
            Motors& sent = sent_[slot];
            if (!ShouldApplyRumble(want != sent, want.left, want.right, now >= resend_[slot])) continue;
            sent = want;
            resend_[slot] = now + kRumbleRefreshMs;
            if (SDL_Gamepad* gamepad = want.id ? source_.Handle(want.id) : nullptr) SDL_RumbleGamepad(gamepad, want.left, want.right, kRumbleMs);
        }
    }

    SdlPadSource source_;
    Slots slots_{ReadsThroughXInput};
    Inventory inventory_;
    std::array<SlotState, kSlots> published_{};
    std::array<Motors, kSlots> sent_{};
    std::array<ULONGLONG, kSlots> resend_{};
    unsigned real_ = 0;
    HANDLE timer_ = nullptr;
};

DWORD WINAPI LayerMain(void*) {
    if (!s_setup.wanted()) {
        Say("the controller layer is off (the player's setting); the game reads the pads itself");
        SetLayerState(LayerState::Off);
    } else {
        // On this thread's stack: SDL starts, runs and ends here.
        LayerThread thread;
        try {
            thread.Run();
        } catch (const std::exception& e) {
            Say(std::string("the controller layer stopped: ") + e.what());
            thread.Shutdown();
        } catch (...) {
            Say("the controller layer stopped");
            thread.Shutdown();
        }
        if (CurrentLayerState() != LayerState::Failed) SetLayerState(LayerState::Stopped);
    }
    SetEvent(s_stopped);
    return 0;
}

} // namespace

void StartLayer(LayerSetup setup) {
    s_setup = std::move(setup);
    s_stopped = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    SetLayerState(LayerState::Starting);
    const HANDLE thread = s_stopped ? CreateThread(nullptr, 0, &LayerMain, nullptr, 0, nullptr) : nullptr;
    if (!thread) {
        Say("the controller layer's thread could not start (Win32 " + std::to_string(GetLastError()) + "); the game reads the pads itself");
        SetLayerState(LayerState::Failed);
        return;
    }
    CloseHandle(thread);
}

void StopLayer() {
    if (!s_stopped) return;
    s_stopRequested = true;
    if (WaitForSingleObject(s_stopped, kStopWaitMs) != WAIT_OBJECT_0)
        Say("the controller layer did not stop within " + std::to_string(kStopWaitMs) + " ms");
}

}}} // namespace sf4e::gamepads::xinput_layer
