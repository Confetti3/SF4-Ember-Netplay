// The Training menu's row table (TrainingRows.hxx): every row names words the
// catalogs have, values step and wrap through their choices, a greyed row
// says why and does nothing, and the menu's entries come from the table.
#include "../ui/TrainingRows.hxx"
#include "../ui/TrainingLab.hxx"
#include "../common/Localization.hxx"
#include "../training/RemoteOptions.hxx"
#include "test_support.hxx"
#include <imgui.h>
#include <cstring>
#include <set>
#include <string>
#include <vector>

using namespace sf4e;
using namespace sf4e::ui;
using namespace sf4e::ui::training_rows;

namespace {
bool Known(const char* key) { return key && *key && std::strcmp(loc::T(key), key) != 0; }
const MenuEntry* Entry(const std::vector<MenuEntry>& entries, const char* id) {
    for (const auto& entry : entries) if (entry.id == id) return &entry;
    return nullptr;
}
MenuAction Adjust(const char* id, int delta) { MenuAction a; a.kind = MenuAction::Adjust; a.id = id; a.delta = delta; return a; }
MenuAction Activate(const char* id) { MenuAction a; a.kind = MenuAction::Activate; a.id = id; return a; }
}

int main() {
    ImGui::CreateContext();
    ImGui::GetIO().DisplaySize = ImVec2(1280, 800);
    ImGui::GetIO().Fonts->Build();
    ImGui::NewFrame();
    training::View view; view.available = view.ready = true; view.generation = 7;
    std::vector<training::Command> sent; bool accept = true;
    const TrainingSubmit submit = [&](const training::Command& c) { sent.push_back(c); return accept; };
    const RowContext context{view, submit};

    // The table: ids once each, in the menu's id alphabet, every word in the
    // catalogs, a value with at least two choices, an action with something to do.
    std::set<std::string> ids;
    for (const auto& row : Rows()) {
        CHECK_MSG(ids.insert(row.id).second, "%s", row.id);
        for (const char* c = row.id; *c; ++c) CHECK_MSG((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '-', "%s", row.id);
        CHECK_MSG(Known(row.label) && Known(row.detail), "%s", row.id);
        CHECK_MSG(*row.page && HasPage(row.page), "%s", row.id);
        if (row.kind == RowKind::Value) CHECK_MSG(row.choices && row.get && row.set && row.choices(context).size() >= 2, "%s", row.id);
        if (row.kind == RowKind::Toggle) CHECK_MSG(row.get && row.set, "%s", row.id);
        if (row.kind == RowKind::Action) CHECK_MSG(static_cast<bool>(row.act), "%s", row.id);
        CHECK(Find(row.id) == &row);
    }
    CHECK(!Find("reply") && !HasPage("reply") && HasPage("dummy") && HasPage("tools"));
    // A greyed row says why in a word the catalogs have.
    {
        training::View idle = view; idle.ready = false; idle.checkpoint = false;
        const RowContext idleContext{idle, submit};
        for (const auto& row : Rows()) {
            const char* why = row.why ? row.why(idleContext) : nullptr;
            if (why && !row.describe) CHECK_MSG(Known(why), "%s", row.id);
        }
    }

    // The pages in order, their values in words and their choices offered.
    view.dummy.guard = 1; view.dummy.action = 5;
    auto dummy = Entries("dummy", context);
    const char* dummyIds[] = {"dummy-action", "dummy-guard", "dummy-counter", "dummy-quick", "dummy-super", "dummy-revenge"};
    CHECK(dummy.size() == 6);
    for (std::size_t i = 0; i < dummy.size(); ++i) CHECK(dummy[i].id == dummyIds[i] && dummy[i].enabled);
    // The action the pause menu set to Record is named, though no choice picks it.
    CHECK(Entry(dummy, "dummy-action")->value == loc::T("training.record") && Entry(dummy, "dummy-action")->choices.empty());
    const auto* guard = Entry(dummy, "dummy-guard");
    CHECK(guard->adjustable && guard->choices.size() >= 2 && guard->chosen == "#" + std::to_string(Find("dummy-guard")->get(context)));
    CHECK(guard->value == guard->choices[static_cast<std::size_t>(Find("dummy-guard")->get(context))].label);
    // Left and Right step the dummy through the game's choices, wrapping;
    // only the setting changed is in the command.
    const auto guards = Find("dummy-guard")->choices(context);
    const int at = Find("dummy-guard")->get(context), n = static_cast<int>(guards.size());
    CHECK(at >= 0);
    CHECK(Apply(Adjust("dummy-guard", -at - 1), context));
    CHECK(sent.size() == 1 && sent[0].action == training::Action::DummyState && sent[0].generation == 7 && sent[0].dummy.action == -1);
    CHECK(sent[0].dummy.guard == training::remote::DummyKindOf("guard").choices[static_cast<std::size_t>(n - 1)].value);
    // A setting not yet read steps to its first choice.
    view.dummy.counterHit = -1; sent.clear();
    CHECK(Apply(Adjust("dummy-counter", 1), context) && sent.size() == 1 && sent[0].dummy.counterHit == training::remote::DummyKindOf("counterHit").choices[0].value);
    // A refused command says so.
    accept = false; sent.clear();
    CHECK(Apply(Adjust("dummy-quick", 1), context));
    bool failed = false;
    CHECK(TrainingNotice(failed) == loc::T("training.command_rejected") && failed);
    accept = true;

    // Tools: no position saved yet greys Reset and says why; Select on it sends nothing.
    view.checkpoint = false; sent.clear();
    auto tools = Entries("tools", context);
    const char* toolIds[] = {"save-pos", "reset-pos", "key-0", "key-1", "pad-back"};
    CHECK(tools.size() == 5);
    for (std::size_t i = 0; i < tools.size(); ++i) CHECK(tools[i].id == toolIds[i]);
    CHECK(Entry(tools, "save-pos")->enabled && !Entry(tools, "reset-pos")->enabled);
    CHECK(Entry(tools, "reset-pos")->detail == loc::T("training.menu.why.no_position"));
    CHECK(Apply(Activate("reset-pos"), context) && sent.empty());
    view.checkpoint = true;
    tools = Entries("tools", context);
    CHECK(Entry(tools, "reset-pos")->enabled && Entry(tools, "reset-pos")->detail == loc::T("training.position.reset.detail"));
    CHECK(Apply(Activate("reset-pos"), context) && sent.size() == 1 && sent[0].action == training::Action::Restore && sent[0].requestId);
    // Out of a fight both say they wait for one.
    view.ready = false; tools = Entries("tools", context);
    CHECK(Entry(tools, "save-pos")->detail == loc::T("training.menu.why.not_in_fight") && !Entry(tools, "save-pos")->enabled);
    view.ready = true;

    // The position keys: one key does one thing, so a step passes over the other row's key.
    auto& lab = training_lab::State();
    lab.keys = {{1, 2}};
    CHECK(Entries("tools", context)[2].value == "F2" && Entries("tools", context)[3].value == "F3");
    CHECK(Apply(Adjust("key-0", 1), context) && lab.keys[0] == 3);
    CHECK(Apply(Adjust("key-0", -1), context) && lab.keys[0] == 1);
    // Off is never passed over, by either key, and the list wraps.
    CHECK(Apply(Adjust("key-0", -2), context) && lab.keys[0] == -1);
    CHECK(Apply(Adjust("key-0", -1), context) && lab.keys[0] == 10);
    CHECK(Entries("tools", context)[2].value == "F11");
    // View on the pad: Right is On, Left is Off; greyed while the layout gives View an attack.
    CHECK(Apply(Adjust("pad-back", -1), context) && !TrainingPadBackOn() && !lab.padBack);
    CHECK(Apply(Adjust("pad-back", 1), context) && TrainingPadBackOn());
    CHECK(Entries("tools", context)[4].toggle == MenuSwitch::On);
    input::TrainingButtons attacked; attacked.viewFights = true; SetTrainingPadButtons(attacked);
    const auto back = Entries("tools", context)[4];
    CHECK(!back.enabled && back.detail.find(loc::Tf("button_layout.view_fight", TrainingPadNames().view)) != std::string::npos);
    CHECK(Apply(Adjust("pad-back", -1), context) && TrainingPadBackOn());
    SetTrainingPadButtons({});

    // An id the table does not have is left to the page's own handler.
    CHECK(!Apply(Adjust("reply-order", 1), context) && !Apply(Activate("record"), context));
    ImGui::EndFrame();
    ImGui::DestroyContext();
    std::puts("Training rows: the table, its entries and its actions passed");
    return 0;
}
