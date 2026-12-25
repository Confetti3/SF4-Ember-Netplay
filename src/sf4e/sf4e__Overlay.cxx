#include "sf4e__Overlay.hxx"
#include "sf4e__OverlayKeys.hxx"
#include "sf4e__OverlayMatchStrip.hxx"
#include "sf4e__OverlayPrefs.hxx"
#include "sf4e__OverlayRandomFighter.hxx"
#include "sf4e__WatchedPicture.hxx"
#include "sf4e__MusicPanelView.hxx"
#include "sf4e__CrashDiagnostics.hxx"
#include "sf4e__NetplayFacade.hxx"
#include "sf4e__SelfTest.hxx"
#include "sf4e__GameEvents.hxx"
#include "sf4e__ReplayPlayback.hxx"
#include "sf4e__Pad.hxx"
#include "sf4e__MenuBackdrop.hxx"
#include "../common/MenuBackdropRules.hxx"
#include "sf4e__FullscreenFit.hxx"
#include "sf4e__Dxvk.hxx"
#include "sf4e__UltraMusic.hxx"
#include "sf4e.hxx"
#include "../Dimps/Dimps__Selection.hxx"
#include "../ui/ApplicationShell.hxx"
#include "../ui/FighterSelector.hxx"
#include "../ui/MenuRows.hxx"
#include "../ui/OverlayLifecycle.hxx"
#include "../ui/MenuSummons.hxx"
#include "../ui/OverlayPresentation.hxx"
#include "../ui/OverlayLayers.hxx"
#include "../ui/Theme.hxx"
#include "../ui/V2.hxx"
#include "../ui/Win32Input.hxx"
#include "../ui/DeveloperOverlay.hxx"
#include "../ui/TrainingPanel.hxx"
#include "../ui/CameraPanel.hxx"
#include "../training/RemoteServer.hxx"
#include "../training/RemoteHud.hxx"
#include "../training/CameraControl.hxx"
#include "../platform/ReplayFiles.hxx"
#include "../platform/DroppedFiles.hxx"
#include "../Dimps/Dimps__Platform.hxx"
#include "../training/TrainingRuntime.hxx"
#include "../netplay/SettingsStore.hxx"
#include "../common/MatchFrameMeter.hxx"
#include "../common/NativeMenuLock.hxx"
#include "../common/Localization.hxx"
#include "../platform/GameDisplaySettings.hxx"
#include "../platform/UiPreferencesStore.hxx"
#include "sf4e__FightChat.hxx"
#include "../common/InputOwners.hxx"
#include <imgui.h>
#include <imgui_impl_dx9.h>
#include <imgui_impl_win32.h>
#include <spdlog/spdlog.h>
#include <ctime>
#include <memory>
#include <atomic>

namespace Overlay = sf4e::Overlay;
using fMainMenu = sf4e::GameEvents::MainMenu;
using rMainMenu = Dimps::GameEvents::MainMenu;
using rVsMode = Dimps::GameEvents::VsMode;
static HWND s_overlayWindow = nullptr;
// The backbuffer's height over 1080 lines, so Ember covers the same share of
// the picture at every resolution; 1 until a backbuffer is read.
static float s_pictureScale = 1.f;
// Ember's scale over the game: the larger of Windows' DPI scale for its window
// and the picture's, so a scaled desktop keeps its size and a 1440p or 4K
// picture grows to match.
static float OverlayScale() { return (std::max)(ImGui_ImplWin32_GetDpiScaleForHwnd(s_overlayWindow), s_pictureScale); }
static sf4e::ui::ControllerNavigation controllerNavigation;
static std::unique_ptr<sf4e::ui::SelectionArt> s_selectionArt;
// The font atlas outlives the overlay's ImGui context. Each Reset (alt-tab out
// of full screen, a mode change) makes a new context, which then uploads the
// kept pixels again instead of baking a new atlas: the fullest one is 2048x4096,
// 32 MB the game's 32-bit address space may no longer have in one piece late in
// a session, and ImGui writes through the null it gets then (EMBER-70). Never
// freed, so no static destructor runs after the device is gone.
static ImFontAtlas& OverlayFontAtlas() { static auto* atlas = IM_NEW(ImFontAtlas)(); return *atlas; }
static sf4e::ui::FighterSelector s_fighterSelectors[3];
static sf4e::ui::ApplicationShell shell;
// The room the drawn shell shows, kept across frames (DrawApplicationHome).
static sf4e::ui::RoomCarry s_roomCarry;
static sf4e::ui::OverlayPresentation presentation;
static sf4e::ui::MenuSummons summons;
// The picks as this session has them (the per-fighter memory included), and
// as the settings writer last accepted them. A save the writer refuses is
// tried again the next frame; the session keeps its picks meanwhile.
static sf4e::OverlayPrefs::Data s_prefs, s_savedPrefs;
// The menu takes the keys and the mouse: shown, with the focus.
static std::atomic<bool> capture{false};
// The menu's opens and its hold on the pads, focus or not (OverlayPresentation.hxx).
static sf4e::ui::MenuPads s_menuPads;
// The pointer is over the training HUD's chip: the mouse (only) is Ember's.
static std::atomic<bool> pointerCapture{false};
static std::atomic<bool> focused{true};
static bool trainingHud = true;
// The training controls: whether they are open, the pad owner and the pad's
// position events, under one controller for both threads (TrainingPad.hxx).
static sf4e::input::TrainingControls s_trainingControls;
static std::atomic<bool> trainingAvailable{false};
// A replay plays with Ember's controls: the window procedure keeps their keys.
static std::atomic<bool> replayPlayback{false};
// This PC watches a room's match: the window procedure keeps Alt+Enter.
static std::atomic<bool> watchingStream{false};
// Go now's Enter on the Training call, taken where the key arrives (Win32Input.hxx).
static sf4e::ui::GoNowKey s_goNowKey;
static int lobbyStageID = 0, lobbyMenuCharaID = 0;
static sf4e::selection::RandomPool lobbyRandomPool;
// The thread that draws the overlay (NoteMessageThread).
static std::atomic<DWORD> s_drawThread{0};
// SF4 can pump the window's messages on another thread than the one that
// draws (sf4e.log then says "window messages arrive on thread"); with its
// render thread off (Faster display) both are the game thread. The Win32
// backend hands their ImGui input to this bridge, which the drawing thread
// applies, so a message and a frame never wait for each other. Each D3D Reset
// frees and recreates the context on the game thread; s_lifecycle keeps that
// from happening under a frame or a message (OverlayLifecycle.hxx).
static sf4e::ui::Win32InputBridge s_inputBridge;
static sf4e::ui::OverlayLifecycle s_lifecycle;
// Who F10 is for now, published by the drawing thread for the window procedure.
static std::atomic<sf4e::ui::F10Owner> s_f10{sf4e::ui::F10Owner::Game};
static rVsMode::ConfirmedCharaConditions lobbyConditions = {0,0,0,0,0,0,0,0,14};
// Training's other side, chosen on Training select (saved as trainingDummy).
static rVsMode::ConfirmedCharaConditions trainingDummy = {0,0,0,0,0,0,0,0,14};

