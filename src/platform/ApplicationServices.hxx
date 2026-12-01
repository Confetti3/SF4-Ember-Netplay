#pragma once
#include "../launcher/update/github_release_client.hxx"
#include "../common/NetworkNat.hxx"
#include "../common/NetworkRoute.hxx"
#include "../common/SteamId.hxx"
#include "Links.hxx"
#include "ReportWorkflow.hxx"
#include "UpdatePolicy.hxx"
#include <functional>
#include <memory>
#include <string>
#include <chrono>
#include <condition_variable>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>
#include <atomic>
#include "FilePicker.hxx"

namespace sf4e { namespace platform {
// SwitchUpdateChannel saves the channel ApplicationServices::SwitchUpdateChannel
// names, then checks for an update on it. OpenLink opens a link of Links
// (Links.hxx) in the browser; only ApplicationServices::OpenLink starts it.
// OpenReplayFolder opens the game's replay archive (the folder the services
// were made with) in Explorer, and ShowReplayFile the folder that holds the
// archived replay the request names; only a folder of the archive is opened.
// LaunchUpdateCheck is the check the game makes once per launch when its
// UpdatePolicy allows (ApplicationServices::RequestLaunchCheck). UpdateNow opens
// the Launcher's Updates window with the offer the player accepted,
// SkipUpdate records that they skipped it, and UpdateLater that they put it
// off. OpenSteamProfile opens a member's
// Steam profile page in the browser; only OpenSteamProfilePage starts it, with a SteamId.
// PickReplays opens the Windows file picker over the game's window, in the
// Downloads folder, for replay and set pack files. It runs on a thread of its
// own, not the worker, so reports, updates and diagnostics go on while it is
// open; what was picked is taken with Picker().Take() (nothing for a cancel).
enum class ServiceAction { None, CheckUpdates, SwitchUpdateChannel, ExportDiagnostics, InstallUpdate, OpenRecovery, OpenLink, OpenReplayFolder, ShowReplayFile, OpenSteamProfile,
    PrepareProblemReport, PrepareCrashReport, SendReport, CancelReport, ReportCrash, LaunchUpdateCheck, UpdateNow, SkipUpdate, UpdateLater, PickReplays };
// Where the launch check is. Off is a service that makes none (a snapshot
// nobody started one for); Waiting is a launch check not yet asked for.
enum class LaunchCheck { Off, Waiting, Running, Settled };
// Starts the Launcher with these arguments; it waits for this game to exit before it acts. False when it could not start.
bool StartLauncherAfterExit(const std::wstring& arguments);
enum class DiagnosticTiming : std::size_t {
    CompleteOuterCall,
    OuterTick,
    RoomRuntime,
    SessionClientStep,
    SessionServerStep,
    GgpoIdle,
    RollbackCallback,
    SaveState,
    LoadState,
    PacingWait,
    DiagnosticEnqueue,
    TraceEnqueue,
    FreeState,
    EffectRestore,
    VfxRestore,
    Count
};
constexpr std::size_t DiagnosticTimingCount = static_cast<std::size_t>(DiagnosticTiming::Count);
struct DiagnosticsView {
    struct Timing { std::uint64_t count=0, over25Ms=0; double meanMs=0, maxMs=0; };
    bool performanceEnabled=false;
    // Snapshot of game-thread counters; the export worker never reads live state.
    std::array<Timing, DiagnosticTimingCount> timings{};
    Timing& TimingAt(DiagnosticTiming timing) { return timings[static_cast<std::size_t>(timing)]; }
    const Timing& TimingAt(DiagnosticTiming timing) const { return timings[static_cast<std::size_t>(timing)]; }
    std::uint64_t rollbackCallbacks=0, predictionStalls=0, predictionSkippedFrames=0;
    std::uint64_t traceDropped=0, logDropped=0;
    double traceLastWriteMs=0;
    bool recoveryCheckpointBuildsAvailable=false;
    std::uint64_t recoveryCheckpointBuilds=0;
    int selectedDelay=-1;
    int room = 0, match = 0, control = 0, gameplay = 0, pingMs = -1;
    bool helperReady = false, verificationAvailable = false;
    // Typed allowlist: no endpoint addresses, identities, credentials or names.
    int probeState=0;
    RouteKind probeRoute=RouteKind::Unknown;
    // The relay region of the measured route when it is relayed, and the local
    // network summary. Region codes and classes only, never an address.
    std::string probeRelay;
    NetworkSummary netReport;
    // The helper's fixed UDP port, 0 when the OS chose it, or empty when no
    // helper has reported one.
    std::optional<std::uint16_t> udpPort;
    unsigned probeFailure=0;
    unsigned sent=0, expected=0;
    bool benchmark=false;
    unsigned replies=0, missed=0, directLinks=0, relayedLinks=0;
    std::uint64_t p50Us=0,p95Us=0,p99Us=0,jitterUs=0,routeChanges=0,localDrops=0,sendPressure=0;
};
struct ServiceSnapshot {
    bool pending = false, closeGame = false, installed = false;
    // The finished action did what it was asked, so `message` is good news
    // (up to date, update found, saved). False while pending, on failure and
    // on cancellation.
    bool succeeded = false;
    // The action `message` describes, so the interface can show it on the
    // row that requested it rather than on whichever row happens to bind it.
    ServiceAction lastAction = ServiceAction::None;
    // With OpenLink: the link of the table that action opens (or opened), so only its rows show `message`.
    const Link* lastLink = nullptr;
    std::string message;
    // The step an update being fetched is at, and how far: bytes while
    // downloading and verifying, files after. A total of 0 is not known.
    launcher::UpdateStage updateStage = launcher::UpdateStage::Downloading;
    std::uint64_t stageDone = 0, stageTotal = 0;
    launcher::UpdateCheckResult update;
    // What the latest check found as an offer Update now can take, a step back
    // included (launcher::OfferFrom); nothing when it found none.
    std::optional<launcher::InstallOffer> offer;
    // The launch check: where it is, and, once it settled, the release the
    // policy wants presented to the player (nothing when it found none, or only
    // the one they skipped).
    LaunchCheck launchCheck = LaunchCheck::Off;
    std::optional<launcher::InstallOffer> launchOffer;
    // Skip this version did not take: the count of refusals and failed saves
    // so far, and why the last one failed. The offer stays, so it can be
    // skipped again.
    unsigned skipFailures = 0;
    std::string skipError;
    // The version on this PC and the channel its checks use, read once at
    // start; the worker changes the channel, so no one else reads the file.
    std::string installedVersion;
    launcher::UpdateChannel channel = launcher::UpdateChannel::Stable;
    std::vector<std::string> connectionHistory;
    reports::WorkflowState reporting;
    // The reports this PC sent, oldest first: read at start and after each
    // report operation. Unreadable, it stops every automatic send.
    std::vector<reports::Record> sentReports;
    bool sentReadable = true;
    // The file picker can be opened now: not while the game owns the whole
    // screen (exclusive full screen), where a window would stay behind it.
    bool canPickFiles = false;
    // The picker is open now.
    bool picking = false;
};
// The home relay and network class, once per export: they rarely change, so
// the connection history lines leave them out.
std::string DescribeNetwork(const DiagnosticsView& view);
std::string DescribeDiagnostics(const DiagnosticsView& view);
// A single bounded worker owns filesystem, HTTP and process operations.
// Report previews contain only the fixed metadata, redacted log tails and
// the optional small dump; they are held unchanged until consent.
// What a test replaces: the release check (which would reach GitHub), the clock
// (unix seconds) and the update policy's store.
struct ServiceHooks {
    std::function<launcher::UpdateCheckResult(launcher::UpdateChannel)> checkForUpdate;
    std::function<std::uint64_t()> clock;
    std::optional<UpdatePolicy::Store> policyStore;
    // PickReplays: the files the player picks, or none (a test has no dialog to
    // open). It runs on the picker's own thread.
    std::function<std::vector<std::wstring>()> pickReplays;
};
class ApplicationServices {
public:
    // replayArchive: the game's replay archive (game::Replays::ArchivePath);
    // without one, the replay folder actions fail.
    explicit ApplicationServices(std::wstring diagnosticsDirectory = {}, ServiceHooks hooks = {},
        std::filesystem::path replayArchive = {});
    ~ApplicationServices();
    // target: the file a ShowReplayFile request names; nothing else reads it.
    bool Request(ServiceAction action, const DiagnosticsView& diagnostics = {}, std::wstring target = {});
    // `link` in the default browser; `link` is one of Links (its address is opened as https://<address>).
    bool OpenLink(const Link& link);
    // The member's Steam profile page in the default browser (SteamProfileUrl).
    bool OpenSteamProfilePage(const SteamId& id);
    // Saves `channel` as the update channel, then checks for an update on it.
    bool SwitchUpdateChannel(launcher::UpdateChannel channel);
    // Makes the launch check, once, if the policy allows it. True also when the
    // policy declines or another operation is running: the launch check is then
    // Settled, or still Waiting for a later ask.
    bool RequestLaunchCheck();
    // The player accepted an offer, at launch or in Help & about: opens the
    // Launcher on it. Refused unless the latest check found exactly that offer.
    bool UpdateNow(const launcher::InstallOffer& offer);
    // The player skipped the launch offer.
    bool SkipUpdate(const launcher::InstallOffer& offer);
    // The player answered the launch offer with Later: the policy rests the
    // question from now. False, and logged with its reason, when it is not the
    // offer held or another operation runs; nothing is lost then but the rest,
    // so the next launch asks again.
    bool UpdateLater(const launcher::InstallOffer& offer);
    // The crash's report in a preview, sent only from it.
    bool PrepareCrashReport(const reports::CrashContext& crash);
    // The crash's report sent without a press, when the worker finds it
    // allowed (ReportWorkflow.hxx: AutomaticCrash); otherwise it is offered.
    bool ReportCrash(const reports::CrashContext& crash, reports::AutomaticCrash::Consent consent);
    bool SendReport(const reports::Submission& submission);
    ServiceSnapshot Snapshot() const;
    // The file picker PickReplays opens: the game tells it its display and
    // collects what was picked from it.
    FilePicker& Picker() { return picker_; }
    // The folder picker for the music player's own music folder, the same way.
    FilePicker& FolderPicker() { return folderPicker_; }
    void Cancel() { cancelled_ = true; }
    void Observe(const DiagnosticsView& diagnostics);
private:
    // Starts `action` on the worker; the caller holds mutex_.
    bool Start(ServiceAction action, const DiagnosticsView& diagnostics, launcher::UpdateChannel channel, std::wstring target = {});
    // Starts a report operation through Start; the caller holds mutex_.
    bool QueueReport(ServiceAction action, reports::Operation operation);
    void Run();
    FilePicker picker_, folderPicker_{PickKind::Folder};
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_ = false;
    ServiceAction request_ = ServiceAction::None;
    launcher::UpdateChannel requestChannel_ = launcher::UpdateChannel::Stable;
    DiagnosticsView diagnostics_;
    std::wstring target_;
    std::optional<launcher::InstallOffer> offer_;
    ServiceHooks hooks_;
    UpdatePolicy policy_;
    std::optional<reports::Operation> reportOperation_;
    ServiceSnapshot state_;
    std::wstring diagnosticsDirectory_;
    std::filesystem::path replayArchive_;
    std::shared_ptr<reports::ReportHistory> history_;
    std::atomic<bool> cancelled_{false};
    std::thread worker_;
};
} }
