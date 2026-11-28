#include "MusicPanel.hxx"

#include <imgui.h>
#include <algorithm>
#include <string>

#include "GameMenu.hxx"
#include "MenuDialogs.hxx"
#include "MenuRows.hxx"
#include "RowId.hxx"
#include "Theme.hxx"
#include "TrainingPanel.hxx"
#include "V2.hxx"
#include "../common/Localization.hxx"

namespace sf4e { namespace ui {
namespace {
GameMenu musicMenu;

const char* const MatchLabels[] = {"music.match.stage", "music.match.yours", "music.match.opponents", "music.mix", "music.match.random"};
const char* const RematchLabels[] = {"music.rematch.new", "music.rematch.same"};
const char* const ModLabels[] = {"music.mods.mod", "music.mods.game"};
const char* const MenuLabels[] = {"music.menu.game", "music.menu.endless", "music.mix"};

template <std::size_t N>
std::vector<std::string> Labels(const char* const (&keys)[N]) {
    std::vector<std::string> labels;
    for (const char* key : keys) labels.push_back(loc::T(key));
    return labels;
}
// A choice as a value row whose every value Select lists; a row the game
// cannot carry out says so and stays greyed.
template <std::size_t N>
MenuEntry Choice(const char* id, const char* label, const char* detail, const char* const (&keys)[N], int at, bool works) {
    auto row = Value(id, loc::T(label), loc::T(keys[at]), works ? std::string(loc::T(detail)) : std::string(loc::T("music.unavailable")), works);
    OfferSteps(row, Labels(keys));
    return row;
}
// Left and Right through a choice's values, held at either end.
template <class Choice>
Choice Stepped(Choice now, int delta, Choice last) {
    const int to = (std::max)(0, (std::min)(static_cast<int>(last), static_cast<int>(now) + delta));
    return static_cast<Choice>(to);
}
}

MenuNavigation& MusicNavigation() { return musicMenu.navigation; }

std::string MusicTrackName(const music::Status& s, const music::TrackId& id) {
    if (id.IsOwn()) {
        const auto* file = music::FindOwn(s.own, id);
        return file ? file->title : id.own;
    }
    const auto* track = music::Find(id);
    if (!track) return loc::T("music.game_track");
    return track->kind == music::TrackKind::Fighter ? loc::Tf("music.fighter_theme", track->name) : std::string(track->name);
}

std::vector<MenuEntry> MusicControlRows(const MusicView& v) {
    const auto& s = v.status;
    std::vector<MenuEntry> rows;
    const bool battle = s.place == music::Place::Battle;
    const bool works = battle ? s.battleWorks : s.menuWorks;
    rows.push_back(InfoRow("now", loc::T("music.now_playing"), MusicTrackName(s, s.playing),
        s.playing.IsOwn() ? loc::T("music.from_folder")
            : loc::T(battle ? "music.now_playing.battle" : s.place == music::Place::Menu ? "music.now_playing.menu" : "music.now_playing.elsewhere")));
    const char* step = !works ? loc::T("music.unavailable") : !battle ? loc::T("music.step.menu")
        : s.live ? loc::T("music.step.live") : loc::T("music.step.battle");
    rows.push_back(Row("previous", loc::T("music.previous"), step, works));
    const bool pauses = works && s.pauseWorks;
    rows.push_back(Row("pause", loc::T(s.paused ? "music.resume" : "music.pause"), loc::T(pauses ? "music.pause.detail" : "music.unavailable"), pauses));
    rows.push_back(Row("next", loc::T("music.next"), step, works));
    if (s.queued != music::TrackId()) rows.push_back(InfoRow("queued", loc::T("music.up_next"), MusicTrackName(s, s.queued), loc::T("music.up_next.detail")));
    // The game's own Options music volume, Left and Right a level, Select every level.
    const bool volume = s.volume >= 0;
    std::vector<std::string> levels;
    for (int level = 0; level <= music::TopVolumeLevel; ++level) levels.push_back(std::to_string(music::LevelPercent(level)) + "%");
    rows.push_back(Value("volume", loc::T("music.volume"), volume ? levels[static_cast<std::size_t>(s.volume)] : std::string(),
        loc::T(volume ? "music.volume.detail" : "music.unavailable"), volume));
    OfferSteps(rows.back(), levels);
    return rows;
}

std::vector<MenuEntry> MusicPageRows(const MusicView& v) {
    auto rows = MusicControlRows(v);
    // The pages of tracks, to play one next or change My mix.
    rows.push_back(Row("music-library", loc::T("music.library"), loc::T("music.library.open"), !v.status.installed.empty()));
    rows.back().opens = true;
    rows.push_back(Value("music-mix", loc::T("music.mix"), loc::Tf("music.mix.count", v.choices.mix.size()), loc::T("music.mix.detail")));
    rows.back().adjustable = false;
    rows.back().opens = true;
    for (auto& row : MusicSettingRows(v)) rows.push_back(std::move(row));
    return rows;
}

bool IsMusicScreen(const std::string& screen) { return screen == MusicScreen || screen == MusicLibraryScreen || screen == MusicMixScreen; }
std::vector<MenuEntry> MusicRowsOf(const MusicView& v, const std::string& screen) {
    if (screen == MusicScreen) return MusicPageRows(v);
    if (screen == MusicLibraryScreen || screen == MusicMixScreen) return MusicTrackRows(v, screen == MusicMixScreen);
    return {};
}

std::vector<MenuEntry> MusicTrackRows(const MusicView& v, bool mixOnly) {
    const auto& s = v.status;
    const auto& c = v.choices;
    std::vector<MenuEntry> rows;
    // A track by its place in the tracks this PC has: Select adds it to My mix or takes it out, or plays it next.
    const auto track = [&](std::size_t i) {
        const auto& id = s.installed[i];
        const bool in = c.InMix(id);
        auto row = Value("music-track-" + std::to_string(i), MusicTrackName(s, id), loc::T(in ? "music.in_mix" : "music.not_in_mix"),
            id.IsOwn() ? loc::T("music.from_folder") : loc::T("music.library.detail"));
        row.adjustable = false;
        row.choices = {{"mix", loc::T(in ? "music.remove" : "music.add"), {}, true},
            {"next", loc::T("music.play_next"), {}, s.battleWorks || s.menuWorks}};
        rows.push_back(row);
    };
    if (!mixOnly) for (std::size_t i = 0; i < s.installed.size(); ++i) track(i);
    else for (const auto& id : c.mix) {
        const auto at = std::find(s.installed.begin(), s.installed.end(), id);
        if (at != s.installed.end()) track(static_cast<std::size_t>(at - s.installed.begin()));
    }
    // My mix's own files the folder no longer holds: skipped, and only taken out from here.
    const auto missing = music::MissingFiles(c.mix, s.own);
    for (std::size_t i = 0; i < missing.size(); ++i) {
        auto row = Value("music-missing-" + std::to_string(i), missing[i].own, loc::T("music.missing"), loc::T("music.missing.detail"));
        row.adjustable = false;
        row.choices = {{"mix", loc::T("music.remove"), {}, true}};
        rows.push_back(row);
    }
    return rows;
}

std::vector<MenuEntry> MusicSettingRows(const MusicView& v) {
    const auto& s = v.status;
    const auto& c = v.choices;
    std::vector<MenuEntry> rows;
    rows.push_back(Choice("music-menu", "music.menu", "music.menu.detail", MenuLabels, static_cast<int>(c.menu), s.menuWorks));
    rows.push_back(Choice("music-match", "music.match", "music.match.detail", MatchLabels, static_cast<int>(c.match), s.battleWorks));
    rows.push_back(Choice("music-rematch", "music.rematch", "music.rematch.detail", RematchLabels, static_cast<int>(c.rematch), s.battleWorks));
    rows.push_back(Choice("music-mods", "music.mods", "music.mods.detail", ModLabels, static_cast<int>(c.mods), s.battleWorks));
    // The own music folder: Select picks it, and it can be opened or read again.
    rows.push_back(Value("music-folder", loc::T("music.folder"), s.folder, loc::Tf("music.folder.detail", s.own.size())));
    rows.back().adjustable = false;
    rows.push_back(Row("music-open-folder", loc::T("music.folder.open"), loc::T("music.folder.open.detail"), true));
    rows.push_back(Row("music-rescan", loc::T("music.folder.rescan"), loc::T("music.folder.rescan.detail"), true));
    return rows;
}

bool MusicAct(const MusicView& v, const MusicSend& send, const MenuAction& a, MenuNavigation& nav) {
    auto sent = [&](music::Request request) { if (send) send(request); };
    // One change of the choices, applied by the game side to the choices it holds.
    auto change = [&](music::Setting setting, int value, music::TrackId track) {
        music::Request request;
        request.setting = setting; request.value = value; request.track = track;
        sent(request);
    };
    if (a.kind == MenuAction::Activate && (a.id == "music-library" || a.id == "music-mix")) { nav.Push(a.id == "music-mix" ? MusicMixScreen : MusicLibraryScreen); return true; }
    if (a.kind == MenuAction::Activate && (a.id == "music-folder" || a.id == "music-open-folder" || a.id == "music-rescan")) {
        music::Request folder;
        folder.ask = a.id == "music-folder" ? music::Ask::PickFolder : a.id == "music-open-folder" ? music::Ask::OpenFolder : music::Ask::Rescan;
        sent(folder);
        return true;
    }
    if (a.kind == MenuAction::Activate && (a.id == "previous" || a.id == "next" || a.id == "pause")) {
        music::Request button;
        button.ask = a.id == "previous" ? music::Ask::Previous : a.id == "next" ? music::Ask::Next : v.status.paused ? music::Ask::Play : music::Ask::Pause;
        sent(button);
        return true;
    }
    if (a.kind == MenuAction::Adjust && a.id == "volume") {
        if (v.status.volume < 0) return true;
        music::Request volume;
        volume.ask = music::Ask::Volume;
        volume.level = music::SteppedLevel(v.status.volume, a.delta);
        if (volume.level != v.status.volume) sent(volume);
        return true;
    }
    if (a.kind == MenuAction::Adjust) {
        const auto& c = v.choices;
        const auto step = [&](music::Setting setting, auto now, auto last) {
            const auto to = Stepped(now, a.delta, last);
            if (to != now) change(setting, static_cast<int>(to), music::TrackId());
            return true;
        };
        if (a.id == "music-match") return step(music::Setting::Match, c.match, music::MatchMusic::Random);
        if (a.id == "music-rematch") return step(music::Setting::Rematch, c.rematch, music::Rematch::SameTrack);
        if (a.id == "music-mods") return step(music::Setting::Mods, c.mods, music::ModMusic::Game);
        if (a.id == "music-menu") return step(music::Setting::Menu, c.menu, music::MenuMusic::Mix);
        return false;
    }
    if (a.kind == MenuAction::Chosen) {
        const auto at = RowKey<int>(a.id, "music-track-");
        const auto gone = RowKey<int>(a.id, "music-missing-");
        const auto missing = music::MissingFiles(v.choices.mix, v.status.own);
        music::TrackId track;
        if (at && *at >= 0 && static_cast<std::size_t>(*at) < v.status.installed.size()) track = v.status.installed[static_cast<std::size_t>(*at)];
        else if (gone && *gone >= 0 && static_cast<std::size_t>(*gone) < missing.size()) track = missing[static_cast<std::size_t>(*gone)];
        else return false;
        if (a.text == "mix") change(music::Setting::Mix, 0, track);
        else if (a.text == "next") { music::Request next; next.ask = music::Ask::PlayNext; next.track = track; sent(next); }
        return true;
    }
    return false;
}

bool DrawMusicSection(const PanelMusic& m) {
    const auto& s = m.view.status;
    const auto& c = v2::Colors();
    const bool battle = s.place == music::Place::Battle;
    const bool works = battle ? s.battleWorks : s.menuWorks, pauses = works && s.pauseWorks;
    const auto act = [&](MenuAction::Kind kind, const char* id, int delta) {
        MenuAction a;
        a.kind = kind; a.id = id; a.delta = delta;
        MusicAct(m.view, m.send, a, musicMenu.navigation);
    };
    const auto rows = MusicControlRows(m.view);
    const auto detailOf = [&](const char* id) {
        for (const auto& row : rows) if (row.id == id) return row.detail.substr(0, row.detail.find('\n'));
        return std::string();
    };
    std::string detail = s.queued != music::TrackId() ? std::string(loc::T("music.up_next")) + "  " + MusicTrackName(s, s.queued) : detailOf("now");
    const auto hovered = [&](const char* id) { if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) detail = detailOf(id); };
    ImGui::PushID("music");
    ImGui::PushStyleColor(ImGuiCol_Text, c.accent);
    ImGui::TextUnformatted(loc::T("music.title"));
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::TextUnformatted(MusicTrackName(s, s.playing).c_str());
    hovered("now");
    // Previous, Pause or Resume, Next on one line: each as wide as its label, the room left shared out,
    // or all narrower alike where the line is too short for them.
    const struct { const char* id; const char* label; bool on; } buttons[] = {
        {"previous", loc::T("music.previous_short"), works}, {"pause", loc::T(s.paused ? "music.resume" : "music.pause"), pauses}, {"next", loc::T("music.next_short"), works}};
    const float gaps = 2 * ImGui::GetStyle().ItemSpacing.x, room = ImGui::GetContentRegionAvail().x - gaps;
    float widths[3], used = 0;
    for (int i = 0; i < 3; ++i) used += widths[i] = ImGui::CalcTextSize(buttons[i].label).x + 2 * ImGui::GetStyle().FramePadding.x;
    const float spare = (std::max)(0.f, room - used) / 3, fit = used > room ? room / used : 1;
    for (int i = 0; i < 3; ++i) {
        if (i) ImGui::SameLine();
        ImGui::BeginDisabled(!buttons[i].on);
        if (ImGui::Button((std::string(buttons[i].label) + "##" + buttons[i].id).c_str(), ImVec2(widths[i] * fit + spare, 0))) act(MenuAction::Activate, buttons[i].id, 0);
        ImGui::EndDisabled();
        hovered(buttons[i].id);
    }
    // The game's own Options music volume, as a share of full volume.
    ImGui::TextUnformatted(loc::T("music.volume"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::BeginDisabled(s.volume < 0);
    int level = (std::max)(0, s.volume);
    const std::string percent = s.volume < 0 ? std::string() : std::to_string(music::LevelPercent(level)) + "%%";
    if (ImGui::SliderInt("##volume", &level, 0, music::TopVolumeLevel, percent.c_str(), ImGuiSliderFlags_AlwaysClamp) && s.volume >= 0 && level != s.volume)
        act(MenuAction::Adjust, "volume", level - s.volume);
    ImGui::EndDisabled();
    hovered("volume");
    const bool settings = ImGui::Button(loc::T("music.settings"), ImVec2(-1, 0));
    if (ImGui::IsItemHovered()) detail = loc::T("music.settings.detail");
    // The description of what the pointer is on, on one line.
    ImGui::PushStyleColor(ImGuiCol_Text, c.muted);
    ImGui::TextUnformatted(FitLabel(detail, ImGui::GetContentRegionAvail().x).c_str());
    ImGui::PopStyleColor();
    ImGui::PopID();
    return settings;
}

bool DrawMusicSettings(const PanelMusic& m) {
    auto& nav = musicMenu.navigation;
    MenuAction a;
    // The F6 panel's window, so Music settings is the same window everywhere.
    if (BeginLabWindow(std::string(loc::T("music.settings")) + "###MusicSettings")) {
        // Its root is the Music tab's page (MusicScreen); the Library and My mix open over it.
        const std::string screen = nav.Screen() == nav.Root() ? std::string(MusicScreen) : nav.Screen();
        // One line per row, the focused row's description at the bottom; speech and the value panel give it whole.
        musicMenu.oneLine = true;
        musicMenu.rootName = loc::T("music.settings");
        musicMenu.backHint = loc::T("music.close");
        musicMenu.tabs.clear();
        musicMenu.tab = -1;
        a = musicMenu.Draw(loc::T(screen == MusicMixScreen ? "music.mix" : screen == MusicLibraryScreen ? "music.library" : "music.settings"),
            MusicRowsOf(m.view, screen), "", {}, 1, {}, GameMenu::Body{}, true);
    }
    EndLabWindow();
    if (a.kind == MenuAction::Close) { nav.Home(); return true; }
    MusicAct(m.view, m.send, a, nav);
    return false;
}
} }
