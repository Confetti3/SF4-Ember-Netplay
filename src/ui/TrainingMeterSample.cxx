#include "TrainingPanel.hxx"
#include "TrainingMeterParts.hxx"
#include "Theme.hxx"
#include "GameMenu.hxx"
#include "MenuRows.hxx"
#include "TextPill.hxx"
#include "InputGlyphs.hxx"
#include "../common/ButtonLayoutTypes.hxx"
#include "../common/FighterCatalog.hxx"
#include "../common/Localization.hxx"
#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <string>
#include <vector>

// What shows a sample of the frame meter outside it: the colour key that names
// what each colour of the bars means.
namespace sf4e { namespace ui {
using namespace meter_parts;
unsigned TrainingCellColor(const training::MeterCell& cell, bool angled) {
    return angled ? AngledColor(cell.kind) : BarColor(cell.phase);
}
// The key lists what the bars draw, with the colour they draw it in. Idle has
// no entry: it is the dim gap between moves and has no label.
std::vector<TrainingKeyEntry> TrainingColorKeyEntries(bool angled) {
    struct Named { Phase phase; MeterKind kind; const char* label; };
    static const Named plain[] = {{Phase::Attack, MeterKind::Attack, "training.meter.attack"}, {Phase::Hit, MeterKind::Hit, "training.meter.hit"},
        {Phase::Guard, MeterKind::Guard, "training.meter.block"}, {Phase::Down, MeterKind::Down, "training.meter.knockdown"},
        {Phase::Movement, MeterKind::Movement, "training.meter.move"}, {Phase::Unknown, MeterKind::Sequence, "training.meter.throw"}};
    static const Named angledKinds[] = {{Phase::Attack, MeterKind::Startup, "training.startup"}, {Phase::Attack, MeterKind::Active, "training.meter.active"},
        {Phase::Attack, MeterKind::Recovery, "training.meter.recovery"}, {Phase::Attack, MeterKind::Attack, "training.meter.attack_unsplit"},
        {Phase::Hit, MeterKind::Hit, "training.meter.hit"}, {Phase::Guard, MeterKind::Guard, "training.meter.block"},
        {Phase::Down, MeterKind::Down, "training.meter.knockdown"}, {Phase::Movement, MeterKind::Movement, "training.meter.move"},
        {Phase::Unknown, MeterKind::Sequence, "training.meter.throw"}};
    std::vector<TrainingKeyEntry> entries;
    // In the bars' own colours: TrainingCellColor of a cell of that kind or phase.
    const auto add = [&](const Named& named) { MeterCell cell; cell.kind = named.kind; cell.phase = named.phase; entries.push_back({named.label, named.phase, named.kind, TrainingCellColor(cell, angled)}); };
    if (angled) for (const auto& named : angledKinds) add(named);
    else for (const auto& named : plain) add(named);
    return entries;
}
void DrawTrainingColorKey(bool angled) {
    const float h = ImGui::GetTextLineHeight();
    for (const auto& entry : TrainingColorKeyEntries(angled)) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x, at.y + h * .2f), ImVec2(at.x + h * .6f, at.y + h * .8f), entry.color);
        ImGui::Dummy(ImVec2(h * .6f, h)); ImGui::SameLine(0, 4 * Scale());
        ImGui::TextUnformatted(loc::T(entry.label));
    }
    // Not a colour: the dotted line where hitstop was left out of the bars.
    const ImVec2 at = ImGui::GetCursorScreenPos();
    StopLine(ImGui::GetWindowDrawList(), ImVec2(at.x + h * .15f, at.y + h * .2f), h * .6f, angled ? h * .21f : 0);
    ImGui::Dummy(ImVec2(h * .6f, h)); ImGui::SameLine(0, 4 * Scale());
    ImGui::TextUnformatted(loc::T("training.meter.hitstop"));
}
} }
