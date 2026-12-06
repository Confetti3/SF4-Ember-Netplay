#include "DesyncWriter.hxx"

#include "DesyncSpool.hxx"
#include "ReportFacts.hxx"

#include "../launcher/update/PackageInstaller.hxx"
#include "../netplay/SettingsStore.hxx"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <system_error>
#include <thread>
#include <utility>

namespace sf4e::reports::desync {

struct WriterState {
	WriterSetup setup;
	std::mutex mutex;
	std::condition_variable wake;
	std::deque<Found> queue;
	bool started = false;
};

namespace {

// The game module's SHA-256 (the module this code is linked into), the build id the intake files reports under; empty
// when it cannot be read.
std::string ModuleHash() {
	static const int anchor = 0; // an address inside the module
	HMODULE module = nullptr;
	if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
	                        reinterpret_cast<LPCWSTR>(&anchor), &module))
		return {};
	wchar_t path[MAX_PATH] = {};
	const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
	if (!length || length >= MAX_PATH) return {};
	try {
		return launcher::Sha256Hex(path);
	} catch (...) {
		return {};
	}
}

// The game log's lines before the desync (TailLines), once what the log queued is on disk.
std::string LogTail(const WriterSetup& setup, std::string_view skip) {
	if (setup.flushLog) setup.flushLog();
	if (setup.logPath.empty()) return {};
	std::ifstream file(std::filesystem::path(setup.logPath), std::ios::binary | std::ios::ate);
	if (!file) return {};
	const std::streamoff end = file.tellg();
	if (end < 0) return {};
	const std::size_t size = static_cast<std::size_t>(end);
	const std::size_t kept = (std::min)(size, kLogReadBytes);
	std::string bytes(kept, '\0');
	file.seekg(static_cast<std::streamoff>(size - kept));
	if (kept && !file.read(bytes.data(), static_cast<std::streamsize>(kept))) return {};
	return TailLines(bytes, size > kept, skip);
}

void Say(const WriterSetup& setup, const std::string& line) {
	if (setup.log) setup.log(line);
}

// The writer's thread: one handed-over report written down for the launcher.
void WriteDown(const WriterSetup& setup, const Found& found) {
	const std::wstring settings = netplay::SettingsStore::DefaultDirectory();
	if (settings.empty()) return Say(setup, "desync report: no settings folder, so nothing is written");
	const std::optional<bool> on = ReportsOn(settings);
	if (!on || !*on)
		return Say(setup, std::string("desync report: ") + (on ? "Send problem reports is off" : "the settings cannot be read") +
		                      ", so this desync's report is not written");
	Spooled spooled;
	spooled.buildId = ModuleHash();
	if (spooled.buildId.size() != 64) return Say(setup, "desync report: the game module's build id could not be read; not written");
	spooled.appVersion = setup.appVersion;
	spooled.sourceRevision = setup.sourceRevision;
	spooled.watcher = found.seen == Seen::Watcher;
	spooled.time = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	spooled.comment = found.comment(spooled.buildId);
	spooled.detail = found.detail;
	spooled.logTail = LogTail(setup, found.detail);
	std::string error;
	switch (WriteSpool(SpoolFolder(settings), spooled, found.tag, error)) {
	case Written::Written:
		return Say(setup, "desync report: written (match " + found.match + ", " + std::to_string(spooled.logTail.size()) +
		                      " bytes of the log's tail); the launcher sends it");
	case Written::Full:
		return Say(setup, "desync report: " + std::to_string(kSpoolLimit) + " reports already wait for the launcher; this one is not written");
	case Written::Failed:
		return Say(setup, "desync report: not written (" + error + ")");
	}
}

void Run(std::shared_ptr<WriterState> shared) {
	for (;;) {
		Found found;
		{
			std::unique_lock lock(shared->mutex);
			shared->wake.wait(lock, [&] { return !shared->queue.empty(); });
			found = std::move(shared->queue.front());
			shared->queue.pop_front();
		}
		try {
			WriteDown(shared->setup, found);
		} catch (...) {
			Say(shared->setup, "desync report: writing it failed; not written");
		}
	}
}

} // namespace

DesyncWriter::DesyncWriter(WriterSetup setup) : state_(std::make_shared<WriterState>()) {
	state_->setup = std::move(setup);
}

bool DesyncWriter::Submit(Found found) {
	Say(state_->setup, "desync report: match " + found.match + "; written down off the game thread");
	std::lock_guard lock(state_->mutex);
	if (state_->queue.size() >= kWriterQueue) {
		Say(state_->setup, "desync report: " + std::to_string(state_->queue.size()) + " reports still wait to be written; this one is dropped");
		return false;
	}
	if (!state_->started) {
		try {
			std::thread(&Run, state_).detach();
		} catch (const std::system_error& error) {
			Say(state_->setup, std::string("desync report: no thread to write it (") + error.what() + "); not written");
			return false;
		}
		state_->started = true;
	}
	state_->queue.push_back(std::move(found));
	state_->wake.notify_one();
	return true;
}

} // namespace sf4e::reports::desync
