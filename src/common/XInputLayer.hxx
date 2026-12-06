#pragma once
// An XInput controller layer's slots, for a game that reads its pads through
// XInput and patches its own XInput imports: a PlayStation pad, a Switch Pro
// pad or a stick in its PlayStation or DirectInput mode, which the game would
// otherwise reach only through DirectInput (where Ember's menus cannot read
// it), answers the game's reads of an XInput slot no real XInput pad holds.
// The layer's thread (XInputLayerThread.hxx) reads those pads with SDL and
// publishes here; the game's patched XInput calls answer from here (FillState,
// FillCapabilities, SetMotors), and the game's DirectInput filter hides the
// copies of the pads served here (PublishedPads). SFxT Ember's layer; SFV
// Ember's mod/PadLayer is the same model, still its own copy.
//
// Which pad takes which slot is GamepadSlots.hxx's model (Classify and Slots,
// with the slots real XInput pads hold as occupied). Links no SDL, so a
// game's tests link it. One layer per process: the published state is the
// process's. Any thread.
#include "GamepadSlots.hxx"
#include "XInputMapping.hxx"
#include <windows.h>
#include <xinput.h>
#include <array>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace sf4e { namespace gamepads { namespace xinput_layer {

// XInput's slots.
constexpr int kSlots = 4;

// Windows names an XInput device's interface with "IG_" (Microsoft's "XInput
// and DirectInput"), and SDL's own XInput backend names its devices
// "XInput#N". Case does not matter in a device path.
inline bool XInputPath(std::string_view path) {
    if (path.substr(0, 7) == "XInput#") return true;
    for (size_t i = 0; i + 3 <= path.size(); i++) {
        if (std::toupper(static_cast<unsigned char>(path[i])) == 'I' &&
            std::toupper(static_cast<unsigned char>(path[i + 1])) == 'G' && path[i + 2] == '_') return true;
    }
    return false;
}

// The layer's rule for the pads the game reads itself (Classify's
// GameReadsPad): an XInput device (an Xbox pad, a stick in its XInput mode)
// or Steam's virtual pad. The layer never opens one. Every other pad SDL maps
// is the layer's, a DirectInput stick included.
inline bool ReadsThroughXInput(const Pad& pad) {
    return XInputPath(pad.identity.path) || pad.type == Type::Xbox360 || pad.type == Type::XboxOne || SteamVirtual(pad);
}

// A slot as the game reads it from the layer: its pad (0: the layer does not
// hold it), XINPUT_STATE's packet number and gamepad.
struct SlotState {
    Id id = 0;
    std::uint32_t packet = 0;
    XInputFields fields;
};

// XInput's packet number changes whenever the state does: a new pad in the
// slot, or any button, trigger or stick.
inline void Advance(SlotState& slot, Id id, const XInputFields& fields) {
    if (id != slot.id || fields != slot.fields) slot.packet++;
    slot.id = id;
    slot.fields = id ? fields : XInputFields{};
}

// The layer's life, for what waits on its first placement (the game's
// DirectInput enumeration, a title's pad pick).
enum class LayerState {
    NotStarted, // the game did not start it (its imports were not patched)
    Starting,   // SDL starts and lists the pads
    Placed,     // the pads have their slots; DirectInput copies of the layer's pads are hidden from now on
    Off,        // the player's setting
    Failed,     // SDL could not start, or the thread could not
    Stopped,    // the game's exit
};
const char* Describe(LayerState state);

// How long anything waits for the layer to place the pads: SDL lists them in
// well under a second, so past this it is taken as stuck, and the game goes
// on without it.
constexpr std::uint64_t kStartLimitMs = 3000;

// Whether the layer has said where the pads are, or never will: anything but
// Starting, or Starting for longer than kStartLimitMs. `startedMs` is when it
// began starting.
inline bool Settled(LayerState state, std::uint64_t startedMs, std::uint64_t nowMs) {
    return state != LayerState::Starting || nowMs - startedMs >= kStartLimitMs;
}

// --- The published state (XInputLayer.cxx).

// The layer's state (Starting records the time Settled counts from).
void SetLayerState(LayerState state);
LayerState CurrentLayerState();
bool LayerSettled();
// The calling thread waits until the layer has settled (at most
// kStartLimitMs from its start).
void WaitUntilSettled();

// The layer thread, after each read of its pads: the slots' states, and SDL's
// pads with the slot each holds.
void Publish(const std::array<SlotState, kSlots>& slots, std::vector<Pad> pads);
// SDL's pads as last published (slot and status included), for the game's
// DirectInput filter.
std::vector<Pad> PublishedPads();
// The pad the layer holds in a slot.
std::optional<Pad> PadInSlot(int slot);

// The game's XInputGetState: false when the layer does not hold the slot, so
// the call goes on to XInput.
bool FillState(int slot, XINPUT_STATE* state);
// The game's XInputGetCapabilities: a wired gamepad with every button, both
// triggers, both sticks and both motors. Never an arcade stick: a game may
// read an arcade stick's right stick and triggers differently (SFxT does).
bool FillCapabilities(int slot, XINPUT_CAPABILITIES* capabilities);
// The game's XInputSetState: the motors are kept for the layer thread to
// apply (RequestedMotors).
bool SetMotors(int slot, const XINPUT_VIBRATION& vibration);

// The motors the game last asked of a slot, for the pad the slot held then.
struct Motors {
    Id id = 0;
    std::uint16_t left = 0, right = 0;
    bool operator==(const Motors& other) const { return id == other.id && left == other.left && right == other.right; }
    bool operator!=(const Motors& other) const { return !(*this == other); }
};
std::array<Motors, kSlots> RequestedMotors();

// Forgets every slot and pad (the layer stops holding any).
void ClearSlots();

}}} // namespace sf4e::gamepads::xinput_layer