// The window's keys and mouse are Ember's while one of the game input's three owners holds it (InputOwners.hxx):
// the menu, shown with the focus (the pads: MenuPads, focus or not), the training controls, or a fight's
// message box, which goes with the focus and the overlay.
static bool CapturesInput() { return sf4e::input::CapturesInput(capture.load(), s_trainingControls, sf4e::overlay::FightChat()); }
bool Overlay::CapturesMenuInput() { return sf4e::input::CapturesInput(s_menuPads.Holds(), s_trainingControls, sf4e::overlay::FightChat()); }
bool Overlay::HasInputFocus() { return focused.load(); }
sf4e::ui::MenuPads& Overlay::MenuPads() { return s_menuPads; }
sf4e::ui::OverlayLifecycle& Overlay::Lifecycle() { return s_lifecycle; }
// Start at the main menu or over a fight (input::ControllerOpensMenu).
// The request holds the pads at once, until the frame that takes it has
// shown the menu (MenuPads), so the press never reaches the native menu or
// the fight. Behind another window it counts only where a pad update has
// placed the game where Start opens the menu.
void Overlay::RequestMainControls() {
    if (focused || s_menuPads.StartOpens()) s_menuPads.Request(sf4e::ui::MenuPads::Kind::Controls);
}
void Overlay::PostTrainingPad(const sf4e::input::TrainingPadEvent& event) {
    if(!focused) return;
    s_trainingControls.Post(event);
}
void Overlay::DropTrainingPad() { s_trainingControls.Invalidate(); }
sf4e::input::TrainingControls& Overlay::TrainingControls() { return s_trainingControls; }
void Overlay::PushNetplayAlert(const char* message) { if (message) sf4e::NetplayFacade::SetLastError(message); }
void Overlay::OnClientError(SessionClient::ErrorType type, SessionClient* const, const SessionClient::Callbacks&) {
    PushNetplayAlert(sf4e::loc::T(sf4e::NetplayFacade::IsRuntimePublicJoin() ? SessionClient::PublicJoinRejectionKey(type) : SessionClient::JoinRejectionKey(type)));
}
// Game thread: the native menu's Network item opens the room shell instead.
// In a room or a match it is the only item that goes through: a button held
// from the end of a game can land on any of them as the menu comes back, and
// Benchmark then reads the battle system the game has just freed. The menu
// is also kept from input there (fMainMenu::GetItemObserverState); this is
// the second layer, for a selection that gets past it.
static_assert(rMainMenu::MainMenuItemID::MMI_NETWORK == sf4e::input::NativeNetworkItem, "the Network item changed");
static int OnMainMenuModeSelected(int mode) {
    const auto snapshot = sf4e::NetplayFacade::GetRuntimeSnapshotShared();
    const auto lock = sf4e::input::NativeMenuLockFor(snapshot->session.room, snapshot->session.match);
    spdlog::info("Main menu: native selection {} (room {}, match {}, Ember menu {})", mode, sf4e::input::RoomStateName(snapshot->session.room),
        sf4e::input::MatchStateName(snapshot->session.match), s_menuPads.Holds() ? "shown" : "hidden");
    if (!sf4e::input::NativeSelectionAllowed(lock, mode)) {
        spdlog::warn("Main menu: selection {} refused while a room or match is open", mode);
        return 1;
    }
    // Training offline starts from Ember's Training select, which sends the game on.
    if (mode == rMainMenu::MainMenuItemID::MMI_TRAINING && lock == sf4e::input::NativeMenuLock::None) {
        s_menuPads.Request(sf4e::ui::MenuPads::Kind::Training); return 1;
    }
    if (mode != rMainMenu::MainMenuItemID::MMI_NETWORK) return 0;
    s_menuPads.Request(sf4e::ui::MenuPads::Kind::Play); return 1;
}
// Which thread creates and frees the overlay, against the one that draws it.
// Freeing it on another thread while a frame draws would use a freed context;
// this says whether that can happen before anything guards against it.
static void NoteLifecycleThread(const char* what) {
    const DWORD self = GetCurrentThreadId(), draw = s_drawThread.load();
    if (draw && self != draw) spdlog::warn("Overlay: {} on thread {} while the overlay draws on thread {}", what, self, draw);
    else spdlog::info("Overlay: {} on thread {}", what, self);
}

void Overlay::InitializeOverlay(HWND hWnd, IDirect3DDevice9* lpDevice) {
	NoteLifecycleThread("initialize");
	// No device, no overlay: with no context every other overlay entry point
	// does nothing, and the next Reset that has a device starts it. Reports
	// from 1.2.0 crashed here on every launch reading through a null device.
	if (!lpDevice) {
		RECT client{}; if (hWnd) GetClientRect(hWnd, &client);
		spdlog::error("Overlay: the game has no Direct3D device (window {}, client area {}x{}); the overlay is not started",
			hWnd ? "present" : "missing", client.right - client.left, client.bottom - client.top);
		return;
	}
	sf4e::ui::OverlayLifecycle::Change change(s_lifecycle);
	sf4e::OverlayPrefs::StartPersistence();
	sf4e::ui::SetTrainingRemote({sf4e::training::remote::Start, sf4e::training::remote::Stop, sf4e::training::remote::Url, sf4e::training::remote::Pin, sf4e::training::remote::Link, sf4e::training::remote::Open, sf4e::training::remote::hud::Allowed, sf4e::training::remote::hud::Allow});
	IMGUI_CHECKVERSION();
	// A context torn down mid-frame leaves a shared atlas locked.
	OverlayFontAtlas().Locked = false;
	ImGui::CreateContext(&OverlayFontAtlas());
    ImGui::GetIO().IniFilename = nullptr;
	ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    sf4e::ui::SetOverlayCursorOwnership(false);
	s_overlayWindow = hWnd;
	// The replay picker is shown over the game's window, which also takes replay
	// files dropped on it (platform/DroppedFiles.hxx).
	sf4e::NetplayFacade::NoteGameWindow(hWnd);
	sf4e::platform::AcceptDroppedFiles(hWnd, true);
	ImGui::GetPlatformIO().Platform_SetImeDataFn = nullptr;
	ImGui_ImplWin32_Init(hWnd);
	s_inputBridge.RequestClear(); // nothing queued for a context that is gone
	ImGui_ImplWin32_SetInputBridge(&s_inputBridge);
	// The game draws at its resolution and Present stretches that over the window, whose
	// client area can differ (a window the screen clips, a borderless tool, a
	// 16:10 desktop). Laying out in the window's size put the match HUD's names below the
	// PLAYER labels, so lay out in the backbuffer's. Each Reset initializes the overlay again.
	// Fullscreen with the picture placed on the screen (sf4e__FullscreenFit.hxx) lays out in that picture.
	sf4e::ui::RenderArea area = sf4e::fullscreenfit::Current();
	IDirect3DSurface9* backBuffer = nullptr; D3DSURFACE_DESC backBufferDesc{};
	if (area.size.x <= 0 && SUCCEEDED(lpDevice->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuffer)) && backBuffer) {
		if (SUCCEEDED(backBuffer->GetDesc(&backBufferDesc)))
			area.size = ImVec2(static_cast<float>(backBufferDesc.Width), static_cast<float>(backBufferDesc.Height));
		backBuffer->Release();
	}
	ImGui_ImplWin32_SetRenderSize(area);
	s_pictureScale = area.size.y > 0 ? area.size.y / 1080.f : 1.f;
	// Before the first build, so that build's atlas size is in the log too.
	sf4e::ui::SetAtlasBuildLog([](const char* line) { spdlog::info("{}", line); });
	sf4e::ui::SetLargestFreeRange([] { return static_cast<std::size_t>(sf4e::crash::LargestFreeRange()); });
	sf4e::ui::ApplyTheme(OverlayScale());
	RECT client{}; GetClientRect(hWnd, &client);
	spdlog::info("Overlay: game draws at {}x{}, window client area {}x{}", area.size.x, area.size.y, client.right - client.left, client.bottom - client.top);
	ImGui_ImplDX9_Init(lpDevice);
	wchar_t gamePath[MAX_PATH] = {}, modulePath[MAX_PATH] = {};
	HMODULE module = nullptr;
	GetModuleFileNameW(nullptr, gamePath, MAX_PATH);
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast<LPCWSTR>(&Overlay::InitializeOverlay), &module);
	GetModuleFileNameW(module, modulePath, MAX_PATH);
	const std::wstring gameFile(gamePath), moduleFile(modulePath);
	s_selectionArt.reset(new sf4e::ui::SelectionArt(lpDevice,
		gameFile.substr(0, gameFile.find_last_of(L"\\/")),
		moduleFile.substr(0, moduleFile.find_last_of(L"\\/")) + L"/assets/selection",
		[](const std::string& line) { spdlog::warn("{}", line); }));
    sf4e::ui::SetMenuArt(s_selectionArt.get());
    // The game's own pictures behind the menu (sf4e__MenuBackdrop.hxx), loaded through the art above.
    sf4e::menu_backdrop::Install();
    shell.SetChatLog([](const std::string& line) { spdlog::info("{}", line); });
	fMainMenu::OnModeSelectedOverride = OnMainMenuModeSelected;

	// The picks are read once: a display Reset initializes the overlay again,
	// and the session's own picks (s_prefs) outlive it.
	static bool picksLoaded = false;
	sf4e::OverlayPrefs::Data prefs{};
	if (!picksLoaded && sf4e::OverlayPrefs::Load(prefs)) {
		picksLoaded = true;
		s_prefs = s_savedPrefs = prefs;
        sf4e::OverlayPrefs::ToConfirmed(lobbyConditions, prefs.lobby);
        sf4e::OverlayPrefs::ToConfirmed(trainingDummy, prefs.trainingDummy);
        lobbyMenuCharaID = prefs.lobby.charaID; lobbyStageID = prefs.stageID;
        lobbyRandomPool = prefs.randomPool;
	}
}

// The edition rule the lobby pick plays by: the room's (its table's) in a room,
// Edition Select outside one.
static bool EditionSelectNow(const sf4e::NetplayFacade::RuntimeSnapshot& snapshot) {
	return snapshot.session.room == sf4e::netplay::RoomState::Joined ? snapshot.lobbySettings.editionSelect : true;
}

