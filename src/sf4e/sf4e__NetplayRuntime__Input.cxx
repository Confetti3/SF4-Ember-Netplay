#include "sf4e__NetplayRuntime.hxx"
#include "../netplay/ControllerRestore.hxx"
#include "../common/RematchInput.hxx"
#include <ctime>
#include "../ui/ButtonLayoutScreen.hxx"

namespace sf4e { namespace NetplayFacade {
namespace internal {
// A device as the player reads it. Ember's own names for the keyboard and for a
// pad the driver did not name are localized; a name the driver reported is not
// ours to translate. Device::name itself stays as it is: connection checks
// compare it.
std::string DeviceName(const input::Device& device) {
    if (device.type == input::PadKeyboard) return loc::T("controller.keyboard");
    if (device.type == input::PadXInput && device.index >= 0 && device.index < 4) {
        const auto identity = Game().input.PadInSlot(device.index);
        if (identity && (device.identity.guid.empty() || gamepads::Same(*identity, device.identity))) return identity->name;
    }
    if (!device.identity.guid.empty()) return device.identity.name;
    if (device.name == "Controller " + std::to_string(device.index + 1)) return loc::Tf("controller.numbered", device.index + 1);
    return device.name;
}
std::string ControllerLabel(const input::Device& device) {
    if (device.name.empty()) return loc::T("controller.none");
    return device.connected ? DeviceName(device) : loc::Tf("controller.disconnected_name", DeviceName(device));
}

void LogGameplayController(const input::Device& device, const char* reason) {
    spdlog::info("Input: gameplay controller '{}' id {:08x} slot {} by {}", DeviceName(device),
        gamepads::IdentityHash(device.identity), device.index, reason);
}

namespace {
// Runs every tick while the saved controller is missing or only stood in for.
void RestoreMenuController() {
    const auto prefs = Game().preferences.SavedGameplayDevice();
    input::Device saved;
    saved.type = prefs.type; saved.index = prefs.index;
    if (prefs.identity) saved.identity = *prefs.identity;
    const auto restored = input::RestoreController(runtime->inputDevices, Game().input.MenuDevice(runtime->inputDevices), saved,
        runtime->input.Selected());
    const auto& device = restored.device;
    runtime->inputInitialized = !restored.provisional && device.connected;
    if (!device.connected) {
        if (!runtime->inputDevices.empty()) runtime->input.Begin();
        return;
    }
    const bool migration = !prefs.identity && prefs.type == input::PadXInput &&
        !device.identity.guid.empty() && !restored.provisional;
    if (!restored.provisional && !device.identity.guid.empty())
        Game().preferences.SaveGameplayDevice(device.type, device.index, device.identity);
    const auto& previous = runtime->input.Selected();
    if (previous.connected && previous.Same(device)) return;
    if (prefs.identity) {
        if (restored.provisional) {
            runtime->padHint = device.type == input::PadKeyboard ? std::string{} :
                loc::Tf("controller.using_for_now", prefs.identity->name, DeviceName(device));
            spdlog::info("Input: saved controller id {:08x} not connected; using '{}' for now",
                gamepads::IdentityHash(*prefs.identity), DeviceName(device));
        } else {
            if (previous.type >= 0) runtime->padHints.Adopted(device.identity,
                Game().input.MenuTakesPads() ? gamepads::HintContext::OpenMainMenu : gamepads::HintContext::HiddenMainMenu, GetTickCount64());
            spdlog::info("Input: saved controller '{}' id {:08x} restored to slot {}",
                DeviceName(device), gamepads::IdentityHash(device.identity), device.index);
        }
        runtime->padHintUntil = GetTickCount64() + 4000;
    }
    runtime->input.Adopt(device);
    LogGameplayController(device, migration ? "migration" : restored.provisional && device.type != input::PadKeyboard ? "only pad" : "restore");
    if (device.type != input::PadKeyboard && !Game().input.AssignToSide(device, 0, false)) runtime->input.Begin();
}
// A game without a gameplay-device choice (Capabilities::gameplayDeviceChoice)
// plays the device it names: that one is taken whenever it changes, with no
// capture and nothing saved. Until the game names a connected one, Ready waits.
void AdoptGameDevice() {
    const auto device = Game().input.MenuDevice(runtime->inputDevices);
    if (!device.connected) { runtime->inputInitialized = false; return; }
    const auto& previous = runtime->input.Selected();
    if (runtime->inputInitialized && previous.connected && previous.Same(device)) return;
    runtime->input.Cancel();
    runtime->input.Adopt(device);
    runtime->inputInitialized = true;
    LogGameplayController(device, "the game's");
    if (!Game().input.AssignToSide(device, 0, false)) spdlog::warn("Input: the game refused its own device '{}' for P1", DeviceName(device));
}
}

void CaptureMenuInput() {
    if (GetTickCount64() >= runtime->padHintUntil) runtime->padHint.clear();
    const bool devicesRead = AtMainMenu();
    if (devicesRead) {
        // The keyboard's held bit is read only by a capture waiting for every
        // key to be released. Pad rows never show the keyboard, so the
        // Controllers page has no use for it either.
        const bool keyboardScanned = runtime->input.State() != input::Capture::Idle;
        runtime->inputDevices = Game().input.ReadDevices(keyboardScanned);
        Game().input.LogInventory(runtime->inputDevices);
        const auto setup = Game().input.ReadPadLayer().setup;
        if (!setup.state.active && setup.outcome != gamepads::SetupEnd::Saved) runtime->setupAdoption.reset();
        if (runtime->setupAdoption && !setup.state.active && setup.outcome == gamepads::SetupEnd::Saved) {
            const auto device = std::find_if(runtime->inputDevices.begin(), runtime->inputDevices.end(), [&](const input::Device& d) {
                return d.connected && d.type == input::PadXInput && !d.identity.guid.empty() && gamepads::Same(d.identity, *runtime->setupAdoption);
            });
            if (device != runtime->inputDevices.end() && Game().input.AssignToSide(*device, 0, false)) {
                runtime->input.Cancel(); runtime->input.Adopt(*device); runtime->inputInitialized = true;
                Game().preferences.SaveGameplayDevice(device->type, device->index, device->identity);
                LogGameplayController(*device, "restore"); runtime->setupAdoption.reset();
            }
        }
        // A DirectInput pad in setup reads disconnected to the game (LendToSetup);
        // a provisional choice is not replaced or captured over meanwhile.
        if (!Game().caps.gameplayDeviceChoice) AdoptGameDevice();
        else if (!runtime->inputInitialized && !setup.state.active && runtime->input.State()==input::Capture::Idle &&
            runtime->controller.GetSnapshot().room==netplay::RoomState::Idle) RestoreMenuController();
        // RestoreMenuController can begin a capture after the read above.
        if (!keyboardScanned && runtime->input.State() != input::Capture::Idle) Game().input.ScanKeyboard(runtime->inputDevices);
        const int previousIndex = runtime->input.Selected().index;
        const bool captured = runtime->input.Tick(runtime->inputDevices);
        const auto& chosen = runtime->input.Selected();
        const bool moved = runtime->input.Ready() && chosen.index != previousIndex &&
            runtime->controller.GetSnapshot().room == netplay::RoomState::Idle;
        if (captured || moved) {
            if (captured) { runtime->padHint.clear(); runtime->padHints.Selected(chosen.identity); }
            if (captured) runtime->inputInitialized=true;
            if (runtime->inputInitialized) {
                const auto identity = chosen.identity.guid.empty() ? std::nullopt : std::make_optional(chosen.identity);
                Game().preferences.SaveGameplayDevice(chosen.type, chosen.index, identity);
            }
            LogGameplayController(chosen, captured ? "capture" : "restore");
            if(!Game().input.AssignToSide(runtime->input.Selected(),0,false))runtime->input.Begin();
        }
        if (RuntimeSession::netplay && runtime->input.Ready()) {
            RuntimeSession::netplay->deviceIdx = static_cast<uint8_t>(runtime->input.Selected().index);
            RuntimeSession::netplay->deviceType = static_cast<uint8_t>(runtime->input.Selected().type);
        }
    } else runtime->input.Cancel();
    if (!AtMainMenu() || runtime->controller.GetSnapshot().room != netplay::RoomState::Idle) Game().input.ControlSetup(gamepads::SetupCommand::LeftMenu, 0);
    const auto layer = Game().input.ReadPadLayer();
    // Every tick: counted as a change only when the layouts differ.
    if (layer.mode == gamepads::Layer::Active && runtime->preferences.buttonLayouts != layer.layouts) runtime->EditPreferences().buttonLayouts = layer.layouts;
    runtime->padLayer = layer.mode; runtime->runningControllerLayer = layer.requested;
    const auto savedIdentity = Game().preferences.SavedDeviceIdentity();
    const auto native = Game().input.NativeControllers();
    runtime->pads = runtime->padInventory.Build(layer.mode, layer.pads, runtime->inputDevices, native, runtime->input.Selected(), savedIdentity, devicesRead);
    for (auto& pad : runtime->pads) {
        if (pad.state == gamepads::RowState::Absent) {
            const auto match = std::find_if(runtime->preferences.buttonLayouts.begin(), runtime->preferences.buttonLayouts.end(), [&](const gamepads::StoredLayout& layout) { return gamepads::Same(layout.identity, pad.identity); });
            if (match != runtime->preferences.buttonLayouts.end()) { pad.layout = match->buttons; pad.table = match->buttons; pad.bound = match->bound; pad.extras = match->extras; }
        }
        pad.buttonNames = ui::LayoutButtonNames(pad, runtime->preferences.buttonPrompts);
        if (pad.name.empty() && pad.state == gamepads::RowState::Steam) pad.name = loc::T("controllers.steam_name");
        if (pad.state == gamepads::RowState::GameRead && pad.slot >= 0)
            for (const auto& device : runtime->inputDevices) if (device.type == input::PadXInput && device.index == pad.slot) pad.name = DeviceName(device);
    }
    for (auto& pad : runtime->pads) {
        if (pad.state == gamepads::RowState::Absent) continue;
        if (pad.slot >= 0) pad.menuButtons = MenuButtonsFor(input::PadXInput, pad.slot);
        else if (pad.directInputIndex >= 0) pad.menuButtons = MenuButtonsFor(input::PadDirectInput, pad.directInputIndex);
    }
    const auto context = !AtMainMenu() ? gamepads::HintContext::NativeMenu :
        runtime->controller.GetSnapshot().room != netplay::RoomState::Idle ? gamepads::HintContext::Room :
        Game().input.MenuTakesPads() ? gamepads::HintContext::OpenMainMenu : gamepads::HintContext::HiddenMainMenu;
    const auto hints = runtime->padHints.Update(runtime->pads, runtime->inputInitialized && runtime->input.Selected().type == input::PadKeyboard, context, GetTickCount64());
    for (const auto& hint : hints) {
        runtime->padHint = loc::Tf(gamepads::PadHintKey(hint.kind), hint.name);
        runtime->padHintUntil = GetTickCount64() + 4000;
    }
    const auto& selected = runtime->input.Selected();
    const auto brand = gamepads::ResolvePrompts(runtime->preferences.buttonPrompts, selected.type, Game().input.BrandForDevice(selected.type, selected.index));
    if (selected.type == input::PadXInput && (!runtime->loggedPromptBrand || !(*runtime->loggedPromptBrand == brand) ||
        runtime->loggedButtonPrompts != runtime->preferences.buttonPrompts)) {
        spdlog::info("Input: prompts {} ({})", gamepads::BrandName(brand.brand == gamepads::Brand::Generic ? gamepads::Brand::Xbox : brand.brand),
            runtime->preferences.buttonPrompts == gamepads::ButtonPrompts::Automatic ? "automatic" : "forced");
        runtime->loggedPromptBrand = brand; runtime->loggedButtonPrompts = runtime->preferences.buttonPrompts;
    }
}

bool CanChooseControllerNow() {
    const auto current = runtime->controller.GetSnapshot();
    return AtMainMenu() && CurrentGates().canChangeController && !runtime->readyIntent.Parked() &&
        !current.readyPending && (current.match == netplay::MatchState::None || current.match == netplay::MatchState::PostMatch);
}

namespace {
// The pad the layer serves on an XInput slot: only such a pad carries an Ember
// layout, and so bound buttons. Null for any other device.
const gamepads::PadView* LayerPad(int deviceType, int deviceIndex) {
    const auto pad = std::find_if(runtime->pads.begin(), runtime->pads.end(), [&](const gamepads::PadView& pad) {
        return deviceType == input::PadXInput && pad.slot == deviceIndex &&
            (pad.state == gamepads::RowState::Recognised || pad.state == gamepads::RowState::Steam);
    });
    return pad == runtime->pads.end() ? nullptr : &*pad;
}
}

input::MenuButtons MenuButtonsFor(int deviceType, int deviceIndex) {
    if (deviceType != input::PadXInput) return Game().input.MenuButtons(deviceType, deviceIndex);
    // An XInput pad reads no tables, so A and B unless bound: the game's button
    // screen moves LK and MK in its menu table along with the fight layout.
    const auto* pad = LayerPad(deviceType, deviceIndex);
    if (!pad) return input::ResolveMenuButtons(input::PadXInput, nullptr, nullptr);
    using namespace gamepads;
    return input::ResolveMenuButtons(input::PadXInput, nullptr, nullptr, input::MenuConfirmFunction, input::MenuBackFunction,
        LayoutButtonMask(pad->bound[MenuConfirmButton], pad->has), LayoutButtonMask(pad->bound[MenuBackButton], pad->has));
}

input::TrainingButtons TrainingButtonsFor(int deviceType, int deviceIndex) {
    const auto* pad = LayerPad(deviceType, deviceIndex);
    input::TrainingButtons buttons;
    using namespace gamepads;
    // An Xbox pad the layer does not serve keeps the controls on R3, as before the button could be bound.
    if (!pad) {
        if (deviceType == input::PadXInput) { buttons.controls = input::xinput::RS; buttons.controlsName = "R3"; }
        return buttons;
    }
    buttons.record = LayoutButtonMask(pad->bound[TrainingRecordButton], pad->has);
    buttons.play = LayoutButtonMask(pad->bound[TrainingPlayButton], pad->has);
    if (buttons.record) buttons.recordName = pad->buttonNames[pad->bound[TrainingRecordButton]];
    if (buttons.play) buttons.playName = pad->buttonNames[pad->bound[TrainingPlayButton]];
    const auto controls = ResolveBound(pad->bound, pad->table)[TrainingControlsButton];
    buttons.controls = LayoutButtonMask(controls, pad->has);
    if (buttons.controls) buttons.controlsName = pad->buttonNames[controls];
    return buttons;
}

namespace {
// The shell's rule for the settings a room leaves open
// (ShellView::CanEditRoomSettings), read from the gates and the controller now.
bool CanEditRoomSettingsNow() {
    const auto session = runtime->controller.GetSnapshot();
    return CurrentGates().canEditPreferences || netplay::RoomSettingsOpen(session.room, session.match);
}
}

// The shell's CanEditLayout: those settings open, at the main menu, no game fought.
bool CanEditButtonLayoutNow() {
    return AtMainMenu() && !netplay::Fighting(runtime->controller.GetSnapshot().match) && CanEditRoomSettingsNow();
}

// The settings a room leaves open (PlayerPreferences::CopyRoomSettings), all of
// them, on the shell's rule, a watcher's included: the shell waits to see what
// it sent (UpdatePreferenceSave). The writer's worker saves them, so this
// queues during a watched game as a rematch's record does (NotifyRuntimeMatchResult).
// The layouts go to the pads whenever they are saved: GamepadLayouts::Update
// leaves them alone while the game holds its tables, and the shell edits them
// only at the main menu (CanEditLayout), so elsewhere these are the layouts in use.
void SaveRoomSettings(const netplay::PlayerPreferences& from) {
    if (!CanEditRoomSettingsNow()) return;
    auto preferences = runtime->preferences;
    preferences.CopyRoomSettings(from);
    if (!preferences.Valid()) return;
    if (!Game().preferences.Save(preferences)) { runtime->error = loc::T("runtime.preferences_queue_failed"); return; }
    runtime->EditPreferences() = std::move(preferences);
    Game().input.SetLayouts(runtime->preferences.buttonLayouts);
}

namespace {
// The music choices saved, and the game side told. Only this file writes them.
void SaveMusicChoices(const music::Choices& choices) {
    if (!choices.Valid() || choices == runtime->preferences.music) return;
    auto preferences = runtime->preferences;
    preferences.music = choices;
    if (!Game().preferences.Save(preferences)) { runtime->error = loc::T("runtime.preferences_queue_failed"); return; }
    runtime->EditPreferences() = std::move(preferences);
    Game().music.Use(runtime->preferences.music);
}
// A change is applied to the choices this PC holds now, so a stale sender
// changes only what it asked for. The folder is not one of them: only the
// folder picker's answer sets it (TickMusic).
struct MusicHandler {
    template <class Edit>
    void operator()(const Edit& edit) const {
        auto choices = runtime->preferences.music;
        if (music::Apply(edit, choices)) SaveMusicChoices(choices);
    }
    // Refused in exclusive full screen or with a picker open: said as a refused replay picker is.
    void operator()(music::PickFolder) const { if (!runtime->services.FolderPicker().Open(Game().music.Read().folder)) runtime->error = loc::T("runtime.operation_busy"); }
    void operator()(music::Button button) const { Game().music.Press(button); }
    void operator()(const music::PlayNext& next) const { Game().music.PlayNext(next); }
    void operator()(const music::Volume& volume) const { Game().music.SetVolume(volume); }
};
}

void HandleMusicRequest(const music::Request& request) { std::visit(MusicHandler{}, request); }

void TickMusic() {
    const auto picked = runtime->services.FolderPicker().Take();
    if (!picked.empty()) {
        auto choices = runtime->preferences.music;
        choices.folder = picked.front();
        SaveMusicChoices(choices);
    }
    // Online and watched battles keep their track: a change is the next battle's.
    Game().music.Tick(AtMainMenu(), !Game().battle.Live() && !IsRuntimeMatchLive() && !IsRuntimeSpectator());
}

void HandleControllerRequest(const gamepads::ControllerRequest& request) {
    using Kind = gamepads::ControllerRequest::Kind;
    if (request.kind == Kind::LayoutLog) { spdlog::info("Input: {}", request.log); return; }
    if (request.kind == Kind::DeclinePrompt) { spdlog::info("Input: setup prompt declined"); return; }
    if (request.kind == Kind::SetupControl) {
        const auto current = Game().input.ReadPadLayer().setup;
        if (!current.state.active || current.padId != request.id) return;
        if (request.command != gamepads::SetupCommand::Save) { Game().input.ControlSetup(request.command, request.step); return; }
        if (!AtMainMenu() || runtime->controller.GetSnapshot().room != netplay::RoomState::Idle || !CurrentGates().canEditPreferences) {
            Game().input.ControlSetup(gamepads::SetupCommand::LeftMenu, 0); return;
        }
        const auto before = Game().input.ReadPadLayer().setup;
        if (const auto mapping = Game().input.SaveSetup()) {
            runtime->EditPreferences().controllerMappings[before.identity.guid] = *mapping;
            Game().preferences.Save(runtime->preferences);
            if (runtime->setupAdoption) runtime->setupAdoption = before.identity;
        }
        return;
    }
    const auto found = std::find_if(runtime->pads.begin(), runtime->pads.end(), [&](const gamepads::PadView& pad) { return pad.id == request.id; });
    if (found == runtime->pads.end()) return;
    const auto& pad = *found;
    const auto gates = CurrentGates();
    if (request.kind == Kind::Layout || request.kind == Kind::RemoveLayout) {
        if (!CanEditButtonLayoutNow() || runtime->padLayer != gamepads::Layer::Active ||
            (pad.state != gamepads::RowState::Recognised && pad.state != gamepads::RowState::Steam)) return;
        if (request.kind == Kind::Layout) {
            if (!gamepads::ValidLayout(request.buttons) || !gamepads::ValidBoundButtons(request.bound) || !gamepads::ValidExtraCopies(request.extras)) return;
            const auto dropped = gamepads::UpsertLayout(runtime->EditPreferences().buttonLayouts,
                {pad.identity, request.buttons, static_cast<std::int64_t>(std::time(nullptr)), request.bound, request.extras});
            if (dropped) spdlog::info("Input: layout for id {} dropped, oldest of 33", gamepads::IdentityHash(*dropped));
        } else gamepads::RemoveLayout(runtime->EditPreferences().buttonLayouts, pad.identity);
        Game().input.SetLayouts(runtime->preferences.buttonLayouts);
        if (!request.log.empty()) spdlog::info("Input: {}", request.log);
        return;
    }
    if (request.kind == Kind::Prompt) { Game().input.SetupPrompt(pad.identity); return; }
    if (request.kind == Kind::Setup) {
        if (Game().caps.padSetup && AtMainMenu() && runtime->controller.GetSnapshot().room == netplay::RoomState::Idle && gates.canEditPreferences && runtime->padLayer == gamepads::Layer::Active &&
            (pad.state == gamepads::RowState::Recognised || pad.state == gamepads::RowState::Unmapped || pad.state == gamepads::RowState::GameRead))
        {
            if (Game().input.ReadPadLayer().setup.state.active) return;
            runtime->setupAdoption = pad.gameplay ? std::make_optional(pad.identity) : std::nullopt;
            Game().input.BeginSetup(pad.identity, pad.id);
        }
        return;
    }
    if (request.kind == Kind::Forget) {
        if (!gates.canEditPreferences || runtime->padLayer != gamepads::Layer::Active || !runtime->preferences.controllerMappings.count(pad.identity.guid)) return;
        auto preferences = runtime->preferences; preferences.controllerMappings.erase(pad.identity.guid);
        if (!Game().preferences.Save(preferences)) return;
        runtime->EditPreferences() = std::move(preferences);
        spdlog::info("Input: setup for guid {} forgotten; applies next start", pad.identity.guid);
        runtime->padHint = loc::T("controllers.forgotten"); runtime->padHintUntil = GetTickCount64() + 4000;
        return;
    }
    if (request.kind != Kind::Play || !CanChooseControllerNow() || pad.gameplay ||
        (pad.state != gamepads::RowState::Recognised && pad.state != gamepads::RowState::Steam)) return;
    const auto device = std::find_if(runtime->inputDevices.begin(), runtime->inputDevices.end(), [&](const input::Device& d) {
        return d.connected && d.type == input::PadXInput && !d.identity.guid.empty() && gamepads::Same(d.identity, pad.identity);
    });
    if (device == runtime->inputDevices.end()) return;
    runtime->setupAdoption.reset();
    runtime->input.Cancel(); runtime->input.Adopt(*device); runtime->inputInitialized = true;
    if (!Game().input.AssignToSide(*device, 0, false)) { runtime->input.Begin(); return; }
    runtime->padHints.Selected(device->identity);
    Game().preferences.SaveGameplayDevice(device->type, device->index, device->identity);
    LogGameplayController(*device, "list");
    runtime->padHint = loc::Tf("controllers.now_playing", pad.name); runtime->padHintUntil = GetTickCount64() + 4000;
}
} // namespace internal

bool BindRuntimeInput(int localSlot) {
    if (!runtime || !RuntimeSession::netplay) return false;
    // Refresh connectivity just before native slot binding; never fall back to keyboard.
    runtime->input.Tick(Game().input.ReadDevices());
    if (!runtime->input.Ready()) { runtime->error = loc::T("runtime.gameplay_device_disconnected"); return false; }
    const auto& device = runtime->input.Selected();
    RuntimeSession::netplay->deviceIdx = static_cast<uint8_t>(device.index);
    RuntimeSession::netplay->deviceType = static_cast<uint8_t>(device.type);
    if(!Game().input.AssignToSide(device, localSlot, true)) {
        runtime->error=loc::T("runtime.controller_assignment_unverified");return false;
    }
    runtime->matchBinding.matchInput=device;runtime->matchBinding.matchInputSide=localSlot;runtime->matchBinding.matchInputFault=false;
    spdlog::info("Input: P{} plays with {} {} '{}'", localSlot + 1,
        device.type == input::PadKeyboard ? "keyboard" : device.type == input::PadXInput ? "xinput" : "dinput",
        device.index, device.identity.guid.empty() ? device.name : device.identity.name);
    return true;
}

// The Rematch parked over the WIN carries another pick or payload than the
// battle loaded for this player (an Ultra changed on the prompt), so it cannot
// go on in place (rematch::GoesOnInPlace). Any fighter of the match: a lead or,
// at a table of pairs, a partner (MatchData::CharaOf).
static bool ParkedRematchChangesPick() {
    const auto* parked=runtime->readyIntent.Parked();
    const auto* press=parked?std::get_if<commands::Ready>(parked):nullptr;
    const int side=runtime->matchBinding.matchInputSide;
    if(!press||!RuntimeSession::netplay||side<0)return false;
    const auto& match=RuntimeSession::netplay->client._matchData;
    const auto fighter=static_cast<std::size_t>(side);
    if(fighter>=match.Fighters())return false;
    return !rematch::GoesOnInPlace(selection::FromNative(match.CharaOf(fighter)),match.PayloadOf(fighter),
        press->pick,Game().state.SeatPayloadFor(press->pick));
}

// Over a WIN the battle may go on from, the prompt's answer travels with
// the inputs (common/RematchInput.hxx): a Rematch pressed there, waiting as
// the parked Ready, or the fighter still being asked, which holds the WIN
// for them. A Random pick's rematch leaves the battle, so the next game
// plays a new roll, and nothing is held for it; so does a Rematch with a
// changed pick, once pressed, so the next game loads it.
unsigned LocalRematchPromptBits() {
    if (!runtime || !runtime->attached || !RuntimeSession::netplay) return 0;
    const bool due = Game().battle.ResultHeld() && internal::PostMatchPromptDue() &&
        !internal::RandomFighterChosen() && !ParkedRematchChangesPick();
    const ULONGLONG now = GetTickCount64();
    if (!due) runtime->promptDueSinceMs = 0;
    else if (!runtime->promptDueSinceMs) runtime->promptDueSinceMs = now;
    return rematch::LocalBits(due, runtime->readyIntent.Active(), now - runtime->promptDueSinceMs);
}

bool ReadRuntimeMatchInput(int side,unsigned& mapped,unsigned& raw) {
    mapped=raw=0;
    if(!runtime||!runtime->attached)return false;
    const bool valid=side==runtime->matchBinding.matchInputSide&&Game().input.ReadAssignedInput(runtime->matchBinding.matchInput,side,mapped,raw);
    runtime->matchBinding.matchInputFault=!valid;
    // The bits are this machine's own read; the prompt's clock goes on even while the read fails, as it always did.
    const unsigned promptBits = LocalRematchPromptBits();
    if(valid)raw|=promptBits;
    // The tournament self-test plays its own fighter; nothing without SF4E_SELFTEST.
    Game().services.SelfTestInput(side,mapped,raw);
    return valid;
}

} } // namespace sf4e::NetplayFacade
