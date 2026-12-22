#include <memory>
#include <vector>

#include <windows.h>
#include <KnownFolders.h>
#include <ShlObj.h>
#include <Shlwapi.h>
#include <strsafe.h>

#include <detours/detours.h>

#include "spdlog/spdlog.h"
#include "spdlog/async.h"
#include "spdlog/sinks/rotating_file_sink.h"
#include "spdlog/sinks/wincolor_sink.h"

#include "../Dimps/Dimps__Eva.hxx"
#include "../Dimps/Dimps__Platform.hxx"
#include "sf4e.hxx"
#include "sf4e__CrashDiagnostics.hxx"
#include "sf4e__Game.hxx"
#include "sf4e__BattleLoad.hxx"
#include "sf4e__Game__Battle.hxx"
#include "BuildIdentity.hxx"
#include "sf4e__Platform.hxx"
#include "../training/RemoteServer.hxx"
#include "../training/TrainingRuntime.hxx"
#include "sf4e__Borderless.hxx"
#include "sf4e__FullscreenFit.hxx"
#include "sf4e__Dxvk.hxx"
#include "sf4e__SelfTest.hxx"
#include "sf4e__StartupLog.hxx"
#include "../platform/ModulePin.hxx"
#include "sf4e__RenderStream.hxx"
#include "sf4e__ReplayCapture.hxx"
#include "sf4e__UserApp.hxx"
#include "sf4e__Overlay.hxx"
#include "sf4e__OverlayPrefs.hxx"
#include "sf4e__Gamepads.hxx"
#include "sf4e__NetplayFacade.hxx"
#include "sf4e__Pad.hxx"
#include "../common/sf4e__PacingController.hxx"
#include "../common/sf4e__RollbackDiagnostics.hxx"
#include "../common/FrameShiftMailbox.hxx"
#include "../common/EnvFlag.hxx"
#include "../common/GameDisplayConfig.hxx"
#include "../common/FrameRateWindow.hxx"

namespace rPlatform = Dimps::Platform;
using rD3D = rPlatform::D3D;
using rGFxApp = rPlatform::GFxApp;
using rMain = rPlatform::Main;
using rSound = rPlatform::Sound;

namespace fPlatform = sf4e::Platform;
using fD3D = fPlatform::D3D;
using fGFxApp = fPlatform::GFxApp;
using fMain = fPlatform::Main;
using fUserApp = sf4e::UserApp;
using fSound = fPlatform::Sound;

template <int N>
using fSoundObjectPoolEntry = fPlatform::SoundObjectPoolEntry<N>;

template <int N>
using fSoundObjectPool = fPlatform::SoundObjectPool<N>;

bool fSound::bAllowNewPlayers = true;

unsigned long long fPlatform::AsyncLogDropped() {
    const auto pool = spdlog::thread_pool();
    return pool ? pool->overrun_counter() : 0;
}

void fPlatform::Install() {
    D3D::Install();
    Main::Install();
    Sound::Install();
}

void fD3D::Install() {
    sf4e::dxvk::Install();
    void (fD3D:: * _fDestroy)() = &fD3D::Destroy;
    DWORD(fD3D:: * _fReset)() = &fD3D::Reset;
    void(fD3D:: * _fRunScene_Render)(rPlatform::CommandBuffer*) = &fD3D::RunScene_Render;
    int(fD3D:: * _fLimitFrame)(float) = &fD3D::LimitFrame;
    void(fD3D:: * _fBuildPresentParameters)() = &fD3D::BuildPresentParameters;
    DWORD(fD3D:: * _fCreateDevice)() = &fD3D::CreateDevice;
    DetourAttach((PVOID*)&rD3D::privateMethods.Destroy, *(PVOID*)&_fDestroy);
    DetourAttach((PVOID*)&rD3D::privateMethods.Reset, *(PVOID*)&_fReset);
    DetourAttach((PVOID*)&rD3D::privateMethods.RunScene_Render, *(PVOID*)&_fRunScene_Render);
    DetourAttach((PVOID*)&rD3D::privateMethods.LimitFrame, *(PVOID*)&_fLimitFrame);
    DetourAttach((PVOID*)&rD3D::privateMethods.BuildPresentParameters, *(PVOID*)&_fBuildPresentParameters);
    DetourAttach((PVOID*)&rD3D::privateMethods.CreateDevice, *(PVOID*)&_fCreateDevice);
}

