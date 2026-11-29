#include "ModerationNotice.hxx"
#include "GameMenu.hxx"
#include "MenuProbes.hxx"
#include "Theme.hxx"
#include "V2.hxx"
#include <algorithm>
#include <cfloat>
#include <cmath>

namespace sf4e { namespace ui {
std::vector<std::string> ModerationNotice::Words() const {
    std::vector<std::string> words{heading, lead};
    const auto say = [&words](const Part& part) { words.push_back(part.heading); words.push_back(part.text); };
    if (reason) say(*reason);
    for (const auto& part : parts) say(part);
    if (ends) { words.push_back(ends->label); words.push_back(ends->value); words.push_back(ends->note); }
    if (appeal) say(*appeal);
    words.erase(std::remove(words.begin(), words.end(), std::string()), words.end());
    return words;
}

namespace {
// The page's measures, in logical pixels: the column's cap, the buttons under
// it and the gap between the two, and the least of a long page that must show.
constexpr float Column = 760, ButtonHeight = 48, ButtonGap = 12, PageGap = 16, LeastShown = 96;

ImU32 RuleColor(ModerationNotice::Severity severity) {
    switch (severity) {
    case ModerationNotice::Severity::Warning: return ImGui::ColorConvertFloat4ToU32(ToneColor(Tone::Pending));
    case ModerationNotice::Severity::Barred: return v2::Colors().danger;
    case ModerationNotice::Severity::Notice: break;
    }
    return v2::Colors().accent;
}

// Sets blocks down a column, each under the last. With no draw list it only
// measures, so a page's height is known before its ground is drawn.
struct Pen {
    ImDrawList* draw;
    float x, y, width;
    void Skip(float gap) { y += gap; }
    // Wrapped words, never cut.
    void Words(const std::string& text, float size, ImU32 color, ImFont* font = ImGui::GetFont()) {
        y += v2::Paragraph(draw, ImVec2(x, y), width, text, size, color, font);
    }
    void Rule() {
        if (draw) draw->AddLine(ImVec2(x, y), ImVec2(x + width, y), v2::Colors().border, Hairline());
    }
    // Someone's own words set apart from Ember's: on the ink, a bar at their side.
    void Quote(const std::string& text, float size) {
        const float s = Scale(), inset = 16 * s, pad = 10 * s;
        const float height = v2::Paragraph(nullptr, ImVec2(), width - 2 * inset, text, size, 0) + 2 * pad;
        if (draw) {
            const auto& c = v2::Colors();
            draw->AddRectFilled(ImVec2(x, y), ImVec2(x + width, y + height), v2::color::Alpha(c.ink, .6f), 4 * s);
            draw->AddRectFilled(ImVec2(x, y), ImVec2(x + 3 * s, y + height), c.border, 4 * s, ImDrawFlags_RoundCornersLeft);
            v2::Paragraph(draw, ImVec2(x + inset, y + pad), width - 2 * inset, text, size, c.text);
            NoteUserText(text, UserTextRole::Chat);
        }
        y += height;
    }
};

// The notice's card `width` wide at `at`, padded by `pad`; returns its height.
// With no draw list it only measures.
float LayNotice(ImDrawList* draw, ImVec2 at, float width, float pad, const ModerationNotice& notice) {
    const float s = Scale(), rule = 4 * s;
    const auto& c = v2::Colors();
    Pen pen{draw, at.x + rule + pad, at.y + pad, width - rule - 2 * pad};
    pen.Words(notice.heading, 26 * s, c.text, HeadingFont());
    pen.Skip(6 * s);
    pen.Words(notice.lead, 17 * s, c.text);
    if (notice.reason) {
        pen.Skip(20 * s);
        pen.Words(notice.reason->heading, 14 * s, c.muted, HeadingFont());
        pen.Skip(6 * s);
        pen.Quote(notice.reason->text, 17 * s);
    }
    for (const auto& part : notice.parts) {
        pen.Skip(20 * s);
        pen.Words(part.heading, 18 * s, c.text, HeadingFont());
        pen.Skip(2 * s);
        pen.Words(part.text, 16 * s, c.muted);
    }
    // What a case's page ends on, under one rule: when it ends, and how to have it looked at again.
    if (notice.ends || notice.appeal) {
        pen.Skip(24 * s);
        pen.Rule();
        pen.Skip(4 * s);
    }
    if (notice.ends) {
        pen.Skip(12 * s);
        pen.Words(notice.ends->label, 14 * s, c.muted, HeadingFont());
        pen.Words(notice.ends->value, 20 * s, c.text, HeadingFont());
        pen.Words(notice.ends->note, 14 * s, c.muted);
    }
    if (notice.appeal) {
        pen.Skip(12 * s);
        pen.Words(notice.appeal->heading, 15 * s, c.text, HeadingFont());
        pen.Words(notice.appeal->text, 15 * s, c.muted);
    }
    return pen.y + pad - at.y;
}
}

void DrawModerationNotice(const ModerationNotice& notice, const std::vector<MenuEntry>& rows, MenuNavigation& navigation, MenuAction& action,
    float height, const MenuVisualFeedback& feedback, unsigned held) {
    const float s = Scale(), available = ImGui::GetContentRegionAvail().x;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = (std::min)(available, Column * s), left = origin.x + (available - width) * .5f;
    // A column squeezed under its cap pads its card less.
    const float pad = (width < Column * s ? 16 : 24) * s, bar = ButtonHeight * s;
    // The page keeps the buttons under it in sight: taller than what they leave, it scrolls, and gives its
    // scroll bar the room at its right.
    const float room = (std::max)(1.f, height - bar - PageGap * s);
    float card = width, content = LayNotice(nullptr, ImVec2(), card, pad, notice);
    if (content > room) {
        card = width - ImGui::GetStyle().ScrollbarSize - 4 * s;
        content = LayNotice(nullptr, ImVec2(), card, pad, notice);
    }
    // A page that fits is shown whole, to the pixel, with nothing to scroll.
    const bool scrolls = content > room;
    const float view = scrolls ? room : (std::min)(room, std::ceil(content));
    ReportMenuText("moderation-notice", (std::min)(content, LeastShown * s), view, card, available);
    ReportMenuCard("moderation-notice", ImVec2(left, origin.y), ImVec2(left + width, origin.y + view));

    ImGui::SetCursorScreenPos(ImVec2(left, origin.y));
    ImGui::BeginChild("Moderation notice", ImVec2(width, view), 0,
        ImGuiWindowFlags_NoNavInputs | (scrolls ? 0 : ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse));
    // A question open over the page (Accept?) has the buttons to itself.
    if (!navigation.Asking()) ScrollHeld(held);
    {
        const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + card, at.y + content);
        const auto& c = v2::Colors();
        auto* d = ImGui::GetWindowDrawList();
        d->AddRectFilled(at, end, v2::PanelGround(), 4 * s);
        d->AddRect(at, end, c.border, 4 * s, 0, Hairline());
        d->AddRectFilled(at, ImVec2(at.x + 4 * s, end.y), RuleColor(notice.severity), 4 * s, ImDrawFlags_RoundCornersLeft);
        LayNotice(d, at, card, pad, notice);
        ImGui::Dummy(ImVec2(card, content));
    }
    ImGui::EndChild();

