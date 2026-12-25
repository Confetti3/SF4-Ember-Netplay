#include "SystemMediaRows.hxx"

#include <algorithm>
#include <string>

#include "MenuRows.hxx"
#include "Theme.hxx"
#include "V2.hxx"
#include "../common/Localization.hxx"

namespace sf4e { namespace ui {
namespace {
// The card's height in unscaled pixels: the cover and three lines.
constexpr float CardHeight = 96;
const char* const SourceLabels[] = {"music.source.game", "music.source.system"};

const media::Snapshot& Media(const MusicView& v) {
    static const media::Snapshot starting;
    return v.media ? *v.media : starting;
}
const char* WhyKey(media::Why why) { return why == media::Why::Wine ? "music.system.unavailable.wine" : "music.system.unavailable.windows"; }
const char* PlaybackKey(media::Playback playback) {
    switch (playback) {
    case media::Playback::Playing: return "music.system.playing";
    case media::Playback::Paused: return "music.system.paused";
    case media::Playback::Changing: return "music.system.changing";
    case media::Playback::Stopped: break;
    }
    return "music.system.stopped";
}
std::string Joined(const std::string& a, const std::string& b) { return a.empty() ? b : b.empty() ? a : a + " \xc2\xb7 " + b; }
bool Shown(const media::Snapshot& m) { return m.service == media::Service::Ready && m.now.session; }
// The app the track plays in and whether it plays.
std::string FromLine(const media::Snapshot& m) {
    const auto& app = m.now.track.app;
    const std::string from = app.empty() ? std::string(loc::T("music.system.another_app")) : loc::Tf("music.system.from", app);
    return Joined(from, loc::T(PlaybackKey(m.now.playback)));
}
}

MenuEntry MusicSourceRow(const MusicView& v) {
    const auto& m = Media(v);
    auto row = Value("source", loc::T("music.source"), loc::T(SourceLabels[v.status.source == music::Source::System ? 1 : 0]),
        loc::T(m.service == media::Service::Unavailable ? WhyKey(m.why) : "music.source.detail"));
    // System media is offered once it can be chosen, and back to the game always.
    row.adjustable = media::SystemChoosable(m) || v.status.source == music::Source::System;
    OfferSteps(row, {loc::T(SourceLabels[0]), loc::T(SourceLabels[1])});
    return row;
}

void AddSystemMediaControls(const MusicView& v, MusicControls& controls) {
    const auto& m = Media(v);
    auto& rows = controls.rows;
    MenuEntry card;
    if (m.service == media::Service::Unavailable) card = InfoRow("now", loc::T("music.system.unavailable"), "", loc::T(WhyKey(m.why)));
    else if (!Shown(m))
        card = InfoRow("now", loc::T(m.service == media::Service::Starting ? "music.system.starting" : "music.system.nothing"), "", loc::T("music.system.nothing.detail"));
    else {
        card = InfoRow("now", m.now.track.title.empty() ? std::string(loc::T("music.system.untitled")) : m.now.track.title, "", loc::T("music.system.now.detail"));
        card.userText = true;
    }
    // The cover and three lines while a track shows; one line otherwise, as every row.
    if (Shown(m)) card.height = CardHeight;
    rows.push_back(card);
    controls.playing = card.label;
    controls.playingUserText = card.userText;
    controls.line = controls.pointed = Shown(m) ? Joined(Joined(m.now.track.artist, m.now.track.album), FromLine(m)) : card.detail;
    const auto button = [&](const char* id, const char* label, media::Order order) {
        const bool works = media::Allowed(m, order);
        rows.push_back(Row(id, loc::T(label), loc::T(works ? "music.system.button.detail" : "music.system.button.off"), works));
    };
    button("previous", "music.previous", media::Order::Previous);
    if (controls.pause == music::Button::Pause) button("pause", "music.pause", media::Order::Pause);
    else button("pause", "music.play", media::Order::Play);
    button("next", "music.next", media::Order::Next);
}

bool DrawSystemMediaCard(const MusicView& v, const MenuEntry& row, ImVec2 min, ImVec2 max) {
    const auto& m = Media(v);
    if (v.status.source != music::Source::System || row.id != "now" || !Shown(m)) return false;
    const auto& c = v2::Colors();
    auto* d = ImGui::GetWindowDrawList();
    const float h = max.y - min.y, pad = h * .12f;
    float x = min.x + pad;
    if (m.art && v.art) {
        // The cover keeps its shape in a square as tall as the card's lines.
        const float side = h - 2 * pad;
        const float w = m.art->width >= m.art->height ? side : side * m.art->width / m.art->height;
        const float t = m.art->height >= m.art->width ? side : side * m.art->height / m.art->width;
        const ImVec2 at(x + (side - w) * .5f, min.y + pad + (side - t) * .5f);
        d->AddImage(v.art, at, ImVec2(at.x + w, at.y + t));
        x += side + pad;
    }
    const float width = (std::max)(1.f, max.x - pad - x), big = ImGui::GetFontSize() * 1.1f, small = ImGui::GetFontSize() * .85f;
    float y = min.y + pad;
    // The other app's words are its own: cut to fit, not checked as interface text.
    if (row.userText) NoteUserText(row.label);
    v2::Text(d, ImVec2(x, y), width, row.label, big, c.text, nullptr, false, !row.userText);
    y += big * 1.3f;
    const auto line = Joined(m.now.track.artist, m.now.track.album);
    if (!line.empty()) {
        NoteUserText(line);
        v2::Text(d, ImVec2(x, y), width, line, small, c.muted, nullptr, false, false);
        y += small * 1.35f;
    }
    const auto from = FromLine(m);
    NoteUserText(from);
    v2::Text(d, ImVec2(x, y), width, from, small, c.muted, nullptr, false, false);
    return true;
}
} }
