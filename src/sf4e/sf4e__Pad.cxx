#include <windows.h>
#include <detours/detours.h>

#include "../Dimps/Dimps__Pad.hxx"
#include "sf4e__Pad.hxx"
#include "sf4e__BackgroundPlay.hxx"
#include "sf4e__Gamepads.hxx"
#include "sf4e__InputLag.hxx"
#include "sf4e__Game__Battle__System.hxx"
#include "sf4e__Overlay.hxx"
#include "sf4e__ReplayStore.hxx"
#include "sf4e__ReplayTakeover.hxx"
#include "sf4e__SelfTest.hxx"
#include "sf4e__StartFight.hxx"
#include "sf4e__UserApp.hxx"
#include "../training/TrainingRuntime.hxx"
#include "../ui/TrainingPanel.hxx"
#include "sf4e__NetplayFacade.hxx"
#include "../common/TrainingPad.hxx"
#include "../common/TrainingCallInput.hxx"
#include "../common/BattlePause.hxx"
#include "../common/MenuInputCapture.hxx"
#include "../common/KeyboardSlots.hxx"
#include <spdlog/spdlog.h>
#include <atomic>

namespace rPad = Dimps::Pad;
using rSystem = rPad::System;

namespace fPad = sf4e::Pad;
using fSystem = fPad::System;

fSystem::Inputs fSystem::playbackData[PLAYBACK_MAX][2];
int fSystem::playbackFrame = -1;
namespace {
std::atomic<bool> inputBlocked{false};
// The last update's input was read behind another window for Ember alone
// (BackgroundPlay::HidesInput), decided once where it was published: the
// caches are cleared and the getters give the game nothing.
std::atomic<bool> hiddenInput{false};
bool keyboardHookFailed = false;
fPad::WithheldUpdates withheld;
}
bool fPad::MenuInputBlocked() { return inputBlocked.load(); }
fPad::WithheldUpdates fPad::TakeWithheldUpdates() {
    const auto taken = withheld;
    withheld = {};
    return taken;
}

void fPad::Install() {
	System::Install();
	Keyboards::Install();
}

void fPad::Keyboards::Install() {
	int (Keyboards::* scan)() = &Keyboards::ScanDevices;
	// Before logging is up, so a failure is only kept for LogFirstScan.
	keyboardHookFailed = DetourAttach((PVOID*)&rPad::System_RawInput::publicMethods.ScanDevices, *(PVOID*)&scan) != NO_ERROR;
}

namespace {
// Game thread. The first scan runs inside Main::Initialize, before logging is
// up, so its result waits for LogFirstScan; later ones (a device change) log
// at once. The line says how many keyboards a crash report's PC had.
sf4e::input::KeyboardTrim s_firstScan;
bool s_scanned = false, s_logging = false;
void LogScan(const sf4e::input::KeyboardTrim& trim) {
	if (trim.dropped)
		spdlog::warn("Keyboards: the game listed {} and has room for {}; the last {} are left out", trim.found,
			sf4e::input::KeyboardSlotLayout::Capacity, trim.dropped);
	else spdlog::info("Keyboards: the game listed {}", trim.found);
}
}

int fPad::Keyboards::ScanDevices() {
	const int out = (this->*rPad::System_RawInput::publicMethods.ScanDevices)();
	const auto trim = sf4e::input::TrimKeyboardSlots(reinterpret_cast<std::uint8_t*>(this));
	if (s_logging) LogScan(trim);
	else { s_firstScan = trim; s_scanned = true; }
	return out;
}

void fPad::Keyboards::LogFirstScan() {
	if (s_logging) return;
	s_logging = true;
	if (keyboardHookFailed) spdlog::warn("Keyboards: the scan could not be hooked; the game keeps every keyboard it lists");
	else if (s_scanned) LogScan(s_firstScan);
}

void fSystem::Install() {
    void (fSystem::* update)() = &fSystem::UpdateInputs;
    DetourAttach((PVOID*)&rSystem::publicMethods.UpdateInputs, *(PVOID*)&update);
    unsigned int (fSystem:: * _fGetButtons_MappedOn)(int) = &fSystem::GetButtons_MappedOn;
    unsigned int (fSystem:: * _fGetButtons_RawOn)(int) = &fSystem::GetButtons_RawOn;
    DetourAttach((PVOID*)&rSystem::publicMethods.GetButtons_MappedOn, *(PVOID*)&_fGetButtons_MappedOn);
    DetourAttach((PVOID*)&rSystem::publicMethods.GetButtons_RawOn, *(PVOID*)&_fGetButtons_RawOn);
    void (fSystem::* load)() = &fSystem::LoadButtonConfig;
    DetourAttach((PVOID*)&rSystem::publicMethods.LoadButtonConfig, *(PVOID*)&load);
}