void DrawNetworkCharaConfig(rVsMode::ConfirmedCharaConditions& charaConditions, int& menuCharaID, int* stageId,
	const sf4e::NetplayFacade::RuntimeSnapshot& snapshot) {
	auto pick = sf4e::selection::FromNative(charaConditions);
	pick.fighter = menuCharaID;
	const bool editionSelect = EditionSelectNow(snapshot);
    int stagedStage = stageId ? *stageId : 0;
    sf4e::selection::RandomPool stagedPool = lobbyRandomPool;
    const sf4e::selection::InstalledContent* installed = snapshot.installedContent.get();
	// The room screens direct the player here when a selection is unusable, so
	// say what is wrong on this screen too, not only on the table.
	const std::string selectionError = sf4e::selection::Available(pick, editionSelect, snapshot.fighterAvailability[pick.fighter], installed) ? std::string() :
		sf4e::loc::T("runtime.selection_combination_unavailable");
	s_fighterSelectors[0].Draw(pick, editionSelect, s_selectionArt.get(), [&](int fighter) { return snapshot.fighterAvailability[fighter]; }, stageId ? &stagedStage : nullptr, snapshot.canEditSelection, selectionError,
		stageId ? &stagedPool : nullptr, installed, snapshot.room && sf4e::room::KeepsFighter(*snapshot.room, snapshot.room->localMember), &s_prefs.lobbyRandom);
	if (snapshot.canEditSelection && pick.fighter != menuCharaID && pick.fighter >= 0 && pick.fighter < sf4e::selection::FighterCount) {
		// Customization is per fighter: the selector carried the previous
		// fighter's values over, so restore what this one last used, fitted to
		// what is unlocked and to the room's edition rule.
		pick = sf4e::selection::FromNative(s_prefs.fighters[pick.fighter]);
		sf4e::selection::Normalize(pick, editionSelect, &snapshot.fighterAvailability[pick.fighter], installed);
	}
	if (snapshot.canEditSelection) {
        sf4e::selection::ToNative(pick, charaConditions);
        menuCharaID = pick.fighter;
        if (stageId) { *stageId = stagedStage; lobbyRandomPool = stagedPool; }
    }

}

// Training select's dummy: the same selector with no stage, kept to the dummy's
// own pick (the player's per-fighter memory is not its).
static void DrawTrainingDummy(const sf4e::NetplayFacade::RuntimeSnapshot& snapshot) {
	auto pick = sf4e::selection::FromNative(trainingDummy);
	const sf4e::selection::InstalledContent* installed = snapshot.installedContent.get();
	const auto available = [&](int fighter) { return snapshot.fighterAvailability[fighter]; };
	const std::string error = sf4e::selection::Available(pick, true, available(pick.fighter), installed) ? std::string() :
		sf4e::loc::T("runtime.selection_combination_unavailable");
	const int shown = pick.fighter;
	s_fighterSelectors[1].Draw(pick, true, s_selectionArt.get(), available, nullptr, snapshot.canEditSelection, error, nullptr, installed);
	if (!snapshot.canEditSelection || pick.fighter < 0 || pick.fighter >= sf4e::selection::FighterCount) return;
	if (pick.fighter != shown) sf4e::selection::Normalize(pick, true, &snapshot.fighterAvailability[pick.fighter], installed);
	sf4e::selection::ToNative(pick, trainingDummy);
}

// Hands the menu's command to the runtime, with what only the overlay holds:
// a Ready's pick, stage and the stages Random may land on.
static bool SubmitToRuntime(sf4e::RuntimeRequest request) {
    if (auto* ready = std::get_if<sf4e::commands::Ready>(&request)) {
        auto character = lobbyConditions;
        character.charaID = static_cast<BYTE>(lobbyMenuCharaID);
        ready->pick = sf4e::selection::FromNative(character);
        ready->stage = lobbyStageID;
        ready->randomPool = lobbyRandomPool;
    }
    return sf4e::NetplayFacade::SubmitRuntimeCommand(std::move(request));
}

// What the shell reads on every frame, hidden or shown
// (ApplicationShell::Background): the session, the room, the identity, a
// watched or finished game, and the player's preferences with their save's
// state, which fight chat reads over a fight. No `can...`
// gate is here: what those open is the shown menu's to do. The room is lent
// (copied once per change, not per match frame; the caller gives it back) and
// only its few notices (at most RoomNoticesKept) are copied. Idle times and
// start holds were stamped when the snapshot was sent; the shell counts them
// on from the stamp where it reads them, so the room is never patched.
static void FillBackgroundView(sf4e::ui::ShellView& view, const sf4e::NetplayFacade::RuntimeSnapshot& snapshot) {
    view.session = snapshot.session;
    s_roomCarry.Lend(view, snapshot.room);
    if (snapshot.roomReceivedMs) view.roomElapsedMs = GetTickCount64() - snapshot.roomReceivedMs;
    view.roomNotices = snapshot.roomNotices;
    view.preferences = snapshot.preferences;
    view.settingsPending = snapshot.settingsPending; view.settingsError = snapshot.settingsError;
    view.watchedGame = snapshot.watchedGame;
    // The post-match prompt goes on while Ember is hidden (UpdatePostMatch).
    view.matchResult = snapshot.menuContext == sf4e::input::MenuContext::MatchResult;
    view.gamesInPlace = snapshot.gamesInPlace; view.foughtGame = snapshot.foughtGame;
    view.identity = snapshot.identity;
    view.identityTicket = snapshot.identityTicket; view.identityRequest = snapshot.identityRequest;
    view.identityRefusal = snapshot.identityRefusal;
    view.hostPublicRoom = snapshot.hostPublicRoom;
    view.streamTableAsked = snapshot.streamTableAsked; view.streamTableSequence = snapshot.streamTableSequence;
}