namespace {
// A rollback restore takes effect elements from the effect engine's pools and
// faults inside the game when the element pool is full (EMBER-77). The pools
// are fields of one static object, so their counts have fixed addresses the
// crash record can read at any fault. They read 0/0 when not made yet or
// already freed at shutdown.
void WatchEffectPools() {
    using Dimps::Eva::EmEffectManager;
    static const char* const names[EmEffectManager::PK_COUNT] = { "effects", "effect nodes", "effect elements" };
    EmEffectManager* effects = EmEffectManager::staticVars.Instance;
    sf4e::crash::PoolWatch pools[EmEffectManager::PK_COUNT];
    for (int i = 0; i < EmEffectManager::PK_COUNT; ++i)
        pools[i] = { names[i], &effects->pools[i].used, &effects->pools[i].capacity, &effects->pools[i].peak };
    sf4e::crash::WatchPools(pools, EmEffectManager::PK_COUNT);
}

// The pacing tick's request and the limiter's applied shift. Reset fences a
// limiter call already in its spin (FrameShiftMailbox).
sf4e::pacing::FrameShiftMailbox s_frameShift;

// Present interval the game asked for when it was last forced; 0 when never.
// The first device is created before logging starts, so Main::Initialize
// reports it once the log is up.
DWORD s_vsyncForcedFrom = 0;

void LogVSyncForced() {
    if (s_vsyncForcedFrom) {
        spdlog::info("Display: VSync forced off (game setting asked for interval {:#x})", s_vsyncForcedFrom);
    }
}

// The game's render thread draws a frame behind the simulation; with the
// player's Faster display on, Ember runs the game with it off. Applied to the
// startup parameters just before the game copies them into Main
// (ApplyStartupParams), so every part of the game that reads the flag sees
// the same value all session, as with RenderingThread=OFF in config.ini.
// StartHelper loaded the preferences before that. The player's file keeps its
// own value (WriteDisplayConfig), as Borderless's mode is.
sf4e::gameconfig::DisplayConfigOverrides s_display;

void LogRenderingThread() {
    if (s_display.renderingThread.Applied()) spdlog::info("Display: {}", s_display.renderingThread.Describe());
}

// Holds the calling thread in the multithreaded COM apartment for its scope.
// Only a successful call (S_OK, or S_FALSE when the thread already was in it)
// takes a reference, and only that reference is released.
class MultithreadedApartment {
public:
    MultithreadedApartment() : result_(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~MultithreadedApartment() { if (result_ == S_OK || result_ == S_FALSE) CoUninitialize(); }
    MultithreadedApartment(const MultithreadedApartment&) = delete;
    MultithreadedApartment& operator=(const MultithreadedApartment&) = delete;
    HRESULT Result() const { return result_; }
private:
    HRESULT result_;
};

// Dev check for the limiter hook: SF4E_PACING_TEST_SHIFT_MS (2, -2, or 0 for a
// baseline) replaces every pacing request with that shift and logs the
// measured frame every 600 frames. Nothing reaches the pacing controller.
struct LimiterTest {
    bool enabled = false;
    double shiftMs = 0.0;
    int frames = 0;
    double frameMs = 0.0, appliedMs = 0.0;

