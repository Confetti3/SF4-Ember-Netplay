#include "TrainingRowKit.hxx"
#include "../training/TrainingSession.hxx"
#include <iterator>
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
// Game::Basic is the gauges, Game::Dummy the dummy's own settings.
enum class Game { None, Basic, Dummy };
void GameDefaults(training::DummyState& d, Game game) {
    if (game == Game::Dummy) d.action = d.guard = d.quickStand = d.counterHit = d.stun = 0;
    if (game == Game::Basic) d.super = d.revenge = 0;
}
// What goes to the game once the lab's part is put back: nothing but
// training.json, the reversals, or the shortcuts too.
enum class Commit { Save, Plans, Shortcuts };
// One page's defaults: the game's settings it holds and its part of the lab.
struct PageDefaults { const char* page; Game game; void (*lab)(training_lab::Lab&); Commit commit; };
const PageDefaults Pages[] = {
    {"basic", Game::Basic, nullptr, Commit::Save},
    {"dummy", Game::Dummy, [](training_lab::Lab& lab) { lab.plans.blocks = training::ReplyPlans{}.blocks; }, Commit::Plans},
    {"recording", Game::None, [](training_lab::Lab& lab) { lab.recording = {}; }, Commit::Save},
    // On block's count is the Dummy tab's, so it stays.
    {"reply", Game::None, [](training_lab::Lab& lab) { lab.plans.by = {}; lab.plans.order = training::ReplyPlans{}.order; }, Commit::Plans},
    {"display", Game::None, [](training_lab::Lab& lab) { lab.meter = {}; }, Commit::Save},
    {"check", Game::None, [](training_lab::Lab& lab) { lab.check = training_lab::Lab{}.check; }, Commit::Save},
    {"shortcuts", Game::None, [](training_lab::Lab& lab) { lab.keys = training_lab::Lab{}.keys; lab.flags = training_lab::Lab{}.flags; }, Commit::Shortcuts},
};
const PageDefaults* DefaultsOf(const std::string& page) {
    for (const auto& one : Pages) if (page == one.page) return &one;
    return nullptr;
}
}
bool HasDefaults(const std::string& page) { return DefaultsOf(page) != nullptr; }
void RestoreDefaults(const std::string& page, const RowContext& c) {
    const auto* defaults = DefaultsOf(page);
    if (!defaults) return;
    if (defaults->game != Game::None) {
        Command command; command.action = Action::DummyState;
        GameDefaults(command.dummy, defaults->game);
        Send(c, command);
    }
    if (!defaults->lab) return;
    auto& lab = LabOf(c);
    defaults->lab(lab);
    if (defaults->commit == Commit::Plans) { CommitPlans(c); return; }
    if (defaults->commit == Commit::Shortcuts) training_lab::SetShortcutFlags(lab.flags);
    training_lab::Save();
}
void MarkChanged(const std::string& page, const RowContext& c, std::vector<MenuEntry>& entries) {
    const auto* defaults = DefaultsOf(page);
    if (!defaults) return;
    // The page's values read from its defaults: a copy of the lab put back,
    // and the game's settings as the game starts them, read through a context
    // of their own, so nothing the menu uses is touched.
    training_lab::Lab restored = LabOf(c);
    if (defaults->lab) defaults->lab(restored);
    training::View view = c.view;
    GameDefaults(view.dummy, defaults->game);
    const RowContext fresh{view, c.submit, nullptr, c.room, &restored};
    for (const auto& row : Rows()) {
        if (page != row.page || !row.get || row.adjust || row.carousel || (row.kind != RowKind::Value && row.kind != RowKind::Toggle)) continue;
        const int was = row.get(fresh), now = row.get(c);
        for (auto& entry : entries) if (entry.id == row.id) entry.valueHighlighted = now >= 0 && was >= 0 && now != was;
    }
}
} } }