// The game's .ctrlsav loader reads and writes the game's own tables: Ember's
// layouts are set aside while it runs, and whatever it leaves becomes the
// table each owned slot returns to (GameTableSwap).
void fSystem::LoadButtonConfig() {
    sf4e::Gamepads::LendGameTables(sf4e::gamepads::GameTableUse::ConfigLoad);
    (this->*rSystem::publicMethods.LoadButtonConfig)();
    sf4e::Gamepads::ReturnGameTables(sf4e::gamepads::GameTableUse::ConfigLoad);
}

void fSystem::UpdateInputs() {
    // The focus period this poll samples under, and the call back from
    // Training offered as it begins, taken before any input is read: what the
    // training controls and go now are asked from this poll is accepted only
    // while both are still current (TrainingPad.hxx: TrainingControls).
    const auto focus=sf4e::Overlay::TrainingControls().Sample();
    auto& goNowGate=sf4e::input::TrainingGoNow();
    const auto offeredCall=goNowGate.Offered();
    const auto sharedSnapshot=sf4e::NetplayFacade::GetRuntimeSnapshotShared();
    const auto& snapshot=*sharedSnapshot;
    // Where Ember's menu may hold the pads follows where the game is now,
    // whatever the drawing thread last published (ui::MenuPads).
    auto& menuPads=sf4e::Overlay::MenuPads();
    menuPads.Place(snapshot.menuContext,sf4e::netplay::Fighting(snapshot.session.match));
    // A replay exported as a video, a room's match this PC only watches and
    // the in-game self-test keep running behind another window whatever the
    // player's setting says. Ember's menu reads the pads there too, while it
    // holds them and where Start opens it, and so does go now while a call
    // back from Training offers it.
    const bool watching=sf4e::Game::Battle::System::ggpo&&sf4e::UserApp::netplay&&sf4e::UserApp::netplay->spectating;
    const bool callOffered=snapshot.menuContext==sf4e::input::MenuContext::OfflineTraining&&offeredCall.Live();
    const auto policy=sf4e::BackgroundPlay::PolicyFor(snapshot.preferences.backgroundPlay,
        sf4e::replaystore::Exporting(),watching,menuPads.Takes()||callOffered,sf4e::selftest::Running());
    const bool clearedBehind=sf4e::BackgroundPlay::BeforePadUpdate(this,policy);
    sf4e::InputLag::BeforePadUpdate(snapshot.preferences.lowerKeyboardLag);
    (this->*rSystem::publicMethods.UpdateInputs)();
    // This is the native input publication boundary (00512180). Both
    // players' held/rising/falling/repeat caches are complete before any
    // event, including native pause, reads them. The provider stays intact.
    // Whether the game is given this input is decided here, with the window
    // as it stands now, and holds for the caches and the getters alike.
    const bool hidden=sf4e::BackgroundPlay::HidesFromGame(policy);
    hiddenInput=hidden;
    const auto& device=snapshot.inputDevice;
    unsigned mapped=0,physical=0;
    const bool connected=Dimps::Pad::ReadController(device.type,device.index,mapped,&physical);
    const bool focused=focus.focused;
    // Start opens Ember at the main menu, over a Practice match this PC
    // fights in and over a game it only watches, with the window in front or
    // behind: the pads are polled there for it. The request holds the pads at
    // once, so the press is cleared below before the game or the fight reads it.
    // Over a fight the same request closes the menu when it is shown
    // (input::StartPress, input::AnswerStart). A Start that is the fight's over
    // a match asks for none (StartFight::HoldsStart).
    static sf4e::input::StartPress startPress;
    static int ownerType=-1,ownerIndex=-1;
    const bool startAllowed=connected&&sf4e::input::ControllerOpensMenu(snapshot.menuContext)&&!sf4e::StartFight::HoldsStart(snapshot,device.type,device.index)&&
        snapshot.inputCapture==sf4e::input::Capture::Idle&&ownerType==device.type&&ownerIndex==device.index;
    if(startPress.Update(startAllowed,physical))sf4e::Overlay::RequestMainControls();
    // Offline Training: the pad's Back and Start (TrainingPad.hxx): Start
    // alone taps the Training menu open or shut, and held is the game's pause. Each press
    // keeps the battle and pad owner it went down under, and the position
    // events it makes are posted in order for the drawing thread with them.
    // The chord opens or closes the controls in their controller at once, and
    // the capture follows that controller, so the caches cleared below hide
    // its Start from native pause in this same frame; a chord that opens
    // nothing (under the call, or on standby, where it starts the recording)
    // still owns its Start, cleared there as well.
    // Behind another window the gesture is read only while a call offers go
    // now, for go now: the reset, save and controls it asks for there are
    // refused without the focus (PostTrainingPad, TrainingControls::Accept).
    static sf4e::input::TrainingPadInput trainingPad;
    static sf4e::input::TrainingButtonPresses trainingButtons;
    static bool trainingPadOwned=false;
    std::uint32_t ownedByGesture=0;
    bool startToGame=false;
    const bool training=(focused||callOffered)&&connected&&snapshot.menuContext==sf4e::input::MenuContext::OfflineTraining&&
        snapshot.inputCapture==sf4e::input::Capture::Idle&&ownerType==device.type&&ownerIndex==device.index;
    if(!training) {
        trainingPad.Reset(); trainingButtons.Reset();
        sf4e::Overlay::TrainingControls().SetStartHeld(-1);
        if(trainingPadOwned) sf4e::Overlay::DropTrainingPad();
        trainingPadOwned=false;
    }
    else {
        trainingPadOwned=true;
        // The call back from a room, as its owner offered it when this poll
        // began; go now is the pad's only while nobody else has the press
        // (TrainingCallInput.hxx).
        const bool paused=sf4e::battlePause.Paused();
        const bool free=!sf4e::Overlay::CapturesMenuInput()&&!paused;
        const auto call=!offeredCall.Live()?sf4e::input::TrainingCall::None:
            free&&device.type==sf4e::input::PadXInput?sf4e::input::TrainingCall::GoNow:sf4e::input::TrainingCall::Called;
        const auto place=sf4e::training::ReadPlace();
        sf4e::input::PadOwner owner;owner.generation=place.generation;owner.epoch=focus.epoch;
        // The player's controls button (R3 unless bound) is the quick way to the
        // controls on an Xbox pad only: other pads have none (TrainingButtonsFor, TrainingPad.hxx).
        // Back is the fight's with Training's View on the pad off or an attack on View in the layout.
        const bool backFights=sf4e::gamepads::BackFights(sf4e::ui::TrainingPadBackOn(),snapshot.trainingButtons.viewFights);
        // The corner chord reads the directions the fight does (the mapped word's
        // first four bits, the stick's too), on top of the pad's own.
        // Shortcut Settings: Start's tap and hold are the gesture's rules; the other shortcuts drop their event below.
        const auto shortcuts=sf4e::ui::TrainingShortcuts();
        trainingPad.SetStartRules(shortcuts.menuTap,shortcuts.gameMenu);
        auto result=trainingPad.Update(physical|(mapped&0xFu),sf4e::Overlay::TrainingControls(),GetTickCount64()/1000.0,call,owner,place.x,sf4e::training::ChordStartsRecording(),paused,snapshot.trainingButtons[sf4e::gamepads::TrainingControlsButton].mask,
            backFights);
        sf4e::input::ApplyShortcutFlags(result.events,shortcuts);
        const auto& events=result.events;
        ownedByGesture=events.owned;
        startToGame=events.startHold;
        if(events.startTap) spdlog::info("Training: Start tapped, the menu {}",events.open?"opens":events.close?"closes":"stays as it was");
        if(events.startHold) spdlog::info("Training: Start held, the game's pause menu gets it");
        // Start alone held towards the game's pause: the HUD fills its bar meanwhile.
        sf4e::Overlay::TrainingControls().SetStartHeld(events.startHeld);
        // View's go now is accepted, as the chord is, only under the focus
        // period its press was sampled in, and only for the call offered then.
        if(events.goNow) spdlog::info("Training: go now on the pad was {}{}",
            sf4e::Overlay::TrainingControls().PressGoNow(result.owner.epoch,offeredCall,goNowGate,sf4e::input::GoNowGate::Source::Pad,free)?"taken":"not taken",
            focused?"":" behind another window");
        // The player's own Training buttons, beside the gesture, take the owner and place they go down under.
        const auto pressed=trainingButtons.Update(physical,snapshot.trainingButtons,sf4e::Overlay::TrainingControls().Open(),call,free,backFights);
        using Kind=sf4e::input::TrainingPadEvent::Kind;
        const auto post=[&events](Kind kind,const sf4e::input::PadOwner& by,const float (&at)[2]) {
            sf4e::input::TrainingPadEvent event;
            event.kind=kind;event.generation=by.generation;event.epoch=by.epoch;
            event.place[0]=at[0];event.place[1]=at[1];
            if(kind==Kind::Corner){event.wall=events.wall;event.backToWall=events.backToWall;}
            sf4e::Overlay::PostTrainingPad(event);
        };
        if(events.reset) post(Kind::Reset,result.owner,result.place);
        if(events.save) post(Kind::Save,result.owner,result.place);
        if(events.wall) post(Kind::Corner,result.owner,result.place);
        if(events.record) post(Kind::Record,result.owner,result.place);
        for(const auto kind:pressed) post(kind,owner,place.x);
    }
    ownerType=device.type;ownerIndex=device.index;
    // A fight this PC fights in: the only updates the withheld counts are kept for.
    const bool fighting=sf4e::Game::Battle::System::ggpo&&sf4e::Game::Battle::System::LocalFighter();
    // Whether Ember holds the game's input, read once for the gate: a message box opening meanwhile is the next update's.
    const bool captured=sf4e::Overlay::CapturesMenuInput();
    const unsigned held=sf4e::input::NativeMenuHeld(this);
    static sf4e::input::MenuInputCapture capture;
    // Native Start is untouched while Ember is closed; an open overlay,
    // including the training controls, captures all inputs, and so do pads
    // polled behind another window for Ember's menu alone. After that only
    // the buttons still held from then wait for their release; a new press
    // goes to the game, to a fight's GGPO input and to the dummy in Training
    // at once (MenuInputCapture, GatePad).
    const auto gate=sf4e::input::GatePad(capture.Update(sf4e::input::PadHolderOf(captured,hidden),held),
        sf4e::input::GestureWithheld(ownedByGesture),clearedBehind,fighting);
    inputBlocked=gate.blocked;
    sf4e::input::WithholdNativeInputs(this,gate.withheld);
    // Start held to the game's pause: the press it kept from the game reaches the pad's side now (Player 1's if none holds it).
    if(startToGame&&!gate.blocked) {
        unsigned side=0;
        for(int other=1;other>=0;--other)
            if((this->*rSystem::publicMethods.GetDeviceTypeForPlayer)(other)==device.type&&(this->*rSystem::publicMethods.GetDeviceIndexForPlayer)(other)==device.index)
                side=static_cast<unsigned>(other);
        sf4e::input::PressNativeStart(this,side);
    }
    sf4e::StartFight::AfterGate(*this,gate,snapshot);
    // Counted for the netplay log window (Netplay [...] withheld=): these
    // updates give GGPO's local input less than the pad held, with no other trace.
    using Reason=sf4e::input::WithheldReason;
    if(gate.counted==Reason::Focus) ++withheld.focus;
    else if(gate.counted==Reason::Menu) ++withheld.menu;
    else if(gate.counted==Reason::Kept) ++withheld.kept;
    // When the window behind and the buttons kept from the menu start and stop costing the fight input.
    static sf4e::input::WithheldRuns runs;
    for(const auto& line:runs.Update(gate,fighting)) spdlog::info("{}",line);
}

