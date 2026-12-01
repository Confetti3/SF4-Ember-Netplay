#include "ApplicationServices.hxx"
#include "UiPreferencesStore.hxx"
#include "../common/install_paths.hxx"
#include "../common/ProductIdentity.hxx"
#include "../netplay/SettingsStore.hxx"
#include "../common/Localization.hxx"
#include "ReplayPath.hxx"
#include "Utf8.hxx"
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include "../common/ReplayLink.hxx"
#include "../common/ReplayImportQueue.hxx"
#include <wrl/client.h>
#include <spdlog/spdlog.h>
#include <atomic>
#include <system_error>
#include <utility>
#include <filesystem>
#include <fstream>
#include <cstring>
#include <ctime>

namespace {
// ShellExecute may hand the target to a COM-based handler; give it an apartment.
// This thread leaves that apartment right after the call, so the call must
// finish its work first: without SEE_MASK_NOASYNC the shell may go on in helper
// threads of shell extension DLLs, and CoUninitialize can unload those DLLs
// under them. The callers show their own failure text, so the shell shows none.
bool ShellOpen(const wchar_t* target) {
    if (!target || !target[0]) return false;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW request = {};
    request.cbSize = sizeof(request);
    request.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    request.lpVerb = L"open";
    request.lpFile = target;
    request.nShow = SW_SHOWNORMAL;
    const bool opened = ShellExecuteExW(&request) != FALSE;
    if (SUCCEEDED(com)) CoUninitialize();
    return opened;
}
}