    void Record(double measuredFrameMs, double measuredAppliedMs) {
        frameMs += measuredFrameMs;
        appliedMs += measuredAppliedMs;
        if (++frames < 600) return;
        spdlog::info("PacingTest: shift={:.2f}ms frames={} meanFrameMs={:.3f} fps={:.2f} appliedMs={:.1f}",
            shiftMs, frames, frameMs / frames, 1000.0 * frames / frameMs, appliedMs);
        frames = 0;
        frameMs = appliedMs = 0.0;
    }
};

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

// Sleeps on a high-resolution waitable timer, only with SF4E_LIMITER_SLEEP=1
// until frame-time captures show a late wake never costs a frame. Otherwise,
// or where that timer is missing (older Windows, some Wine builds), it returns
// at once and the game's limiter spins the whole slack as before.
bool LimiterSleepEnabled() {
    static const bool enabled = sf4e::EnvFlag("SF4E_LIMITER_SLEEP");
    return enabled;
}

void SleepBeforeLimiter(double ms) {
    if (ms <= 0.0 || !LimiterSleepEnabled()) return;
    thread_local HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr,
        CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) return;
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG)(ms * 10000.0); // relative, in 100 ns units
    if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
        WaitForSingleObject(timer, (DWORD)ms + 5);
}

// The counter frequency is fixed at boot, so it is read once.
double QpcTickMs() {
    static const double tickMs = [] {
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        return 1000.0 / (double)frequency.QuadPart;
    }();
    return tickMs;
}

// One line a minute with the frame rate the player saw, for field reports.
void NoteFrame(unsigned long long previousExit, unsigned long long exit, float periodSeconds) {
    static sf4e::pacing::FrameRateWindow window;
    sf4e::pacing::FrameRateSummary minute;
    if (!previousExit || exit <= previousExit) return;
    if (window.Add((double)(exit - previousExit) * QpcTickMs(), periodSeconds * 1000.0, minute)) {
        spdlog::info("Frame rate: {:.2f} fps over {:.0f} s, {} of {} frames late (over {:.1f} ms), longest {:.1f} ms; render thread {}",
            minute.fps, minute.seconds, minute.late, minute.frames, minute.lateMs, minute.longestMs,
            s_display.renderingThread.RenderThread() ? "on" : "off");
    }
}

LimiterTest& Test() {
    static LimiterTest test = [] {
        LimiterTest t;
        char value[16] = {};
        const DWORD length = GetEnvironmentVariableA("SF4E_PACING_TEST_SHIFT_MS", value, sizeof(value));
        if (length > 0 && length < sizeof(value)) {
            t.enabled = true;
            t.shiftMs = atof(value);
            spdlog::warn("PacingTest: shifting every frame by {:.2f} ms; netplay pacing is off", t.shiftMs);
        }
        return t;
    }();
    return test;
}
}

void fD3D::RequestFrameShift(double ms) {
    s_frameShift.Request((int)(ms * 1000.0));
}

double fD3D::TakeAppliedShift() {
    return s_frameShift.TakeApplied() / 1000.0;
}

void fD3D::CancelFrameShift() {
    s_frameShift.Reset();
}

