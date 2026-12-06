#pragma once

// The launcher's side of a desync's report (docs/design/DESYNC_REPORTS.md): sends the reports the game wrote down
// (DesyncSpool) to the report intake, from a thread of its own, while the launcher waits on the game and after. A pass
// over the waiting files runs at the start, every kPassInterval and whenever the launcher wakes it (the game ended). For
// each file, oldest first:
//   - taken with exclusive access, so two launchers never send one report; a file another process holds waits;
//   - deleted unsent when it is not a report this code reads, older than kSpoolMaxAgeSeconds, or Send problem reports is
//     off; it waits while the settings cannot be read;
//   - counted as an automatic problem report in the record of sent reports (ReportHistory: the day's automatic reports
//     are shared with crashes'), with the game log's tail redacted of the player's names;
//   - uploaded with the product's game log (ProductIdentity::gameLog); an intake that does not take that log yet gets the report once more without
//     it; delivered or refused, the file goes; with no answer, a rate limit or a busy intake it stays, tried at most
//     kTriesPerRun times in one launcher's life. A busy intake's answer gives the day's slot back (Release); no answer
//     keeps it, as the upload may have reached the intake. The answer is read once (ReadIntakeAnswer) and settles the
//     record as the report workflow's does (SettleRecord); a report that cannot be built into an upload is deleted unsent,
//     before any slot is taken.
// Nothing here can stall the launcher: Settle waits at most its budget, and the destructor cancels an upload under way
// and joins the thread.

#include "DesyncSpool.hxx"
#include "ProblemReport.hxx"
#include "ReportWorkflow.hxx"

#include "../common/sf4e__NetUtil.hxx"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>

namespace sf4e::reports::desync {

// What the courier needs of its product and its world. IntakeSetup fills the product's; tests give their own.
struct CourierSetup {
	std::wstring settingsDirectory;      // the spool folder's parent; Send problem reports and the names to redact
	std::string channel;                 // the intake's name for the build's channel (ReportChannel)
	std::filesystem::path sentReports;   // the record of sent reports (SentReportsPath)
	std::function<HttpResponse(const Multipart&, const std::function<bool()>& cancelled)> upload;
	std::function<Identity(const std::function<bool()>& cancelled)> identity;
	std::function<void(const std::string&)> log; // one line of the launcher's log
};

// The product's courier: uploads to the report intake (HttpPostReport, ReportIntakeHost), the player's names
// (CollectIdentity) and the record of sent reports (SentReportsPath), all for `settingsDirectory`.
CourierSetup IntakeSetup(std::wstring settingsDirectory, std::string channel, std::function<void(const std::string&)> log);

class DesyncCourier {
public:
	static constexpr std::chrono::seconds kPassInterval{30};
	// Tries of one report in one launcher's life that came to nothing.
	static constexpr int kTriesPerRun = 2;
	// Larger than any report a game writes (its log's tail is at most a few hundred KiB): a larger file is deleted.
	static constexpr std::uintmax_t kFileBytes = 1024 * 1024;

	explicit DesyncCourier(CourierSetup setup);
	~DesyncCourier();
	DesyncCourier(const DesyncCourier&) = delete;
	DesyncCourier& operator=(const DesyncCourier&) = delete;

	// Starts the thread; once it runs, a Start is a Wake. Without a thread (none could be made) reports wait for the
	// next launcher.
	void Start();
	void Wake();
	// Wakes the thread and waits, at most `budget`, for a pass that began after this call to end: the launcher's last
	// look as the game ends, so a report the game wrote just before goes now. False without a thread or past the budget.
	bool Settle(std::chrono::milliseconds budget);

	// One pass, on the caller's thread, as the thread runs it at `now` (unix seconds). Tests call it directly.
	void Pass(std::int64_t now);

private:
	void Run();
	// One report; false when it stays for a later try.
	bool Deliver(const std::filesystem::path& path, std::int64_t now);
	// One upload of a built report; `withLog`: it carries the report's log.
	Outcome Send(const Multipart& multipart, bool withLog);
	bool Cancelled() const { return cancelled_.load(); }

	const CourierSetup setup_;
	const std::string logName_; // the product's game log, the report's one log
	std::mutex mutex_;
	std::condition_variable wake_;
	std::condition_variable passed_;
	bool stop_ = false;
	bool pending_ = false;
	std::uint64_t passesBegun_ = 0; // by the thread, under mutex_
	std::uint64_t passesEnded_ = 0;
	std::atomic<bool> cancelled_{false};
	std::map<std::wstring, int> tries_; // the passes' thread only
	// Last: started after everything above, stopped (joined) before it goes.
	std::thread thread_;
};

} // namespace sf4e::reports::desync