namespace sf4e { namespace platform {
std::string DescribeNetwork(const DiagnosticsView& view) {
    // Region code and network class only; never a relay address or an IP.
    const auto& net = view.netReport;
    return std::string("Home relay: ") + (net.relay.empty() ? "none" : net.relay.c_str()) +
        (net.relay.empty() ? "" : net.relayConnected ? " (connected)" : " (not connected)") +
        " | Network: " + NatClassLabel(net.nat) + " | UDP: " + (net.reported ? (net.udp ? "yes" : "no") : "unknown") +
        " | Captive portal: " + (net.captivePortal ? "yes" : "no");
}
std::string DescribeDiagnostics(const DiagnosticsView& view) {
    const char* rooms[] = {"Idle", "Opening", "Joined", "Closing", "Lost"};
    const char* matches[] = {"None", "Preparing", "Playing", "Post-match", "Failed"};
    const char* health[] = {"Offline", "Connecting", "Healthy", "Lost"};
    const auto label = [](int value, const char* const* names, int count) { return value >= 0 && value < count ? names[value] : "Unavailable"; };
    const char* probes[] = {"Not checked","Checking","Complete","Invalidated","Unavailable","Timed out","Local overload"};
    const char* probeFailures[] = {"Unspecified", "Room or request changed", "Helper busy", "Peer control unavailable",
        "Check already active", "Room authority missing", "Peer admission missing", "Authority not ready",
        "Seat or table revision changed", "Reservation not committed", "Authorization changed or expired", "Room proposal busy"};
    return std::string("Helper: ") + (view.helperReady ? "Ready" : "Unavailable") +
        " | Room: " + label(view.room,rooms,5) + " | Match: " + label(view.match,matches,5) +
        " | Control: " + label(view.control,health,4) + " | Gameplay: " + label(view.gameplay,health,4) +
        " | Verification: " + (view.verificationAvailable ? "Available" : "Unavailable") +
        " | Network check: " + label(view.probeState,probes,7) + (view.benchmark ? " (30s benchmark)" : " (5s check)") +
        (view.probeState==4 ? std::string(" | Check rejection: ") + label(view.probeFailure,probeFailures,12) : std::string()) +
        " | Measured route: " + RouteLabel(view.probeRoute) + (view.probeRoute==RouteKind::Relayed&&!view.probeRelay.empty() ? " via " + view.probeRelay : std::string()) +
        " | Sent/scheduled: " + std::to_string(view.sent) + "/" + std::to_string(view.expected) +
        " | Replies/missed: " + std::to_string(view.replies) + "/" + std::to_string(view.missed) +
        " | RTT p50/p95/p99 us: " + std::to_string(view.p50Us) + "/" + std::to_string(view.p95Us) + "/" + std::to_string(view.p99Us) +
        " | RTT variation us: " + std::to_string(view.jitterUs) +
        " | Gameplay direct/relay links: " + std::to_string(view.directLinks) + "/" + std::to_string(view.relayedLinks) +
        " | Route changes/local drops/send pressure: " + std::to_string(view.routeChanges) + "/" + std::to_string(view.localDrops) + "/" + std::to_string(view.sendPressure);
}
namespace {
// One line for each launch check, so a player's log says why they were or were not asked.
void LogLaunchCheck(launcher::UpdateChannel channel, const launcher::UpdateCheckResult& update, const UpdatePolicy::Finding& finding) {
    using Kind = UpdatePolicy::Finding::Kind;
    const char* on = launcher::UpdateChannelName(channel);
    switch (finding.kind) {
    case Kind::Failed: spdlog::warn("Updates: the launch check on {} failed: {}", on, update.error); break;
    case Kind::Offer: spdlog::info("Updates: the launch check on {} found {}; the player is asked once Home is free", on, finding.offer->tag); break;
    case Kind::Skipped: spdlog::info("Updates: the launch check on {} found {}, which the player skipped", on, update.latestVersion); break;
    case Kind::NotNewer: spdlog::info("Updates: the launch check on {} found nothing newer (latest {})", on, update.latestVersion); break;
    case Kind::StepBack: spdlog::info("Updates: the launch check on {} found only a step back to {}, which it never asks about", on, update.latestVersion); break;
    case Kind::Unverifiable: spdlog::warn("Updates: the launch check on {} found {} but no offer this PC can verify or hand to the Launcher", on, update.latestVersion); break;
    }
}
}
bool StartLauncherAfterExit(const std::wstring& arguments) {
    wchar_t root[MAX_PATH] = {};
    if (!install::GetInstallRoot(root, MAX_PATH)) return false;
    const auto executable = std::filesystem::path(root) / ember::Product().launcherExe;
    std::wstring command = L"\"" + executable.wstring() + L"\" " + arguments + L" --wait-pid " + std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW startup{}; startup.cb = sizeof(startup); PROCESS_INFORMATION process{};
    if (!CreateProcessW(executable.c_str(), &command[0], nullptr, nullptr, FALSE, 0, nullptr, root, &startup, &process)) return false;
    CloseHandle(process.hThread); CloseHandle(process.hProcess);
    return true;
}
ApplicationServices::ApplicationServices(std::wstring diagnosticsDirectory, ServiceHooks hooks, std::filesystem::path replayArchive) :
    picker_(PickKind::Replays, hooks.pickReplays), policy_(hooks.policyStore ? UpdatePolicy(*hooks.policyStore) : UpdatePolicy()), diagnosticsDirectory_(std::move(diagnosticsDirectory)),
    replayArchive_(std::move(replayArchive)) {
    hooks_ = std::move(hooks);
    if (!hooks_.checkForUpdate) hooks_.checkForUpdate = [this](launcher::UpdateChannel channel) { return launcher::CheckForUpdate(channel, cancelled_); };
    if (!hooks_.clock) hooks_.clock = [] { return static_cast<std::uint64_t>(std::time(nullptr)); };
    state_.launchCheck = LaunchCheck::Waiting;
    char installed[64] = {};
    launcher::ReadInstalledVersion(installed, sizeof(installed));
    state_.installedVersion = installed;
    state_.channel = launcher::ResolveUpdateChannel(UpdateChannelPreference(), installed);
    history_ = std::make_shared<reports::ReportHistory>(reports::SentReportsPath());
    const auto history = history_->Load();
    state_.sentReports = history.sent; state_.sentReadable = history.readable;
    worker_ = std::thread(&ApplicationServices::Run, this);
}
ApplicationServices::~ApplicationServices() {
    Cancel();
    { std::lock_guard<std::mutex> lock(mutex_); stop_ = true; }
    wake_.notify_one(); worker_.join();
    // An open picker is closed, not waited for without end (FilePicker::Close).
    picker_.Close();
    folderPicker_.Close();
}
ServiceSnapshot ApplicationServices::Snapshot() const {
    ServiceSnapshot snapshot;
    { std::lock_guard<std::mutex> lock(mutex_); snapshot = state_; }
    snapshot.canPickFiles = picker_.CanOpen();
    snapshot.picking = picker_.IsOpen();
    return snapshot;
}
void ApplicationServices::Observe(const DiagnosticsView& diagnostics) {
    const auto description = DescribeDiagnostics(diagnostics);
    std::lock_guard<std::mutex> lock(mutex_);
    auto& history = state_.connectionHistory;
    if (!history.empty() && history.back() == description) return;
    if (history.size() == 16) history.erase(history.begin());
    history.push_back(description);
}
bool ApplicationServices::Request(ServiceAction action, const DiagnosticsView& diagnostics, std::wstring target) {
    if (action == ServiceAction::CancelReport) { Cancel(); return true; }
    if (action == ServiceAction::SendReport || action == ServiceAction::PrepareCrashReport || action == ServiceAction::ReportCrash ||
        action == ServiceAction::OpenSteamProfile || action == ServiceAction::OpenLink) return false;
    if (action == ServiceAction::LaunchUpdateCheck) return RequestLaunchCheck();
    // These carry the offer the player saw: UpdateNow, SkipUpdate and UpdateLater.
    if (action == ServiceAction::UpdateNow || action == ServiceAction::SkipUpdate || action == ServiceAction::UpdateLater) return false;
    // The picker is not part of the worker's one-at-a-time rule: it waits on the player.
    if (action == ServiceAction::PickReplays) return picker_.Open();
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_ || state_.pending) return false;
    if (action == ServiceAction::PrepareProblemReport)
        return QueueReport(action, reports::Preparation{std::nullopt, state_.channel});
    return Start(action, diagnostics, state_.channel, std::move(target));
}
bool ApplicationServices::OpenSteamProfilePage(const SteamId& id) {
    if (!id.Present()) return false;
    const std::string digits = id.ToString();  // ASCII, so widening is byte for byte.
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_ || state_.pending) return false;
    return Start(ServiceAction::OpenSteamProfile, {}, state_.channel, std::wstring(digits.begin(), digits.end()));
}
bool ApplicationServices::OpenLink(const Link& link) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_ || state_.pending) return false;
    state_.lastLink = &link;
    return Start(ServiceAction::OpenLink, {}, state_.channel);
}
bool ApplicationServices::SwitchUpdateChannel(launcher::UpdateChannel channel) {
    std::lock_guard<std::mutex> lock(mutex_);
    return Start(ServiceAction::SwitchUpdateChannel, {}, channel);
}
bool ApplicationServices::RequestLaunchCheck() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_) return false;
    if (state_.launchCheck != LaunchCheck::Waiting || state_.pending) return true;
    if (const auto due = policy_.DueAt(hooks_.clock()); due != UpdatePolicy::Due::Check) {
        spdlog::info("Updates: no launch check, {}", due == UpdatePolicy::Due::TurnedOff ? "it is turned off in Settings" :
            "the question was put to rest under " + std::to_string(UpdatePolicy::CheckCooldownSeconds / 3600) + " hours ago");
        state_.launchCheck = LaunchCheck::Settled; return true;
    }
    state_.launchCheck = LaunchCheck::Running;
    return Start(ServiceAction::LaunchUpdateCheck, {}, state_.channel);
}
bool ApplicationServices::UpdateNow(const launcher::InstallOffer& offer) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_ || state_.pending || state_.offer != offer) return false;
    offer_ = offer;
    return Start(ServiceAction::UpdateNow, {}, state_.channel);
}
bool ApplicationServices::SkipUpdate(const launcher::InstallOffer& offer) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_ || !state_.launchOffer || *state_.launchOffer != offer) return false;
    if (state_.pending) { ++state_.skipFailures; state_.skipError = loc::T("runtime.operation_busy"); return false; }
    offer_ = offer;
    return Start(ServiceAction::SkipUpdate, {}, state_.channel);
}
bool ApplicationServices::UpdateLater(const launcher::InstallOffer& offer) {
    std::lock_guard<std::mutex> lock(mutex_);
    const char* refused = stop_ ? "the game is closing" : state_.pending ? "another operation is running" :
        !state_.launchOffer || *state_.launchOffer != offer ? "it is not the offer held" : nullptr;
    if (refused) { spdlog::info("Updates: Later was not taken ({}); the next launch asks again", refused); return false; }
    return Start(ServiceAction::UpdateLater, {}, state_.channel);
}
bool ApplicationServices::PrepareCrashReport(const reports::CrashContext& crash) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_ || state_.pending) return false;
    return QueueReport(ServiceAction::PrepareCrashReport, reports::Preparation{crash, state_.channel});
}
bool ApplicationServices::ReportCrash(const reports::CrashContext& crash, reports::AutomaticCrash::Consent consent) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_ || state_.pending) return false;
    return QueueReport(ServiceAction::ReportCrash, reports::AutomaticCrash{consent, crash, state_.channel});
}
bool ApplicationServices::SendReport(const reports::Submission& submission) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_ || state_.pending) return false;
    return QueueReport(ServiceAction::SendReport, submission);
}
bool ApplicationServices::QueueReport(ServiceAction action, reports::Operation operation) {
    if (stop_ || state_.pending || !reports::ReportWorkflow::Begin(operation, state_.reporting)) return false;
    reportOperation_ = std::move(operation);
    return Start(action, {}, state_.channel);
}
bool ApplicationServices::Start(ServiceAction action, const DiagnosticsView& diagnostics, launcher::UpdateChannel channel, std::wstring target) {
    if (stop_ || state_.pending || action == ServiceAction::None) return false;
    cancelled_ = false;
    state_.updateStage = launcher::UpdateStage::Downloading; state_.stageDone = state_.stageTotal = 0;
    request_ = action; requestChannel_ = channel; diagnostics_ = diagnostics; target_ = std::move(target); state_.pending = true; state_.succeeded = false; state_.lastAction = action;
    if (action != ServiceAction::OpenLink) state_.lastLink = nullptr;
    state_.message = reportOperation_ ? state_.reporting.message :
        action == ServiceAction::OpenLink ? loc::Tf("services.opening_link", state_.lastLink->address) :
        action == ServiceAction::OpenSteamProfile ? loc::T("services.opening_steam_profile") :
        action == ServiceAction::OpenReplayFolder || action == ServiceAction::ShowReplayFile ? loc::T("services.opening_replay_folder") :
        action == ServiceAction::CheckUpdates || action == ServiceAction::SwitchUpdateChannel || action == ServiceAction::LaunchUpdateCheck ? loc::T("services.checking") :
        action == ServiceAction::SkipUpdate || action == ServiceAction::UpdateLater ? std::string() :
        action == ServiceAction::ExportDiagnostics ? loc::T("services.exporting") :
        action == ServiceAction::InstallUpdate ? loc::T("services.downloading") : loc::T("services.opening_updater");
    wake_.notify_one(); return true;
}
void ApplicationServices::Run() {
    for (;;) {
        ServiceAction action; DiagnosticsView diagnostics; ServiceSnapshot next; std::wstring target;
        launcher::UpdateChannel channel;
        std::optional<reports::Operation> reportOperation;
        std::optional<launcher::InstallOffer> offer;
        bool skipFailed = false;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [&] { return stop_ || request_ != ServiceAction::None; });
            if (stop_) return;
            action = request_; request_ = ServiceAction::None; channel = requestChannel_; diagnostics = diagnostics_; next = state_;
            target.swap(target_);
            reportOperation = std::move(reportOperation_); reportOperation_.reset();
            offer.swap(offer_); offer_.reset();
        }
        try {
            if (action == ServiceAction::SwitchUpdateChannel) {
                std::string saveError;
                if (SaveUpdateChannelPreference(launcher::UpdateChannelName(channel), saveError)) { next.channel = channel; action = ServiceAction::CheckUpdates; }
                else { next.message = loc::T("common.save_failed"); next.succeeded = false; }
            }
            if (reportOperation) {
                reports::WorkflowDependencies dependencies;
                dependencies.history = history_;
                // An automatic send shows as on its way once it is allowed.
                dependencies.progress = [this](const reports::WorkflowState& reporting) {
                    std::lock_guard<std::mutex> lock(mutex_); state_.reporting = reporting; state_.message = reporting.message;
                };
                next.reporting = reports::ReportWorkflow::Execute(*reportOperation, std::move(next.reporting), [&] { return cancelled_.load(); },
                    dependencies);
                const auto history = history_->Load();
                next.sentReports = history.sent; next.sentReadable = history.readable;
                next.succeeded = next.reporting.Succeeded(); next.message = next.reporting.message;
            } else if (action == ServiceAction::CheckUpdates || action == ServiceAction::LaunchUpdateCheck) {
                next.update = hooks_.checkForUpdate(next.channel); next.offer = launcher::OfferFrom(next.channel, next.update); next.succeeded = next.update.ok;
                next.message = !next.update.ok ? next.update.error : next.update.goesBack ?
                    loc::Tf("services.go_back_available",next.update.latestVersion) : next.update.updateAvailable ?
                    loc::Tf("services.update_available",next.update.latestVersion) : loc::T("services.up_to_date");
                if (action == ServiceAction::LaunchUpdateCheck) {
                    auto finding = policy_.Finish(next.channel, next.update, hooks_.clock());
                    LogLaunchCheck(next.channel, next.update, finding);
                    next.launchOffer = std::move(finding.offer);
                    next.launchCheck = LaunchCheck::Settled;
                }
            } else if (action == ServiceAction::SkipUpdate) {
                next.succeeded = offer && policy_.Skip(offer->tag);
                if (next.succeeded) next.launchOffer.reset();
                else { skipFailed = true; next.message = loc::T("common.save_failed"); }
            } else if (action == ServiceAction::UpdateLater) {
                // The offer stays for this run: News and the toast still lead to Update now.
                next.succeeded = policy_.Later(hooks_.clock());
                spdlog::info("Updates: the player answered Later; {}", next.succeeded ? "the launch check rests" : "that could not be saved, so the next launch asks again");
            } else if (action == ServiceAction::ExportDiagnostics) {
                const auto directory = diagnosticsDirectory_.empty() ? std::filesystem::path(netplay::SettingsStore::DefaultDirectory()) / L"diagnostics" : std::filesystem::path(diagnosticsDirectory_);
                std::filesystem::create_directories(directory);
                const auto path = directory / L"ember-diagnostics.txt";
                std::ofstream output(path, std::ios::trunc);
                output << ember::Product().branding.productName << "\nVersion: " << SF4E_APP_VERSION
                    << "\nTransport: Iroh / GGPO\nUDP port: " << (!diagnostics.udpPort ? std::string("Unavailable") :
                        *diagnostics.udpPort ? std::to_string(*diagnostics.udpPort) : std::string("random"))
                    << '\n' << DescribeNetwork(diagnostics) << '\n' << DescribeDiagnostics(diagnostics)
                    << "\nPing: " << (diagnostics.pingMs < 0 ? "Unavailable" : std::to_string(diagnostics.pingMs) + " ms")
                    << "\nSelected input delay: " << (diagnostics.selectedDelay<0?"Unavailable":
                        std::to_string(diagnostics.selectedDelay)+" frames") << '\n';
                if(diagnostics.performanceEnabled) {
                    output << "CPU work since latest match diagnostics reset (not displayed FPS):\n";
                    const char* names[]={"Complete outer call","Outer tick","Room runtime","Session-client step","Session-server step","GGPO idle",
                        "Rollback callback","Save state","Load state","Pacing wait","Diagnostic enqueue","Trace enqueue",
                        "Free state","Effect restore","VFX restore"};
                    static_assert(sizeof(names)/sizeof(names[0]) == DiagnosticTimingCount, "diagnostic timing labels must stay fixed");
                    for(std::size_t i=0;i<DiagnosticTimingCount;++i) {
                        const auto& t=diagnostics.timings[i];
                        output << names[i] << ": samples=" << t.count << " mean_ms=" << t.meanMs
                            << " max_ms=" << t.maxMs << " over_25ms=" << t.over25Ms << '\n';
                    }
                    output << "Rollback callbacks: " << diagnostics.rollbackCallbacks
                        << " | Prediction stalls: " << diagnostics.predictionStalls
                        << " | Prediction-skipped frames: " << diagnostics.predictionSkippedFrames << '\n';
                } else output << "CPU timing: unavailable (launch with rollback diagnostics enabled).\n";
                output << "Async logs: dropped=" << diagnostics.logDropped << '\n';
                output << "Lifecycle trace: dropped=" << diagnostics.traceDropped
                    << " last_write_ms=" << diagnostics.traceLastWriteMs << '\n';
                output << "Recovery checkpoint builds (current room lifetime): "
                    << (diagnostics.recoveryCheckpointBuildsAvailable ? std::to_string(diagnostics.recoveryCheckpointBuilds) : "Unavailable") << '\n';
                output << "Recent connection transitions (oldest first):\n";
                for (const auto& event : next.connectionHistory) output << event << '\n';
                output.close(); next.succeeded = static_cast<bool>(output);
                next.message = output ? loc::T("services.diagnostics_saved") : loc::T("services.diagnostics_failed");
            } else if (action == ServiceAction::OpenRecovery || action == ServiceAction::UpdateNow) {
                const char* tag = loc::Tag(loc::Active());  // ASCII, so widening is byte for byte.
                std::wstring arguments = std::wstring(action == ServiceAction::OpenRecovery ? L"--recovery" : L"--updates") +
                    L" --locale " + std::wstring(tag, tag + std::strlen(tag));
                // The accepted release goes along, to be installed at once only if it is still the current one.
                if (action == ServiceAction::UpdateNow && offer) arguments += launcher::InstallOfferArguments(*offer);
                if (!StartLauncherAfterExit(arguments)) {
                    next.message = loc::T("services.updater_start_failed");
                } else {
                    next.closeGame = next.succeeded = true; next.message = loc::T("services.game_closing");
                }
            } else if (action == ServiceAction::OpenLink) {
                const std::string address = next.lastLink->address;
                const bool opened = ShellOpen((L"https://" + std::wstring(address.begin(), address.end())).c_str());  // ASCII
                next.succeeded = opened;
                next.message = opened ? loc::T("services.link_opened") : loc::Tf("services.link_failed", address);
            } else if (action == ServiceAction::OpenSteamProfile) {
                // The target is the text OpenSteamProfilePage made from a SteamId; it is read back as one.
                const SteamId id = SteamId::Parsed(WideToUtf8(target));
                const std::string url = SteamProfileUrl(id);
                const bool opened = id.Present() && ShellOpen(std::wstring(url.begin(), url.end()).c_str());
                next.succeeded = opened;
                next.message = loc::T(opened ? "services.steam_profile_opened" : "services.steam_profile_failed");
            } else if (action == ServiceAction::OpenReplayFolder) {
                std::error_code ignored; std::filesystem::create_directories(replayArchive_, ignored);
                const bool opened = ShellOpen(replayArchive_.c_str());
                next.succeeded = opened;
                next.message = opened ? loc::Tf("services.replay_folder_opened", WideToUtf8(replayArchive_.wstring())) : loc::T("services.replay_folder_failed");
            } else if (action == ServiceAction::ShowReplayFile) {
                // The archive's listing named the file; only the folder handles
                // reach is opened, and only one of the archive by identity. The
                // replay and its folder stay held through the shell's handoff,
                // so neither can be moved, emptied or swapped meanwhile
                // (ReplayPath.hxx: ArchiveFolder).
                const ArchiveFolder folder = ArchiveFolderOf(target, replayArchive_.wstring());
                const bool opened = !folder.Empty() && ShellOpen(folder.Path().c_str());
                next.succeeded = opened;
                next.message = opened ? loc::Tf("services.replay_folder_opened", WideToUtf8(folder.Path())) : loc::T("services.replay_folder_failed");
            } else if (action == ServiceAction::InstallUpdate) {
                if (!next.update.ok || !next.update.updateAvailable || next.update.expectedSha256.size() != 64) {
                    next.message = loc::T("services.no_verified_update");
                } else {
                    const auto result = launcher::DownloadAndApplyUpdate(next.update, cancelled_,
                        [&](launcher::UpdateStage stage, std::uint64_t done, std::uint64_t total) {
                            std::lock_guard<std::mutex> lock(mutex_);
                            if (stage != state_.updateStage) {
                                state_.updateStage = stage;
                                state_.message = loc::T(stage == launcher::UpdateStage::Downloading ? "services.downloading" :
                                    stage == launcher::UpdateStage::Verifying ? "services.verifying" :
                                    stage == launcher::UpdateStage::Extracting ? "services.extracting" : "services.preparing");
                            }
                            state_.stageDone = done; state_.stageTotal = total;
                        },
                        loc::T("services.installing"));
                    next.installed = next.succeeded = result.ok;
                    next.message = result.ok ? loc::T("services.update_prepared") : result.error;
                }
            }
        } catch (...) { next.succeeded = false; next.message = loc::T("services.operation_failed"); skipFailed = action == ServiceAction::SkipUpdate; }
        if (cancelled_ && !next.installed && !reportOperation) {
            next.succeeded = false;
            next.message = loc::T("services.operation_cancelled");
        }
        next.pending = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            next.connectionHistory = std::move(state_.connectionHistory);
            // A skip refused while this ran was counted on state_ itself.
            next.skipFailures = state_.skipFailures + (skipFailed ? 1 : 0);
            next.skipError = skipFailed ? next.message : std::move(state_.skipError);
            state_ = std::move(next);
        }
    }
}
} }