int fD3D::LimitFrame(float frameDelta) {
    // With the game's rendering thread on, a scene is replayed a pass after it was recorded, while the
    // game thread simulates the next step, so the newest boxes were a frame ahead of the fighters. The
    // thread is between two replays here: the game thread waited for this pass's replay to end before it
    // presented (0x77CDFC) and starts the next only in the next pass (0x77CDDD).
    sf4e::training::PicturePresented();
    sf4e::battleload::Tick();
    const unsigned long long previousExit = *rD3D::GetLastLimiterExit(this);
    // A fast export (sf4e__ReplayCapture.hxx: Fast) plays as fast as the
    // encoder takes its pictures, which holds the game (VideoLink.cxx: Send);
    // SF4E_EXPORT_SPEED=N caps it at N times the game's own speed instead.
    static const double exportSpeed = [] {
        char value[16] = {};
        const DWORD length = GetEnvironmentVariableA("SF4E_EXPORT_SPEED", value, sizeof(value));
        const double speed = length > 0 && length < sizeof(value) ? atof(value) : 0.0;
        if (speed > 1.0) spdlog::info("Video: fast exports capped at {:.2f} times the game's speed", speed);
        return speed > 1.0 ? speed : 100.0;
    }();
    if (sf4e::replaycapture::Fast()) {
        // Every frame drawn, none skipped: with a period shorter than any
        // frame takes, each would count as late, and the limiter would skip
        // drawing to catch up, so the video would lose pictures its sound has.
        float* period = rD3D::GetFramePeriodSeconds(this);
        const float saved = *period;
        *period = (float)(saved / exportSpeed);
        *rD3D::GetLimiterLateness(this) = 0.0f;
        (this->*rD3D::privateMethods.LimitFrame)(frameDelta);
        if (*period == (float)(saved / exportSpeed)) *period = saved;
        *rD3D::GetLimiterLateness(this) = 0.0f;
        *rD3D::GetLimiterSkips(this) = 0;
        NoteFrame(previousExit, *rD3D::GetLastLimiterExit(this), (float)(saved / exportSpeed));
        return 0;
    }
    const int result = LimitPacedFrame(frameDelta);
    NoteFrame(previousExit, *rD3D::GetLastLimiterExit(this), *rD3D::GetFramePeriodSeconds(this));
    return result;
}

