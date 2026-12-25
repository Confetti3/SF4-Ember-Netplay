#include "../common/ButtonLayoutJson.hxx"
#include "../common/ButtonLayoutSlots.hxx"
#include "../common/ButtonLayoutCapture.hxx"
#include "../common/ControllerView.hxx"
#include "../common/XInputMapping.hxx"
#include "../netplay/PlayerPreferences.hxx"
#include "test_support.hxx"
#include <algorithm>
#include <cstring>

using namespace sf4e::gamepads;
static Identity PadOf(unsigned n) { return {"guid" + std::to_string(n), "serial" + std::to_string(n), "path", "Pad"}; }
static void Model() {
    CHECK(DefaultLayout == ButtonLayout({0x40, 0x80, 0x10, 0x20, 0x430, 0x400, 0x8C0, 0x800, 0, 0}));
    CHECK(LayoutPresets[1].buttons == ButtonLayout({0x40, 0x80, 0x10, 0x20, 0x800, 0x400, 0x430, 0x8C0, 0, 0}));
    CHECK(LayoutPresets[2].buttons == ButtonLayout({0x40, 0x80, 0x10, 0x20, 0xA0, 0x400, 0x50, 0x800, 0x430, 0x8C0}));
    for (const auto& preset : LayoutPresets) {
        CHECK(ValidLayout(preset.buttons) && PresetOf(preset.buttons) == &preset);
        auto changed = preset.buttons; changed[0] = 0;
        CHECK(!PresetOf(changed));
    }
    const std::pair<unsigned, const char*> names[] = {{0x10, "LP"}, {0x430, "3P"}, {0x8C0, "3K"}, {0x50, "LP+LK"},
        {0xA0, "MP+MK"}, {0xB0, "LP+MP+MK"}, {0xC00, "HP+HK"}, {0x70, "LP+MP+LK"}, {0, ""}};
    for (const auto& name : names) CHECK(FightName(name.first) == name.second);
    auto layout = DefaultLayout;
    auto swap = Assign(layout, 3, 0x10); CHECK(swap.changed && swap.swapped == 2 && swap.old == 0x20);
    CHECK(layout[2] == 0x20 && layout[3] == 0x10 && layout[4] == 0x430);
    layout = DefaultLayout; Assign(layout, 5, 0x430); CHECK(layout[4] == 0x400 && layout[5] == 0x430);
    layout = DefaultLayout; Assign(layout, 6, 0x50); CHECK(layout[6] == 0x50 && layout[0] == 0x40);
    layout = DefaultLayout; CHECK(!Assign(layout, 2, 0x10).changed);
    layout[3] = 0; Assign(layout, 3, 0x10); CHECK(layout[2] == 0);
    for (unsigned mask = 0; mask <= FightMask; ++mask) if (!(mask & ~FightMask)) { SetMask(layout, 0, mask); CHECK(layout[0] == mask); }
    CHECK(!SetMask(layout, 0, 0x1000));
    SetMask(layout, 0, 0xA0); SetMask(layout, 1, 0xA0); CHECK(layout[0] == layout[1]);
    SetMask(layout, 0, 0); CHECK(layout[0] == 0);
    layout = DefaultLayout; CHECK(MissingAttacks(layout, AllLayoutButtons, {}).empty());
    layout[2] = 0; CHECK(MissingAttacks(layout, AllLayoutButtons, {}) == std::vector<std::uint32_t>{0x10});
    layout[2] = 0x50; CHECK(MissingAttacks(layout, AllLayoutButtons, {}) == std::vector<std::uint32_t>{0x10});
    auto listed = AllLayoutButtons; listed[2] = false; layout = DefaultLayout;
    CHECK(MissingAttacks(layout, listed, {}) == std::vector<std::uint32_t>{0x10});
    layout[2] = 0; layout[6] = 0x10; listed = AllLayoutButtons; listed[6] = false;
    CHECK(MissingAttacks(layout, listed, {}) == std::vector<std::uint32_t>{0x10});
    // Back is the fight's with View off in Training, or with an attack on View
    // in the layout; unset, or set to nothing, it is Training's.
    {
        SystemFights system{};
        CHECK(!ViewFights(system) && !BackFights(true, ViewFights(system)) && BackFights(false, ViewFights(system)));
        system[ViewButton] = 0x430u; CHECK(ViewFights(system) && BackFights(true, ViewFights(system)));
        system[ViewButton] = 0u; CHECK(!ViewFights(system) && !BackFights(true, ViewFights(system)) && BackFights(false, ViewFights(system)));
    }
    // An attack on View alone is not missing.
    SystemFights onView{}; onView[ViewButton] = 0x10; CHECK(MissingAttacks(layout, listed, onView).empty());
    SystemFights onStart{}; onStart[StartButton] = 0x10; CHECK(MissingAttacks(layout, listed, onStart).empty());
    Assign(layout, 3, 0x10, listed); CHECK(layout[6] == 0x10);
    layout = DefaultLayout;
    Assign(layout, 5, 0x10); const auto relayout = NamesOf(layout);
    CHECK(relayout[5] == "LP" && relayout[2] == "HP");
    SetMask(layout, 0, 0); CHECK(NamesOf(layout)[0].empty());
}
static void Persistence() {
    const std::vector<StoredLayout> original = {{{LayoutPresets[1].buttons}, PadOf(1), 123}, {{LayoutPresets[2].buttons}, PadOf(2), 456}};
    unsigned rejected = 0;
    const auto read = [&](const nlohmann::json& json) { return ReadLayouts(json, [&](unsigned, sf4e::gamepads::LayoutLoadError) { ++rejected; }); };
    CHECK(read({}).empty());
    auto json = nlohmann::json{{"buttonLayouts", LayoutsToJson(original)}};
    CHECK(read(json) == original);
    auto wrong = json["buttonLayouts"][0]; wrong["buttons"].erase(9); json["buttonLayouts"].push_back(wrong);
    wrong = json["buttonLayouts"][0]; wrong["buttons"][0] = 0x1000; json["buttonLayouts"].push_back(wrong);
    CHECK(read(json) == original && rejected == 2);
    auto layouts = original;
    for (unsigned n = 3; n <= 32; ++n) UpsertLayout(layouts, {{DefaultLayout}, PadOf(n), static_cast<std::int64_t>(n + 1000)});
    CHECK(UpsertLayout(layouts, {{DefaultLayout}, PadOf(33), 9999}) == original[0].identity && layouts.size() == 32);
    sf4e::netplay::PlayerPreferences prefs; prefs.buttonLayouts = original; CHECK(prefs.Valid());
    prefs.buttonLayouts[0].buttons[0] = 0x1000; CHECK(!prefs.Valid());
    prefs.buttonLayouts.assign(33, original[0]); CHECK(!prefs.Valid());
    prefs.buttonLayouts = original; prefs.layoutProfiles[1] = LayoutProfile{}; CHECK(prefs.Valid());
    prefs.layoutProfiles[1]->bound[TrainingPlayButton] = 12; CHECK(!prefs.Valid());
    auto pad = PadOf(1); pad.guid = "bluetooth"; CHECK(FindLayout(original, pad, {pad}).index == 0);
    auto port = original; port[0].identity.serial.clear(); pad = port[0].identity; CHECK(FindLayout(port, pad, {pad}).index == 0);
    pad.path = "new-port"; CHECK(FindLayout(port, pad, {pad}).byGuid);
    CHECK(!FindLayout(port, pad, {pad, pad}).index);
    auto other = pad; other.path = "other-port"; CHECK(!FindLayout(port, pad, {other}).index);
    port.push_back(port[0]); CHECK(!FindLayout(port, pad, {pad}).index);
}
static void PositionButtons() {
    // Reset and Save round-trip by name; a layout saved before they existed loads with both off.
    unsigned rejected = 0;
    const auto read = [&](const nlohmann::json& json) { return ReadLayouts(json, [&](unsigned, LayoutLoadError) { ++rejected; }); };
    StoredLayout layout{{DefaultLayout}, PadOf(1), 5};
    layout.bound[TrainingResetButton] = 8; layout.bound[TrainingSaveButton] = 9;
    auto json = nlohmann::json{{"buttonLayouts", LayoutsToJson({layout})}};
    CHECK(json["buttonLayouts"][0]["trainingReset"] == 8 && json["buttonLayouts"][0]["trainingSave"] == 9);
    CHECK(read(json) == std::vector<StoredLayout>{layout});
    json["buttonLayouts"][0].erase("trainingReset"); json["buttonLayouts"][0].erase("trainingSave");
    const auto old = read(json).at(0).bound;
    CHECK(old[TrainingResetButton] == -1 && old[TrainingSaveButton] == -1 && old[TrainingControlsButton] == BoundAuto && rejected == 0);
}
static void ExtraButtons() {
    // A layout saved before extra buttons existed loads with every extra button off.
    unsigned rejected = 0;
    const auto read = [&](const nlohmann::json& json) { return ReadLayouts(json, [&](unsigned, LayoutLoadError) { ++rejected; }); };
    StoredLayout layout{{DefaultLayout}, PadOf(1), 5};
    const StoredLayout one{{}, PadOf(1), 5}, other{{}, PadOf(2), 5}, later{{}, PadOf(1), 6};
    CHECK(one != other && one != later && one == StoredLayout(one));
    auto json = nlohmann::json{{"buttonLayouts", LayoutsToJson({layout})}};
    json["buttonLayouts"][0].erase("extraButtons");
    CHECK(read(json).at(0).extras == NoExtraCopies && rejected == 0);
    layout.extras = {2, -1, 9, -1, -1, 0, -1};
    json = nlohmann::json{{"buttonLayouts", LayoutsToJson({layout})}};
    CHECK(read(json) == std::vector<StoredLayout>{layout});
    // Any bad copy or a bad list turns every extra button off. The layout still loads.
    json["buttonLayouts"][0]["extraButtons"][0] = CopyTargetCount;
    CHECK(read(json).at(0).extras == NoExtraCopies);
    json["buttonLayouts"][0]["extraButtons"][0] = 1.5;
    CHECK(read(json).at(0).extras == NoExtraCopies);
    json["buttonLayouts"][0]["extraButtons"] = {1, 2};
    CHECK(read(json).at(0).extras == NoExtraCopies);
    json["buttonLayouts"][0]["extraButtons"] = "touchpad";
    CHECK(read(json).at(0).extras == NoExtraCopies && rejected == 0);
    sf4e::netplay::PlayerPreferences prefs; prefs.buttonLayouts = {layout}; CHECK(prefs.Valid());
    prefs.buttonLayouts[0].extras[1] = CopyTargetCount; CHECK(!prefs.Valid());
    prefs.buttonLayouts[0].extras[1] = -2; CHECK(!prefs.Valid());
    // A copy of a button the pad lacks copies nothing.
    auto listed = AllLayoutButtons; listed[2] = false;
    CHECK(CopiedButton(layout.extras, 0, AllLayoutButtons) == 2u && !CopiedButton(layout.extras, 0, listed) && !CopiedButton(layout.extras, 1, AllLayoutButtons));
    // Each held extra button presses the layout button it copies; triggers press fully.
    State state; state.extras[static_cast<unsigned>(Extra::Touchpad)] = true;
    CHECK(MapToXInput(WithExtraCopies(state, NoExtraCopies)) == MapToXInput(state));
    ExtraCopies copies = NoExtraCopies; copies[static_cast<unsigned>(Extra::Touchpad)] = 2;
    CHECK(MapToXInput(WithExtraCopies(state, copies)).buttons == 0x4000);
    copies[static_cast<unsigned>(Extra::Touchpad)] = 7;
    CHECK(MapToXInput(WithExtraCopies(state, copies)).rightTrigger == 255 && MapToXInput(WithExtraCopies(state, copies)).buttons == 0);
    copies[static_cast<unsigned>(Extra::Touchpad)] = 9;
    CHECK(MapToXInput(WithExtraCopies(state, copies)).buttons == 0x0080);
    // An extra button that is not held, or copies nothing, presses nothing; a held copy stays one press.
    copies = {0, 1, 2, 3, 4, 5, 6};
    CHECK(MapToXInput(WithExtraCopies(State{}, copies)) == XInputFields{});
    state = {}; state.buttons[static_cast<unsigned>(Button::South)] = true; state.extras[0] = true; copies = NoExtraCopies; copies[0] = 0;
    CHECK(MapToXInput(WithExtraCopies(state, copies)).buttons == 0x1000);
    const std::pair<int, std::uint16_t> bits[] = {{0, 0x1000}, {1, 0x2000}, {2, 0x4000}, {3, 0x8000}, {4, 0x0100}, {5, 0x0200}, {8, 0x0040}, {9, 0x0080}};
    for (const auto& bit : bits) {
        state = {}; state.extras[static_cast<unsigned>(Extra::LeftPaddle2)] = true; copies = NoExtraCopies; copies[static_cast<unsigned>(Extra::LeftPaddle2)] = bit.first;
        CHECK(MapToXInput(WithExtraCopies(state, copies)).buttons == bit.second);
    }
    state = {}; state.extras[static_cast<unsigned>(Extra::Home)] = true; copies = NoExtraCopies; copies[static_cast<unsigned>(Extra::Home)] = 6;
    CHECK(MapToXInput(WithExtraCopies(state, copies)).leftTrigger == 255);
    // View and Start are copies too, whatever the pad lists, and survive a save.
    copies = NoExtraCopies; copies[static_cast<unsigned>(Extra::Touchpad)] = CopiesView; copies[static_cast<unsigned>(Extra::Home)] = CopiesStart;
    state = {}; state.extras[static_cast<unsigned>(Extra::Touchpad)] = true; state.extras[static_cast<unsigned>(Extra::Home)] = true;
    CHECK(MapToXInput(WithExtraCopies(state, copies)).buttons == (0x0020 | 0x0010));
    CHECK(CopiedButton(copies, 0, listed) == static_cast<unsigned>(CopiesView) && CopiedButton(copies, 1, listed) == static_cast<unsigned>(CopiesStart));
    CHECK(!std::strcmp(CopyTargetGlyph(CopiesView), "View") && !std::strcmp(CopyTargetGlyph(CopiesStart), "Start") && !std::strcmp(CopyTargetGlyph(2), "X"));
    layout.extras = copies; json = nlohmann::json{{"buttonLayouts", LayoutsToJson({layout})}};
    CHECK(read(json).at(0).extras == copies);
}
static void TrainingButtons() {
    // A layout saved before Training buttons existed loads with record and play off and the controls automatic.
    unsigned rejected = 0;
    const auto read = [&](const nlohmann::json& json) { return ReadLayouts(json, [&](unsigned, LayoutLoadError) { ++rejected; }); };
    const auto training = [](const StoredLayout& layout) { return std::make_pair(layout.bound[TrainingRecordButton], layout.bound[TrainingPlayButton]); };
    const auto off = std::make_pair(-1, -1);
    StoredLayout layout{{DefaultLayout}, PadOf(1), 5};
    auto json = nlohmann::json{{"buttonLayouts", LayoutsToJson({layout})}};
    json["buttonLayouts"][0].erase("trainingRecord"); json["buttonLayouts"][0].erase("trainingPlay"); json["buttonLayouts"][0].erase("trainingControls");
    CHECK(training(read(json).at(0)) == off && read(json).at(0).bound[TrainingControlsButton] == BoundAuto && rejected == 0);
    // Automatic is saved and read back as itself, distinct from off.
    StoredLayout automatic{{DefaultLayout}, PadOf(1), 5};
    CHECK(automatic.bound[TrainingControlsButton] == BoundAuto && read(nlohmann::json{{"buttonLayouts", LayoutsToJson({automatic})}}) == std::vector<StoredLayout>{automatic});
    CHECK(LayoutsToJson({automatic})[0]["trainingControls"] == BoundAuto);
    layout.bound[TrainingControlsButton] = -1;
    layout.bound[TrainingRecordButton] = 9; layout.bound[TrainingPlayButton] = 8; layout.bound[MenuConfirmButton] = 2;
    json = nlohmann::json{{"buttonLayouts", LayoutsToJson({layout})}};
    CHECK(read(json) == std::vector<StoredLayout>{layout});
    // An index out of range, or one button for two, puts the Training group back
    // to its defaults and leaves the menu pair alone; a value that is no
    // integer is that action's default. The layout still loads.
    json["buttonLayouts"][0]["trainingRecord"] = 10;
    CHECK(training(read(json).at(0)) == off && read(json).at(0).bound[MenuConfirmButton] == 2);
    json["buttonLayouts"][0]["trainingRecord"] = 1.5;
    CHECK(training(read(json).at(0)) == std::make_pair(-1, 8));
    json["buttonLayouts"][0]["trainingControls"] = 8;
    CHECK(training(read(json).at(0)) == off && read(json).at(0).bound[TrainingControlsButton] == BoundAuto);
    json["buttonLayouts"][0]["trainingControls"] = -1;
    json["buttonLayouts"][0]["trainingRecord"] = 8;
    CHECK(training(read(json).at(0)) == off);
    json["buttonLayouts"][0]["trainingRecord"] = "RS";
    CHECK(training(read(json).at(0)) == std::make_pair(-1, 8) && rejected == 0);
    // A menu button and a Training button may share one: only a group's own actions may not.
    json["buttonLayouts"][0]["trainingRecord"] = 2;
    CHECK(training(read(json).at(0)) == std::make_pair(2, 8));
    sf4e::netplay::PlayerPreferences prefs; prefs.buttonLayouts = {layout}; CHECK(prefs.Valid());
    const auto set = [&](int record, int play) { prefs.buttonLayouts[0].bound[TrainingRecordButton] = record; prefs.buttonLayouts[0].bound[TrainingPlayButton] = play; };
    set(8, 8); CHECK(!prefs.Valid());
    set(10, -1); CHECK(!prefs.Valid());
    set(-1, -2); CHECK(!prefs.Valid());
    set(-1, -1); CHECK(prefs.Valid());
    prefs.buttonLayouts[0].bound[TrainingControlsButton] = 9; set(9, -1); CHECK(!prefs.Valid());
    set(-1, 9); CHECK(!prefs.Valid());
    set(8, 7); prefs.buttonLayouts[0].bound[TrainingControlsButton] = 7; CHECK(!prefs.Valid());
    prefs.buttonLayouts[0].bound[TrainingControlsButton] = 6; CHECK(prefs.Valid());
    prefs.buttonLayouts[0].bound[TrainingControlsButton] = BoundAuto; CHECK(prefs.Valid());
    prefs.buttonLayouts[0].bound[TrainingControlsButton] = -3; CHECK(!prefs.Valid());
    prefs.buttonLayouts[0].bound[TrainingRecordButton] = BoundAuto; CHECK(!prefs.Valid());
    prefs.buttonLayouts[0].bound[TrainingRecordButton] = -1;
    prefs.buttonLayouts[0].bound[TrainingControlsButton] = 10; CHECK(!prefs.Valid());
    prefs.buttonLayouts[0].bound[TrainingControlsButton] = -1; set(-1, -1); CHECK(prefs.Valid());
    // The stick clicks are bits 24 and 25; none for no button or one the pad lacks.
    CHECK(LayoutButtonMask(8) == 0x1000000u && LayoutButtonMask(9) == 0x2000000u && LayoutButtonMask(-1) == 0);
    auto listed = AllLayoutButtons; listed[8] = false;
    CHECK(LayoutButtonMask(8, listed) == 0);
    // Offline Training's table: the Training buttons do nothing in the fight
    // there, whatever the layout gives them; the menu buttons and the rest keep theirs.
    auto bound = DefaultBoundButtons; bound[TrainingRecordButton] = 8; bound[TrainingPlayButton] = 9; bound[MenuConfirmButton] = 2;
    bound[TrainingControlsButton] = 7;
    auto table = DefaultLayout; table[7] = 0x800; table[8] = 0x430; table[9] = 0x8C0;
    auto expected = table; expected[7] = expected[8] = expected[9] = 0;
    CHECK(TrainingTable(table, bound) == expected);
    // The controls button is automatic until chosen: R3 while R3 attacks nothing, else off.
    CHECK(DefaultBoundButtons[TrainingControlsButton] == BoundAuto);
    const auto controlsOf = [](const BoundButtons& stored, const ButtonLayout& layout) { return ResolveBound(stored, layout)[TrainingControlsButton]; };
    CHECK(controlsOf(DefaultBoundButtons, DefaultLayout) == 9);
    auto attackOnR3 = DefaultLayout; attackOnR3[9] = 0x430;
    CHECK(controlsOf(DefaultBoundButtons, attackOnR3) == -1);
    // Automatic gives way to Record or Play on R3, and leaves them alone.
    auto recordOnR3 = DefaultBoundButtons; recordOnR3[TrainingRecordButton] = 9;
    CHECK(controlsOf(recordOnR3, DefaultLayout) == -1 && ResolveBound(recordOnR3, DefaultLayout)[TrainingRecordButton] == 9);
    // A choice always wins: a button, even R3 on an attack, and off, even with R3 free.
    auto chosen = DefaultBoundButtons; chosen[TrainingControlsButton] = 9;
    CHECK(controlsOf(chosen, attackOnR3) == 9 && controlsOf(chosen, DefaultLayout) == 9);
    chosen[TrainingControlsButton] = 5; CHECK(controlsOf(chosen, attackOnR3) == 5);
    chosen[TrainingControlsButton] = -1; CHECK(controlsOf(chosen, DefaultLayout) == -1);
    // Training's table zeroes only the resolved button: automatic with R3 an attack leaves the attack.
    auto attackTable = table; attackTable[9] = 0x8C0;
    CHECK(TrainingTable(attackTable, DefaultBoundButtons) == attackTable);
    auto freeTable = table; freeTable[9] = 0;
    CHECK(TrainingTable(freeTable, DefaultBoundButtons) == freeTable);
    auto controlsOff = DefaultBoundButtons; controlsOff[TrainingControlsButton] = -1;
    CHECK(TrainingTable(table, controlsOff) == table);
    auto chosenOnAttack = DefaultBoundButtons; chosenOnAttack[TrainingControlsButton] = 9;
    CHECK(TrainingTable(attackTable, chosenOnAttack)[9] == 0);
    // Reset and Save leave the fight in Training as Record and Play do, and
    // automatic gives way to either on R3.
    auto position = DefaultBoundButtons; position[TrainingResetButton] = 4; position[TrainingSaveButton] = 9;
    auto positionTable = DefaultLayout; positionTable[9] = 0;
    auto withoutPosition = positionTable; withoutPosition[4] = 0;
    CHECK(TrainingTable(positionTable, position) == withoutPosition && controlsOf(position, DefaultLayout) == -1);
    // One Training group: Reset may not share a button with Play.
    position[TrainingPlayButton] = 4; CHECK(!ValidBoundButtons(position));
}
// A bit outside the fight functions in the game's table: the layout starts without it, the restore copy keeps it.
static void FightTableRead() {
    alignas(std::uint32_t) std::array<unsigned char, PadBindingRecords::Stride * 6> memory;
    memory.fill(0);
    PadBindingRecords records(memory.data(), memory.data() + memory.size());
    ButtonLayout game = DefaultLayout; game[0] |= 0x1000; game[9] = 0x1000;
    CHECK(WriteSlot(records, 0, {game}) && !ValidLayout(game));
    ButtonLayout read; CHECK(ReadFightSlot(records, 0, read));
    CHECK(ValidLayout(read) && read[0] == DefaultLayout[0] && read[9] == 0 && read[1] == DefaultLayout[1]);
    LayoutOwners owners; LayoutPlacements placements; std::array<bool, 4> occupied{};
    placements[0] = LayoutPlacement{PadOf(1), {read}}; occupied[0] = true;
    CHECK(ApplySlotWrites(owners, placements, SlotWritePlan(owners, placements, occupied), records));
    CHECK(owners[0]->gameCopy.buttons == game);
    SlotTable restored; CHECK(RestoreGameLayouts(owners, records) && ReadSlot(records, 0, restored) && restored.buttons == game);
}
// The game's own functions on the stick clicks (its Training ones) under a layout: the slot keeps them on a button the
// layout gives no attack, automatic leaves R3 to the game, and only a Training button the player chose takes one away.
static void GameFunctionsKept() {
    alignas(std::uint32_t) std::array<unsigned char, PadBindingRecords::Stride * 6> memory;
    memory.fill(0);
    PadBindingRecords records(memory.data(), memory.data() + memory.size());
    ButtonLayout game = DefaultLayout; game[8] = 0x1000; game[9] = 0x2000;
    CHECK(WriteSlot(records, 0, {game}));
    LayoutOwners owners; LayoutPlacements placements; std::array<bool, 4> occupied{}; occupied[0] = true;
    CHECK(GameTable(owners, records, 0).buttons == game && GameTable(owners, records, 12).buttons == ButtonLayout{});
    StoredLayout stored; stored.identity = PadOf(1); CHECK(ReadFightSlot(records, 0, stored.buttons) && stored.buttons == DefaultLayout);
    SlotTable read;
    const auto place = [&](bool training) {
        placements[0] = LayoutPlacement{stored.identity, PlacedTable(stored, GameTable(owners, records, 0), training)};
        CHECK(ApplySlotWrites(owners, placements, SlotWritePlan(owners, placements, occupied), records) && ReadSlot(records, 0, read));
    };
    // The controls button off, as a player frees R3 for the game: both stick clicks still do the game's, in Training too.
    stored.bound[TrainingControlsButton] = -1;
    place(false); CHECK(read.buttons == game && GameTable(owners, records, 0).buttons == game);
    place(true); CHECK(read.buttons == game);
    // Automatic is off while the game uses R3, and R3 once it does not.
    stored.bound = DefaultBoundButtons; place(true); CHECK(read.buttons == game);
    PadView pad; pad.game = game;
    CHECK(ResolvedBound(pad)[TrainingControlsButton] == -1);
    pad.game[9] = 0; CHECK(ResolvedBound(pad)[TrainingControlsButton] == 9);
    pad.table[9] = 0x800; CHECK(ResolvedBound(pad)[TrainingControlsButton] == -1);
    // An attack the layout gives a stick click replaces the game's function there.
    stored.buttons[9] = 0x800; place(false); CHECK(read.buttons[9] == 0x800 && read.buttons[8] == 0x1000);
    // A Training button chosen on a stick click takes it from the game in Training, and nowhere else.
    stored.buttons[9] = 0; stored.bound[TrainingRecordButton] = 8; stored.bound[TrainingControlsButton] = 9;
    place(true); CHECK(read.buttons == DefaultLayout);
    place(false); CHECK(read.buttons == game);
    // The game's button screen moves its functions under the layout: the copy is what the game left, read before the
    // layout goes back, and the next placement puts the layout over that copy.
    GameTableSwap tables; CHECK(tables.Open(GameTableUse::ButtonScreen, owners, records) && ReadSlot(records, 0, read) && read.buttons == game);
    ButtonLayout moved = DefaultLayout; moved[9] = 0x1000;
    CHECK(WriteSlot(records, 0, {moved}) && tables.Close(owners, records) && owners[0]->gameCopy.buttons == moved);
    place(false); CHECK(read.buttons == moved && owners[0]->gameCopy.buttons == moved);
    CHECK(RestoreGameLayouts(owners, records) && ReadSlot(records, 0, read) && read.buttons == moved);
}
static void Writer() {
    alignas(std::uint32_t) std::array<unsigned char, PadBindingRecords::Stride * 6> memory;
    memory.fill(0x5A); const auto untouched = memory;
    PadBindingRecords records(memory.data(), memory.data() + memory.size());
    SlotTable game; CHECK(ReadSlot(records, 0, game));
    LayoutOwners owners; LayoutPlacements placements; std::array<bool, 4> occupied{};
    const auto apply = [&] { const auto plan = SlotWritePlan(owners, placements, occupied); CHECK(ApplySlotWrites(owners, placements, plan, records)); return plan; };
    placements[0] = LayoutPlacement{PadOf(1), {DefaultLayout}}; occupied[0] = true;
    CHECK(apply()[0].copyFirst && owners[0]->gameCopy == game);
    SlotTable read; ReadSlot(records, 0, read); CHECK(read.buttons == DefaultLayout);
    // Disconnect retains the table until a replacement actually occupies it.
    occupied[0] = false; placements[0].reset(); CHECK(apply().empty());
    placements[2] = LayoutPlacement{PadOf(1), {LayoutPresets[1].buttons}}; occupied[2] = true;
    CHECK(apply().size() == 1); ReadSlot(records, 0, read); CHECK(read.buttons == DefaultLayout);
    occupied[0] = true; CHECK(apply()[0].source == LayoutSource::GameCopy); ReadSlot(records, 0, read); CHECK(read == game);
    CHECK(apply().empty());
    placements[2].reset(); CHECK(apply()[0].source == LayoutSource::GameCopy);
    placements[1] = LayoutPlacement{PadOf(2), {DefaultLayout}}; occupied[1] = true; apply();
    placements[1]->table.buttons[0] = 0x50; CHECK(apply().size() == 1);
    placements[1]->table.buttons[0] = 0x10;
    const auto beforeInvalid = memory; const auto beforeOwners = owners;
    placements[3] = LayoutPlacement{PadOf(3), {DefaultLayout}}; occupied[3] = true;
    const auto plan = SlotWritePlan(owners, placements, occupied);
    PadBindingRecords shortRecords(memory.data(), memory.data() + 3 * PadBindingRecords::Stride);
    CHECK(!ApplySlotWrites(owners, placements, plan, shortRecords) && memory == beforeInvalid);
    CHECK(!owners[3]);
    PadBindingRecords reversed(memory.data() + 4, memory.data()); CHECK(!WriteSlot(reversed, 0, {DefaultLayout}));
    CHECK(!WriteSlot(records, 4, {DefaultLayout}));
    for (unsigned record = 0; record < 6; ++record) for (unsigned offset = 0; offset < PadBindingRecords::Stride; ++offset) {
        bool bindable = false;
        if (record < 4) for (auto bit : LayoutBits) if (offset >= 0x17C + bit * 4 && offset < 0x17C + (bit + 1) * 4) bindable = true;
        if (!bindable) CHECK(memory[record * PadBindingRecords::Stride + offset] == untouched[record * PadBindingRecords::Stride + offset]);
    }
    // A new connection in the same reserved slot is a placement, even with the same identity.
    placements[3].reset(); occupied[3] = false;
    placements[1]->instance = 19; CHECK(apply().size() == 1);
    // The game's edit copy now contains only its own tables, across two owners.
    placements[0] = LayoutPlacement{PadOf(1), {DefaultLayout}}; apply();
    GameTableSwap screen; CHECK(screen.Open(GameTableUse::ButtonScreen, owners, records) && screen.Use() == GameTableUse::ButtonScreen);
    for (unsigned slot : {0u, 1u}) { ReadSlot(records, slot, read); CHECK(read == owners[slot]->gameCopy); }
    auto newGame = DefaultLayout; newGame[2] = 0x50; WriteSlot(records, 0, {newGame});
    auto otherGame = DefaultLayout; otherGame[3] = 0xA0; WriteSlot(records, 1, {otherGame});
    CHECK(screen.Close(owners, records) && !screen.Use());
    CHECK(owners[0]->gameCopy.buttons == newGame && owners[1]->gameCopy.buttons == otherGame);
    ReadSlot(records, 0, read); CHECK(read.buttons == owners[0]->table.buttons); ReadSlot(records, 1, read); CHECK(read.buttons == owners[1]->table.buttons);
    // Shutdown restores every owned slot, including a disconnected owner's slot.
    const auto beforeShutdown = memory;
    PadBindingRecords shutdownShort(memory.data(), memory.data() + PadBindingRecords::Stride);
    CHECK(!RestoreGameLayouts(owners, shutdownShort) && memory == beforeShutdown && owners[0] && owners[1]);
    CHECK(RestoreGameLayouts(owners, records));
    CHECK(ReadSlot(records, 0, read) && read.buttons == newGame && !owners[0]);
    CHECK(ReadSlot(records, 1, read) && read.buttons == otherGame && !owners[1]);
}
// The game's config load (.ctrlsav) rewrites owned tables after Ember wrote them.
static void Reload() {
    alignas(std::uint32_t) std::array<unsigned char, PadBindingRecords::Stride * 4> memory; memory.fill(0);
    PadBindingRecords records(memory.data(), memory.data() + memory.size());
    for (unsigned slot = 0; slot < 4; ++slot) WriteSlot(records, slot, {DefaultLayout});
    LayoutOwners owners; LayoutPlacements placements; std::array<bool, 4> occupied{};
    const auto apply = [&] { CHECK(ApplySlotWrites(owners, placements, SlotWritePlan(owners, placements, occupied), records)); };
    placements[0] = LayoutPlacement{PadOf(1), {LayoutPresets[1].buttons}}; placements[2] = LayoutPlacement{PadOf(2), {LayoutPresets[2].buttons}};
    occupied[0] = occupied[2] = true; apply();
    GameTableSwap tables; SlotTable read;
    // The loader runs on the game's own tables, and what it leaves is kept.
    CHECK(tables.Open(GameTableUse::ConfigLoad, owners, records));
    for (unsigned slot : {0u, 2u}) CHECK(ReadSlot(records, slot, read) && read.buttons == DefaultLayout);
    auto loaded = DefaultLayout; loaded[0] = 0x50; WriteSlot(records, 0, {loaded});
    auto unowned = DefaultLayout; unowned[1] = 0xA0; WriteSlot(records, 1, {unowned});
    CHECK(tables.Close(owners, records) && !tables.Use());
    CHECK(owners[0]->gameCopy.buttons == loaded && ReadSlot(records, 0, read) && read.buttons == LayoutPresets[1].buttons);
    CHECK(owners[2]->gameCopy.buttons == DefaultLayout && ReadSlot(records, 2, read) && read.buttons == LayoutPresets[2].buttons);
    CHECK(!owners[1] && ReadSlot(records, 1, read) && read.buttons == unowned);
    // A later remove writes back the reloaded table, not the one saved at placement.
    placements[0].reset(); apply();
    CHECK(!owners[0] && ReadSlot(records, 0, read) && read.buttons == loaded);
    // Bounds failure: slot 2 lies outside these records, so nothing is written
    // and the tables stay with Ember until a Close succeeds.
    auto before = memory;
    PadBindingRecords shortRecords(memory.data(), memory.data() + 2 * PadBindingRecords::Stride);
    CHECK(!tables.Open(GameTableUse::ConfigLoad, owners, shortRecords) && memory == before && !tables.Use());
    CHECK(tables.Open(GameTableUse::ConfigLoad, owners, records)); WriteSlot(records, 2, {loaded}); before = memory;
    CHECK(!tables.Close(owners, shortRecords) && memory == before && tables.Use() == GameTableUse::ConfigLoad);
    CHECK(tables.Close(owners, records) && owners[2]->gameCopy.buttons == loaded && ReadSlot(records, 2, read) && read.buttons == LayoutPresets[2].buttons);
    // A load while the button screen holds the tables is left to the screen's Close.
    CHECK(tables.Open(GameTableUse::ButtonScreen, owners, records) && !tables.Open(GameTableUse::ConfigLoad, owners, records));
    auto edited = loaded; edited[4] = 0x20; WriteSlot(records, 2, {edited});
    CHECK(tables.Use() == GameTableUse::ButtonScreen && tables.Close(owners, records) && owners[2]->gameCopy.buttons == edited);
}
// A loaded table equal to the Ember layout still replaces the startup table.
static void ReloadEqual() {
    alignas(std::uint32_t) std::array<unsigned char, PadBindingRecords::Stride * 4> memory; memory.fill(0);
    PadBindingRecords records(memory.data(), memory.data() + memory.size());
    for (unsigned slot = 0; slot < 4; ++slot) WriteSlot(records, slot, {DefaultLayout});
    LayoutOwners owners; LayoutPlacements placements; std::array<bool, 4> occupied{};
    const auto apply = [&] { CHECK(ApplySlotWrites(owners, placements, SlotWritePlan(owners, placements, occupied), records)); };
    const auto layout = LayoutPresets[1].buttons;
    placements[0] = LayoutPlacement{PadOf(1), {layout}}; occupied[0] = true; apply();
    CHECK(owners[0]->gameCopy.buttons == DefaultLayout);
    GameTableSwap tables; SlotTable read;
    CHECK(tables.Open(GameTableUse::ConfigLoad, owners, records));
    WriteSlot(records, 0, {layout});
    CHECK(tables.Close(owners, records) && owners[0]->gameCopy.buttons == layout && ReadSlot(records, 0, read) && read.buttons == layout);
    // The button screen opened after the load shows the loaded table.
    CHECK(tables.Open(GameTableUse::ButtonScreen, owners, records) && ReadSlot(records, 0, read) && read.buttons == layout);
    CHECK(tables.Close(owners, records));
    // Removing the layout restores the loaded table, not the startup one.
    placements[0].reset(); apply();
    CHECK(!owners[0] && ReadSlot(records, 0, read) && read.buttons == layout);
}
// View's fight function is written only while set, over the game's own,
// which every way back to the game's table restores.
static void SystemSlots() {
    alignas(std::uint32_t) std::array<unsigned char, PadBindingRecords::Stride * 4> memory; memory.fill(0);
    PadBindingRecords records(memory.data(), memory.data() + memory.size());
    const auto view = [&] { return records.FightTable(0)[SystemButtons[ViewButton].bit]; };
    records.FightTable(0)[8] = 0x2000;
    LayoutOwners owners; LayoutPlacements placements; std::array<bool, 4> occupied{}; occupied[0] = true;
    const auto apply = [&] { const auto plan = SlotWritePlan(owners, placements, occupied); CHECK(ApplySlotWrites(owners, placements, plan, records)); return plan; };
    placements[0] = LayoutPlacement{PadOf(1), {DefaultLayout}}; apply();
    CHECK(view() == 0x2000 && owners[0]->gameCopy.system[ViewButton] == 0x2000u);
    placements[0]->table.system[ViewButton] = 0x430; CHECK(apply().size() == 1 && view() == 0x430);
    // Back to unset: the game's function comes back at once.
    placements[0]->table.system[ViewButton].reset(); CHECK(apply().size() == 1 && view() == 0x2000);
    // The game's screen sees its own View, and what it leaves there is the new copy.
    placements[0]->table.system[ViewButton] = 0x430; apply();
    GameTableSwap tables; CHECK(tables.Open(GameTableUse::ButtonScreen, owners, records) && view() == 0x2000);
    records.FightTable(0)[8] = 0x1000;
    CHECK(tables.Close(owners, records) && owners[0]->gameCopy.system[ViewButton] == 0x1000u && view() == 0x430);
    CHECK(RestoreGameLayouts(owners, records) && view() == 0x1000);
    // Saved only when set; anything but a fight mask is dropped and the entry still loads.
    LayoutProfile ppp; ppp.system[ViewButton] = 0x430;
    CHECK(ValidProfile(ppp) && ppp != LayoutProfile{} && !LayoutEntryToJson(LayoutProfile{}).contains("viewFight"));
    auto entry = LayoutEntryToJson(ppp); CHECK(entry["viewFight"] == 0x430);
    LayoutProfile read; CHECK(ReadLayoutEntry(entry, read, 0, [](unsigned, LayoutLoadError) {}) && read == ppp);
    for (const auto& bad : {nlohmann::json(0x1000), nlohmann::json(-1), nlohmann::json("3P")}) {
        entry["viewFight"] = bad; read = {};
        CHECK(ReadLayoutEntry(entry, read, 0, [](unsigned, LayoutLoadError) {}) && !read.system[ViewButton]);
    }
    ppp.system[ViewButton] = 0x1000; CHECK(!ValidProfile(ppp));
    // Start: entry 9, the same way, beside View and apart from it.
    const auto start = [&] { return records.FightTable(0)[SystemButtons[StartButton].bit]; };
    records.FightTable(0)[9] = 0x1000; owners = {}; placements = {};
    placements[0] = LayoutPlacement{PadOf(1), {DefaultLayout}}; apply();
    CHECK(start() == 0x1000 && owners[0]->gameCopy.system[StartButton] == 0x1000u);
    placements[0]->table.system[StartButton] = 0x800; CHECK(apply().size() == 1 && start() == 0x800 && view() == 0x1000);
    GameTableSwap swap; CHECK(swap.Open(GameTableUse::ButtonScreen, owners, records) && start() == 0x1000);
    CHECK(swap.Close(owners, records) && start() == 0x800);
    CHECK(RestoreGameLayouts(owners, records) && start() == 0x1000);
    LayoutProfile hk; hk.system[StartButton] = 0x800;
    entry = LayoutEntryToJson(hk); CHECK(entry["startFight"] == 0x800 && !entry.contains("viewFight") && !LayoutEntryToJson(LayoutProfile{}).contains("startFight"));
    read = {}; CHECK(ReadLayoutEntry(entry, read, 0, [](unsigned, LayoutLoadError) {}) && read == hk && !read.system[ViewButton]);
    entry["startFight"] = 0x1000; read = {}; CHECK(ReadLayoutEntry(entry, read, 0, [](unsigned, LayoutLoadError) {}) && !read.system[StartButton]);
    hk.system[StartButton] = 0x1000; CHECK(!ValidProfile(hk));
}
static void Profiles() {
    LayoutProfiles profiles;
    CHECK(FirstFreeProfile(profiles) == 0u && !ProfileHolding(profiles, {}) && ValidProfiles(profiles));
    LayoutProfile focus{LayoutPresets[2].buttons, {-1, -1, 8, 9, -1, -1, -1}, {CopiesView, -1, -1, -1, -1, -1, -1}};
    profiles[0] = LayoutProfile{}; profiles[3] = focus;
    CHECK(FirstFreeProfile(profiles) == 1u && ProfileHolding(profiles, focus) == 3u && ProfileHolding(profiles, {}) == 0u);
    // Slots, tables, bindings and copies come back as saved; empty slots stay empty.
    auto json = nlohmann::json{{"layoutProfiles", ProfilesToJson(profiles)}};
    CHECK(json["layoutProfiles"].size() == 2 && ReadProfiles(json) == profiles && ReadProfiles({}) == LayoutProfiles{});
    // A slot out of range, a slot taken twice or an unusable table loads nothing for that entry.
    auto entries = json["layoutProfiles"];
    auto entry = entries[1]; entry["slot"] = 8; entries.push_back(entry);
    entry["slot"] = -1; entries.push_back(entry);
    entry.erase("slot"); entries.push_back(entry);
    entry = entries[1]; entry["slot"] = 0; entries.push_back(entry);
    entry["slot"] = 5; entry["buttons"][0] = 0x1000; entries.push_back(entry);
    CHECK(ReadProfiles({{"layoutProfiles", entries}}) == profiles);
    for (unsigned slot = 0; slot < ProfileSlots; ++slot) profiles[slot] = LayoutProfile{};
    CHECK(!FirstFreeProfile(profiles));
    profiles[7]->buttons[0] = 0x1000; CHECK(!ValidProfiles(profiles));
}
static void Capture() {
    const auto all = CaptureTargets(AllLayoutButtons, false);
    LayoutCapture capture; capture.Begin(0, {"A"});
    CHECK(!capture.Read(1, {"A"}, all).button); capture.Read(2, {}, all);
    CHECK(capture.Read(3, {"Y"}, all).button == 3);
    capture.Begin(0, {}); CHECK(capture.Read(1, {"left"}, all).cancelled == LayoutCancel::Direction);
    // Start neither cancels nor binds where it is not taken; View and Start bind only where they are.
    capture.Begin(0, {}); const auto start = capture.Read(1, {"Start"}, all);
    CHECK(!start.button && start.cancelled == LayoutCancel::None && capture.Active());
    CHECK(!capture.Read(2, {"View"}, all).button && capture.Active());
    CHECK(capture.Read(3, {"View"}, CaptureTargets(AllLayoutButtons, true)).button == static_cast<unsigned>(CopiesView) && !capture.Active());
    capture.Begin(0, {}); CHECK(capture.Read(1, {"Start"}, CaptureTargets(AllLayoutButtons, true)).button == static_cast<unsigned>(CopiesStart));
    CHECK(SystemButtonOf(CopiesStart) == StartButton && SystemButtonOf(CopiesView) == ViewButton && !SystemButtonOf(3));
    // A button the pad lacks is not taken.
    auto noY = AllLayoutButtons; noY[3] = false;
    capture.Begin(0, {}); CHECK(!capture.Read(1, {"Y"}, CaptureTargets(noY, false)).button && capture.Active());
    for (auto reason : {LayoutCancel::Escape, LayoutCancel::Back, LayoutCancel::State}) {
        capture.Begin(0, {}); CHECK(capture.Read(1, {}, all, reason).cancelled == reason);
    }
    capture.Begin(0, {}); CHECK(capture.Left(0) == 1 && capture.Left(2.5) == .75 && capture.Left(12) == 0);
    CHECK(capture.Read(10, {}, all).cancelled == LayoutCancel::Timeout && capture.Left(10) == 0);
}
// A fight Ember runs under the game's menu mapping borrows the fight tables
// and gives back what it found, whatever changed the mapping meanwhile.
static void MappingLoan() {
    FightMappingLoan loan;
    int mapping = MenuMapping;
    loan.Return(mapping); CHECK(mapping == MenuMapping && !loan.Held());
    loan.Hold(mapping); CHECK(mapping == FightMapping && loan.Held());
    mapping = MenuMapping;  // the game put its menus' table back
    loan.Hold(mapping); CHECK(mapping == FightMapping);
    loan.Return(mapping); CHECK(mapping == MenuMapping && !loan.Held());
    loan.Return(mapping); CHECK(mapping == MenuMapping);
    // Found in a fight already: nothing changes either way.
    mapping = FightMapping;
    loan.Hold(mapping); loan.Return(mapping); CHECK(mapping == FightMapping && !loan.Held());
}
int main() { Model(); Persistence(); PositionButtons(); ExtraButtons(); TrainingButtons(); Writer(); FightTableRead(); GameFunctionsKept(); Reload(); ReloadEqual(); SystemSlots(); Capture(); MappingLoan(); Profiles(); }