unsigned int fSystem::ReadButtons(int pindex, bool raw) {
    const auto overridden = OverrideFor(pindex);
    if (!overridden) return NativeButtons(pindex, raw);
    return raw ? overridden->raw : overridden->mapped;
}

std::optional<fPad::SideRead> fSystem::OverrideFor(int pindex) {
    if (playbackFrame > -1 && pindex >= 0 && pindex < 2) {
        const Inputs& played = playbackData[playbackFrame][pindex];
        return fPad::SideRead{played.mappedOn, played.rawOn};
    }
    sf4e::training::Input trainingInput;
    if (sf4e::training::ReadOverride(pindex, trainingInput)) return fPad::SideRead{trainingInput.mapped, trainingInput.raw};
    return sf4e::replaytakeover::ReadFor(pindex, *this);
}

unsigned int fSystem::NativeButtons(int pindex, bool raw) {
    const auto buttons = raw
        ? (this->*rSystem::publicMethods.GetButtons_RawOn)(pindex)
        : (this->*rSystem::publicMethods.GetButtons_MappedOn)(pindex);
    // Buttons captured by the menu, per channel and player.
    static unsigned int held[2][2]{};
    if (pindex < 0 || pindex >= 2) return buttons;
    unsigned int& captured = held[raw ? 1 : 0][pindex];
    if (sf4e::Overlay::CapturesMenuInput() || hiddenInput.load()) { captured = buttons; return 0; }
    // Release each captured button before returning it to the native menu.
    captured &= buttons;
    return buttons & ~captured;
}

unsigned int fSystem::GetButtons_MappedOn(int pindex) { return ReadButtons(pindex, false); }

unsigned int fSystem::GetButtons_RawOn(int pindex) { return ReadButtons(pindex, true); }
