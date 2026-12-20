#pragma once
#include <imgui.h>

// The replay bar's drawing, shared by the replay controls' strip (ReplayPlaybackHud.cxx), which plays a replay with
// the pad, the keyboard and the mouse, and the video editor's timeline (CameraTimeline.cxx), which takes the mouse
// and the keyboard: the seven buttons' icons as a player's transport draws them, a key or pad prompt, and the rounds
// as a strip of their lengths with the one playing lit.
namespace sf4e { namespace ui { namespace replaybar {
// The bar's seven buttons, left to right: the start, the previous round or mark, a frame back, play or pause, a
// frame on, the next round or mark, the end.
enum class Icon { Start, Previous, Back, PlayPause, Forward, Next, End };
constexpr int IconCount = 7;
// The icon in a square `r` from its centre `c`; play or pause by `paused`.
void DrawIcon(ImDrawList* d, Icon icon, ImVec2 c, float r, bool paused, ImU32 color);
// A key's name on a small cap, `size` high, its left at `at`; its width.
float DrawKeyCap(ImDrawList* d, const char* key, ImVec2 at, float size, ImU32 color);
// A pad's own glyph (MenuGlyphs.hxx) when `pad` and there is one, else the key's cap; its width.
float DrawPrompt(ImDrawList* d, bool pad, const char* glyph, const char* key, ImVec2 at, float size, ImU32 color);
// The rounds from `p0`, `w` by `h`: a segment each as long as its frames (`rounds` of them in `frames`, 0 past the
// last), `round` in the accent and each named where its name fits. With `cursor` at 0 or more a playhead stands at
// that frame of `round`.
void DrawRounds(ImDrawList* d, ImVec2 p0, float w, float h, const int* frames, int rounds, int round, int cursor, float unit);
} } }