// The limiter waits until one period after its own previous exit, so a wait
// anywhere else in the frame only eats into that spin and the frame rate never
// changes. Rift pacing therefore moves the limiter's period for one frame.
int fD3D::LimitPacedFrame(float frameDelta) {
    LimiterTest& test = Test();
    const auto taken = s_frameShift.Take();
    const double shiftMs = test.enabled ? test.shiftMs : taken.requestUs / 1000.0;
    float* period = rD3D::GetFramePeriodSeconds(this);
    const float savedPeriod = *period;
    // The first call has no previous exit to measure from.
    const unsigned long long previousExit = *rD3D::GetLastLimiterExit(this);
    // From here to the end of the game's spin is the frame's spare time.
    sf4e::diag::ScopedTimer wait(sf4e::diag::OP_LIMITER_WAIT);
    // With no shift to apply and no sleep, the frame is the game's own: skip
    // the clock read, as before the mailbox.
    const bool shifted = shiftMs != 0.0 || test.enabled;
    if (savedPeriod <= 0.0f || previousExit == 0 || (!shifted && !LimiterSleepEnabled())) {
        return (this->*rD3D::privateMethods.LimitFrame)(frameDelta);
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    const double tickMs = QpcTickMs();
    const double periodMs = savedPeriod * 1000.0;
    const double elapsedMs = (double)(long long)(now.QuadPart - previousExit) * tickMs;
    const double targetPeriodMs = shifted ? sf4e::pacing::ShiftedPeriodMs(periodMs, elapsedMs, shiftMs) : periodMs;
    const float shiftedPeriod = (float)(targetPeriodMs / 1000.0);
    if (shifted) *period = shiftedPeriod;
    SleepBeforeLimiter(sf4e::pacing::LimiterSleepMs(targetPeriodMs, elapsedMs));
    const int result = (this->*rD3D::privateMethods.LimitFrame)(frameDelta);
    if (!shifted) return result;
    // A display-settings change made meanwhile wins over the restore.
    if (*period == shiftedPeriod) {
        *period = savedPeriod;
    }
    const double frameMs = (double)(long long)(*rD3D::GetLastLimiterExit(this) - previousExit) * tickMs;
    const double appliedMs = sf4e::pacing::AppliedShiftMs(periodMs, frameMs, shiftMs);
    if (test.enabled) {
        test.Record(frameMs, appliedMs);
    }
    else {
        s_frameShift.Complete(taken.generation, (int)(appliedMs * 1000.0));
    }
    return result;
}

// Builds the present parameters for device creation and every Reset, so this
// is the one place VSync takes effect. It is forced off: with VSync on, Present
// waits for a vblank, so a pacing shift of a few milliseconds costs a whole
// refresh and the controller overcorrects. It also adds input latency.
void fD3D::BuildPresentParameters() {
    sf4e::borderless::BeforePresentParameters(this, rMain::staticMethods.GetSingleton(), s_display.borderless);
    (this->*rD3D::privateMethods.BuildPresentParameters)();
    D3DPRESENT_PARAMETERS* parameters = rD3D::GetPresentParameters(this);
    // A file picker would stay behind a game that owns the screen.
    sf4e::NetplayFacade::NoteExclusiveFullScreen(!parameters->Windowed);
    if (parameters->PresentationInterval != D3DPRESENT_INTERVAL_IMMEDIATE) {
        s_vsyncForcedFrom = parameters->PresentationInterval;
        parameters->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        LogVSyncForced();
    }
    sf4e::fullscreenfit::AfterPresentParameters(this, *parameters);
}

DWORD fD3D::CreateDevice() {
    DWORD out = (this->*rD3D::privateMethods.CreateDevice)();
    // DXVK made the Direct3D but not the device: once more on the system's.
    if (IDirect3D9* system = sf4e::dxvk::SystemAfterFailedDevice(lpD3D, static_cast<long>(out))) {
        lpD3D = system;
        if (adapterOrdinal >= system->GetAdapterCount()) adapterOrdinal = 0;
        out = (this->*rD3D::privateMethods.CreateDevice)();
    }
    if (out == 0) sf4e::fullscreenfit::AfterDevice(this);
    return out;
}

void fD3D::RunScene_Render(rPlatform::CommandBuffer* sceneCommandList) {
    if (sf4e::RenderStream::Check(sceneCommandList)) (this->*rD3D::privateMethods.RunScene_Render)(sceneCommandList);
    // An export is the game's picture with only the layers Ember draws for
    // its video, its caption and the frame meter: the overlay draws those,
    // the picture is taken, and then the rest of Ember, so its menu and HUD
    // never reach the video (sf4e__Overlay.hxx: DrawOverlay).
    IDirect3DDevice9* const device = lpD3DDevice;
    Overlay::DrawOverlay([device] { sf4e::replaycapture::Frame(device); sf4e::selftest::Picture(device); });
    sf4e::fullscreenfit::Show(this);
}

void fD3D::Destroy() {
    sf4e::training::remote::Stop();  // its threads must be over before the process ends
    sf4e::replaycapture::Release();
    sf4e::selftest::ReleasePictures();
    Overlay::FreeOverlay();
    sf4e::fullscreenfit::BeforeRelease();
    (this->*rD3D::privateMethods.Destroy)();
}

DWORD fD3D::Reset() {
    // Field logs: the largest free block of the 2 GB address space falls with the number of device
    // resets in a battle. Three samples say whose share that is: before anything is freed, after
    // the game's own reset, and after Ember's overlay is back.
    sf4e::crash::NoteMatchBoundary("device_reset_begin");
    sf4e::replaycapture::Release();
    sf4e::selftest::ReleasePictures();
    Overlay::FreeOverlay();
    sf4e::fullscreenfit::BeforeRelease();
    DWORD out = (this->*rD3D::privateMethods.Reset)();
    // A failed Reset (0x7725B0) has released the targets and left +0x184 at 0.
    if (out == 0) sf4e::fullscreenfit::AfterDevice(this);
    sf4e::crash::NoteMatchBoundary("device_reset_game");
    sf4e::replaycapture::Resume(lpD3DDevice);
    Overlay::InitializeOverlay(
        (*rMain::GetWindowData(rMain::staticMethods.GetSingleton()))->hWnd,
        Dimps::Platform::D3D::staticMethods.GetSingleton()->lpD3DDevice
    );
    sf4e::crash::NoteMatchBoundary("device_reset_end");
    return out;
}

static_assert(sizeof(Dimps::Eva::IEmSpriteAction) == 0x260, "the pool's slot stride (0x6EE9A0)");
static_assert(NUM_GFX_ACTIONS == sf4e::gfx::MaxActions, "memento slots");

void fGFxApp::RecordToAdditionalMemento(rGFxApp* a, AdditionalMemento& m) {
    const auto* actionPool = rGFxApp::GetActionPool(a);
    if (!sf4e::gfx::Capture(*actionPool, m.pool)) {
        spdlog::error("GFx memento: action pool max={} used={} does not fit the memento", actionPool->max, actionPool->used);
        sf4e::Game::MementoFailure::record = true;
        return;
    }
    for (std::uint32_t i = 0; i < m.pool.max; i++)
        if (m.pool.inUse[i]) sf4e::Eva::IEmSpriteAction::RecordToAdditionalMemento(&actionPool->raw[i], m.actions[i]);
}

void fGFxApp::RestoreFromAdditionalMemento(rGFxApp* a, const AdditionalMemento& m) {
    auto* actionPool = rGFxApp::GetActionPool(a);
    if (!sf4e::gfx::Fits(*actionPool, m.pool)) {
        spdlog::error("GFx memento: saved action pool (max={} used={}) does not fit the live one (max={} used={})",
            m.pool.max, m.pool.used, actionPool->max, actionPool->used);
        sf4e::Game::MementoFailure::restore = true;
        return;
    }
    sf4e::gfx::Apply(*actionPool, m.pool);
    for (std::uint32_t i = 0; i < m.pool.max; i++)
        if (m.pool.inUse[i]) sf4e::Eva::IEmSpriteAction::RestoreFromAdditionalMemento(&actionPool->raw[i], m.actions[i]);
}

void fMain::Install() {
    int (fMain:: * _fInitialize)(void*, void*, void*) = &fMain::Initialize;
    void (fMain:: * _fDestroy)() = &fMain::Destroy;
    void (fMain:: * _fWriteDisplayConfig)() = &fMain::WriteDisplayConfig;
    int (fMain:: * _fApplyStartupParams)(void*) = &fMain::ApplyStartupParams;
    DetourAttach((PVOID*)&rMain::publicMethods.Initialize, *(PVOID*)&_fInitialize);
    DetourAttach((PVOID*)&rMain::privateMethods.ApplyStartupParams, *(PVOID*)&_fApplyStartupParams);
    DetourAttach((PVOID*)&rMain::publicMethods.Destroy, *(PVOID*)&_fDestroy);
    DetourAttach((PVOID*)&rMain::privateMethods.WriteDisplayConfig, *(PVOID*)&_fWriteDisplayConfig);
    DetourAttach((PVOID*)&rMain::staticMethods.RunWindowFunc, &RunWindowFunc);
}

int fMain::Initialize(void* a, void* b, void* c) {
	// The game builds this singleton on first use and marks it built before
	// its constructor has run. A focus change while a loading thread was in
	// that constructor made the window procedure enter a lock that was still
	// zeroed. Build it here, while this is the only game thread.
	rMain::staticMethods.GetFocusStateSingleton();
	// This hook is outside DllMain: worker creation and named-pipe IPC are safe.
	sf4e::NetplayFacade::StartHelper();
	// XAudio2_7.dll reports that it can unload while an engine is alive, so a COM
	// cleanup sweep can free it under the game's sound thread (seen in EMBER-110,
	// -114 and -116). Pin it before the game's Main::Initialize creates the
	// engine. Logged through StartupLog: Sidecar's logger does not exist yet.
	if (const HMODULE audio = sf4e::platform::PinSystemModule(L"XAudio2_7.dll"))
		sf4e::StartupLog::Log(spdlog::level::info, fmt::format("Audio: XAudio2_7.dll pinned at {}", static_cast<void*>(audio)));
	else
		sf4e::StartupLog::Log(spdlog::level::warn, fmt::format("Audio: XAudio2_7.dll could not be pinned (error {})", GetLastError()));
	// Order matters: Main::Initialize (0x77E3E0) asks for the multithreaded
	// apartment and gives up with -3 when its CoInitializeEx returns
	// RPC_E_CHANGED_MODE, and SDL's Windows backends, started by
	// Gamepads::Start, join whichever apartment the thread is already in. So
	// the thread enters the multithreaded apartment before both. This scope's
	// reference ends when Initialize returns; the game's own reference, released
	// in Main::Destroy (0x77E6C0), keeps the apartment for the session.
	const MultithreadedApartment apartment;
	// The layouts and setups StartHelper read, not a second read of the settings.
	const auto started = sf4e::NetplayFacade::GetRuntimeSnapshotShared();
	sf4e::Gamepads::Start(started->preferences.buttonLayouts, started->preferences.controllerMappings);
    if (sf4e::hSyncEvent != NULL) {
        SetEvent(sf4e::hSyncEvent);
        CloseHandle(sf4e::hSyncEvent);
        sf4e::hSyncEvent = NULL;
    }

    int rval = (this->*(rMain::publicMethods.Initialize))(a, b, c);

    BOOL hasConsole = false;
    if (sf4e::args.bShowConsole) {
        hasConsole = AllocConsole();
        if (!hasConsole) {
            MessageBox(NULL, TEXT("Could not allocate console!"), NULL, MB_OK);
        }
    }

    // Set up spdlog
    PWSTR path;
    HRESULT queryResult = SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, NULL, &path);
    if (queryResult == S_OK) {
        try
        {
            wchar_t logpath[MAX_PATH];
            PathCombineW(logpath, path, L"sf4e/logs/sf4e.log");
            int max_size = 1048576 * 5; // 5MB
            int max_files = 10;

            std::vector<spdlog::sink_ptr> sinks;
            // A log file that cannot be opened or rotated (read-only, or held
            // open elsewhere) must not stop the game: play on without it, with
            // the crash ring and crash capture still in place.
            std::string fileError;
            try {
                sinks.push_back(std::shared_ptr<spdlog::sinks::rotating_file_sink_mt>(
                    new spdlog::sinks::rotating_file_sink_mt(logpath, max_size, max_files, true)
                ));
            }
            catch (const spdlog::spdlog_ex& ex) {
                fileError = ex.what();
            }
            if (hasConsole) {
                sinks.push_back(std::shared_ptr<spdlog::sinks::wincolor_stdout_sink_mt>(
                    new spdlog::sinks::wincolor_stdout_sink_mt()
                ));
            }
            sinks.push_back(sf4e::crash::RingSink());
            spdlog::init_thread_pool(8192, 1); // one worker: the ring sink relies on it
            std::shared_ptr<spdlog::logger> logger(new spdlog::async_logger("sf4e", sinks.begin(), sinks.end(),
                spdlog::thread_pool(), spdlog::async_overflow_policy::overrun_oldest));
            spdlog::set_default_logger(logger);
            spdlog::flush_on(spdlog::level::info);
            spdlog::info("Welcome to sf4e");
            spdlog::info("Sidecar build: revision={}", SF4E_SOURCE_REVISION);
            if (!fileError.empty()) spdlog::error("sf4e.log is unavailable, so this session is not written to it: {}", fileError);
            wchar_t logsDirectory[MAX_PATH];
            PathCombineW(logsDirectory, path, L"sf4e/logs");
            sf4e::crash::Install(logsDirectory);
            sf4e::crash::WatchGameExit();
            WatchEffectPools();
            LogVSyncForced();
            LogRenderingThread();
            sf4e::StartupLog::Flush();
            spdlog::info("Sidecar logging initialized; install hooks are active");
            spdlog::info("{}", Game::Battle::MatchReplayListNote());
            Pad::Keyboards::LogFirstScan();
        }
        catch (const spdlog::spdlog_ex& ex)
        {
            MessageBoxA(NULL, ex.what(), NULL, MB_OK);
        }
    }
    else {
        MessageBox(NULL, TEXT("Could not get appdata path for logs!"), NULL, MB_OK);
    }
    CoTaskMemFree(path);
    if (apartment.Result() != S_OK && apartment.Result() != S_FALSE)
        spdlog::warn("COM: the game thread could not enter the multithreaded apartment before Main::Initialize ({:#010x})",
            static_cast<unsigned long>(apartment.Result()));

    if (rval != 0) {
        // The game failed to initialize and ends after this returns: it has no device to draw on.
        spdlog::critical("Game initialization failed ({}); the overlay is not started", rval);
        return rval;
    }
    sf4e::Gamepads::LogInventory();
    Overlay::InitializeOverlay(
        (*rMain::GetWindowData(rMain::staticMethods.GetSingleton()))->hWnd,
        Dimps::Platform::D3D::staticMethods.GetSingleton()->lpD3DDevice
    );

    sf4e::NetplayFacade::NotifyGameReady();

    return rval;
}

