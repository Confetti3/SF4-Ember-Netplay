#include "TrainingRowKit.hxx"
#include "../training/TrainingSession.hxx"
#include <cstring>
#include <utility>

// Restore default (View on the pad, Delete on the keyboard): what each page
// goes back to. Only the page's own settings change; the slots, recordings
// and saved position are the player's work and stay. The same defaults mark
// a value the player changed, which the menu draws in the value colour.
namespace sf4e { namespace ui { namespace training_rows {
using training::Action;
using training::Command;
namespace {
// The game's Training menu as it starts: everything normal and off.
void GameDefaults(training::DummyState& d, bool dummy) {
    if (dummy) d.action = d.guard = d.quickStand = d.counterHit = d.stun = 0;
    else d.super = d.revenge = 0;
}
void SendGameDefaults(const RowContext& c, bool dummy) {
    Command command; command.action = Action::DummyState;
    GameDefaults(command.dummy, dummy);
    Send(c, command);
}
// The lab as Restore default leaves `page`; false for a page whose settings
// are the game's alone (Basic) or that has none.
bool DefaultLab(const std::string& page, training_lab::Lab& lab) {
    if (page == "dummy") lab.plans.blocks = 1;
    else if (page == "recording") lab.recording = {};
    // On block's count is the Dummy tab's, so it stays.
    else if (page == "reply") { lab.plans.by = {}; lab.plans.order = training::ReplyPlans{}.order; }
    else if (page == "display") lab.meter = {};
    else if (page == "check") lab.check = training_lab::Lab{}.check;
    else if (page == "shortcuts") { lab.keys = training_lab::Lab{}.keys; lab.flags = training_lab::Lab{}.flags; }
    else return false;
    return true;
}
}
bool HasDefaults(const std::string& page) {
    for (const char* one : {"basic", "dummy", "recording", "reply", "display", "check", "shortcuts"}) if (page == one) return true;
    return false;
}
void RestoreDefaults(const std::string& page, const RowContext& c) {
    auto& lab = training_lab::State();
    if (page == "basic" || page == "dummy") SendGameDefaults(c, page == "dummy");
    if (page == "basic") return;
    auto restored = lab;
    if (!DefaultLab(page, restored)) return;
    lab = std::move(restored);
    if (page == "dummy" || page == "reply") { CommitPlans(c); return; }
    if (page == "shortcuts") training_lab::SetShortcutFlags(lab.flags);
    training_lab::Save();
}
void MarkChanged(const std::string& page, const RowContext& c, std::vector<MenuEntry>& entries) {
    if (!HasDefaults(page)) return;
    // The page's values read once from its defaults: the lab swapped for a
    // restored copy and the game's dummy settings as the game starts them.
    auto& lab = training_lab::State();
    auto restored = lab;
    DefaultLab(page, restored);
    training::View view = c.view;
    GameDefaults(view.dummy, page == "dummy");
    const RowContext fresh{view, c.submit, nullptr, c.room};
    std::swap(lab, restored);
    std::vector<std::pair<std::string, int>> defaults;
    for (const auto& row : Rows())
        if (page == row.page && row.get && !row.adjust && (row.kind == RowKind::Value || row.kind == RowKind::Toggle) && !std::strstr(row.id, "carousel"))
            defaults.push_back({row.id, row.get(fresh)});
    std::swap(lab, restored);
    for (const auto& one : defaults) {
        const auto* row = Find(one.first);
        const int now = row->get(c);
        for (auto& entry : entries) if (entry.id == one.first) entry.valueHighlighted = now >= 0 && one.second >= 0 && now != one.second;
    }
}
} } }
