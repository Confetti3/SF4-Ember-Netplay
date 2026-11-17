#pragma once
#include "../ui/ButtonLayoutProfiles.hxx"
#include "../ui/ControllersScreen.hxx"
namespace {
template<class Draw, class Page>
void ShootButtonLayout(sf4e::ui::ApplicationShell& shell, sf4e::ui::ShellView& view, const Draw& draw, const Page& page) {
    using namespace sf4e; using namespace ui; using namespace gamepads;
    const auto saved = view;
    PadView pad; pad.id = 81; pad.identity = {"render-layout", "render-layout", "render-layout", "DualSense Wireless Controller"};
    pad.name = pad.identity.name; pad.picture = "controller_playstation5"; pad.slot = 0; pad.gameplay = true;
    pad.brand = {Brand::PlayStation, PlayStationArt::PS5}; pad.held = {"LB", "A"};
    view.session = {}; view.room = {}; draw();
    view.pads = {pad}; view.padLayer = Layer::Active; view.atMainMenu = view.canEditPreferences = true;
    view.inputDevice.type = input::PadXInput; view.gameplayBrand = view.promptBrand = pad.brand;
    view.preferences.buttonLayouts.clear();
    const auto open = [&] { page("player"); draw(); shell.Navigation().Focus("controls", PlayerControllerRows(view.preferences, pad.name, input::PadXInput, pad.brand, view.pads, false, true, true, true)); draw(nullptr, MenuInput::Select, 1); draw(); };
    const auto focus = [&](const char* id) { draw(); const auto& target = view.pads[0]; shell.Navigation().Focus(id, ButtonLayoutRows(target, view.preferences.layoutProfiles, true, {})); draw(); };
    open();
    view.pads[0].brand = view.gameplayBrand = {Brand::Xbox}; view.pads[0].picture = "controller_xboxseries"; view.pads[0].name = "Xbox Series controller";
    draw("button-layout-xbox"); view.pads[0] = pad; view.gameplayBrand = pad.brand; draw("button-layout-ps5");
    view.preferences.buttonLayouts = {{{LayoutPresets[2].buttons}, pad.identity, 1}};
    draw("button-layout-ps5-stick-clicks"); view.preferences.buttonLayouts.clear(); draw();
    view.pads[0].brand = view.gameplayBrand = {Brand::Nintendo}; view.pads[0].name = "Nintendo Switch Pro Controller"; view.pads[0].picture = "controller_switch_pro";
    draw("button-layout-switch");
    view.pads[0].brand = view.gameplayBrand = pad.brand; view.pads[0].name = pad.name; view.pads[0].picture = pad.picture;
    // The Layout list with Profiles 1, 2 and 4 saved: on the profile in use, an empty slot, a delete question,
    // and on a pad without stick clicks, Focus and throw's missing buttons.
    auto mixed = LayoutPresets[1].buttons; mixed[8] = 0x50;
    view.preferences.layoutProfiles = {};
    view.preferences.layoutProfiles[0] = LayoutProfile{}; view.preferences.layoutProfiles[1] = LayoutProfile{mixed, {-1, -1, 8, -1, -1, -1, -1}};
    view.preferences.layoutProfiles[3] = LayoutProfile{LayoutPresets[2].buttons};
    view.preferences.buttonLayouts = {{{DefaultLayout}, pad.identity, 1}};
    const auto list = [&](const char* id) { draw(); shell.Navigation().Focus(id, LayoutListRows(view.pads[0], view.preferences.layoutProfiles)); draw(); };
    focus("layout"); draw("button-layout-profiles-rows"); draw(nullptr, MenuInput::Select, 1); draw("button-layout-profiles-list");
    list("profile-3"); draw("button-layout-profiles-empty-slot");
    list("profile-2"); draw(nullptr, MenuInput::Options, 1); draw(); draw("button-layout-profiles-delete"); draw(nullptr, MenuInput::Back, 1); draw();
    view.pads[0].has[8] = view.pads[0].has[9] = false; list("layout-focus-throw"); draw("button-layout-profiles-missing");
    view.pads[0].has = AllLayoutButtons; draw(nullptr, MenuInput::Back, 1); draw();
    view.preferences.layoutProfiles = {}; view.preferences.buttonLayouts.clear(); draw();
    view.pads[0].brand = view.gameplayBrand = {Brand::Stick}; view.pads[0].name = "Eight button arcade stick"; view.pads[0].picture = "generic_joystick_red";
    view.pads[0].has[8] = view.pads[0].has[9] = false;
    // What SDL binds for the stick's Ember setup: faces and shoulders on buttons, LT on a whole axis.
    const auto button = [](int index, const char* target) { return SdlBinding{{SdlBindType::Button, index}, SdlTarget(target)}; };
    view.pads[0].bindings = {button(7, "a"), button(8, "b"), button(4, "x"), button(5, "y"), button(10, "leftshoulder"), button(6, "rightshoulder"),
        {{SdlBindType::Axis, 0, SdlAxisMin, SdlAxisMax}, SdlTarget("lefttrigger")}, button(9, "righttrigger")};
    const auto names = LayoutButtonNames(view.pads[0], view.preferences.buttonPrompts);
    // Button 8, Button 11 and Trigger axis 1 in English, in the active locale's words.
    Require(names[0] == RawInputName({RawKind::Button, 7}) && names[4] == RawInputName({RawKind::Button, 10}) && names[6] == RawInputName({RawKind::Trigger, 0}),
        "The Stick render does not name its bound inputs");
    draw("button-layout-stick");
    view.pads[0].brand = view.gameplayBrand = pad.brand; view.pads[0].picture = pad.picture; view.pads[0].name = pad.name; view.pads[0].has = AllLayoutButtons;
    view.pads[0].bindings.clear();
    view.pads[0].held.clear(); focus("fn-red-focus"); draw(nullptr, MenuInput::Select, 1); draw("button-layout-capture");
    view.pads[0].held = {"Start"}; draw(); view.pads[0].held.clear(); draw();
    focus("edit-button"); draw(nullptr, MenuInput::Select, 1); draw("button-layout-capture-pick"); view.pads[0].held = {"LB"}; draw(); view.pads[0].held.clear(); draw();
    for (const auto* bit : {"bit-mp", "bit-hp", "bit-lk"}) {
        shell.Navigation().Focus(bit, ButtonEditorRows(view.pads[0], 4, true));
        draw(nullptr, MenuInput::Right, 1); draw();
    }
    draw("button-layout-button"); draw(nullptr, MenuInput::Back, 1); draw();
    focus("edit-button"); draw(nullptr, MenuInput::Select, 1); draw(); view.pads[0].held = {"X"}; draw(); view.pads[0].held.clear(); draw();
    draw(nullptr, MenuInput::Right, 1); draw(); draw(nullptr, MenuInput::Back, 1); draw(); draw(nullptr, MenuInput::Back, 1); draw("button-layout-warning");
    draw(nullptr, MenuInput::Back, 1); draw();
    LayoutProfile custom; custom.buttons[4] = 0x50; view.pads[0].stored = custom;
    page("controllers"); shell.Navigation().Focus("pad-81", ControllerRows(view.padLayer, view.pads, view.preferences.layoutProfiles, true, true));
    draw("button-layout-controllers-custom"); view.pads[0].stored.reset(); page("button-layout"); draw();
    view.canEditPreferences = false; view.atMainMenu = false; draw("button-layout-read-only");
    view.atMainMenu = true; view.session.room = netplay::RoomState::Joined; draw(); open();
    Require(shell.Navigation().Screen() == "button-layout", "Room render did not open Button layout"); draw("button-layout-room");
    view.pads.clear(); draw("button-layout-absent");
    view.pads = {pad}; view.pads[0].state = RowState::GameRead; view.canEditPreferences = true; view.session.room = netplay::RoomState::Idle; draw(); open();
    Require(shell.Navigation().Screen() == "button-layout", "Setup-first render did not open Button layout"); draw("button-layout-setup-first");
    view = saved; page("home");
}
}
