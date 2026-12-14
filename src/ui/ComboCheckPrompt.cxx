#include "TrainingPanel.hxx"
#include "MenuProbes.hxx"
#include "Theme.hxx"
#include "../common/Localization.hxx"
#include <cfloat>
#include <string>

// What Combo check asks of Player 1 while it records their combo, across the
// top of the fight under the game's timer: what to do, the hits so far, the
// seconds of neutral left, and for a moment after, the combo it kept.
namespace sf4e { namespace ui {
namespace {
void Line(ImDrawList* draw, const char* id, float tall, float y, ImU32 colour, const std::string& text) {
    const auto* vp = ImGui::GetMainViewport();
    auto* font = ImGui::GetFont();
    // A long translation in a narrow window shrinks to nine tenths of its width.
    const float room = vp->Size.x * .9f, wide = font->CalcTextSizeA(tall, FLT_MAX, 0, text.c_str()).x;
    const float size = wide > room ? tall * room / wide : tall;
    const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str());
    ReportMenuText(id, size, size, extent.x, room);
    const ImVec2 at(vp->Pos.x + (vp->Size.x - extent.x) / 2, y);
    const float pad = size * .4f;
    // On the theme's window colour, so it reads over any stage.
    draw->AddRectFilled(ImVec2(at.x - pad * 2, at.y - pad), ImVec2(at.x + extent.x + pad * 2, at.y + extent.y + pad), ImGui::GetColorU32(ImGuiCol_WindowBg), pad);
    draw->AddText(font, size, at, colour, text.c_str());
}
}

void ComboCheckPrompt(const training::View& view, bool shown) {
    namespace cc = training::combo_check;
    if (!view.available || !shown) return;
    const cc::Prompt prompt = cc::RecordPrompt(view.check);
    if (prompt.kind == cc::Prompt::None) return;
    const auto* vp = ImGui::GetMainViewport();
    auto* draw = ImGui::GetForegroundDrawList();
    const float size = 30 * Scale(), small = size * .7f, y = vp->Pos.y + vp->Size.y * TrainingPromptTop;
    switch (prompt.kind) {
    case cc::Prompt::Begin:
        Line(draw, "combo-check-begin", size, y, palette::Ivory, loc::T("training.combo_check.prompt.begin"));
        Line(draw, "combo-check-begin-detail", small, y + size * 1.6f, palette::Muted, loc::Tf("training.combo_check.prompt.begin_detail", cc::IdleStop / 60));
        break;
    case cc::Prompt::Recording:
        Line(draw, "combo-check-recording", size, y, palette::Ember, loc::Tf("training.combo_check.prompt.recording", prompt.hits));
        break;
    case cc::Prompt::Keeping:
        Line(draw, "combo-check-keeping", size, y, palette::Ready, loc::Tf("training.combo_check.prompt.keeping", prompt.seconds));
        break;
    case cc::Prompt::Kept:
        Line(draw, "combo-check-kept", size, y, palette::Ready, loc::Tf("training.combo_check.prompt.kept", prompt.hits));
        break;
    case cc::Prompt::None: break;
    }
}
} }
