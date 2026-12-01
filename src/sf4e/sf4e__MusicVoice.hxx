#pragma once
#include <cstdint>
#include <functional>
#include <vector>

// Ember's own music voice: an MP3 (Mp3.hxx) played on an XAudio2 source
// voice of its own, from XAudio2_7.dll as the game's sound uses it (also
// FAudio's under Proton). Everything runs on one thread of its own, which
// makes the engine and the voice: never the draw thread, a GGPO callback or
// a re-simulated frame. It plays at the game's music volume, and is silent
// where the game's sound is (BackgroundPlay::SoundHeard). The game side
// (sf4e__Music) decides when it plays and pauses the game's music meanwhile.
namespace sf4e { namespace MusicVoice {
// Plays what `load` returns, from its start and again from there at its
// end, until Stop or the next Play. `load` runs on the voice's thread.
void Play(std::function<std::vector<std::uint8_t>()> load);
void Stop();
void Pause(bool pause);
// Since the last Play: the file could not be played (nothing loaded, no
// frame in it, no voice). A neutral warning is logged once for it.
bool Failed();
} }