// Hidden, the shell still takes identity answers, ends a cancelled Discord
// sign-in on its service, keeps the room chat, follows the room, saves a
// room's open settings and draws fight chat.
static void ConcealApplicationHome(const sf4e::NetplayFacade::RuntimeSnapshot& snapshot, const sf4e::ui::FightChatSeat& seat) {
    sf4e::ui::ShellView view;
    FillBackgroundView(view, snapshot);
    const sf4e::ui::ApplicationShell::Submit submit = [](sf4e::ui::ShellAction action) { auto request = sf4e::ui::ForRuntime(std::move(action)); return request && SubmitToRuntime(std::move(*request)); };
    shell.Background(view, view.room, submit);
    sf4e::overlay::DrawFightChat(shell, view, seat, submit);
    s_roomCarry.Return(view);
}
static void DrawApplicationHome(const sf4e::NetplayFacade::RuntimeSnapshot& snapshot, const sf4e::NetplayStatus& status, const sf4e::ui::FightChatSeat& seat) {
	sf4e::ui::ShellView view;
    view.controllerAvailable = controllerNavigation.Available();
    view.controllerUnavailable = controllerNavigation.Unavailable();
    view.controllerFocus = controllerNavigation.FocusRequested();
    view.controllerBack = controllerNavigation.BackRequested();
	FillBackgroundView(view, snapshot);
	view.lobbySettings = snapshot.lobbySettings;
	view.helperReady = snapshot.helperReady;
	view.canOpenRoom = snapshot.canOpenRoom;
	view.canReplaceRoom = snapshot.canReplaceRoom;
	view.canReady = snapshot.canReady;
	view.canReady = snapshot.atMainMenu && view.canReady && sf4e::selection::Available(sf4e::selection::FromNative(lobbyConditions),
		EditionSelectNow(snapshot), snapshot.fighterAvailability[lobbyConditions.charaID], snapshot.installedContent.get());
	view.canEditSelection = snapshot.canEditSelection; view.canChangeUltra = snapshot.canChangeUltra;
    view.selectionLockReason = snapshot.selectionLockReason;
    view.readyPress = snapshot.readyPress; view.readyFailure = snapshot.readyFailure;
    view.readyFailureSequence = snapshot.readyFailureSequence;
    view.opponentChangedFighter = snapshot.opponentChangedFighter; view.opponentChangeSequence = snapshot.opponentChangeSequence;
    view.trainingCallSequence = snapshot.trainingCallSequence; view.trainingReadySequence = snapshot.trainingReadySequence;
    view.trainingReadySeconds = snapshot.trainingReadySeconds; view.canTrain = snapshot.canTrain;
    view.practiceFight = snapshot.menuContext == sf4e::input::MenuContext::PracticeMatch;
    view.rematchChoices = snapshot.rematchChoices;
    // Taken before Ember draws anything this frame, so it holds the game's picture alone.
    if (view.watchedGame.Active() && snapshot.preferences.pictureMode != sf4e::netplay::PictureOff) {
        const auto& size = ImGui::GetMainViewport()->Size;
        // The texture is made once, at the largest size the picture can be shown, so any size stays sharp.
        const float share = sf4e::ui::WatchedPictureTaken;
        view.watchedPicture = sf4e::overlay::WatchedPicture(static_cast<unsigned>(size.x * share), static_cast<unsigned>(size.y * share));
    }
    view.lockInDrops = snapshot.lockInDrops;
	view.canEditPreferences = snapshot.canEditPreferences;
	view.canEditLobby = snapshot.canEditLobby;
    view.selectedDelay=snapshot.selectedDelay; view.recommendedDelay=snapshot.recommendedDelay; view.autoDelayMeasured=snapshot.autoDelayMeasured;
    view.delayLocked=snapshot.delayLocked; view.canProbe=snapshot.canProbe; view.canApplyDelay=snapshot.canApplyDelay;
    view.probeRelay=snapshot.probeRelay; view.probeOpponent=snapshot.probeOpponent;
    view.probeOpponentNat=snapshot.probeOpponentNat; view.netReport=snapshot.netReport;
    view.probeRoute=snapshot.probeRoute; view.probeP50Us=snapshot.probeP50Us; view.probeP95Us=snapshot.probeP95Us;
    view.probeP99Us=snapshot.probeP99Us; view.probeJitterUs=snapshot.probeJitterUs; view.probeBenchmark=snapshot.probeBenchmark;
    view.probeStatus=snapshot.probeStatus; view.probeSamples=snapshot.probeSamples; view.probeLost=snapshot.probeLost;
    view.probeSent=snapshot.probeSent; view.probeExpected=snapshot.probeExpected;
    view.memberLatency=snapshot.memberLatency;view.knownPings=snapshot.knownPings;
	view.localSlot = snapshot.localSlot;
	view.invitation = snapshot.invitation;
	view.shortInvitation = snapshot.shortInvitation;
	view.shortInvitationPending = snapshot.shortInvitationPending;
	view.shortInvitationFailures = snapshot.shortInvitationFailures;
	view.pendingJoinLink = snapshot.pendingJoinLink;
	view.pendingJoinSequence = snapshot.pendingJoinSequence;
	view.pendingJoinDirect = snapshot.pendingJoinDirect;
	view.error = snapshot.helperError;
	view.languagePreference = snapshot.languagePreference;
	view.checkUpdatesAtLaunch = snapshot.checkUpdatesAtLaunch;
	view.automaticCountry = snapshot.automaticCountry;
	view.automaticArea = snapshot.automaticArea;
	view.speechCrashedOff = snapshot.speechCrashedOff;
	view.dxvk = sf4e::dxvk::CurrentStatus();
	view.unixNow = static_cast<std::uint64_t>(std::time(nullptr));
	// Both read their file once; the card's own outcome decides whether to ask.
	static const bool showGameSettingsCard = !sf4e::platform::GameSettingsCardHidden();
	view.gameSettings = sf4e::platform::GameDisplaySettings();
	view.showGameSettingsCard = showGameSettingsCard;
	view.build = sf4e::sidecarHash;
	view.members = snapshot.Members();
    view.network = snapshot.network; view.services = snapshot.services;
    view.controller = snapshot.controller;
    view.discordPending=snapshot.discordPending; view.discordConfirm=snapshot.discordConfirm;
    view.discordRevision=snapshot.discordRevision;
    view.inviteOrigin=snapshot.inviteOrigin;
    view.discordCanSwitch=snapshot.discordCanSwitch; view.discordStatus=snapshot.discordStatus;
    view.inputDevice = snapshot.inputDevice; view.menuButtons = snapshot.menuController.menu;
    view.gameplayBrand = snapshot.gameplayBrand; view.promptBrand = snapshot.promptBrand;
    view.padHint = snapshot.padHint;
    view.padHintUntil = snapshot.padHintUntil; view.padLayer = snapshot.padLayer;
    view.padSetup = snapshot.padSetup; view.atMainMenu = snapshot.atMainMenu;
    view.padLayerPending = snapshot.padLayerPending; view.runningControllerLayer = snapshot.runningControllerLayer;
    view.gameThemes = snapshot.gameThemes;
    view.gameThemeNotes = snapshot.gameThemeNotes;
    view.music = snapshot.music;
    view.pads = snapshot.pads; view.captureCandidate = snapshot.captureCandidate;
    view.inputCapture = snapshot.inputCapture;
    view.controllerReady = snapshot.controllerReady;
    view.canChangeController = snapshot.canChangeController;
    view.tournament = snapshot.tournament;
    view.publicRooms = snapshot.publicRooms;
    view.rankings = snapshot.rankings;
    view.archiveBrowse = snapshot.archive;
    view.archiveFetch = snapshot.archiveFetch;
    view.levels = snapshot.levels;
    view.memberCards = snapshot.memberCards;
    view.profile = snapshot.profile;
    view.playerSearch = snapshot.playerSearch;
    view.recentOpponents = snapshot.recentOpponents;
    view.profileSets = snapshot.profileSets;
    view.profilesService = snapshot.profilesService;
    view.ownLink = snapshot.ownLink;
    view.friends = snapshot.friends;
    // The archive is listed, and an entry's inputs read, off this thread (the
    // runtime's workers). The screen on show says what to ask for; the last
    // listing and detail they made come with the snapshot.
    const auto replayWants = shell.ReplayWants();
    if (replayWants.listing) sf4e::platform::replays::WantListing();
    if (replayWants.detail) sf4e::platform::replays::WantDetail(replayWants.detailFile, replayWants.detailRevision);
    view.replays = snapshot.replays;
    const auto* fighter = sf4e::selection::FindFighter(lobbyMenuCharaID);
    auto summaryPick = sf4e::selection::FromNative(lobbyConditions); summaryPick.fighter = lobbyMenuCharaID;
    view.selectedPick = summaryPick; view.selectedRandom = s_prefs.lobbyRandom;
    view.selectionSummary = sf4e::loc::Tf("runtime.selection_summary", sf4e::overlay::PickName(lobbyMenuCharaID, s_prefs.lobbyRandom),
        sf4e::ui::CostumeLabel(summaryPick, snapshot.installedContent.get()), lobbyConditions.color + 1, sf4e::ui::UltraLabel(lobbyConditions.ultraCombo));
    const auto* dummy = sf4e::selection::FindFighter(trainingDummy.charaID);
    view.dummySummary = sf4e::loc::Tf("runtime.selection_summary", dummy ? dummy->name : sf4e::loc::T("card.choose_fighter"),
        sf4e::ui::CostumeLabel(sf4e::selection::FromNative(trainingDummy), snapshot.installedContent.get()), trainingDummy.color + 1, sf4e::ui::UltraLabel(trainingDummy.ultraCombo));
    view.fighterName = sf4e::overlay::PickName(lobbyMenuCharaID, s_prefs.lobbyRandom);
    view.ultraName = sf4e::ui::UltraName(lobbyMenuCharaID, summaryPick.ultra);
    view.ultraSteps = sf4e::selection::AllowedUltras(summaryPick.fighter, summaryPick.edition).size() > 1;
    view.appearanceName = !fighter ? std::string() :
        sf4e::loc::Tf("selection.appearance_value", sf4e::ui::CostumeLabel(summaryPick, snapshot.installedContent.get()), lobbyConditions.color + 1);
    view.stageName = sf4e::ui::StageLabel(lobbyStageID, snapshot.installedContent.get());
    view.fighterOptionsName = sf4e::loc::Tf("room.fighter_options.value",
        lobbyConditions.personalAction == 255 ? std::string(sf4e::loc::T("common.none")) : std::to_string(lobbyConditions.personalAction + 1),
        lobbyConditions.winQuote == 255 ? std::string(sf4e::loc::T("selection.random")) : std::to_string(lobbyConditions.winQuote + 1));
    view.colorSteps = fighter && sf4e::selection::AllowedColors(summaryPick.fighter, summaryPick.costume,
        snapshot.fighterAvailability[lobbyMenuCharaID], snapshot.installedContent.get()).size() > 1;
    if (snapshot.atMainMenu && !sf4e::selection::Available(sf4e::selection::FromNative(lobbyConditions),
        EditionSelectNow(snapshot), snapshot.fighterAvailability[lobbyMenuCharaID], snapshot.installedContent.get()))
        view.selectionError = sf4e::loc::T("runtime.selection_unavailable");
    if (!sf4e::selection::Available(sf4e::selection::FromNative(trainingDummy), true,
        snapshot.fighterAvailability[trainingDummy.charaID], snapshot.installedContent.get()))
        view.dummyError = sf4e::loc::T("runtime.selection_unavailable");
    // Outside a fight the shell status line carries the notice; transient
    // info ("Connection restored.") belongs to the match HUD only.
    if (view.error.empty() && status.lastError[0] && status.lastErrorSeverity != sf4e::NoticeSeverity::Info) view.error = status.lastError;
	bool open = true;
    const sf4e::ui::ApplicationShell::Submit submit = [&](sf4e::ui::ShellAction action) {
		// The Ultra (the board, the table page, the post-match prompt) and the
		// table page's Appearance edit the pick here; nothing is sent.
		if (const auto* step = std::get_if<sf4e::ui::SelectionStep>(&action)) {
			const bool ultra = step->field == sf4e::ui::SelectionStep::Field::Ultra;
			if (!(ultra ? snapshot.canChangeUltra : snapshot.canEditSelection) || !sf4e::selection::FindFighter(lobbyMenuCharaID)) return false;
			auto pick = sf4e::selection::FromNative(lobbyConditions); pick.fighter = lobbyMenuCharaID;
			sf4e::ui::Step(ultra ? pick.ultra : pick.color, ultra ? sf4e::selection::AllowedUltras(pick.fighter, pick.edition) :
				sf4e::selection::AllowedColors(pick.fighter, pick.costume, snapshot.fighterAvailability[lobbyMenuCharaID], snapshot.installedContent.get()), step->delta);
			sf4e::selection::ToNative(pick, lobbyConditions);
			return true;
		}
		// Training select's Start: the main menu enters Training with these
		// once it is idle (GameEvents::TrainingMode). Not from a room or match.
		if (std::holds_alternative<sf4e::ui::StartTraining>(action)) {
			if (!snapshot.atMainMenu || snapshot.session.room != sf4e::netplay::RoomState::Idle || snapshot.session.match != sf4e::netplay::MatchState::None)
				return false;
			sf4e::GameEvents::TrainingSides sides;
			sides.sides[0] = lobbyConditions;
			sides.sides[0].charaID = static_cast<BYTE>(lobbyMenuCharaID);
			sides.sides[1] = trainingDummy;
			sides.stage = sf4e::selection::ResolveStage(lobbyStageID, sf4e::localRand(), lobbyRandomPool, snapshot.installedContent->stages);
			sf4e::GameEvents::TrainingMode::Choose(sides);
			sf4e::overlay::RandomFighterPlayed();
			presentation.Close("Training select");
			return true;
		}
		const bool training = std::holds_alternative<sf4e::commands::Training>(action);
		auto request = sf4e::ui::ForRuntime(std::move(action));
		if (!request || !SubmitToRuntime(std::move(*request))) return false;
		// Training from a room or Home: the menu closes behind it while the runtime
		// sends the game on.
		if (training) presentation.Close("Training");
		return true;
	};
    shell.Draw(view, &open, submit, [&] {
		if (shell.SelectingDummy()) DrawTrainingDummy(snapshot);
		else DrawNetworkCharaConfig(lobbyConditions, lobbyMenuCharaID,
			(snapshot.session.room == sf4e::netplay::RoomState::Idle || snapshot.localSlot == 0) ? &lobbyStageID : nullptr, snapshot);
	}
#ifdef SF4E_DEVELOPER_UI
    , [] { sf4e::ui::DrawDeveloperOverlay(s_selectionArt.get()); }
#endif
    );
    if (shell.BoardDrawn()) sf4e::NetplayFacade::NoteLatencyBoard(view.room.roomEpoch);
    if (shell.SelectionDrawn()) sf4e::NetplayFacade::NoteFighterSelector(view.room.roomEpoch);
    sf4e::NetplayFacade::NotePostMatchAnswer(shell.PostMatchAnswer());
    sf4e::overlay::DrawFightChat(shell, view, seat, submit);
    s_roomCarry.Return(view);
    if (!open) presentation.Close("Back on Ember's Home");
}


