#include "TrainingRowKit.hxx"
#include "../training/ComboStore.hxx"
#include "../training/FighterMoves.hxx"
#include "../training/MoveInputs.hxx"
#include "RowId.hxx"
#include <algorithm>

// The Reply slot page (spec 3.8): the slot's own rows from the table, then the
// moves the list offers, one row a move ("pick-" and its index), its
// strengths as chips on the row (LP, MP, HP, EX).
namespace sf4e { namespace ui { namespace training_rows {
namespace {
training_lab::Lab& Lab() { return training_lab::State(); }
training::ReplySlotSetting& Slot() { return Lab().slots[Lab().slotAt]; }
// Back to the reply slots once a move is picked or the slot is emptied.
void ToSlots() { TrainingNavigation().Replace("reply-slots"); }
// A move's name ends in its strength, or starts with EX, as the tables and the
// command list write it; the same name in the same group is one row.
struct Pickable { std::string name, group; std::vector<std::pair<std::string, std::string>> strengths; };
void AddPick(std::vector<Pickable>& list, std::string name, const char* moves, const std::string& group) {
    std::string strength;
    if (name.compare(0, 3, "EX ") == 0) { strength = "EX"; name.erase(0, 3); }
    const auto space = name.rfind(' ');
    if (space != std::string::npos && space + 1 < name.size() && name.find_first_not_of("LMHPK+", space + 1) == std::string::npos) {
        const auto buttons = name.substr(space + 1); name.erase(space);
        strength = buttons.find('+') == std::string::npos && !strength.empty() ? strength + " " + buttons : buttons; // a pair is EX by itself: "LK+MK"
    }
    for (auto& pick : list) if (pick.name == name && pick.group == group) { pick.strengths.push_back({strength, moves}); return; }
    list.push_back({std::move(name), group, {{strength, moves}}});
}
// The moves the list offers: the same for every fighter first, then the dummy's own.
std::vector<Pickable> Pickables(const training::View& view) {
    std::vector<Pickable> list;
    for (const auto& move : training::UniversalMoves) AddPick(list, move.name, move.moves, loc::T("training.reply.every_fighter"));
    const auto* fighter = selection::FindFighter(view.check.dummy);
    for (const auto* move : training::MovesOf(fighter ? fighter->code : nullptr)) AddPick(list, move->name, move->moves, training_lab::FighterName(view.check.dummy));
    return list;
}
// The chip a pick row (which 0) or its charge row (1) has lit, kept while the move list is open.
std::size_t LitAt(std::size_t row, int which, std::size_t count) {
    auto& lit = Lab().lit;
    if (lit.size() <= row) lit.resize(row + 1, {{0, 0}});
    return static_cast<std::size_t>(lit[row][which]) % count;
}
// A pick's ways to hold its charge (combo::ChargeHolds); none when it is no single charge move.
std::vector<combo::Step> ChargeHolds(const std::string& moves) {
    combo::Step step; std::string error;
    return combo::ParseStep(moves, step, error) ? combo::ChargeHolds(step) : std::vector<combo::Step>{};
}
// A pick row's moves as its chips have them: the lit strength, held the lit way.
std::string PickedMoves(const Pickable& pick, std::size_t row) {
    const std::string& moves = pick.strengths[LitAt(row, 0, pick.strengths.size())].second;
    const auto holds = ChargeHolds(moves);
    return holds.empty() ? moves : combo::Canonical(holds[LitAt(row, 1, holds.size())]);
}
void Changed(const RowContext& c) { CommitPlans(c); }
}
std::vector<TrainingRow> SlotRows() {
    std::vector<TrainingRow> rows;
    auto on = Switch("slot.on", "reply-slot", "training.reply.slot_on", "training.reply.slot_on.detail",
        [](const RowContext&) { return Slot().on; }, [](const RowContext& c, bool value) { Slot().on = value && !Slot().moves.empty(); Changed(c); });
    on.why = [](const RowContext&) { return Slot().moves.empty() ? "training.menu.why.slot_empty" : nullptr; };
    rows.push_back(on);
    rows.push_back(Pick("slot.weight", "reply-slot", "training.reply.weight", "training.reply.weight.detail",
        [](const RowContext&) {
            std::vector<Option> options;
            for (int weight = 1; weight <= training::MaxReplyWeight; ++weight) options.push_back({weight, std::to_string(weight)});
            return options;
        },
        [](const RowContext&) { return Slot().weight; }, [](const RowContext& c, int value) { Slot().weight = value; Changed(c); }));
    TrainingRow moves;
    moves.id = "slot.moves"; moves.page = "reply-slot"; moves.kind = RowKind::Text; moves.label = "training.reply.moves"; moves.detail = "training.reply.moves.detail";
    moves.text = [](const RowContext&) { return Slot().moves; };
    // Typed moves that do not read are refused with the reason, and the slot keeps what it had.
    moves.accept = [](const RowContext& c, const std::string& typed) {
        training::ReplyChoice reply; std::string error; const auto text = combo::Clean(typed);
        if (!training::BuildReply(text, reply, error)) { training_lab::Notice(loc::Tf("training.invalid", error), true); return; }
        Slot().moves = text; Slot().on = !text.empty();
        Changed(c);
    };
    rows.push_back(moves);
    auto clear = Do("slot.clear", "reply-slot", "training.reply.clear_slot", "training.reply.clear_slot.detail", [](const RowContext& c) { Slot() = {}; Changed(c); ToSlots(); });
    clear.why = [](const RowContext&) { return Slot().moves.empty() ? "training.menu.why.slot_empty" : nullptr; };
    rows.push_back(clear);
    return rows;
}
std::vector<MenuEntry> PickEntries(const training::View& view) {
    std::vector<MenuEntry> rows;
    // A move's strengths are chips on its row: Left and Right light one,
    // Select puts it in the slot. A move with one strength shows its input.
    const auto picks = Pickables(view);
    for (std::size_t i = 0; i < picks.size(); ++i) {
        const auto& pick = picks[i]; const auto& lit = pick.strengths[LitAt(i, 0, pick.strengths.size())];
        const auto moves = PickedMoves(pick, i);
        auto e = Row("pick-" + std::to_string(i), pick.name, pick.group + ": " + pick.name + ", " + (lit.first.empty() ? "" : lit.first + ", ") + moves);
        if (pick.strengths.size() == 1) e.value = moves;
        else { e.value = lit.first; e.adjustable = e.opens = true; for (const auto& strength : pick.strengths) e.segments.push_back({strength.first, strength.first}); }
        rows.push_back(e);
        // Its charge's ways to hold, as chips the same way.
        const auto holds = ChargeHolds(lit.second);
        if (holds.empty()) continue;
        auto c = Row("charge-" + std::to_string(i), loc::T("training.reply.charge"), pick.name + ", " + loc::T("training.reply.charge") + ", " + moves);
        c.value = moves; c.adjustable = c.opens = true;
        for (const auto& hold : holds) { const auto word = combo::Canonical(hold); c.segments.push_back({word, word}); }
        rows.push_back(c);
    }
    return rows;
}
bool ApplyPick(const MenuAction& a, const RowContext& context) {
    const auto pick = RowKey<std::size_t>(a.id, "pick-"), charge = RowKey<std::size_t>(a.id, "charge-");
    if (!pick && !charge) return false;
    const int which = charge ? 1 : 0; const std::size_t at = pick ? *pick : *charge;
    const auto picks = Pickables(context.view);
    if (at >= picks.size()) return true;
    if (a.kind == MenuAction::Adjust) {
        const auto& strengths = picks[at].strengths;
        const int n = static_cast<int>(which ? ChargeHolds(strengths[LitAt(at, 0, strengths.size())].second).size() : strengths.size());
        // A click on a chip lights that chip: the whole distance, not one step.
        if (n) Lab().lit[at][which] = ((static_cast<int>(LitAt(at, which, n)) + a.delta) % n + n) % n;
        return true;
    }
    if (a.kind != MenuAction::Activate) return true;
    Slot().moves = PickedMoves(picks[at], at); Slot().on = true;
    Changed(context); ToSlots();
    return true;
}
} } }
