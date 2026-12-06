#include "DesyncCourier.hxx"

#include "ReportHistory.hxx"
#include "Utf8.hxx"

#include "../common/ProductIdentity.hxx"

#include <windows.h>

#include <exception>
#include <optional>
#include <system_error>
#include <utility>

namespace sf4e::reports::desync {

namespace {

// The tail with the player's names and the rest a crash report's logs lose taken out, line by line, as valid UTF-8.
std::string Redacted(const std::string& tail, const Account& account)
{
	std::string text;
	for (std::size_t start = 0; start < tail.size();) {
		const std::size_t end = tail.find('\n', start);
		text += RedactLine(std::string_view(tail).substr(start, end == std::string::npos ? std::string::npos : end - start), account);
		text += '\n';
		if (end == std::string::npos) break;
		start = end + 1;
	}
	return Utf8Tail(text, kLogBytes);
}

Status StatusOf(const Outcome& outcome)
{
	if (outcome.verdict == Verdict::Delivered) return Status::Received;
	// No answer at all, or a busy one: not sent; only a real refusal is Refused.
	const bool unanswered = outcome.verdict == Verdict::Later || outcome.verdict == Verdict::Busy || outcome.reason == "invalid";
	return unanswered ? Status::NotSent : Status::Refused;
}

// A report file held open by this process alone, deleted when it is settled.
class HeldFile {
public:
	explicit HeldFile(const std::filesystem::path& path)
		: handle_(CreateFileW(path.c_str(), GENERIC_READ | DELETE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr))
	{
	}
	~HeldFile()
	{
		if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
	}
	HeldFile(const HeldFile&) = delete;
	HeldFile& operator=(const HeldFile&) = delete;
	bool Held() const { return handle_ != INVALID_HANDLE_VALUE; }
	// The whole file, or nothing when it is larger than `limit` or unreadable.
	std::optional<std::string> Read(std::uintmax_t limit) const
	{
		LARGE_INTEGER size{};
		if (!GetFileSizeEx(handle_, &size) || size.QuadPart < 0 || static_cast<std::uintmax_t>(size.QuadPart) > limit) {
			return std::nullopt;
		}
		std::string bytes(static_cast<std::size_t>(size.QuadPart), '\0');
		DWORD read = 0;
		if (!bytes.empty() && (!ReadFile(handle_, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr) || read != bytes.size())) {
			return std::nullopt;
		}
		return bytes;
	}
	// False when the file could not be marked for deletion.
	bool Delete() const
	{
		FILE_DISPOSITION_INFO disposition{TRUE}; // its one member, DeleteFile, which a macro of the same name shadows
		return SetFileInformationByHandle(handle_, FileDispositionInfo, &disposition, sizeof(disposition)) != 0;
	}

private:
	HANDLE handle_;
};

// The product's game log's name (ASCII, as every product's is).
std::string GameLogName()
{
	std::string name;
	for (const wchar_t* c = ember::Product().gameLog; *c; ++c) name += static_cast<char>(*c);
	return name;
}

std::int64_t Now()
{
	return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

} // namespace

CourierSetup IntakeSetup(std::wstring settingsDirectory, std::string channel, std::function<void(const std::string&)> log)
{
	CourierSetup setup;
	setup.settingsDirectory = settingsDirectory;
	setup.channel = std::move(channel);
	setup.sentReports = SentReportsPath();
	setup.upload = [](const Multipart& multipart, const std::function<bool()>& cancelled) {
		return HttpPostReport(ReportIntakeHost, multipart.contentType, multipart.body, cancelled);
	};
	setup.identity = [settingsDirectory](const std::function<bool()>& cancelled) {
		return CollectIdentity(settingsDirectory, cancelled);
	};
	setup.log = std::move(log);
	return setup;
}

DesyncCourier::DesyncCourier(CourierSetup setup) : setup_(std::move(setup)), logName_(GameLogName()) {}

DesyncCourier::~DesyncCourier()
{
	{
		std::lock_guard lock(mutex_);
		stop_ = true;
	}
	cancelled_ = true;
	wake_.notify_all();
	if (thread_.joinable()) thread_.join();
}

void DesyncCourier::Start()
{
	std::lock_guard lock(mutex_);
	if (thread_.joinable()) {
		pending_ = true;
		wake_.notify_all();
		return;
	}
	try {
		thread_ = std::thread(&DesyncCourier::Run, this);
	} catch (const std::system_error& error) {
		setup_.log(std::string("desync report: no thread to send reports (") + error.what() + "); they wait for the next launcher");
	}
}

void DesyncCourier::Wake()
{
	std::lock_guard lock(mutex_);
	pending_ = true;
	wake_.notify_all();
}

bool DesyncCourier::Settle(std::chrono::milliseconds budget)
{
	std::unique_lock lock(mutex_);
	if (!thread_.joinable()) return false;
	const std::uint64_t awaited = passesBegun_ + 1;
	pending_ = true;
	wake_.notify_all();
	return passed_.wait_for(lock, budget, [&] { return passesEnded_ >= awaited; });
}

void DesyncCourier::Run()
{
	for (;;) {
		{
			std::lock_guard lock(mutex_);
			++passesBegun_;
		}
		try {
			Pass(Now());
		} catch (...) {
			setup_.log("desync report: a pass over the waiting reports failed");
		}
		std::unique_lock lock(mutex_);
		++passesEnded_;
		passed_.notify_all();
		wake_.wait_for(lock, kPassInterval, [&] { return stop_ || pending_; });
		if (stop_) return;
		pending_ = false;
	}
}

void DesyncCourier::Pass(std::int64_t now)
{
	if (setup_.settingsDirectory.empty()) return;
	for (const std::filesystem::path& path : Waiting(SpoolFolder(setup_.settingsDirectory))) {
		if (Cancelled()) return;
		int& tries = tries_[path.filename().wstring()];
		if (tries >= kTriesPerRun) continue;
		if (!Deliver(path, now)) tries++;
	}
}

bool DesyncCourier::Deliver(const std::filesystem::path& path, std::int64_t now)
{
	const std::string name = "desync report " + sf4e::platform::WideToUtf8(path.filename().wstring()) + ": ";
	const HeldFile file(path);
	// Another launcher has it, or the game is still naming it.
	if (!file.Held()) return true;
	const auto settle = [&](const std::string& why) {
		setup_.log(name + why + (file.Delete() ? "" : " (the file could not be deleted)"));
		return true;
	};
	const std::optional<std::string> text = file.Read(kFileBytes);
	const std::optional<Spooled> spooled = text ? ParseSpool(*text) : std::nullopt;
	if (!spooled) return settle("not a report this launcher reads; deleted");
	if (now - spooled->time > kSpoolMaxAgeSeconds) return settle("older than a week; deleted unsent");
	const std::optional<bool> on = ReportsOn(setup_.settingsDirectory);
	if (!on) {
		setup_.log(name + "the settings cannot be read; it waits");
		return false;
	}
	if (!*on) return settle("Send problem reports is off; deleted unsent");
	const Identity identity = setup_.identity([this] { return Cancelled(); });
	if (Cancelled()) return false;
	const std::string tail = identity.ok ? Redacted(spooled->logTail, identity.account) :
		"(left out: the names to take out of it could not be read)\n";

	Report report;
	report.meta.kind = "problem";
	report.meta.appVersion = spooled->appVersion;
	report.meta.channel = setup_.channel;
	report.meta.buildId = spooled->buildId;
	report.meta.sourceRevision = spooled->sourceRevision;
	report.meta.windowsVersion = WindowsVersion();
	report.logs.push_back({logName_, ReportLog(spooled->comment, spooled->detail, tail, logName_)});

	ReportHistory history(setup_.sentReports);
	reports::Record attempt;
	attempt.kind = "problem";
	const Reservation reservation = history.Reserve(attempt, true, now);
	if (reservation != Reservation::Reserved) {
		setup_.log(name + (reservation == Reservation::LimitReached ? "today's automatic reports are used up" :
			"the record of sent reports cannot be changed") + "; it waits");
		return false;
	}
	Outcome outcome = Send(report, spooled->comment);
	const bool withLog = outcome.verdict != Verdict::WithoutLog;
	if (!withLog) {
		setup_.log(name + "the intake does not take " + logName_ + " yet; sent again without it");
		report.logs.clear();
		outcome = Send(report, spooled->comment);
	}
	reports::Record record = attempt;
	record.id = outcome.id;
	record.reason = outcome.reason;
	record.status = StatusOf(outcome);
	// A busy intake took nothing: the reservation goes back, so the retries do not use the day's slots up.
	const bool recorded = outcome.verdict == Verdict::Busy ? history.Release(record) : history.Complete(record);
	if (!recorded) setup_.log(name + "the record of sent reports was not updated");
	switch (outcome.verdict) {
	case Verdict::Delivered:
		return settle("received as " + (outcome.id.empty() ? std::string("(no id)") : outcome.id) + (withLog ? "" : ", without its log") +
			(spooled->watcher ? ", a watcher's" : ""));
	case Verdict::Refused:
	case Verdict::WithoutLog:
		return settle("refused (" + outcome.reason + "); deleted");
	case Verdict::Later:
	case Verdict::Busy:
		break;
	}
	setup_.log(name + "not sent (" + outcome.reason + "); it waits");
	return false;
}

// One upload; Verdict::Refused with reason "invalid" when the report cannot be built at all.
Outcome DesyncCourier::Send(const Report& report, const std::string& comment)
{
	Submission submission;
	submission.comment = comment;
	submission.includeDump = false;
	Multipart multipart;
	std::string error;
	bool built = false;
	try {
		// A boundary that happens to occur in the report is drawn again.
		for (int i = 0; i < 3 && !built; ++i) built = BuildMultipart(report, submission, ReportBoundary(), multipart, error);
	} catch (const std::exception&) {
		built = false;
	}
	if (!built) return {Verdict::Refused, {}, "invalid"};
	return Judge(setup_.upload(multipart, [this] { return Cancelled(); }), !report.logs.empty());
}

} // namespace sf4e::reports::desync
