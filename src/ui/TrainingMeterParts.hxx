#pragma once
#include "Theme.hxx"
#include "../training/FrameMeter.hxx"
#include <imgui.h>
#include <algorithm>

// The frame meter's colours and marks, shared by the meter (TrainingMeter.cxx)
// and what shows a sample of it (TrainingMeterSample.cxx: the colour key).
namespace sf4e { namespace ui { namespace meter_parts {
using namespace training;
inline ImU32 PhaseColor(Phase phase) {
    switch (phase) {
    case Phase::Neutral: return IM_COL32(100, 112, 110, 255);
    case Phase::Movement: return IM_COL32(88, 160, 204, 255);
    case Phase::Attack: return palette::Ember;
    case Phase::Guard: return IM_COL32(109, 151, 241, 255);
    case Phase::Hit: return IM_COL32(232, 91, 103, 255);
    case Phase::Down: return IM_COL32(178, 123, 210, 255);
    default: return IM_COL32(220, 206, 166, 255);
    }
}
inline ImU32 CellAlpha(ImU32 color, bool idle) {
    return (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(idle ? 130 : 215) << IM_COL32_A_SHIFT);
}
// What a bar cell and the F6 colour key both draw for a phase; idle is dimmer.
inline ImU32 BarColor(Phase phase) { return CellAlpha(PhaseColor(phase), phase == Phase::Neutral); }
// Angled bars: an attack's startup, active and recovery in the theme's green,
// Ember and amber, and an attack whose script names no boundary in Muted.
// Hitstun and blockstun keep the flat bars' colours, as does every other kind.
inline ImU32 KindColor(MeterKind kind) {
    switch (kind) {
    case MeterKind::Startup: return palette::Ready;
    case MeterKind::Active: return palette::Ember;
    case MeterKind::Recovery: return ImGui::ColorConvertFloat4ToU32(ToneColor(Tone::Pending));
    case MeterKind::Attack: return palette::Muted;
    case MeterKind::Neutral: return PhaseColor(Phase::Neutral);
    case MeterKind::Movement: return PhaseColor(Phase::Movement);
    case MeterKind::Guard: return PhaseColor(Phase::Guard);
    case MeterKind::Hit: return PhaseColor(Phase::Hit);
    case MeterKind::Down: case MeterKind::Rise: return PhaseColor(Phase::Down);
    default: return PhaseColor(Phase::Unknown);
    }
}
inline ImU32 AngledColor(MeterKind kind) { return CellAlpha(KindColor(kind), kind == MeterKind::Neutral); }
constexpr ImU32 StopColor = IM_COL32(120, 200, 255, 235);
// The stop line's dashes, slanted by slant, over a box from origin height tall.
inline void StopLine(ImDrawList* draw, ImVec2 origin, float height, float slant) {
    for (int dash = 0; dash < 3; ++dash) {
        const float a = dash / 3.f, b = a + 1 / 6.f;
        draw->AddLine(ImVec2(origin.x + slant * (1 - a), origin.y + height * a), ImVec2(origin.x + slant * (1 - b), origin.y + height * b), StopColor, (std::max)(1.f, height / 10));
    }
}
} } }
