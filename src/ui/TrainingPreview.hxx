#pragma once
#include "V2.hxx"
#include "../training/FrameMeter.hxx"
#include <imgui.h>
#include <string>

// The preview tile beside Screen Display's rows (training overhaul spec 3.5):
// a sample of what the focused row changes, drawn with the HUD's own colours
// and the real option values, never a picture, and the Live view note.
namespace sf4e { namespace ui { namespace training_look {
enum class Sample { None, Meter, Boxes, Inputs, Data, Hud };
// What the tile shows while the row `id` is focused.
Sample SampleFor(const std::string& id);
// Draws the tile in `tile` at design scale `u`; `key` names the Live view button ("LT" or "Tab").
void DrawPreviewTile(ImDrawList* d, v2::Box tile, float u, const std::string& focusedId, const training::MeterOptions& options, const std::string& key);
} } }