int fMain::ApplyStartupParams(void* params) {
    const auto snapshot = sf4e::NetplayFacade::GetRuntimeSnapshotShared();
    sf4e::borderless::Choose(snapshot->preferences.borderless);
    sf4e::fullscreenfit::Choose(snapshot->preferences.fullscreenActualSize);
    sf4e::dxvk::Choose(snapshot->preferences.dxvk);
    bool fasterDisplay = snapshot->preferences.fasterDisplay;
#ifdef SF4E_SELFTEST
    // A self-test run with SF4E_SELFTEST_RENDER_THREAD=1 draws on the game's rendering thread, as a player with
    // Faster display off and RenderingThread=ON in config.ini does.
    if (sf4e::selftest::Environment(L"SF4E_SELFTEST_RENDER_THREAD") == L"1") { fasterDisplay = false; *rMain::StartupRenderingThread(params) = 1; }
#endif
    const int result = s_display.renderingThread.ApplyThenStart(fasterDisplay,
        *rMain::StartupRenderingThread(params),
        [&] { return (this->*rMain::privateMethods.ApplyStartupParams)(params); });
    // On its rendering thread the game replays a scene a pass after the step that recorded it.
    sf4e::training::ReplayPicturesLate(s_display.renderingThread.RenderThread());
    return result;
}