void Overlay::DrawOverlay(const std::function<void()>& picture) {
    // Once each call, wherever the frame ends: with nothing drawn, before it.
    struct Capture {
        const std::function<void()>& take; bool taken = false;
        void operator()() { if (!taken) { taken = true; if (take) take(); } }
        ~Capture() { (*this)(); }
    } captureOnce{picture};
    s_drawThread.store(GetCurrentThreadId());

    // Skipped while a Reset replaces the context; held until the frame is drawn.
    sf4e::ui::OverlayLifecycle::Frame drawing(s_lifecycle);
    if (!drawing || !ImGui::GetCurrentContext()) return;
    // The focus period this frame draws under, taken before it reads anything:
    // the training controls open only under it, so a frame that began before
    // the focus went never opens them, even once the focus is back.
    const auto focus = s_trainingControls.Sample();
    // The frame reads only this: the game thread's state as its last tick left it.
    const auto frame = sf4e::NetplayFacade::GetPresentationSnapshotShared();
    const auto& snapshot = *frame->runtime;
    const auto& status = frame->netplay;
    // Whether the pick may change this frame, and the edition rule it plays by:
    // read once for the follow below and the save at the end of the frame.
    const bool pickEditable = snapshot.canEditSelection, pickEditionSelect = EditionSelectNow(snapshot);
    // Text is a quarter larger in TV mode.
    if (sf4e::ui::ApplyTheme(OverlayScale(), snapshot.preferences.interfaceScale * (snapshot.preferences.tvMode ? 1.25f : 1.f)))
        ImGui_ImplDX9_InvalidateDeviceObjects();
    // A replay being exported can be followed or cancelled from Ember's menu,
    // so the menu stays available over the battle log while it runs; a
    // Practice match's fighter ends the game from it, and a spectator leaves
    // the game it watches (input::MenuContext).
    const bool exporting = snapshot.replays.exportStage != sf4e::replay::ExportStage::None;
    presentation.Update(snapshot.menuContext, snapshot.session.match, snapshot.offlineRequested, focused);
    const auto openRequest = s_menuPads.Take();
    // The Network and Training items open the menu on their pages; Start's
    // request (Controls) opens it, or over a fight closes it (input::AnswerStart).
    switch (openRequest.kind) {
    case sf4e::ui::MenuPads::Kind::None: break;
    case sf4e::ui::MenuPads::Kind::Play:
        if (presentation.Available()) { presentation.Open("the Network item"); shell.ShowPlay(); }
        break;
    case sf4e::ui::MenuPads::Kind::Training:
        if (presentation.Available()) { presentation.Open("the Training item"); shell.ShowTraining(); }
        break;
    case sf4e::ui::MenuPads::Kind::Controls:
        switch (sf4e::input::AnswerStart(presentation.Visible(), snapshot.menuContext, shell.TextEntryOpen())) {
        case sf4e::input::StartAnswer::Open: if (presentation.Available()) presentation.Open("Start"); break;
        case sf4e::input::StartAnswer::Close: presentation.Close("Start"); break;
        case sf4e::input::StartAnswer::None: break;
        }
        break;
    }
    // The menu opens by itself for each of these, once per event
    // (MenuSummons.hxx). Away from the main menu an event waits there until the
    // player is back; the shell turns the menu to the screen each one is about.
    {
        using sf4e::ui::SummonsAsk; using sf4e::ui::SummonsReason; using sf4e::ui::SummonsSequenceKey;
        const bool atMenu = snapshot.atMainMenu, menuFree = atMenu && presentation.Available();
        std::array<SummonsAsk, static_cast<std::size_t>(SummonsReason::Count)> asks;
        const auto ask = [&asks](SummonsReason reason, std::string key, bool ready, bool opens = true) {
            asks[static_cast<std::size_t>(reason)] = SummonsAsk{std::move(key), ready, opens};
        };
        // The WIN screen of a room game this PC fought: the post-match prompt opens over it, once per game.
        ask(SummonsReason::MatchResult, snapshot.menuContext == sf4e::input::MenuContext::MatchResult ? "1" : "", true);
        ask(SummonsReason::DiscordInvite, snapshot.discordPending ? "1" : "", atMenu);
        // A room link from the browser opens the menu at the main menu, where the shell puts it on the Join screen.
        ask(SummonsReason::JoinLink, SummonsSequenceKey(snapshot.pendingJoinSequence), menuFree);
        // Called out of Training: back at the main menu the menu opens on the player's table, which the shell turns to.
        ask(SummonsReason::TrainingCall, SummonsSequenceKey(snapshot.trainingCallSequence), menuFree);
        // A Discord connect link likewise, at the main menu only: during play it waits until the player opens Ember, which then asks before going on.
        ask(SummonsReason::DiscordConnectLink, SummonsSequenceKey(snapshot.tournament.connect.sequence), menuFree);
        // A replay link opens the menu at the main menu with no room, where the shell puts its question on the Replays screen.
        ask(SummonsReason::ReplayLink, snapshot.replays.link, menuFree && snapshot.session.room == sf4e::netplay::RoomState::Idle);
        // A public room link the player was free to follow opens the menu, where the shell takes them to Public rooms;
        // one that was not waits until the player opens Ember, and the shell says so.
        ask(SummonsReason::PublicRoomLink, SummonsSequenceKey(snapshot.tournament.roomLink.sequence), menuFree, snapshot.tournament.roomLink.free);
        summons.Update(asks, [](const char* why) { presentation.Open(why); });
    }
    const bool assigning = snapshot.inputCapture != sf4e::input::Capture::Idle;
    // Player navigation is semantic, not ImGui spatial scoring. Text input is
    // still provided by the Win32 backend after explicit field activation.
    ImGui::GetIO().ConfigFlags &= ~(ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard);
    ImGui_ImplDX9_NewFrame(); ImGui_ImplWin32_NewFrame();
    static std::size_t notedOverflows = 0;
    if (const auto overflows = s_inputBridge.Overflows(); overflows != notedOverflows) {
        if (!notedOverflows) spdlog::warn("Overlay: window input backed up past {} events; dropped it and released every key",
            sf4e::ui::Win32InputBridge::MaxQueuedEvents);
        notedOverflows = overflows;
    }
    // The pad drives the menu behind another window too (ShellHoldsPads).
    const auto& setup = snapshot.padSetup.state;
    const bool targetIsGameplay = std::any_of(snapshot.pads.begin(), snapshot.pads.end(), [&](const gamepads::PadView& pad) {
        return pad.gameplay && gamepads::Same(pad.identity, snapshot.padSetup.identity);
    });
    const auto training = sf4e::training::ReadView();
    // A replay the game plays, not for a video: its keys are Ember's, and training's own keys stay off.
    const auto& playback = snapshot.replays.playback;
    const bool replayKeys = playback.playback && !playback.exporting;
    sf4e::ui::SetPanelKey(snapshot.preferences.panelKey);
    // The panel's view, decided once before anything reads the input; every owner below reads it.
    const auto panel = sf4e::ui::CameraPanelFrame(sf4e::ui::OfferedViews(training.available, replayKeys, frame->ggpoSessionActive && frame->localFighter), training.available, focused, presentation, snapshot.preferences.trainingWidth);
    const auto menuShown = [&] { return sf4e::ui::MenuShown(presentation.Visible(), panel); };  // as shown at each use
    controllerNavigation.Update(snapshot.menuController, sf4e::input::ControllerMenuAvailable(snapshot.menuContext),
        menuShown() || s_trainingControls.Open(), !assigning && !(setup.active && (setup.mode == gamepads::SetupMode::Capture || targetIsGameplay)));
    ImGui::NewFrame();
    unsigned menuButtons = controllerNavigation.Buttons();
    // The menu self-test presses the menu's buttons itself, with the menu shown.
    if (sf4e::selftest::MenuFrame(shell.Navigation(), menuButtons) && !presentation.Visible() && presentation.Available()) presentation.Open("the menu self-test");
    sf4e::ui::SetMenuInput({menuButtons, ImGui::GetTime()});
    for (const auto& pad : snapshot.pads) if (pad.gameplay) sf4e::ui::SetMenuPromptBrand(snapshot.promptBrand, gamepads::NamesOf(pad.table));
    // The runtime fills the sample only while the pad can drive the menu; a frame it did not fill leaves the prompts as they were.
    if (snapshot.menuController.deviceType >= 0) sf4e::ui::SetMenuGlyphs(snapshot.menuController.deviceType,snapshot.menuController.menu,snapshot.promptBrand);
    if (presentation.Reopened()) shell.ShowPlay();
    // The game's battle log was opened from the Replays screen: Ember's menu
    // gets out of the way, and comes back on that screen when the replay
    // operation says the main menu is back (sf4e__ReplayStore.hxx).
    static std::uint64_t logOpensSeen = 0, returnsSeen = 0;
    if (snapshot.replays.logOpens != logOpensSeen) { logOpensSeen = snapshot.replays.logOpens; presentation.Close("the battle log opened"); }
    if (snapshot.replays.returns != returnsSeen) { returnsSeen = snapshot.replays.returns; presentation.Open("the battle log closed"); shell.ShowReplays(); }
    if (ImGui::IsKeyPressed(ImGuiKey_F10, false)) presentation.Toggle("F10");
    // Every overlay frame, since the training panel draws art with the menu
    // closed. Pump returns at once when nothing drew art since the last pump.
    if (s_selectionArt) s_selectionArt->Pump();
    // While the selection can be edited the lobby pick follows the edition rule
    // it plays by, so a room without Edition Select can be readied at once and
    // one with it brings back the fighter's own edition. While it is locked
    // (Training, a game) neither this nor the save below touches the edition,
    // so a rule that changes meanwhile is taken up when it can be edited again.
    if (pickEditable) {
        sf4e::OverlayPrefs::CharaPick lobby;
        sf4e::OverlayPrefs::FromConfirmed(lobby, lobbyConditions);
        if (sf4e::OverlayPrefs::FollowEditionRule(lobby, s_prefs.fighters, pickEditionSelect))
            sf4e::OverlayPrefs::ToConfirmed(lobbyConditions, lobby);
    }
    sf4e::overlay::FollowRandomFighter(snapshot, s_prefs, lobbyConditions, lobbyMenuCharaID, pickEditionSelect);
    // The game's own pictures behind the menu's pages (sf4e__MenuBackdrop.hxx): only
    // with the menu over the game's main menu and nothing played, watched or replayed.
    {
        sf4e::backdrop::Surface surface;
        surface.shellShown = presentation.Visible();
        surface.mainMenu = snapshot.menuContext == sf4e::input::MenuContext::MainMenu;
        surface.fighting = sf4e::netplay::Fighting(snapshot.session.match) || frame->ggpoSessionActive;
        surface.watching = snapshot.watchedGame.Active();
        surface.replaying = snapshot.replays.playback.playback || exporting;
        sf4e::menu_backdrop::Frame(surface, snapshot.preferences.menuArtwork, shell.Navigation().Screen(), s_selectionArt.get());
    }
    // Called back from Training (TRAINING_IN_ROOMS.md): the call is the
    // room's call owner's, published as the snapshot's trainingCall, and
    // this battle is called only while that call stands for it. The controls
    // close for the call and cannot open again under it. Go now is not read
    // here: its Enter and View are taken where they arrive and carried out by
    // the call's owner (common/TrainingCallInput.hxx); the banner only shows
    // its prompt while it can be pressed.
    const auto& call = snapshot.trainingCall;
    const bool called = training.available && training.leavingIn > 0 && call.Live() && call.generation == training.generation && training.leavingCall == call.serial;
    const bool inRoom = snapshot.session.room == sf4e::netplay::RoomState::Joined;
    // Training from a room counts as a fight this PC plays, until it is called back (FIGHT_CHAT.md):
    // Enter is Go now's then.
    const bool roomTraining = training.available && inRoom && !called;
    // Where fight chat finds the fight this frame (FightChatBox.hxx), keeping off the strip's panel the layers draw below.
    sf4e::ui::FightChatSeat chatSeat;
    chatSeat.fighting = frame->ggpoSessionActive || roomTraining; chatSeat.fighter = frame->localFighter || roomTraining; chatSeat.focused = focused;
    chatSeat.open = sf4e::overlay::FightChat().Open();
    chatSeat.clear = sf4e::ui::PassiveOverlayShown(menuShown(), s_trainingControls.Open(), sf4e::battlePause.Paused());
    const auto matchStrip = frame->ggpoSessionActive ? sf4e::overlay::MatchStripOf(status, snapshot.preferences) : sf4e::ui::MatchStripView();
    if (frame->ggpoSessionActive && snapshot.preferences.showMatchHud) chatSeat.strip = sf4e::ui::MatchStripGeometry(matchStrip).panel;
    if (presentation.Visible()) DrawApplicationHome(snapshot, status, chatSeat);
    else ConcealApplicationHome(snapshot, chatSeat);
    if (!presentation.Visible() && assigning) {
        sf4e::NetplayFacade::SubmitRuntimeCommand(sf4e::commands::Input{snapshot.session.generation, sf4e::input::Action::Cancel});
    }
    // The setter keeps only its first call, and the lookup asks the shell each time.
    // Before the HUD, the match meter and the hotkeys, which read the lab's settings.
    static bool trainingDirectorySet=false;
    if(!trainingDirectorySet) { sf4e::ui::SetTrainingDirectory(sf4e::netplay::SettingsStore::DefaultDirectory()); trainingDirectorySet=true; }
    // The meter in a match is a Practice match's own, or the player's choice
    // for a match they watch, in private rooms only; the runtime reads nothing
    // for it otherwise. The seat is the last tick's; the runtime observes a
    // match only after GGPO has synchronised, so it is settled by then.
    namespace meter = sf4e::match_frame_meter;
    const auto seat = frame->localFighter ? meter::Seat::Fighting : meter::Seat::Watching;
    sf4e::training::WatchMatches(meter::Watched(meter::Wanted(snapshot.preferences.matchFrameMeter, snapshot.practiceMatch, seat),
        snapshot.Room().serverOwned, snapshot.replays.meterShown));
    // How far back a held meter reaches and whether it starts over after a pause, as the Meter settings page chose.
    const auto meterOptions = sf4e::ui::TrainingMeterOptions();
    sf4e::training::SetMeterHistory(meterOptions.history, meterOptions.continuous);
    // The fighters' boxes are read only while Hitboxes is on and the HUD (F5) shows them.
    sf4e::training::ShowHitBoxes(meterOptions.hitboxes && trainingHud);
    // And the Data panel's readings while it shows.
    sf4e::training::ShowData(meterOptions.data && trainingHud);
    sf4e::training::KeepOilFull(meterOptions.oilFull);
    sf4e::ultra_music::Use(meterOptions.ultraMusic);
    trainingAvailable = training.available;
    // Every Training command goes through here. The player's own return to the
    // room (F10, "Back to room", the pad or the phone) goes through the game's
    // main menu, and Ember's menu comes back on the room there, as after a game.
    const sf4e::ui::TrainingSubmit submit = [](sf4e::training::Command command) {
        const bool taken = sf4e::training::Submit(command);
        if (taken && command.action == sf4e::training::Action::LeaveToRoom) presentation.ReopenWhenBack("back from Training");
        return taken;
    };
    sf4e::ui::ServeTrainingPhone(training, submit);
    const bool nativePaused = sf4e::battlePause.Paused();
    replayPlayback = replayKeys;
    watchingStream = snapshot.watchedGame.Active();
    if (focused && replayKeys && !menuShown() && !nativePaused && !ImGui::GetIO().WantTextInput && !ImGui::GetIO().KeyAlt)
        sf4e::overlay::SendReplayKeys(playback.session);
    if (!training.available || !focused) s_trainingControls.Close();
    // Taken every frame, in the order the pad asked, so a press from before
    // the lab was shown never acts later.
    const auto padEvents = s_trainingControls.Take();
    // Behind another window only the Xbox pad's View can go now (sf4e__Pad.cxx),
    // so the banner offers that one there; Enter needs the focus.
    const bool padBehind = !focused && snapshot.inputDevice.connected && snapshot.inputDevice.type == sf4e::input::PadXInput;
    const bool offerGoNow = called && (focused || padBehind) && !menuShown() && !nativePaused;
    if (called) s_trainingControls.Close();
    // Waiting in Training from a room: where the player stands there, and on
    // the call who sat down. The room is the snapshot's; the unread count is
    // the room screen's own.
    const auto trainingRoom = training.available && inRoom ? sf4e::ui::DescribeTrainingRoom(snapshot.Room(), shell.UnreadChat()) : sf4e::ui::TrainingRoomStatus{};
    const sf4e::ui::PanelMusic music{sf4e::overlay::MusicPanelView(snapshot.music, snapshot.preferences.music), [](const sf4e::music::Request& r) { return sf4e::NetplayFacade::SubmitRuntimeCommand(sf4e::commands::Music{r}); }};
    s_f10 = presentation.Available() ? sf4e::ui::F10Owner::Menu : trainingRoom.InRoom() ? sf4e::ui::F10Owner::RoomTraining : sf4e::ui::F10Owner::Game;
    // Training's keys and pad stay off during any replay, an export's too.
    if (focused && training.available && !playback.playback && !menuShown()) {
        // The pad drives the controls while they are open, through the same
        // adapter as the shell's menus; the prompts follow the device last used.
        if (!s_trainingControls.Open()) sf4e::ui::NoteMenuDevice(snapshot.menuController.buttons);
        sf4e::ui::SetTrainingPadButtons(snapshot.trainingButtons);
        for (const auto& pad : padEvents) {
            // Each is applied only under the owner it was pressed under, which
            // may have changed since the batch was taken.
            if (pad.generation != training.generation || !s_trainingControls.Current(pad)) continue;
            sf4e::ui::ApplyTrainingPadEvent(training, submit, s_trainingControls, pad, called);
        }
        // Record from rest on a recorded slot: the session asked about overwriting it, so the recordings open under the owner that press went down with.
        if (sf4e::input::TrainingControls::Token asked; sf4e::ui::TakeOverwriteAsk(training, asked) && !called) sf4e::ui::OpenTrainingRecordings(s_trainingControls, asked);
        if (ImGui::IsKeyPressed(ImGuiKey_F6, false) && !called) s_trainingControls.Toggle(focus); else if (sf4e::ui::TakeTrainingMusicOpen() && !called) s_trainingControls.Open(focus);
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false) && sf4e::ui::TrainingShortcuts().hud) trainingHud = !trainingHud;
        auto practice = [&](sf4e::training::Action action) {
            sf4e::training::Submit({action, training.generation});
        };
        sf4e::ui::TrainingHotkeys(training, submit, trainingRoom.InRoom() && !called);
        // Not under the call either: F7 could otherwise open the recordings there.
        if (sf4e::ui::TrainingPressesAct(s_trainingControls, called) && !ImGui::GetIO().WantTextInput) {
            // F7: standby, then record, then stop. From rest on a recorded
            // slot the session asks about overwriting it first (TakeOverwriteAsk).
            if (sf4e::ui::TrainingShortcuts().record && ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_F1 + sf4e::ui::TrainingRecordKey), false))
                sf4e::ui::TrainingRecordPress(training, sf4e::training::Submit, focus);
            if (sf4e::ui::TrainingShortcuts().play && ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_F1 + sf4e::ui::TrainingPlayKey), false))
                sf4e::ui::TrainingPlayPress(training, sf4e::training::Submit);
            // Escape leaves standby, keeps a recording, and stops a playback.
            if (training.mode != sf4e::training::Mode::Idle && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) practice(sf4e::training::Action::Interrupt);
        }
        // The controls opening, by any key, chip or pad, interrupt the same
        // way, once per opening.
        static bool controlsWereOpen = false;
        const bool controlsOpen = s_trainingControls.Open();
        if (controlsOpen && !controlsWereOpen) practice(sf4e::training::Action::Interrupt);
        controlsWereOpen = controlsOpen;
        // Start held alone towards the game's pause fills its bar (TrainingPad.hxx).
        if (!called) sf4e::ui::DrawTrainingHoldIndicator(s_trainingControls.StartHeld());
        if (s_trainingControls.Open()) {
            // Only what this frame's flyout forwards is read below.
            sf4e::ui::TakeForwardedMenuAction();
            sf4e::ui::DrawTrainingFlyout(training, submit, trainingRoom, snapshot.preferences.trainingWidth, music);
            sf4e::ui::DrawGameThemesFloat(true, true, true);
            if(sf4e::ui::TakeForwardedMenuAction().kind==sf4e::ui::MenuAction::Close) s_trainingControls.Close();
        }
    }
    sf4e::ui::DrawCameraPanel(panel, sf4e::netplay::SettingsStore::DefaultDirectory(), replayKeys, snapshot.replays, [&playback](sf4e::replaytransport::Command command) { sf4e::replayplayback::Submit(command, sf4e::replaytransport::Device::Pointer, playback.session); }, music);
    sf4e::ui::DrawGameThemesFloat(focused, !training.available && snapshot.session.match == sf4e::netplay::MatchState::None && !presentation.Visible());
    sf4e::ui::OverlayLayersView layers;
    layers.shellVisible = presentation.Visible(); layers.shellAvailable = presentation.Available(); layers.exporting = exporting;
    const bool trainingOpen = s_trainingControls.Open();
    // Live view hides the controls while it is held, so the passive HUD draws as with them shut.
    layers.trainingControlsOpen = trainingOpen && !sf4e::ui::TrainingLiveView(); layers.nativePaused = nativePaused;
    layers.focused = focused; layers.trainingHud = trainingHud;
    layers.matchActive = frame->ggpoSessionActive; layers.matchWaitsForMenu = snapshot.matchWaitsForMenu;
    layers.showMatchHud = snapshot.preferences.showMatchHud;
    layers.trainingRoom = trainingRoom;
    if (called && inRoom) layers.challenger = sf4e::ui::DescribeChallenger(snapshot.Room(), call);
    if (offerGoNow) layers.challenger.goNowGlyph = sf4e::ui::GoNowGlyph(focused ? sf4e::ui::MenuPromptDevice() : sf4e::input::PadXInput, sf4e::gamepads::BackFights(sf4e::ui::TrainingPadBackOn(), snapshot.trainingButtons.viewFights));
    layers.controllerWarning = snapshot.gameplayInputError; layers.captionShown = snapshot.replays.captionShown &&
        (exporting || snapshot.preferences.classEmblems); // a watched replay's plates are there for its classes
    layers.padHint = snapshot.padHint;
    if (snapshot.replays.captionShown)
        layers.caption = sf4e::ui::ExportCaptionViewOf(snapshot.replays.caption, snapshot.preferences.matchHudNameOffset);
    // The strip and the chip are timed on the process clock, as the hints below
    // are: ImGui's restarts with a device reset.
    static sf4e::ui::ReplayHudFeed replayHud;
    replayHud.Fill(layers.replay, snapshot.replays, replayKeys, GetTickCount64() / 1000.0);
    layers.replay.panelKey = snapshot.preferences.panelKey;
    layers.match = matchStrip;
    // "F10 or Start" for its first seconds each time it applies again, on the
    // process clock for the same reason as watchingHint below.
    static sf4e::ui::TimedHint shortcutHint(sf4e::ui::ShortcutHintSeconds);
    layers.shortcutHintAlpha = sf4e::ui::ShortcutHintAlpha(shortcutHint.Left(snapshot.preferences.showShortcutHint &&
        layers.shellAvailable && !layers.matchActive &&
        sf4e::ui::PassiveOverlayShown(layers.shellVisible, layers.trainingControlsOpen, layers.nativePaused), GetTickCount64() / 1000.0));
    const auto hud = sf4e::ui::DrawOverlayLayers(layers, training);
    if (hud.open && !called) s_trainingControls.Open(focus);
    if (hud.replay) sf4e::replayplayback::Submit(*hud.replay, sf4e::replaytransport::Device::Pointer, playback.session);
    // The hint's Replay options: the panel opens on its Replay tab, as its key does over a replay.
    if (hud.replayOptions) sf4e::ui::OpenReplayOptions();
    // Shown survives alt-tab and so do the pads; the cursor and keys are taken only with the focus.
    const bool shown = menuShown() || s_trainingControls.Open();
    const bool passive = sf4e::ui::PassiveOverlayShown(menuShown(), s_trainingControls.Open(), nativePaused);
    const bool fight = layers.matchActive && focused && passive;
    const bool visible = focused && shown;
    pointerCapture = focused && !visible && hud.pointer;
    // A Training table keeps its pointer for the F6 chip until a pad press.
    const bool table = frame->localFighter && snapshot.practiceMatch;
    // A game this PC only watches has no pointer to keep out of the picture:
    // the cursor stays shown and free, so it can leave for another monitor, and
    // no pad press hides it either.
    const bool watched = fight && snapshot.menuContext == sf4e::input::MenuContext::WatchedMatch;
    // A fought game hides it when it starts (HiddenPointer) and a pad press hides it anywhere
    // else Ember draws (PadPointer), shown again by the mouse moving.
    static sf4e::ui::HiddenPointer fightPointer;
    static sf4e::ui::PadPointer padPointer;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const auto at = ImGui::IsMousePosValid(&mouse) ? std::optional<sf4e::ui::HiddenPointer::Point>({mouse.x, mouse.y}) : std::nullopt;
    const bool fightHides = fightPointer.Hidden(fight && !table && !watched, at);
    const bool padHides = padPointer.Hidden(focused && !watched && snapshot.padHeld, at);
    const bool hideCursor = focused && (padHides || fightHides);
    if (watched) sf4e::ui::ShowFreeCursor();
    else sf4e::ui::SetOverlayCursorOwnership(visible || pointerCapture || hideCursor);
    if (hideCursor) ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    // This frame publishes the menu's part of the capture; the training controls' part is their own (CapturesInput).
    capture = focused && menuShown();
    s_menuPads.Publish(menuShown(), openRequest, panel.MusicSettings());
    static bool wasCapturing = false;
    const bool capturing = CapturesInput();
    if (wasCapturing && !capturing) { ImGui::GetIO().ClearInputKeys(); ImGui::GetIO().ClearInputMouse(); }
    wasCapturing = capturing;
    // Said when it changes, with the room: the shell's visibility decides
    // whether the pad reaches Ember's menu or the game's.
    static bool shellWasVisible = false;
    if (presentation.Visible() != shellWasVisible) {
        shellWasVisible = presentation.Visible();
        spdlog::info("Overlay: Ember menu {} ({}), room {}, match {}", shellWasVisible ? "shown" : "hidden", presentation.Why(),
            sf4e::input::RoomStateName(snapshot.session.room), sf4e::input::MatchStateName(snapshot.session.match));
    }
    // The native menu stays parked under a shown shell, focused or not; while the pad update
    // captures every button (the shell's capture, or behind another window, so an alt-tabbed
    // press cannot drive it); and while the owner pad still holds a press from the shell (MenuGuard).
    fMainMenu::bOverrideItemObserverState = (shown || controllerNavigation.MenuGuard() || sf4e::Pad::MenuInputBlocked())
        ? rMainMenu::MMIOS_TRANSITION : -1;
    // A Training table's match has no shared save and reset; the HUD says so.
    // A watched game says how to leave it, for its first seconds.
    // The hint outlives the ImGui context a DX9 reset recreates, whose clock
    // restarts, so it runs on the process clock.
    static sf4e::ui::TimedHint watchingHint(10);
    const bool watchingHintDue = watchingHint.Due(
        snapshot.menuContext == sf4e::input::MenuContext::WatchedMatch, GetTickCount64() / 1000.0);
    if (fight) {
        if (table)
            sf4e::ui::DrawMatchKeysNotice({"training.match.checkpoint_disabled", "training.match.end_hint"});
        else if (watchingHintDue) sf4e::ui::DrawMatchKeysNotice({"runtime.watching_hint"});
    }
    sf4e::OverlayPrefs::Data prefs = s_prefs;
    sf4e::OverlayPrefs::FromConfirmed(prefs.lobby, lobbyConditions); prefs.stageID = lobbyStageID;
    sf4e::OverlayPrefs::FromConfirmed(prefs.trainingDummy, trainingDummy);
    prefs.randomPool = lobbyRandomPool;
    // Every edit is remembered for the fighter it was made on (OverlayPrefs::Remember).
    if (pickEditable) sf4e::OverlayPrefs::Remember(prefs, pickEditionSelect);
    s_prefs = prefs;
    if (prefs != s_savedPrefs && sf4e::OverlayPrefs::Save(prefs)) s_savedPrefs = prefs;
    // An export takes its picture between the layers its video holds and
    // the rest of Ember, so the menu and the HUD are never in it.
    ImGui::Render();
    sf4e::ui::ExportPasses passes;
    sf4e::ui::SplitExportPasses(*ImGui::GetDrawData(), passes);
    if (passes.video.CmdListsCount) ImGui_ImplDX9_RenderDrawData(&passes.video);
    captureOnce();
    if (passes.rest.CmdListsCount) ImGui_ImplDX9_RenderDrawData(&passes.rest);

}
void Overlay::FreeOverlay() {
    NoteLifecycleThread("free");
    // After any frame still drawing has ended, so nothing it publishes
    // outlives the teardown.
    sf4e::ui::OverlayLifecycle::Change change(s_lifecycle);
    capture = false; pointerCapture = false; sf4e::overlay::FightChat().Offer(0);
    s_menuPads.Reset();
    trainingAvailable = false; replayPlayback = false; watchingStream = false;
    fMainMenu::bOverrideItemObserverState = -1;
    if (!ImGui::GetCurrentContext()) return;
    controllerNavigation.Reset();
    sf4e::ui::SetMenuArt(nullptr);
    // Its pictures are the art's textures, which go now.
    sf4e::menu_backdrop::ArtGone();
    s_selectionArt.reset();
    sf4e::overlay::ReleaseWatchedPicture();
    sf4e::overlay::ReleaseMusicPanelView();
    // The window no longer takes drops once Ember's hooks are gone.
    sf4e::platform::AcceptDroppedFiles(s_overlayWindow, false);
    sf4e::NetplayFacade::NoteGameWindow(nullptr);
    ImGui_ImplDX9_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext();
}
// ImGui's input queue is not thread-safe: the window messages that feed it
// must come on the thread that draws the overlay. Say once which threads
// those are, so a crash report shows whether they ever differ.
static void NoteMessageThread() {
    static std::atomic<bool> noted{false};
    const DWORD draw = s_drawThread.load();
    if (!draw || noted.exchange(true)) return;
    const DWORD messages = GetCurrentThreadId();
    if (messages == draw) spdlog::info("Overlay: window messages and drawing share thread {}", messages);
    else spdlog::warn("Overlay: window messages arrive on thread {} but the overlay draws on thread {}", messages, draw);
}
LRESULT WINAPI Overlay::OverlayWindowFunc(HWND window, UINT message, WPARAM w, LPARAM l) {
    NoteMessageThread();
    // The click that brings the game forward again must not press an Ember
    // row that is drawn under the pointer while the game is behind another window.
    static sf4e::ui::ActivationClickFilter activationClick;
    const sf4e::ui::OverlayLifecycle::Message handling(s_lifecycle);
    // Native display resets can pump activation messages after FreeOverlay and
    // before InitializeOverlay. Focus belongs to the window, not its ImGui
    // context: dropping reactivation here leaves F10/Start permanently gated.
    if (message == WM_ACTIVATEAPP) {
        focused = w != 0;
        if (!focused) {
            const auto training = sf4e::training::ReadView();
            // Standby is dropped and a recording kept (TrainingCommands.hxx keeps a place for it).
            sf4e::training::Submit({sf4e::training::Action::Interrupt, training.generation});
            capture = false; pointerCapture = false; sf4e::overlay::FightChat().Offer(0);
            activationClick.Reset();
            sf4e::ui::SetOverlayCursorOwnership(false);
            s_inputBridge.RequestClear();
            // The controls close with the focus, in the same step that ends
            // the focus period, so nothing sampled before can open them again.
            s_trainingControls.LoseFocus(); s_goNowKey.Reset();
        }
        else s_trainingControls.GainFocus();
    }
    if (message == WM_DROPFILES) {
        sf4e::NetplayFacade::HandReplayFiles(sf4e::platform::ReadDroppedFiles(reinterpret_cast<void*>(w)));
        return 1;
    }
    if (!ImGui::GetCurrentContext()) return 0;
    if (activationClick.Swallow(message, l)) return 0;
    // Go now's Enter on the Training call: decided here, once, before Ember's
    // menu or the game sees it, for the call that stands now. Taken, it is
    // the call's alone; otherwise it goes on as any key does.
    if (s_goNowKey.Take(message, w, l, sf4e::input::TrainingGoNow(), focused && !CapturesInput() && !sf4e::battlePause.Paused())) return 1;
    if (sf4e::overlay::FightChat().TakeMessage(message, w, l, focused && !CapturesInput())) return 1;
    const auto handled = sf4e::ui::HandleOverlayMessage(window, message, w, l, CapturesInput(), s_f10, pointerCapture);
    return sf4e::overlay::KeepsKeyFromGame(message, w, l, {replayPlayback, watchingStream, trainingAvailable}) ? 1 : handled;
}
