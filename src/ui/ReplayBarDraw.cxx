#include "ReplayBarDraw.hxx"
#include "GameMenu.hxx"
#include "MenuGlyphs.hxx"
#include "V2.hxx"
#include "../common/Localization.hxx"
#include <algorithm>
#include <cfloat>
#include <string>

namespace sf4e { namespace ui { namespace replaybar {
namespace {
void Triangle(ImDrawList* d, ImVec2 c, float r, bool right, ImU32 color) {
    const float x = right ? r : -r;
    d->AddTriangleFilled(ImVec2(c.x - x * .5f, c.y - r * .6f), ImVec2(c.x + x * .5f, c.y), ImVec2(c.x - x * .5f, c.y + r * .6f), color);
}
void Stroke(ImDrawList* d, ImVec2 c, float dx, float r, ImU32 color) {
    d->AddRectFilled(ImVec2(c.x + dx - r * .1f, c.y - r * .6f), ImVec2(c.x + dx + r * .1f, c.y + r * .6f), color);
}
}  // namespace

void DrawIcon(ImDrawList* d, Icon icon, ImVec2 c, float r, bool paused, ImU32 color) {
    switch (icon) {
    case Icon::Start: Stroke(d, c, -r * .75f, r, color); Triangle(d, ImVec2(c.x - r * .15f, c.y), r, false, color); Triangle(d, ImVec2(c.x + r * .45f, c.y), r, false, color); break;
    case Icon::Previous: Triangle(d, ImVec2(c.x - r * .3f, c.y), r, false, color); Triangle(d, ImVec2(c.x + r * .3f, c.y), r, false, color); break;
    case Icon::Back: Triangle(d, ImVec2(c.x - r * .1f, c.y), r, false, color); Stroke(d, c, r * .5f, r, color); break;
    case Icon::PlayPause:
        if (paused) Triangle(d, ImVec2(c.x + r * .1f, c.y), r * 1.2f, true, color);
        else { Stroke(d, c, -r * .3f, r * 1.2f, color); Stroke(d, c, r * .3f, r * 1.2f, color); }
        break;
    case Icon::Forward: Stroke(d, c, -r * .5f, r, color); Triangle(d, ImVec2(c.x + r * .1f, c.y), r, true, color); break;
    case Icon::Next: Triangle(d, ImVec2(c.x - r * .3f, c.y), r, true, color); Triangle(d, ImVec2(c.x + r * .3f, c.y), r, true, color); break;
    case Icon::End: Triangle(d, ImVec2(c.x - r * .45f, c.y), r, true, color); Triangle(d, ImVec2(c.x + r * .15f, c.y), r, true, color); Stroke(d, c, r * .75f, r, color); break;
    }
}

float DrawKeyCap(ImDrawList* d, const char* key, ImVec2 at, float size, ImU32 color) {
    const float font = size * .55f;
    const ImVec2 text = ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0, key);
    const float w = (std::max)(size, text.x + size * .5f);
    d->AddRect(at, ImVec2(at.x + w, at.y + size), color, size * .2f, 0, (std::max)(1.f, size / 16));
    d->AddText(ImGui::GetFont(), font, ImVec2(at.x + (w - text.x) * .5f, at.y + (size - text.y) * .5f), color, key);
    return w;
}

float DrawPrompt(ImDrawList* d, bool pad, const char* glyph, const char* key, ImVec2 at, float size, ImU32 color) {
    if (pad && glyph) { DrawPromptGlyph(d, glyph, at, size, MenuArt(), size / 32); return size; }
    return DrawKeyCap(d, key, at, size, color);
}

void DrawRounds(ImDrawList* d, ImVec2 p0, float w, float h, const int* frames, int rounds, int round, int cursor, float unit) {
    const auto& c = v2::Colors();
    const float gap = 4 * unit;
    int count = 0, sum = 0;
    for (int r = 0; r < rounds; ++r) { if (frames[r] <= 0) break; ++count; sum += frames[r]; }
    if (count == 0 || sum <= 0) return;
    const float room = w - gap * static_cast<float>(count - 1);
    float x = p0.x;
    for (int r = 0; r < count; ++r) {
        const float rw = room * static_cast<float>(frames[r]) / static_cast<float>(sum);
        const bool now = r == round;
        d->AddRectFilled(ImVec2(x, p0.y + h * .35f), ImVec2(x + rw, p0.y + h), now ? c.accent : v2::color::Alpha(c.border, .8f), 2 * unit);
        const std::string name = loc::Tf("replays.controls.round", r + 1);
        const float font = h * .9f, text = ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0, name.c_str()).x;
        if (text + 4 * unit < rw) d->AddText(ImGui::GetFont(), font, ImVec2(x + 3 * unit, p0.y - h * .25f), now ? c.text : c.muted, name.c_str());
        if (now && cursor >= 0) {
            const float at = x + rw * (std::min)(1.f, static_cast<float>(cursor) / static_cast<float>((std::max)(frames[r] - 1, 1)));
            d->AddLine(ImVec2(at, p0.y - h * .1f), ImVec2(at, p0.y + h + 2 * unit), c.text, (std::max)(2.f, 2 * unit));
        }
        x += rw + gap;
    }
}
} } }