void fMain::Destroy() {
    fUserApp::ShutdownNetplay(true);
	sf4e::NetplayFacade::StopHelper();

    (this->*rMain::publicMethods.Destroy)();
	sf4e::OverlayPrefs::StopPersistence();
	sf4e::Gamepads::Shutdown();
    spdlog::shutdown();
}

void fMain::WriteDisplayConfig() {
    auto& display = *rMain::GetDisplay(this);
    s_display.WriteRequested(*rMain::GetRenderingThread(this), sf4e::borderless::ModeOf(display),
        [&](const sf4e::gameconfig::DisplayMode& mode) { sf4e::borderless::PutMode(mode, display); },
        [this] { (this->*rMain::privateMethods.WriteDisplayConfig)(); });
}

void WINAPI fMain::RunWindowFunc(rMain* lpMain, HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (sf4e::borderless::WindowMessage(hwnd, uMsg, wParam, lParam)) return;
    // The overlay is done with the message before the game's procedure runs,
    // which can update and draw a whole frame (WM_TIMER while the window is
    // dragged or sized) and so reach DrawOverlay from in here.
    if (Overlay::OverlayWindowFunc(hwnd, uMsg, wParam, lParam)) {
        return;
    }
    rMain::staticMethods.RunWindowFunc(lpMain, hwnd, uMsg, wParam, lParam);
}


void fSound::Install() {
    DetourAttach((PVOID*)&rSound::staticMethods.GetNewPlayerHandle, &GetNewPlayerHandle);
}

uint32_t fSound::GetNewPlayerHandle() {
    if (!bAllowNewPlayers) {
        return 0xffffffff;
    }

    return rSound::staticMethods.GetNewPlayerHandle();
}
