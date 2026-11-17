#include "shell_journey_support.hxx"
#include "../ui/ButtonLayoutProfiles.hxx"

namespace {
using namespace sf4e;
using namespace gamepads;
PadView LayoutPad() {
    PadView pad; pad.id = 27; pad.slot = 0; pad.gameplay = true;
    pad.identity = {"layout-guid", "layout-serial", "layout-path", "DualSense Wireless Controller"};
    pad.name = pad.identity.name; pad.picture = "controller_playstation5"; pad.brand = {Brand::PlayStation, PlayStationArt::PS5};
    return pad;
}
void Prepare(Harness& h) {
    h.view.padLayer = Layer::Active; h.view.inputDevice.type = input::PadXInput;
    h.view.pads = {LayoutPad()}; h.view.controller = h.view.pads[0].name;
    h.view.gameplayBrand = h.view.promptBrand = h.view.pads[0].brand;
    h.Screen("player"); h.Choose("controls");
    Check(h.shell.Navigation().Screen() == "button-layout" && h.shell.Navigation().Focus() == "test", "Player did not open Button layout on test");
}
const ControllerRequest& LastLayout(const Harness& h) {
    const auto at = std::find_if(h.actions.rbegin(), h.actions.rend(), [](const ShellAction& action) { return PadIs(action, ControllerRequest::Kind::Layout); });
    Check(at != h.actions.rend(), "No layout submitted"); return As<commands::Pad>(*at)->padAction;
}
// A controller request whose log holds `text`.
bool PadLogHas(const ShellAction& action, const char* text) {
    return Is<commands::Pad>(action, [&](const commands::Pad& pad) { return pad.padAction.log.find(text) != std::string::npos; });
}
void LayoutAssignPresetReset() {
    Harness h; Prepare(h);
    h.view.pads[0].held = {"A"}; h.Choose("fn-lp");
    h.Frame(0, 3); Check(std::none_of(h.actions.begin(), h.actions.end(), [](const ShellAction& a) { return PadIs(a, ControllerRequest::Kind::Layout); }), "Opening A assigned itself");
    h.view.pads[0].held.clear(); h.Frame(); h.view.pads[0].held = {"Y"}; h.Frame();
    const auto assigned = LastLayout(h);
    Check(assigned.id == 27 && assigned.layout.buttons[2] == 0x20 && assigned.layout.buttons[3] == 0x10, "Capture did not swap LP onto Triangle");
    Check(assigned.log.find("fn-lp") != std::string::npos, "Assign log omitted its row");
    h.view.pads[0].held.clear(); h.Frame(); h.Wait(.5f);
    Check(Is<commands::SavePreferences>(h.actions.back(), [&](const commands::SavePreferences& s) { return s.preferences.buttonLayouts[0].buttons == assigned.layout.buttons; }),
        "Layout did not reach autosave after applying");
    h.view.preferences = std::get<commands::SavePreferences>(h.actions.back()).preferences; h.view.settingsPending = true; h.Frame(); h.view.settingsPending = false; h.Frame();
    h.Choose("layout"); h.Choose("layout-triggers");
    Check(LastLayout(h).layout.buttons == LayoutPresets[1].buttons, "Triggers preset did not apply");
    h.Choose("layout"); h.Choose("layout-default");
    Check(LastLayout(h).layout.buttons == DefaultLayout, "Default preset did not reset");
    h.Choose("remove"); h.Press(MenuInput::Right); h.Press(MenuInput::Select);
    Check(PadIs(h.actions.back(), ControllerRequest::Kind::RemoveLayout) && h.shell.Navigation().Focus() == "layout", "Use game's layout did not remove and focus Layout");
    h.Press(MenuInput::Back); Check(h.shell.Navigation().Screen() == "player", "Remove left an unwanted missing-attack warning");
    h.Choose("game-buttons"); Check(Is<commands::StartOffline>(h.actions.back()), "Game's button settings did not send StartOffline");
}
void LayoutEditorWarningRoom() {
    Harness h; Prepare(h);
    h.Choose("edit-button"); h.view.pads[0].held = {"X"}; h.Frame();
    Check(h.shell.Navigation().Screen() == "button-layout-button" && h.shell.Navigation().Focus() == "bit-lp", "Pick capture did not open the button editor");
    h.view.pads[0].held.clear(); h.Frame(); h.Choose("clear");
    Check(LastLayout(h).layout.buttons[2] == 0, "Clear did not empty X");
    h.Press(MenuInput::Back); Check(h.shell.Navigation().Screen() == "button-layout" && !ImGui::GetTopMostPopupModal(), "Returning from editor opened the warning");
    h.Press(MenuInput::Back); Check(ImGui::GetTopMostPopupModal(), "Missing LP did not open leaving warning");
    h.Press(MenuInput::Select); Check(h.shell.Navigation().Screen() == "button-layout", "Keep editing was not the default");
    h.Press(MenuInput::Back); h.Press(MenuInput::Right); h.Press(MenuInput::Select);
    Check(h.shell.Navigation().Screen() == "player", "Leave did not return to Player");
    Check(PadLogHas(h.actions.back(), "left with no button for LP"), "Leave warning log missing");
    h.Choose("controls"); h.Press(MenuInput::Back);
    Check(h.shell.Navigation().Screen() == "player", "Unchanged visit warned again");
}
void LayoutRoom() {
    Harness room;
    Prepare(room); room.Press(MenuInput::Back);
    room.view.canEditPreferences = false; JoinedRoom(room, 42); room.Frame(); room.Screen("player"); room.Choose("controls");
    room.Choose("fn-lp"); room.view.pads[0].held = {"RB"}; room.Frame(); room.view.pads[0].held.clear(); room.Frame();
    Check(LastLayout(room).layout.buttons[5] == 0x10, "Room layout edit was locked");
    room.Wait(.5f);
    Check(Is<commands::RoomSettings>(room.actions.back()), "Room edit did not autosave through the room settings request");
}
void LayoutCancelsAndEdges() {
    {
        Harness h; Prepare(h); h.Choose("fn-lp"); h.view.pads[0].held = {"up"}; h.Frame();
        Check(PadLogHas(h.actions.back(), "cancelled"), "Target cancel did not stop capture");
        Check(std::none_of(h.actions.begin(), h.actions.end(), [](const ShellAction& a) { return PadIs(a, ControllerRequest::Kind::Layout); }), "Cancel changed layout");
    }
    {
        // Start is no cancel: a capture that does not take it (here the one
        // that picks a button to edit) still waits, and takes nothing from it.
        Harness h; Prepare(h); h.Choose("edit-button"); h.view.pads[0].held = {"Start"}; h.Frame(0, 2);
        Check(h.shell.Navigation().Focus() == "edit-button" && std::none_of(h.actions.begin(), h.actions.end(), [](const ShellAction& a) {
            return PadIs(a, ControllerRequest::Kind::Layout) || PadLogHas(a, "cancelled"); }), "Start cancelled or bound a capture");
        h.view.pads[0].held = {"up"}; h.Frame(); Check(PadLogHas(h.actions.back(), "cancelled (direction)"), "A direction did not cancel after Start");
    }
    {
        Harness escape; Prepare(escape); escape.Choose("fn-lp");
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true); escape.Frame();
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false); escape.Frame();
        Check(PadLogHas(escape.actions.back(), "cancelled (escape)"), "Escape did not cancel layout capture");
    }
    Harness h; Prepare(h); h.Choose("fn-lp"); h.Wait(10.1f);
    Check(PadLogHas(h.actions.back(), "timeout"), "Capture did not time out");
    h.Choose("fn-lp"); h.view.pads.clear(); h.Frame();
    Check(h.shell.Navigation().Focus() == "layout-absent", "Disconnect did not focus Not connected");
    Check(PadLogHas(h.actions.back(), "assign fn-lp cancelled (state)"), "Disconnect capture lost the original function row");
    h.view.pads = {LayoutPad()}; h.Frame(); Check(h.shell.Navigation().Focus() == "test", "Reconnect did not focus test");
    h.view.canEditPreferences = false; h.Frame();
    const auto readonly = ButtonLayoutRows(h.view.pads[0], h.view.preferences.layoutProfiles, false, "");
    Check(readonly[0].id == "test" && std::all_of(readonly.begin() + 1, readonly.end(), [](const MenuEntry& row) { return !row.enabled; }), "Read-only rows were editable");
    const auto before = h.actions.size(); h.Choose("fn-lp"); h.view.pads[0].held = {"Y"}; h.Frame();
    Check(h.actions.size() == before, "Read-only screen opened capture");
}
void WizardLayoutEntry() {
    Harness h;
    auto pad = LayoutPad(); pad.state = RowState::Unmapped; pad.gameplay = false;
    h.view.pads = {pad}; h.view.padLayer = Layer::Active;
    h.Screen("controllers"); h.Choose("pad-27");
    h.view.padSetup.identity = pad.identity; h.view.padSetup.padId = pad.id;
    auto& state = h.view.padSetup.state; state.active = true; state.mode = SetupMode::Summary;
    for (int i = 0; i < SetupStepCount; ++i) state.recorded[i] = RawInput{RawKind::Button, i};
    h.Frame(); h.Choose("save");
    h.view.preferences.controllerMappings[pad.identity.guid] = SetupMapping(state, SdlSnapshot{}, pad.identity.guid, pad.name, {}).value();
    h.view.pads[0].state = RowState::Recognised; h.view.pads[0].brand = {Brand::Stick}; h.view.pads[0].slot = 0;
    h.view.pads[0].has[8] = h.view.pads[0].has[9] = false;
    state.active = false; h.view.padSetup.outcome = SetupEnd::Saved; ++h.view.padSetup.revision; h.Frame();
    h.Press(MenuInput::Right); h.Press(MenuInput::Select);
    Check(h.shell.Navigation().Screen() == "button-layout" && h.shell.Navigation().Focus() == "test", "Wizard alternative did not open Button layout");
    h.Press(MenuInput::Back); Check(h.shell.Navigation().Screen() == "controllers", "Wizard layout did not return to Controllers");
    h.view.pads[0].state = RowState::GameRead; h.view.pads[0].gameplay = true; h.view.inputDevice.type = input::PadXInput;
    h.Screen("player"); h.Choose("controls"); h.Choose("setup");
    state = {}; state.active = true; state.mode = SetupMode::Summary;
    for (int i = 0; i < SetupStepCount; ++i) state.recorded[i] = RawInput{RawKind::Button, i};
    h.Frame(); h.Choose("save"); h.view.pads[0].state = RowState::Recognised;
    state.active = false; h.view.padSetup.outcome = SetupEnd::Saved; ++h.view.padSetup.revision; h.Frame();
    Check(h.shell.Navigation().Screen() == "button-layout" && h.shell.Navigation().Focus() == "test", "Setup-first save did not return to Button layout on test");
    h.Press(MenuInput::Back); Check(h.shell.Navigation().Screen() == "button-layout", "Setup-first saved notice changed screens");
}
void TargetNavigation() {
    Harness h; Prepare(h); h.view.pads[0].gameplay = false; h.Frame();
    h.view.pads[0].held = {"down"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    Check(h.shell.Navigation().Focus() == "fn-lp", "Target pad did not navigate its own layout");
    h.view.pads[0].held = {"A"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    h.view.pads[0].held = {"B"}; h.Frame();
    Check(LastLayout(h).layout.buttons[1] == 0x10 && h.shell.Navigation().Screen() == "button-layout", "Target B was not bindable or also went back");
    h.view.pads[0].held.clear(); h.Frame();
}

void GuidFallbackEdit() {
    Harness h; auto pad = LayoutPad(); pad.identity.serial.clear(); pad.identity.path = "new-port";
    auto saved = pad.identity; saved.path = "old-port";
    h.view.padLayer = Layer::Active; h.view.inputDevice.type = input::PadXInput; h.view.pads = {pad};
    h.view.preferences.buttonLayouts = {{{DefaultLayout}, saved, 1}};
    h.Screen("player"); h.Choose("controls"); h.Choose("fn-lp");
    h.view.pads[0].held = {"Y"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame(); h.Wait(.5f);
    Check(Is<commands::SavePreferences>(h.actions.back(), [](const commands::SavePreferences& s) {
        return s.preferences.buttonLayouts.size() == 1 && s.preferences.buttonLayouts[0].identity.path == "new-port"; }),
        "Guid fallback edit duplicated the layout or saved the old port");
    h.view.preferences = std::get<commands::SavePreferences>(h.actions.back()).preferences; h.Frame(); h.Choose("remove"); h.Press(MenuInput::Right); h.Press(MenuInput::Select); h.Wait(.5f);
    Check(Is<commands::SavePreferences>(h.actions.back(), [](const commands::SavePreferences& s) { return s.preferences.buttonLayouts.empty(); }), "Guid fallback layout could not be removed");
}
// Red Focus (LP+MP+MK) has its own row. While a capture waits, its row reads
// "Press a button..." in Ember and the others dim; the row then flashes and
// the status reads as a success.
void RedFocusAndCaptureRows() {
    Check(AttackLongName(0xB0) == loc::T("button_layout.red_focus"), "0xB0 has no long name");
    Harness h; std::vector<MenuEntry> rows; std::string status; Tone tone = Tone::Neutral;
    SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r) { rows = r; });
    SetMenuStatusProbe([&](const char* text, Tone t) { status = text; tone = t; });
    const auto row = [&](const char* id) {
        const auto at = std::find_if(rows.begin(), rows.end(), [&](const MenuEntry& e) { return e.id == id; });
        Check(at != rows.end(), "Button layout row missing"); return *at;
    };
    auto pad = LayoutPad(); pad.table[2] = 0xB0; Prepare(h); h.view.pads = {pad}; h.Frame();
    const auto focus = std::find_if(rows.begin(), rows.end(), [](const MenuEntry& e) { return e.id == "fn-focus"; });
    Check(focus != rows.end() && focus + 1 != rows.end() && focus[1].id == "fn-red-focus", "Red Focus does not follow Focus");
    Check(row("fn-red-focus").label == loc::T("button_layout.red_focus") && row("fn-red-focus").value == "Square", "Red Focus row does not show its button");
    h.Choose("fn-red-focus");
    Check(row("fn-red-focus").value == loc::T("button_layout.waiting") && row("fn-red-focus").valueHighlighted && row("fn-red-focus").enabled,
        "Capture did not show the waiting value on its row");
    Check(!row("fn-lp").enabled && !row("layout").enabled && !row("test").enabled, "Capture did not dim the other rows");
    h.view.pads[0].held = {"RB"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    Check(LastLayout(h).layout.buttons[5] == 0xB0 && LastLayout(h).layout.buttons[2] == 0x400, "Red Focus did not swap onto R1");
    Check(row("fn-red-focus").value == "R1" && row("fn-red-focus").valueHighlighted && row("fn-lp").enabled, "Assigned row did not flash with its new button");
    Check(status.find(loc::T("button_layout.red_focus")) != std::string::npos && tone == Tone::Success, "Assignment status is not a success naming Red Focus");
    h.Wait(.7f); Check(!row("fn-red-focus").valueHighlighted, "Flash did not end");
    h.Choose("edit-button");
    Check(row("edit-button").value == loc::T("button_layout.waiting") && !row("fn-red-focus").enabled, "Pick capture did not wait on Change one button");
    h.view.pads[0].held = {"up"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    Check(row("edit-button").value.empty() && row("fn-lp").enabled, "Cancelled capture left the waiting value");
    SetMenuEntriesProbe({}); SetMenuStatusProbe({});
}
// Menu confirm and Menu back: a press binds the button for this controller,
// the other row's button is refused, presets keep the binding, and the legend
// and the target pad follow the answer the runtime resolves from it.
void MenuButtonRows() {
    Harness h; std::vector<MenuEntry> rows; std::string status; Tone tone = Tone::Neutral;
    SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r) { rows = r; });
    SetMenuStatusProbe([&](const char* text, Tone t) { status = text; tone = t; });
    const auto row = [&](const char* id) {
        const auto at = std::find_if(rows.begin(), rows.end(), [&](const MenuEntry& e) { return e.id == id; });
        Check(at != rows.end(), "Menu button row missing"); return *at;
    };
    Prepare(h);
    Check(row("menu-confirm").value == "Cross" && row("menu-back").value == "Circle", "Menu rows do not show the game's buttons by default");
    const auto layouts = [&] { return std::count_if(h.actions.begin(), h.actions.end(), [](const ShellAction& a) { return PadIs(a, ControllerRequest::Kind::Layout); }); };
    h.Choose("menu-confirm"); h.view.pads[0].held = {"B"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    Check(layouts() == 0 && tone == Tone::Error && status.find(loc::T("button_layout.menu_back")) != std::string::npos,
        "Menu confirm took the Menu back button");
    h.Choose("menu-confirm"); h.view.pads[0].held = {"X"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    Check(LastLayout(h).layout.bound[MenuConfirmButton] == 2 && LastLayout(h).layout.bound[MenuBackButton] == -1 && LastLayout(h).layout.buttons == DefaultLayout,
        "Menu confirm did not bind Square alone");
    Check(tone == Tone::Success && status.find(loc::T("button_layout.menu_confirm")) != std::string::npos, "Binding did not say so");
    h.Wait(.5f);
    Check(Is<commands::SavePreferences>(h.actions.back(), [](const commands::SavePreferences& s) {
        return s.preferences.buttonLayouts.size() == 1 && s.preferences.buttonLayouts[0].bound[MenuConfirmButton] == 2; }), "Binding did not autosave");
    h.view.preferences = std::get<commands::SavePreferences>(h.actions.back()).preferences;
    // The runtime resolves the binding on its next frame.
    h.view.pads[0].stored = h.view.preferences.buttonLayouts[0]; h.view.pads[0].menuButtons = input::ResolveMenuButtons(input::PadXInput, nullptr, nullptr,
        input::MenuConfirmFunction, input::MenuBackFunction, LayoutButtonMask(2), 0);
    h.view.menuButtons = h.view.pads[0].menuButtons; SetMenuGlyphs(input::PadXInput, h.view.menuButtons, h.view.promptBrand); h.Frame();
    Check(row("menu-confirm").value == "Square", "Menu confirm row does not show its binding");
    h.Choose("menu-back"); h.view.pads[0].held = {"X"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    Check(LastLayout(h).layout.bound[MenuBackButton] == -1 && tone == Tone::Error, "Menu back took the bound Menu confirm button");
    h.Choose("layout"); h.Choose("layout-triggers");
    Check(LastLayout(h).layout.buttons == LayoutPresets[1].buttons && LastLayout(h).layout.bound[MenuConfirmButton] == 2, "A preset dropped the menu binding");
    // A target pad that is not the gameplay controller selects with its bound button.
    h.view.pads[0].gameplay = false; h.Frame(); h.FocusOn("test");
    h.view.pads[0].held = {"down"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    Check(h.shell.Navigation().Focus() == "fn-lp", "Target pad did not move");
    const auto before = h.actions.size();
    h.view.pads[0].held = {"A"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame(); h.Frame(0, 2);
    Check(!row("fn-lp").value.empty() && row("fn-lp").value != loc::T("button_layout.waiting"), "A still selected after Menu confirm moved");
    h.view.pads[0].held = {"X"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    Check(row("fn-lp").value == loc::T("button_layout.waiting") && h.actions.size() >= before, "The bound button did not select");
    h.view.pads[0].held = {"up"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    SetMenuEntriesProbe({}); SetMenuStatusProbe({});
    SetMenuGlyphs(input::PadXInput, input::xinput::A, input::xinput::B);
}
// Extra buttons: only the ones the pad reports get a row, a choice makes one
// copy a layout button, and presets and menu bindings keep the copies.
void ExtraButtonRows() {
    Harness h; std::vector<MenuEntry> rows; std::string status; Tone tone = Tone::Neutral;
    SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r) { rows = r; });
    SetMenuStatusProbe([&](const char* text, Tone t) { status = text; tone = t; });
    const auto has = [&](const std::string& id) { return std::any_of(rows.begin(), rows.end(), [&](const MenuEntry& e) { return e.id == id; }); };
    const auto row = [&](const char* id) {
        const auto at = std::find_if(rows.begin(), rows.end(), [&](const MenuEntry& e) { return e.id == id; });
        Check(at != rows.end(), "Extra button row missing"); return *at;
    };
    Prepare(h);
    Check(!has("extra-touchpad") && !has("extra-home"), "A pad without extra buttons showed their rows");
    h.view.pads[0].hasExtras[static_cast<unsigned>(Extra::Touchpad)] = true; h.view.pads[0].hasExtras[static_cast<unsigned>(Extra::Home)] = true; h.Frame();
    Check(row("extra-touchpad").label == loc::T("button_layout.extra.touchpad") && row("extra-touchpad").value == loc::T("common.off") &&
        row("extra-home").label == "PS" && !has("extra-share"), "Touchpad and PS rows do not show as Off");
    Check(row("extra-touchpad").choices.size() == 13 && row("extra-touchpad").choices[3].label == loc::Tf("button_layout.extra_copy", "Square") &&
        row("extra-touchpad").choices[11].id == "View" && row("extra-touchpad").choices[12].id == "Start",
        "Touchpad choices are not Off, the ten buttons by name, View and Start");
    h.Choose("extra-touchpad"); for (int i = 0; i < 3; ++i) h.Press(MenuInput::Right); h.Press(MenuInput::Select);
    Check(LastLayout(h).layout.extras[static_cast<unsigned>(Extra::Touchpad)] == 2 && LastLayout(h).layout.buttons == DefaultLayout,
        "Touchpad did not copy Square on the game's buttons");
    Check(LastLayout(h).log.find("touchpad copies X") != std::string::npos, "Copy log missing");
    Check(tone == Tone::Success && row("extra-touchpad").value == loc::Tf("button_layout.extra_copy", "Square"), "Touchpad row does not show its copy");
    h.Wait(.5f);
    Check(Is<commands::SavePreferences>(h.actions.back(), [](const commands::SavePreferences& s) {
        return s.preferences.buttonLayouts.size() == 1 && s.preferences.buttonLayouts[0].extras[0] == 2; }), "Copy did not autosave");
    h.view.preferences = std::get<commands::SavePreferences>(h.actions.back()).preferences;
    h.view.pads[0].held = {"touchpad"}; h.Frame();
    Check(row("extra-touchpad").valueHighlighted, "Holding the touchpad did not light its row");
    h.view.pads[0].held.clear(); h.Frame();
    h.Choose("layout"); h.Choose("layout-triggers");
    Check(LastLayout(h).layout.buttons == LayoutPresets[1].buttons && LastLayout(h).layout.extras[0] == 2, "A preset dropped the touchpad copy");
    h.Choose("extra-touchpad"); for (int i = 0; i < 3; ++i) h.Press(MenuInput::Left); h.Press(MenuInput::Select);
    Check(LastLayout(h).layout.extras == NoExtraCopies && row("extra-touchpad").value == loc::T("common.off"), "Off did not clear the touchpad copy");
    // View is a copy too: the touchpad can be the pad's Back.
    h.Choose("extra-touchpad"); for (int i = 0; i < 11; ++i) h.Press(MenuInput::Right); h.Press(MenuInput::Select);
    Check(LastLayout(h).layout.extras[static_cast<unsigned>(Extra::Touchpad)] == CopiesView && LastLayout(h).log.find("touchpad copies View") != std::string::npos,
        "Touchpad did not copy View");
    h.Choose("extra-touchpad"); for (int i = 0; i < 11; ++i) h.Press(MenuInput::Left); h.Press(MenuInput::Select);
    Check(LastLayout(h).layout.extras == NoExtraCopies, "Off did not clear the View copy");
    // A capture told the touchpad while it copies nothing says how to give it a press, and takes nothing.
    const auto before = h.actions.size();
    h.Choose("fn-lp"); h.view.pads[0].held = {"touchpad"}; h.Frame(); h.Frame();
    Check(tone == Tone::Error && status.find(loc::Tf("button_layout.extra_uncopied", loc::T("button_layout.extra.touchpad"))) != std::string::npos &&
        row("fn-lp").value == loc::T("button_layout.waiting"), "An uncopied touchpad press did not explain itself while the capture waited");
    h.view.pads[0].held = {"up"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    Check(std::none_of(h.actions.begin() + static_cast<std::ptrdiff_t>(before), h.actions.end(), [](const ShellAction& a) { return PadIs(a, ControllerRequest::Kind::Layout); }),
        "An uncopied touchpad press changed the layout");
    SetMenuEntriesProbe({}); SetMenuStatusProbe({});
}

// Training record and play: a press binds any layout button for this
// controller, even one that attacks, the other row's button is refused,
// presets keep the binding, and Clear turns both off. The Training controls
// button starts automatic (R3 while it attacks nothing), shares no button with them, and can be rebound, turned off, or set back to automatic.
void TrainingButtonRows() {
    Harness h; std::vector<MenuEntry> rows; std::string status; Tone tone = Tone::Neutral;
    SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r) { rows = r; });
    SetMenuStatusProbe([&](const char* text, Tone t) { status = text; tone = t; });
    const auto has = [&](const char* id) { return std::any_of(rows.begin(), rows.end(), [&](const MenuEntry& e) { return e.id == id; }); };
    const auto row = [&](const char* id) {
        const auto at = std::find_if(rows.begin(), rows.end(), [&](const MenuEntry& e) { return e.id == id; });
        Check(at != rows.end(), "Training button row missing"); return *at;
    };
    const auto press = [&](const char* id, const char* glyph) { h.Choose(id); h.view.pads[0].held = {glyph}; h.Frame(); h.view.pads[0].held.clear(); h.Frame(); };
    const auto training = [](const BoundButtons& bound) { return std::make_pair(bound[TrainingRecordButton], bound[TrainingPlayButton]); };
    Prepare(h);
    Check(row("training-record").value == loc::T("common.off") && row("training-play").value == loc::T("common.off") && !has("training-clear"),
        "Training rows do not start Off");
    Check(row("training-controls").value != loc::T("common.off") && has("training-controls-off") && !has("training-controls-auto"), "The Training controls button does not start automatic on R3");
    press("training-record", "X");
    // A button the layout gives an attack binds too: in Training it records instead (TrainingTable).
    Check(LastLayout(h).layout.bound[TrainingRecordButton] == 2 && tone == Tone::Success && row("training-record").value == "Square", "Record did not take a button that attacks");
    // Automatic gives way to a chosen button: Record takes R3 and the controls button reads Off, still automatic.
    press("training-record", "RS");
    Check(LastLayout(h).layout.bound[TrainingRecordButton] == 9 && LastLayout(h).layout.bound[TrainingPlayButton] == -1 && LastLayout(h).layout.buttons == DefaultLayout,
        "Record did not bind the right stick click alone");
    Check(LastLayout(h).layout.bound[TrainingControlsButton] == BoundAuto && row("training-controls").value.rfind("Off", 0) == 0, "Automatic did not give way to Record");
    Check(tone == Tone::Success && status.find(loc::T("button_layout.training_record")) != std::string::npos, "Binding did not say so");
    Check(row("training-record").value != loc::T("common.off") && has("training-clear"), "Record row does not show its button");
    h.Wait(.5f);
    Check(Is<commands::SavePreferences>(h.actions.back(), [](const commands::SavePreferences& s) {
        return s.preferences.buttonLayouts.size() == 1 && s.preferences.buttonLayouts[0].bound[TrainingRecordButton] == 9; }), "Binding did not autosave");
    h.view.preferences = std::get<commands::SavePreferences>(h.actions.back()).preferences;
    press("training-play", "RS");
    Check(LastLayout(h).layout.bound[TrainingPlayButton] == -1 && tone == Tone::Error, "Play took the Record button");
    press("training-play", "LS");
    Check(training(LastLayout(h).layout.bound) == std::make_pair(9, 8), "Play did not bind the left stick click");
    h.Choose("layout"); h.Choose("layout-triggers");
    Check(LastLayout(h).layout.buttons == LayoutPresets[1].buttons && training(LastLayout(h).layout.bound) == std::make_pair(9, 8), "A preset dropped the Training buttons");
    // With Record on R3 and Play on LS the controls button takes any other button, never theirs.
    press("training-controls", "RS");
    Check(LastLayout(h).layout.bound[TrainingControlsButton] == BoundAuto && tone == Tone::Error, "The Training controls button took the Record button");
    press("training-controls", "RB");
    Check(LastLayout(h).layout.bound[TrainingControlsButton] == 5 && tone == Tone::Success && has("training-controls-off"), "The Training controls button did not bind another button");
    h.Choose("training-controls-off"); h.Press(MenuInput::Right); h.Press(MenuInput::Select);
    Check(LastLayout(h).layout.bound[TrainingControlsButton] == -1 && row("training-controls").value == loc::T("common.off") && !has("training-controls-off") && has("training-controls-auto"),
        "The Training controls button did not turn Off");
    h.Choose("training-controls-auto"); h.Press(MenuInput::Right); h.Press(MenuInput::Select);
    Check(LastLayout(h).layout.bound[TrainingControlsButton] == BoundAuto && has("training-controls-off") && !has("training-controls-auto"), "The Training controls button did not return to automatic");
    // Reset and Save join the Training group: Play's LS is refused, free buttons bind.
    press("training-reset", "LS");
    Check(LastLayout(h).layout.bound[TrainingResetButton] == -1 && tone == Tone::Error, "Reset took the Play button");
    press("training-reset", "LB"); press("training-save", "Y");
    Check(LastLayout(h).layout.bound[TrainingResetButton] == 4 && LastLayout(h).layout.bound[TrainingSaveButton] == 3 && row("training-reset").value != loc::T("common.off"),
        "Reset and Save did not bind their buttons");
    h.Choose("training-clear"); h.Press(MenuInput::Right); h.Press(MenuInput::Select);
    Check(training(LastLayout(h).layout.bound) == std::make_pair(-1, -1) && row("training-record").value == loc::T("common.off") && !has("training-clear"), "Clear did not turn both Off");
    Check(LastLayout(h).layout.bound[TrainingResetButton] == -1 && LastLayout(h).layout.bound[TrainingSaveButton] == -1, "Clear left Reset or Save on");
    Check(LastLayout(h).layout.bound[TrainingControlsButton] == BoundAuto, "Clear changed the Training controls button");
    SetMenuEntriesProbe({}); SetMenuStatusProbe({});
}
// A function of the game's own on R3, set on its button screen: the automatic Training controls button reads Off, R3 in
// use, and is R3 again once the game gives R3 nothing.
void AutomaticControlsAndGameFunction() {
    Harness h; std::vector<MenuEntry> rows;
    SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r) { rows = r; });
    const auto controls = [&] {
        const auto at = std::find_if(rows.begin(), rows.end(), [](const MenuEntry& e) { return e.id == "training-controls"; });
        Check(at != rows.end(), "Training controls row missing"); return at->value;
    };
    Prepare(h);
    const auto r3 = LayoutButtonNames(h.view.pads[0], h.view.preferences.buttonPrompts)[AutoControlsButton];
    h.view.pads[0].game[AutoControlsButton] = 0x2000; h.Frame();
    Check(controls() == loc::Tf("button_layout.auto_off", r3), "Automatic took R3 from the game's own function");
    h.view.pads[0].game = {}; h.Frame();
    Check(controls() == loc::Tf("button_layout.auto_on", r3), "Automatic did not take a free R3");
    SetMenuEntriesProbe({});
}
// Layout profiles: Save as profile fills the first free slot, the Layout list
// uses a preset or a profile and saves into an empty slot, one row at most is
// in use and a layout is in one slot at most, X overwrites and Y deletes after
// a question that starts on Keep it and is void once editing stops, a layout
// the pad lacks buttons for applies and says which, and the list closes when
// editing does.
void LayoutProfileJourney() {
    Harness h; Prepare(h); std::vector<MenuEntry> rows;
    SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r) { rows = r; });
    const auto row = [&](const std::string& id) {
        const auto at = std::find_if(rows.begin(), rows.end(), [&](const MenuEntry& e) { return e.id == id; });
        Check(at != rows.end(), "Layout profile row missing"); return *at;
    };
    // The autosave the shell sends, taken back as the runtime would.
    const auto saved = [&] {
        h.Wait(.5f);
        Check(Is<commands::SavePreferences>(h.actions.back()), "Profile change did not autosave");
        h.view.preferences = std::get<commands::SavePreferences>(h.actions.back()).preferences; h.Frame();
        return h.view.preferences.layoutProfiles;
    };
    const LayoutProfile game{DefaultLayout, DefaultBoundButtons, NoExtraCopies};
    h.Choose("save-profile");
    Check(saved()[0] == game, "Save as profile did not fill Profile 1 with the layout in use");
    Check(!row("save-profile").enabled && row("save-profile").detail.find(loc::Tf("button_layout.profile", "1")) != std::string::npos,
        "Save as profile did not say the layout is saved already");
    h.Choose("layout"); h.Choose("layout-triggers");
    Check(LastLayout(h).layout.buttons == LayoutPresets[1].buttons && h.shell.Navigation().Screen() == "button-layout" && h.shell.Navigation().Focus() == "layout",
        "A ready-made layout from the list did not apply and return to Layout");
    saved(); h.Choose("layout"); h.Choose("profile-3");
    Check(saved()[2] == LayoutProfile{LayoutPresets[1].buttons}, "Save here did not store the layout in use in Profile 3");
    Check(row("layout").value == loc::Tf("button_layout.profile", "3"), "The Layout row does not name the profile in use");
    h.Choose("layout"); Check(h.shell.Navigation().Focus() == "profile-3", "The list did not open on the profile in use");
    Check(row("profile-3").value.find(loc::T("button_layout.in_use")) == 0 && row("profile-2").value == loc::T("button_layout.empty"), "List rows do not say In use and Empty");
    h.Choose("profile-1");
    Check(LastLayout(h).layout.buttons == DefaultLayout && LastLayout(h).layout.bound == DefaultBoundButtons, "Profile 1 did not apply");
    // Default and Profile 1 hold this layout: only the profile is in use.
    const auto inUse = [&](const std::string& id) { return row(id).value.find(loc::T("button_layout.in_use")) == 0; };
    saved(); h.Choose("layout");
    Check(h.shell.Navigation().Focus() == "profile-1" && inUse("profile-1") && !inUse("layout-default"), "Two rows say In use");
    // While a slot holds the layout in use no other slot takes it: X is off and Save here refuses.
    h.FocusOn("profile-3"); h.Press(MenuInput::Fighter); Check(!ImGui::GetTopMostPopupModal(), "X saved the layout in use in a second slot");
    h.Choose("profile-2");
    Check(h.shell.Navigation().Screen() == "button-layout-list" && row("profile-2").value == loc::T("button_layout.empty"), "Save here saved the layout in use in a second slot");
    // Y asks first, then empties the slot; Default is then the layout in use.
    h.FocusOn("profile-1"); h.Press(MenuInput::Options); Check(ImGui::GetTopMostPopupModal(), "Y did not ask before deleting");
    h.Press(MenuInput::Right); h.Press(MenuInput::Select);
    Check(!saved()[0] && h.shell.Navigation().Focus() == "profile-1" && row("profile-1").value == loc::T("button_layout.empty") && inUse("layout-default"),
        "Delete did not empty Profile 1");
    // X: the question starts on Keep it, which writes nothing; Right then Select overwrites.
    h.FocusOn("profile-3");
    h.Press(MenuInput::Fighter); Check(ImGui::GetTopMostPopupModal(), "X did not ask before overwriting");
    const auto before = h.actions.size(); h.Press(MenuInput::Select); h.Wait(.5f);
    Check(h.actions.size() == before && !ImGui::GetTopMostPopupModal(), "Keep it changed the profile");
    h.Press(MenuInput::Fighter); h.Press(MenuInput::Right); h.Press(MenuInput::Select);
    Check(saved()[2] == game && inUse("profile-3"), "Overwrite did not store the layout in use");
    // A Delete answered once the main menu is left writes nothing: the question closes with the list.
    h.Press(MenuInput::Options); Check(ImGui::GetTopMostPopupModal(), "Y did not ask before deleting");
    const auto asked = h.actions.size();
    h.view.atMainMenu = false; h.Press(MenuInput::Right); h.Press(MenuInput::Select); h.Wait(.5f);
    Check(std::none_of(h.actions.begin() + asked, h.actions.end(), [](const auto& a) { return Is<commands::SavePreferences>(a) || Is<commands::RoomSettings>(a); }),
        "A Delete answered outside the main menu saved");
    h.view.atMainMenu = true; h.Frame(); h.Choose("layout");
    Check(inUse("profile-3"), "A Delete answered outside the main menu emptied the slot");
    // A layout needing buttons the pad lacks applies anyway and names them.
    h.view.pads[0].has[8] = h.view.pads[0].has[9] = false; h.Frame();
    Check(row("layout-focus-throw").value.find(loc::Tf("button_layout.missing_count", "2")) == 0, "The list does not count the missing buttons");
    h.Choose("layout-focus-throw");
    Check(LastLayout(h).layout.buttons == LayoutPresets[2].buttons, "A layout needing missing buttons was refused");
    Check(row("layout").detail.find(loc::Tf("button_layout.not_on_pad", "L3 (" + std::string(loc::T("pad_setup.step.3p")) + "), R3 (" + loc::T("pad_setup.step.3k") + ")")) == 0,
        "The Layout row does not name the buttons the pad lacks");
    // With every slot used, Save as profile opens the list on Profile 1.
    saved(); h.view.preferences.layoutProfiles.fill(game); h.Frame();
    h.Choose("save-profile");
    Check(h.shell.Navigation().Screen() == "button-layout-list" && h.shell.Navigation().Focus() == "profile-1", "A full Save as profile did not open the list to overwrite");
    // The edit gate closes the list and every profile row says why.
    h.view.atMainMenu = false; h.Frame(); h.Frame();
    Check(h.shell.Navigation().Screen() == "button-layout" && !row("layout").enabled && !row("save-profile").enabled &&
        row("layout").detail == loc::T("button_layout.refused_menu"), "The list stayed open or the profile rows stayed editable outside the main menu");
    // A running game locks the rows with its own reason; a room that keeps the settings, with the room's.
    h.view.atMainMenu = true; h.view.session.match = netplay::MatchState::Playing; h.Frame();
    Check(row("layout").detail == loc::T("button_layout.refused_game") && row("fn-lp").detail == loc::T("button_layout.refused_game"), "A running game did not say why the layout is locked");
    h.view.session.match = netplay::MatchState::None; h.view.padLayer = Layer::GameReads; h.Frame();
    Check(row("layout").detail == loc::T("player.button_layout_game_reads"), "With the game reading controllers the rows did not say so");
    h.view.padLayer = Layer::Active; h.Frame();
    SetMenuEntriesProbe({});
    // The pane names the layout's menu buttons: its choice, else the bottom and right face buttons.
    auto pad = h.view.pads[0]; pad.buttonNames = LayoutButtonNames(pad, ButtonPrompts::Automatic);
    pad.stored = LayoutProfile{}; pad.stored->bound[MenuConfirmButton] = 4;
    const auto line = [&](const LayoutProfile& layout, const char* key) {
        const auto lines = LayoutActionLines(pad, layout);
        const auto at = std::find_if(lines.begin(), lines.end(), [&](const auto& l) { return l.first == loc::T(key); });
        return at == lines.end() ? std::string("none") : at->second;
    };
    Check(line({DefaultLayout, {3, -1, -1, -1, -1, -1, BoundAuto}}, "button_layout.menu_confirm") == pad.buttonNames[3], "The pane does not name the layout's Menu confirm");
    Check(line({}, "button_layout.menu_confirm") == pad.buttonNames[0] && line({}, "button_layout.menu_back") != "none",
        "An unset Menu confirm is not the bottom face button, or Menu back is missing");
    // Back bound to the bottom button moves confirm to the right one, as the runtime resolves them.
    Check(line({DefaultLayout, {-1, 0, -1, -1, -1, -1, BoundAuto}}, "button_layout.menu_confirm") == pad.buttonNames[1], "The pane resolves the menu buttons its own way");
}
}
// Preferences that cannot be sent end in Save failed, never in Saving... for good.
void InvalidPreferencesSaveFailed() {
    Harness h; h.view.preferences.displayName.clear(); Prepare(h);
    std::string status; Tone tone = Tone::Neutral; SetMenuStatusProbe([&](const char* text, Tone t) { status = text; tone = t; });
    h.Choose("training-record"); h.view.pads[0].held = {"RS"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    h.Wait(.5f); h.Frame(0, 1, 3.f);
    Check(std::none_of(h.actions.begin(), h.actions.end(), [](const ShellAction& a) { return Is<commands::SavePreferences>(a); }), "Invalid preferences were sent");
    // As a save the runtime never confirms ends: the failure text replaces the status line, in the error tone.
    Check(status == loc::T("error.settings_not_saved") && tone == Tone::Error, "Invalid preferences did not end in Save failed");
    Check(PadLogHas(h.actions.back(), "settings not saved: invalid display name length"), "The invalid check was not logged");
    SetMenuStatusProbe({});
}
// Select (View) takes an attack from an attack row's capture, shows it on its
// row and the attack's, gives it back to the game, and no other capture takes it.
void SelectRows() {
    Harness h; std::vector<MenuEntry> rows;
    SetMenuEntriesProbe([&](const std::vector<MenuEntry>& r) { rows = r; });
    const auto has = [&](const char* id) { return std::any_of(rows.begin(), rows.end(), [&](const MenuEntry& e) { return e.id == id; }); };
    const auto row = [&](const char* id) {
        const auto at = std::find_if(rows.begin(), rows.end(), [&](const MenuEntry& e) { return e.id == id; });
        Check(at != rows.end(), "Select row missing"); return *at;
    };
    const auto press = [&](const char* id, const char* glyph) { h.Choose(id); h.view.pads[0].held = {glyph}; h.Frame(); h.view.pads[0].held.clear(); h.Frame(); };
    Prepare(h);
    // A DualSense names View Create.
    Check(row("view-fight").value == loc::T("button_layout.view_game") && !has("view-game"), "Select does not start as the game's");
    press("fn-3p", "View");
    Check(LastLayout(h).layout.system[ViewButton] == 0x430u && LastLayout(h).layout.buttons == DefaultLayout, "3P did not go on Select alone");
    Check(row("view-fight").value == loc::T("pad_setup.step.3p") && row("fn-3p").value.find("Create") != std::string::npos && has("view-game"),
        "Select's attack is not shown on its row and the 3P row");
    // Change one button and the Training captures do not take Select.
    const auto before = h.actions.size();
    for (const auto* id : {"edit-button", "training-record"}) {
        press(id, "View");
        Check(row(id).value == loc::T("button_layout.waiting"), "A capture other than an attack's did not keep waiting past Select");
        h.view.pads[0].held = {"up"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    }
    Check(h.shell.Navigation().Screen() == "button-layout" && std::none_of(h.actions.begin() + static_cast<std::ptrdiff_t>(before), h.actions.end(),
        [](const ShellAction& a) { return PadIs(a, ControllerRequest::Kind::Layout); }), "A capture other than an attack's took Select");
    h.Choose("view-game"); h.Press(MenuInput::Right); h.Press(MenuInput::Select);
    Check(!LastLayout(h).layout.system[ViewButton] && row("view-fight").value == loc::T("button_layout.view_game") && !has("view-game"), "Select was not given back");
    // Start the same way, on its own row, beside Select and apart from it.
    Check(row("start-fight").value == loc::T("button_layout.view_game") && !has("start-game"), "Start does not start as the game's");
    press("fn-hk", "Start");
    Check(LastLayout(h).layout.system[StartButton] == 0x800u && !LastLayout(h).layout.system[ViewButton] && LastLayout(h).layout.buttons == DefaultLayout,
        "HK did not go on Start alone");
    Check(row("start-fight").value == loc::T("pad_setup.step.hk") && has("start-game") && !has("view-game"), "Start's attack is not shown on its row");
    press("training-record", "Start");
    Check(row("training-record").value == loc::T("button_layout.waiting"), "A Training capture took Start");
    h.view.pads[0].held = {"up"}; h.Frame(); h.view.pads[0].held.clear(); h.Frame();
    h.Choose("start-game"); h.Press(MenuInput::Right); h.Press(MenuInput::Select);
    Check(!LastLayout(h).layout.system[StartButton] && !has("start-game"), "Start was not given back");
    // Each system button's give-back row finds that button, and no other row does.
    for (unsigned button = 0; button < SystemButtonCount; ++button)
        Check(SystemButtonOfGameRow(SystemButtonRows[button].gameRow) == static_cast<SystemButton>(button), "A give-back row finds another button");
    Check(!SystemButtonOfGameRow("view-fight") && !SystemButtonOfGameRow("remove"), "A row that gives nothing back finds a button");
    SetMenuEntriesProbe({});
}
void ButtonLayoutJourneys() { RedFocusAndCaptureRows(); LayoutAssignPresetReset(); LayoutEditorWarningRoom(); LayoutRoom(); LayoutCancelsAndEdges(); WizardLayoutEntry(); TargetNavigation(); GuidFallbackEdit(); MenuButtonRows(); ExtraButtonRows(); TrainingButtonRows(); AutomaticControlsAndGameFunction(); SelectRows(); LayoutProfileJourney(); InvalidPreferencesSaveFailed(); }
