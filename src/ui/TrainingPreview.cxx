#include "TrainingPreview.hxx"
#include "TrainingPanel.hxx"
#include "TrainingMeterParts.hxx"
#include "../training/PracticeSettings.hxx"
#include "MenuPresentation.hxx"
#include "MenuProbes.hxx"
#include "Theme.hxx"
#include "../common/Localization.hxx"
#include <algorithm>
#include "../training/HitBoxes.hxx"
#include <array>
#include <cfloat>
#include <cstring>
#include <vector>

namespace sf4e { namespace ui { namespace training_look {
namespace {
using namespace meter_parts;
using training::MeterOptions;
constexpr ImU32 CaptionColor = palette::look::Caption;
using v2::color::Fade;
// The hitbox palette's places (palette::hitbox) for the kinds the sample draws.
constexpr int HurtBox = static_cast<int>(training::BoxKind::Hurt), ThrowableBox = static_cast<int>(training::BoxKind::Throwable), HitBox = static_cast<int>(training::BoxKind::Hit);
// `text` in `width`: a long one shrinks to 82% (never under 12 px), then is cut. Each is also in the description.
void Line(ImDrawList* d, ImVec2 at, float width, const std::string& text, float size, ImU32 color, float align = 0) {
    if (text.empty() || width <= 0) return;
    ImFont* font = ImGui::GetFont();
    const auto wide = [&](float s, const std::string& t) { return font->CalcTextSizeA(s, FLT_MAX, 0, t.c_str()).x; };
    float drawn = size, w = wide(size, text);
    if (w > width) { drawn = (std::max)((std::min)(size, (std::max)(size * .82f, 12.f)), size * width / w); w = wide(drawn, text); }
    std::string shown = text;
    if (w > width) { shown = v2::Fit(text, width, drawn, font, false); w = wide(drawn, shown); }
    d->AddText(font, drawn, ImVec2(at.x + (width - w) * align, at.y), color, shown.c_str());
}
float Text(float design, float u) { return (std::max)(design * u, 12.f); }
// A run of cells of one kind in a bar: angled bars lean, the others stand.
struct Run { training::MeterKind kind; training::Phase phase; int frames; };
void Bar(ImDrawList* d, ImVec2 at, float width, float height, const std::vector<Run>& runs, bool angled, float alpha) {
    int total = 0;
    for (const auto& run : runs) total += run.frames;
    const float cell = width / static_cast<float>(total), lean = angled ? height * .3f : 0;
    float x = at.x;
    for (const auto& run : runs) {
        const float w = cell * static_cast<float>(run.frames);
        const ImU32 color = Fade(angled ? AngledColor(run.kind) : BarColor(run.phase), alpha);
        const ImVec2 a(x + lean, at.y), b(x + w + lean, at.y), c(x + w, at.y + height), e(x, at.y + height);
        d->AddQuadFilled(a, b, c, e, color);
        x += w;
    }
}
void Screen(ImDrawList* d, v2::Box b, float u) {
    d->AddRectFilled(b.min, b.max, palette::look::Sky, 3 * u);
    d->AddRectFilled(ImVec2(b.min.x, b.min.y + b.H() * .8f), b.max, palette::look::Floor, 3 * u, ImDrawFlags_RoundCornersBottom);
    d->AddRect(b.min, b.max, v2::Colors().border, 3 * u, 0, u);
}
void Swatch(ImDrawList* d, ImVec2 at, float size, ImU32 color) { d->AddRectFilled(at, ImVec2(at.x + size, at.y + size), color); }
// One legend entry: the colour and its name, a row of `step` pixels.
void Entry(ImDrawList* d, ImVec2 at, float width, float step, ImU32 color, const char* label, float u) {
    Swatch(d, ImVec2(at.x, at.y + 2 * u), step - 6 * u, color);
    Line(d, ImVec2(at.x + step, at.y), width - step, label, Text(14, u), palette::Ivory);
}
void MeterSample(ImDrawList* d, v2::Box s, float u, const MeterOptions& o, float& legendFrom) {
    using training::MeterKind; using training::Phase;
    Screen(d, s, u);
    if (!o.bars) {
        Line(d, ImVec2(s.min.x, s.min.y + s.H() * .42f), s.W(), loc::T("training.menu.why.meter_off"), Text(14, u), CaptionColor, .5f);
        legendFrom = s.max.y + 10 * u;
        return;
    }
    const bool angled = o.style != training::MeterStyle::Flat, classic = o.style == training::MeterStyle::Classic;
    const float height = (classic ? o.barHeight * .7f : 12.f) * u * (1 + o.size * .12f), gap = 4 * u;
    // Its bottom edge at the chosen percent of the screen's height.
    const float bottom = s.min.y + s.H() * static_cast<float>(o.position) / 100.f;
    const float top = (std::max)(s.min.y + 4 * u, bottom - 2 * height - gap);
    const float left = s.min.x + 12 * u, width = s.W() - 24 * u;
    const std::vector<Run> one{{MeterKind::Neutral, Phase::Neutral, 4}, {MeterKind::Startup, Phase::Attack, 6}, {MeterKind::Active, Phase::Attack, 3}, {MeterKind::Recovery, Phase::Attack, 9}, {MeterKind::Neutral, Phase::Neutral, 6}};
    const std::vector<Run> two{{MeterKind::Neutral, Phase::Neutral, 8}, {MeterKind::Guard, Phase::Guard, 12}, {MeterKind::Neutral, Phase::Neutral, 8}};
    Bar(d, ImVec2(left, top), width, height, one, angled, 1);
    Bar(d, ImVec2(left, top + height + gap), width, height, two, angled, 1);
    if (o.recovery) Line(d, ImVec2(left, top - Text(14, u) - 2 * u), width, "+9", Text(14, u), palette::Ivory, 1);
    legendFrom = s.max.y + 10 * u;
}
void BoxSample(ImDrawList* d, v2::Box s, float u, const MeterOptions& o, float& legendFrom) {
    Screen(d, s, u);
    const float k = o.hitboxes ? 1.f : .35f;
    const float cx = s.min.x + s.W() * .5f, foot = s.min.y + s.H() * .8f, h = s.H() * .62f, w = h * .34f;
    const auto quad = [&](ImVec2 a, ImVec2 b, ImU32 line, ImU32 fill) {
        d->AddRectFilled(a, b, Fade(fill, k)); d->AddRect(a, b, Fade(line, k), 0, 0, 2 * u);
    };
    if (o.throwBoxes) quad(ImVec2(cx - w * .9f, foot - h * .78f), ImVec2(cx + w * .9f, foot), palette::hitbox::Line[ThrowableBox], palette::hitbox::Fill[ThrowableBox]);
    if (o.hurtBoxes) {
        quad(ImVec2(cx - w * .5f, foot - h), ImVec2(cx + w * .5f, foot - h * .78f), palette::hitbox::Line[HurtBox], palette::hitbox::Fill[HurtBox]);
        quad(ImVec2(cx - w * .6f, foot - h * .78f), ImVec2(cx + w * .6f, foot - h * .34f), palette::hitbox::Line[HurtBox], palette::hitbox::Fill[HurtBox]);
        quad(ImVec2(cx - w * .5f, foot - h * .34f), ImVec2(cx + w * .5f, foot), palette::hitbox::Line[HurtBox], palette::hitbox::Fill[HurtBox]);
    }
    quad(ImVec2(cx + w * .9f, foot - h * .72f), ImVec2(cx + w * 1.9f, foot - h * .56f), palette::hitbox::Line[HitBox], palette::hitbox::Fill[HitBox]);
    if (o.skeleton) {
        const ImU32 white = Fade(palette::hitbox::Skeleton, k);
        const ImVec2 head(cx, foot - h * .9f), hip(cx, foot - h * .38f), hand(cx + w * 1.4f, foot - h * .64f), knee(cx - w * .2f, foot - h * .18f);
        d->AddLine(head, hip, white, 2 * u); d->AddLine(hip, knee, white, 2 * u); d->AddLine(ImVec2(cx, foot - h * .68f), hand, white, 2 * u);
        for (const ImVec2 p : {head, hip, hand, knee}) d->AddCircleFilled(p, 3 * u, white);
    }
    legendFrom = s.max.y + 10 * u;
}
void ArrowMark(ImDrawList* d, ImVec2 c, float r, int dx, int dy, ImU32 color) {
    const ImVec2 along(static_cast<float>(dx), static_cast<float>(dy)), across(-along.y, along.x);
    d->AddTriangleFilled(ImVec2(c.x + along.x * r, c.y + along.y * r), ImVec2(c.x - along.x * r * .6f + across.x * r * .8f, c.y - along.y * r * .6f + across.y * r * .8f),
        ImVec2(c.x - along.x * r * .6f - across.x * r * .8f, c.y - along.y * r * .6f - across.y * r * .8f), color);
}
void InputSample(ImDrawList* d, v2::Box s, float u, const MeterOptions& o, float& legendFrom) {
    Screen(d, s, u);
    if (o.inputs == training::InputDisplay::Off) {
        Line(d, ImVec2(s.min.x, s.min.y + s.H() * .42f), s.W(), loc::T("common.off"), Text(16, u), CaptionColor, .5f);
        legendFrom = s.max.y + 10 * u;
        return;
    }
    const bool stick = o.inputs != training::InputDisplay::Arrows, arrows = o.inputs != training::InputDisplay::Stick;
    const float cy = s.min.y + s.H() * .5f;
    float x = s.min.x + 18 * u;
    if (stick) {
        const float r = 24 * u;
        d->AddCircle(ImVec2(x + r, cy), r, palette::Muted, 0, 1.5f * u);
        d->AddCircleFilled(ImVec2(x + r + r * .5f, cy + r * .5f), 8 * u, palette::Ember);
        for (int i = 0; i < 3; ++i) d->AddCircleFilled(ImVec2(x + 2 * r + 20 * u + i * 16 * u, cy - 6 * u), 5 * u, i == 1 ? palette::Ivory : Fade(palette::Muted, .6f));
        x += 2 * r + 80 * u;
    }
    if (arrows) {
        const int steps[3][2] = {{0, 1}, {1, 1}, {1, 0}};
        const float start = stick ? x : s.min.x + 28 * u;
        for (int i = 0; i < 3; ++i) {
            const float ax = start + i * 36 * u;
            ArrowMark(d, ImVec2(ax, cy), 9 * u, steps[i][0], steps[i][1], palette::Ivory);
            Line(d, ImVec2(ax - 9 * u, cy + 12 * u), 18 * u, std::to_string(2 + i), Text(12, u), CaptionColor, .5f);
        }
    }
    legendFrom = s.max.y + 10 * u;
}
void DataSample(ImDrawList* d, v2::Box s, float u, const MeterOptions& o, float& legendFrom) {
    Screen(d, s, u);
    const bool both = o.dataFighters == training::DataFighter::Both;
    const float inset = 14 * u, line = Text(16, u) + 2 * u;
    // The Data panel's own window ground at its opacity.
    const ImU32 ground = v2::color::Alpha(v2::Colors().ink, o.dataOpacity / 100.f);
    d->AddRectFilled(ImVec2(s.min.x + 8 * u, s.min.y + 8 * u), ImVec2(s.max.x - 8 * u, s.max.y - 8 * u), ground, 3 * u);
    const float columns = both ? 2.f : 1.f, colW = (s.W() - 2 * inset - 16 * u) / columns;
    const char* const names[] = {"P1", "P2"};
    struct Part { const training::HudPart* part; const char* value; };
    const char* const values[] = {"12", "-1.20", "0", "612", "2", "34"};
    for (int c = 0; c < static_cast<int>(columns); ++c) {
        float y = s.min.y + 12 * u;
        const float x = s.min.x + inset + 8 * u + colW * static_cast<float>(c);
        Line(d, ImVec2(x, y), colW, both ? names[c] : (o.dataFighters == training::DataFighter::P1 ? names[0] : names[1]), Text(13, u), palette::Ember);
        y += line;
        int i = 0;
        for (const auto& part : training::DataParts) {
            if (o.*part.shown) {
                if (y + line > s.max.y - 8 * u) break;
                Line(d, ImVec2(x, y), colW * .6f, loc::T(part.label), Text(13, u), CaptionColor);
                Line(d, ImVec2(x + colW * .55f, y), colW * .4f, values[i], Text(13, u), palette::Ivory, 1);
                y += line * .9f;
            }
            ++i;
        }
    }
    legendFrom = s.max.y + 10 * u;
}
void HudSample(ImDrawList* d, v2::Box s, float u, const MeterOptions& o, float& legendFrom) {
    Screen(d, s, u);
    const float scale = .8f + o.size * .25f, line = 20 * u * scale;
    float y = s.min.y + 14 * u;
    if (o.numbers) { Line(d, ImVec2(s.min.x + 14 * u, y), s.W() - 28 * u, "12  +3  -4", line, palette::Ivory); y += line * 1.3f; }
    if (o.bars) { Bar(d, ImVec2(s.min.x + 14 * u, y), s.W() - 28 * u, 10 * u * scale, {{training::MeterKind::Startup, training::Phase::Attack, 5}, {training::MeterKind::Active, training::Phase::Attack, 3}, {training::MeterKind::Recovery, training::Phase::Attack, 8}}, true, 1); y += 18 * u * scale; }
    if (o.state) { Line(d, ImVec2(s.min.x + 14 * u, y), s.W() - 28 * u, "0 / 0", Text(14, u) * scale, CaptionColor); y += 20 * u * scale; }
    if (o.status) { d->AddCircleFilled(ImVec2(s.min.x + 22 * u, y + 8 * u), 5 * u, v2::Colors().live); Line(d, ImVec2(s.min.x + 34 * u, y), s.W() - 48 * u, "REC 01", Text(14, u), palette::Ivory); }
    if (o.shortcuts) Line(d, ImVec2(s.min.x + 14 * u, s.max.y - Text(14, u) - 8 * u), s.W() - 28 * u, "F5  F6  F7  F8", Text(14, u), CaptionColor);
    legendFrom = s.max.y + 10 * u;
}
}

Sample SampleFor(const std::string& id) {
    for (const char* meter : {"disp.meter", "disp.frames", "disp.position", "disp.history", "disp.after-pause", "disp.scroll", "disp.recovery", "disp.classic"})
        if (id == meter) return Sample::Meter;
    if (id == "disp.hitboxes") return Sample::Boxes;
    if (id == "disp.inputs") return Sample::Inputs;
    if (id == "disp.data") return Sample::Data;
    if (id == "disp.size" || id == "disp.parts") return Sample::Hud;
    return Sample::None;
}

void DrawPreviewTile(ImDrawList* d, v2::Box tile, float u, const std::string& focusedId, const MeterOptions& o, const std::string& key) {
    using training::MeterKind; using training::Phase;
    const float width = tile.W();
    if (MenuProbesActive()) ReportMenuCard("preview-tile", tile.min, tile.max);
    Line(d, tile.min, width, loc::T("training.menu.preview"), Text(12, u), CaptionColor);
    const Sample sample = SampleFor(focusedId);
    float y = tile.min.y + Text(12, u) + 8 * u, legend = y;
    const float screenH = 150 * u;
    const v2::Box screen{ImVec2(tile.min.x, y), ImVec2(tile.max.x, y + screenH)};
    const char* explain = nullptr;
    if (sample != Sample::None) {
        switch (sample) {
        case Sample::Meter: MeterSample(d, screen, u, o, legend); explain = loc::T("training.menu.preview.meter"); break;
        case Sample::Boxes: BoxSample(d, screen, u, o, legend); explain = loc::T("training.menu.preview.boxes"); break;
        case Sample::Inputs: InputSample(d, screen, u, o, legend); explain = loc::T("training.menu.preview.inputs"); break;
        case Sample::Data: DataSample(d, screen, u, o, legend); explain = loc::T("training.menu.preview.data"); break;
        default: HudSample(d, screen, u, o, legend); explain = loc::T("training.menu.preview.hud"); break;
        }
        // The colours with their names: the words carry the meaning, the colour only matches the bars.
        const float step = Text(14, u) + 5 * u;
        if (sample == Sample::Meter && o.bars) {
            for (const auto& entry : TrainingColorKeyEntries(o.style != training::MeterStyle::Flat)) {
                Entry(d, ImVec2(tile.min.x, legend), width, step, entry.color, loc::T(entry.label), u);
                legend += step;
            }
        } else if (sample == Sample::Boxes) {
            struct Named { ImU32 color; const char* label; };
            const std::array<Named, 3> named{{{v2::color::Alpha(palette::hitbox::Line[HurtBox], 1), loc::T("training.hitboxes.hurt")}, {v2::color::Alpha(palette::hitbox::Line[ThrowableBox], 1), loc::T("training.hitboxes.throw")}, {v2::color::Alpha(palette::hitbox::Skeleton, 1), loc::T("training.hitboxes.skeleton")}}};
            for (const auto& entry : named) { Entry(d, ImVec2(tile.min.x, legend), width, step, entry.color, entry.label, u); legend += step; }
        }
        Line(d, ImVec2(tile.min.x, legend + 2 * u), width, explain, Text(14, u), CaptionColor);
        legend += Text(14, u) + 14 * u;
    }
    // Live view, always: how to look at the fight without the menu.
    const ImU32 rule = v2::Colors().border;
    d->AddRectFilled(ImVec2(tile.min.x, legend), ImVec2(tile.max.x, legend + (std::max)(1.f, u)), rule);
    legend += 10 * u;
    Line(d, ImVec2(tile.min.x, legend), width, loc::Tf("training.menu.preview.live", key.c_str()), Text(16, u), focusedId == "disp.live" ? palette::Ember : palette::Ivory);
    legend += Text(16, u) + 4 * u;
    Line(d, ImVec2(tile.min.x, legend), width, loc::Tf("training.menu.disp.live.detail", key.c_str()), Text(14, u), CaptionColor);
}
} } }
