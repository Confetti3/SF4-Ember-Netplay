#pragma once
// An XInput controller layer's thread (XInputLayer.hxx): SDL3, through the
// SDL pad source (SdlPadSource.hxx, XInput's backends off), reads the pads
// the game cannot read through XInput, and each one gets an XInput slot no
// real XInput pad holds (GamepadSlots.hxx's Slots), where the game's patched
// XInput reads find it.
//
// SDL lives on this thread alone: its start, its reads, opening and closing
// pads, their motors and its end. SDL's Windows backends start COM on the
// thread that starts them, and SF4 Ember's layer, which ran SDL on the game's
// thread, made the game's pad detection the risky site. The game's threads
// only read what this thread publishes.
//
// Built into ember_sdl_pads, which links SDL statically.
#include <functional>
#include <string>

namespace sf4e { namespace gamepads { namespace xinput_layer {

// What the layer needs of the game.
struct LayerSetup {
    // The player's setting: whether the layer runs at all. Asked on the
    // layer's thread, off the game's, before SDL starts.
    std::function<bool()> wanted;
    // Whether XInput itself has a pad in a slot: the game's own XInput,
    // beneath its patch, never the layer's answer. XInput gives a pad
    // plugged in later the lowest slot it sees free, and the layer's slots
    // look free to it, so the layer moves its pad off a slot a real one took.
    std::function<bool(int slot)> realPadIn;
    // The game's log, a line at a time.
    std::function<void(const std::string&)> log;
};

// Starts the layer's thread, which first asks `wanted` and then starts SDL,
// or says why the game reads the pads itself. Once, after the game's XInput
// imports are patched; returns at once.
void StartLayer(LayerSetup setup);

// The game's exit: the thread lets every pad go (motors stopped, slots back
// to XInput, SDL quit) on its own thread. Waits for it at most kStopWaitMs;
// any thread.
constexpr unsigned long kStopWaitMs = 500;
void StopLayer();

}}} // namespace sf4e::gamepads::xinput_layer
