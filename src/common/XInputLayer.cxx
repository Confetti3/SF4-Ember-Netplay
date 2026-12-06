#include "XInputLayer.hxx"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <utility>

namespace sf4e { namespace gamepads { namespace xinput_layer {

namespace {

// The game reads pads on its own thread and Ember's menus on theirs; the
// layer thread publishes about once a millisecond. A read copies what it
// needs under the lock, and nothing waits on anything else while it is held.
std::mutex s_mutex;
std::condition_variable s_settled;
LayerState s_state = LayerState::NotStarted;
std::uint64_t s_startedMs = 0;
std::array<SlotState, kSlots> s_slots;
std::array<Motors, kSlots> s_motors;
std::vector<Pad> s_pads;

bool InRange(int slot) { return slot >= 0 && slot < kSlots; }

} // namespace

const char* Describe(LayerState state) {
    switch (state) {
    case LayerState::NotStarted: return "not started";
    case LayerState::Starting: return "starting";
    case LayerState::Placed: return "running";
    case LayerState::Off: return "off";
    case LayerState::Failed: return "failed";
    case LayerState::Stopped: return "stopped";
    }
    return "?";
}

void SetLayerState(LayerState state) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_state = state;
        if (state == LayerState::Starting) s_startedMs = GetTickCount64();
    }
    s_settled.notify_all();
}

LayerState CurrentLayerState() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_state;
}

bool LayerSettled() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return Settled(s_state, s_startedMs, GetTickCount64());
}

void WaitUntilSettled() {
    std::unique_lock<std::mutex> lock(s_mutex);
    while (!Settled(s_state, s_startedMs, GetTickCount64())) {
        const std::uint64_t waited = GetTickCount64() - s_startedMs;
        s_settled.wait_for(lock, std::chrono::milliseconds(kStartLimitMs > waited ? kStartLimitMs - waited : 0));
    }
}

void Publish(const std::array<SlotState, kSlots>& slots, std::vector<Pad> pads) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_slots = slots;
    s_pads = std::move(pads);
    // A slot that changed pads keeps no motors asked of the pad before.
    for (int slot = 0; slot < kSlots; slot++) {
        if (s_motors[slot].id != slots[slot].id) s_motors[slot] = {};
    }
}

std::vector<Pad> PublishedPads() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_pads;
}

std::optional<Pad> PadInSlot(int slot) {
    if (!InRange(slot)) return std::nullopt;
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_slots[slot].id) return std::nullopt;
    for (const Pad& pad : s_pads) {
        if (pad.id == s_slots[slot].id) return pad;
    }
    return std::nullopt;
}

bool FillState(int slot, XINPUT_STATE* state) {
    if (!InRange(slot) || !state) return false;
    SlotState held;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        held = s_slots[slot];
    }
    if (!held.id) return false;
    const XInputFields& f = held.fields;
    *state = {};
    state->dwPacketNumber = held.packet;
    state->Gamepad.wButtons = f.buttons;
    state->Gamepad.bLeftTrigger = f.leftTrigger;
    state->Gamepad.bRightTrigger = f.rightTrigger;
    state->Gamepad.sThumbLX = f.leftX;
    state->Gamepad.sThumbLY = f.leftY;
    state->Gamepad.sThumbRX = f.rightX;
    state->Gamepad.sThumbRY = f.rightY;
    return true;
}

bool FillCapabilities(int slot, XINPUT_CAPABILITIES* capabilities) {
    if (!InRange(slot) || !capabilities) return false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_slots[slot].id) return false;
    }
    *capabilities = {};
    capabilities->Type = XINPUT_DEVTYPE_GAMEPAD;
    capabilities->SubType = XINPUT_DEVSUBTYPE_GAMEPAD;
    capabilities->Gamepad = {0xF3FF, 255, 255, 32767, 32767, 32767, 32767};
    capabilities->Vibration = {65535, 65535};
    return true;
}

bool SetMotors(int slot, const XINPUT_VIBRATION& vibration) {
    if (!InRange(slot)) return false;
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_slots[slot].id) return false;
    s_motors[slot] = {s_slots[slot].id, vibration.wLeftMotorSpeed, vibration.wRightMotorSpeed};
    return true;
}

std::array<Motors, kSlots> RequestedMotors() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_motors;
}

void ClearSlots() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_slots = {};
    s_motors = {};
    s_pads.clear();
}

}}} // namespace sf4e::gamepads::xinput_layer