    // The actions, each as wide as its label asks, the first at the right end; in a column too narrow for
    // that they share it evenly.
    const float gap = ButtonGap * s, top = origin.y + view + PageGap * s;
    const auto need = [s](const MenuEntry& e) { return (std::max)(160 * s, HeadingFont()->CalcTextSizeA(17 * s, FLT_MAX, 0, e.label.c_str()).x + 48 * s); };
    float total = rows.empty() ? 0 : gap * (rows.size() - 1);
    for (const auto& e : rows) total += need(e);
    const float share = total > width && !rows.empty() ? (width - gap * (rows.size() - 1)) / rows.size() : 0;
    auto* d = ImGui::GetWindowDrawList();
    float right = left + width;
    for (const auto& e : rows) {
        const float w = share > 0 ? share : need(e);
        const v2::Box box{ImVec2(right - w, top), ImVec2(right, top + bar)};
        right = box.min.x - gap;
        ReportMenuCard(e.id.c_str(), box.min, box.max);
        const bool hovered = PressEntry(navigation, rows, e, box, action).hovered;
        v2::Button(d, box, e.label, e.id == notice.primary ? v2::ButtonKind::Primary : v2::ButtonKind::Secondary, e.id == navigation.Focus(), hovered, feedback.Enabled(e));
    }
    ImGui::SetCursorScreenPos(ImVec2(origin.x, top + bar));
    ImGui::Dummy(ImVec2(available, 0));
}
} }
