// A desync's report (platform/DesyncReport, DesyncSpool, DesyncCourier, ReportsDefault): the title and the report's
// log, the spool file's round trip and its folder's limit, then the courier against a local intake over real HTTP
// (the loopback seam of HttpPostReport): a waiting report is picked up, sent with its log, redacted, and deleted once
// the intake has it; a busy intake keeps it for a later try and gives the day's slot back, at most kTriesPerRun tries in one courier's life; an intake that
// does not take the log gets it again without; a file too large, too old or not a report is deleted unsent, as is any
// report while Send problem reports is off. Last, the product's one-time default turns reports on once only.

#include <winsock2.h>
#include <ws2tcpip.h>

#include "../platform/DesyncCourier.hxx"
#include "../platform/ReportsDefault.hxx"
#include "../netplay/SettingsStore.hxx"

#include "../common/ProductIdentity.hxx"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include "loopback_server.hxx"
#include "test_support.hxx"

namespace fs = std::filesystem;
using namespace sf4e::reports;
using namespace sf4e::reports::desync;

namespace {

const std::string kBuild(64, 'a');
constexpr std::int64_t kNow = 1'800'000'000;
constexpr const char* kAccepted = "{\"id\":\"0123456789abcdef0123456789abcdef\"}";

// One connection at a time on 127.0.0.1: reads a whole request, keeps it, and answers with the next canned answer
// (202 with a receipt once they run out).
class FakeIntake {
public:
	FakeIntake() : server_([this](SOCKET client) { Serve(client); }) {}
	int Port() const { return server_.Port(); }
	void Answer(int status, std::string body)
	{
		std::lock_guard lock(mutex_);
		answers_.push_back({status, std::move(body)});
	}
	std::vector<std::string> Requests()
	{
		std::lock_guard lock(mutex_);
		return requests_;
	}

private:
	struct Canned {
		int status;
		std::string body;
	};
	void Serve(SOCKET client)
	{
		std::string request;
		char buffer[4096];
		std::size_t expected = std::string::npos;
		for (;;) {
			const int got = recv(client, buffer, sizeof(buffer), 0);
			if (got <= 0) return;
			request.append(buffer, static_cast<std::size_t>(got));
			const auto head = request.find("\r\n\r\n");
			if (head == std::string::npos) continue;
			if (expected == std::string::npos) {
				const auto at = request.find("Content-Length: ");
				expected = head + 4 + (at == std::string::npos ? 0 : std::strtoul(request.c_str() + at + 16, nullptr, 10));
			}
			if (request.size() >= expected) break;
		}
		Canned answer{202, kAccepted};
		{
			std::lock_guard lock(mutex_);
			requests_.push_back(request);
			if (!answers_.empty()) {
				answer = answers_.front();
				answers_.pop_front();
			}
		}
		const std::string reply = "HTTP/1.1 " + std::to_string(answer.status) + " X\r\nContent-Type: application/json\r\n" +
			"Content-Length: " + std::to_string(answer.body.size()) + "\r\nConnection: close\r\n\r\n" + answer.body;
		send(client, reply.data(), static_cast<int>(reply.size()), 0);
	}
	std::mutex mutex_;
	std::deque<Canned> answers_;
	std::vector<std::string> requests_;
	// Last, so it only starts serving once the rest is built.
	sf4e_test::LoopbackServer server_;
};

// A settings folder of the test's own, emptied first.
fs::path Folder(const char* name)
{
	const fs::path folder = fs::temp_directory_path() / "desync-courier-test" / name;
	fs::remove_all(folder);
	fs::create_directories(folder);
	return folder;
}

Spooled Report(std::int64_t time, const std::string& comment = "SFxT desync: build aaaaaaaaaaaa match m.1.1\nCheckpoint 120")
{
	Spooled spooled;
	spooled.time = time;
	spooled.appVersion = "1.0.0-beta.16";
	spooled.buildId = kBuild;
	spooled.sourceRevision = "abc123";
	spooled.comment = comment;
	spooled.detail = "detail line\n";
	spooled.logTail = "checkpoint: 90 00000000000000aa\nplayer1 joined\n";
	return spooled;
}

void Spool(const fs::path& settings, const Spooled& spooled, const wchar_t* tag)
{
	std::string error;
	CHECK(WriteSpool(SpoolFolder(settings.wstring()), spooled, tag, error) == Written::Written);
}

CourierSetup Setup(const fs::path& settings, FakeIntake& intake, std::vector<std::string>& lines)
{
	CourierSetup setup;
	setup.settingsDirectory = settings.wstring();
	setup.channel = "beta";
	setup.sentReports = settings / "sent-reports.json";
	const int port = intake.Port();
	setup.upload = [port](const Multipart& multipart, const std::function<bool()>& cancelled) {
		return sf4e::testing::HttpPostReportLoopback(port, multipart.contentType, multipart.body, cancelled);
	};
	setup.identity = [](const std::function<bool()>&) { return Identity{true, Account{{"player1"}}}; };
	setup.log = [&lines](const std::string& line) {
		std::printf("  %s\n", line.c_str());
		lines.push_back(line);
	};
	return setup;
}

// The report's log, as the courier names it: this build's product's game log.
std::string LogPart()
{
	std::string name;
	for (const wchar_t* c = ember::Product().gameLog; *c; ++c) name += static_cast<char>(*c);
	return "filename=\"" + name + "\"";
}

bool Contains(const std::string& text, const std::string& part)
{
	return text.find(part) != std::string::npos;
}

void TheTitleAndTheLog()
{
	CHECK(Title("SFxT", Seen::Fighter, kBuild, "0a-1-7.1.2") == "SFxT desync: build aaaaaaaaaaaa match 0a-1-7.1.2");
	CHECK(Title("SFxT", Seen::Watcher, kBuild, "") == "SFxT desync seen by a watcher: build aaaaaaaaaaaa");
	CHECK(Title("SFxT", Seen::Test, kBuild, "m") == "SFxT desync (test): build aaaaaaaaaaaa match m");
	// Never more than the intake takes, never half a character.
	std::string long_(1999, 'x');
	long_ += "\xC3\xA9\xC3\xA9";
	CHECK(FitComment(long_).size() == 2001);
	CHECK(TailLines("partial\nkeep 1\r\nskip me\nkeep 2\n", true, "skip", 300) == "keep 1\nkeep 2\n");
	CHECK(TailLines("a\nb\nc\n", false, "", 2) == "b\nc\n");
	const std::string log = ReportLog("Title\nbody", "d1\n", "tail 1\ntail 2\n", "sfxt.log");
	CHECK(log == "Title\nbody\n\nd1\n\nThe last lines of sfxt.log before the desync (redacted):\ntail 1\ntail 2\n");
	// A tail larger than the log's room loses its oldest lines, whole.
	std::string tail;
	for (int i = 0; i < 20000; ++i) tail += "line " + std::to_string(i) + "\n";
	const std::string fitted = ReportLog("T", "", tail, "sfxt.log");
	CHECK(fitted.size() <= kLogBytes && Contains(fitted, "line 19999\n") && !Contains(fitted, "line 0\n"));
}

void TheSpoolFile()
{
	const Spooled spooled = Report(kNow);
	const auto read = ParseSpool(SpoolJson(spooled));
	CHECK(read && read->time == kNow && read->buildId == kBuild && read->comment == spooled.comment &&
		read->detail == spooled.detail && read->logTail == spooled.logTail && !read->watcher);
	Spooled bad = spooled;
	bad.buildId = "abc";
	CHECK(!ParseSpool(SpoolJson(bad)));
	bad = spooled;
	bad.comment.clear();
	CHECK(!ParseSpool(SpoolJson(bad)));
	CHECK(!ParseSpool("{\"schema\":1}") && !ParseSpool("not json"));

	const fs::path settings = Folder("spool");
	for (int i = 0; i < static_cast<int>(kSpoolLimit); ++i) Spool(settings, Report(kNow + 9 - i), std::to_wstring(i).c_str());
	std::string error;
	CHECK(WriteSpool(SpoolFolder(settings.wstring()), Report(kNow), L"over", error) == Written::Full);
	const auto waiting = Waiting(SpoolFolder(settings.wstring()));
	CHECK(waiting.size() == kSpoolLimit);
	CHECK(waiting.front().filename().wstring().rfind(std::to_wstring(kNow + 9 - (kSpoolLimit - 1)), 0) == 0); // oldest first
}

void TheIntakesAnswers()
{
	// The one reader of an answer (ReadIntakeAnswer) and what the courier makes of it (VerdictOf).
	const auto judged = [](const sf4e::HttpResponse& answer, bool withLog, Verdict verdict, IntakeResult result,
							const std::string& reason) {
		const Outcome outcome = Judge(answer, withLog);
		return outcome.verdict == verdict && outcome.answer.result == result && outcome.answer.reason == reason;
	};
	sf4e::HttpResponse answer;
	answer.request.ok = true;
	answer.request.statusCode = 202;
	answer.body = kAccepted;
	CHECK(judged(answer, true, Verdict::Delivered, IntakeResult::Received, "") && Judge(answer, true).answer.id.size() == 32);
	answer.request.ok = false;
	answer.request.statusCode = 400;
	answer.body = "{\"reason\":\"unknown_log_filename\"}";
	CHECK(judged(answer, true, Verdict::WithoutLog, IntakeResult::Refused, "unknown_log_filename"));
	CHECK(judged(answer, false, Verdict::Refused, IntakeResult::Refused, "unknown_log_filename"));
	answer.request.statusCode = 503;
	answer.body.clear();
	CHECK(judged(answer, true, Verdict::Busy, IntakeResult::Unavailable, "http_503"));
	answer.request.statusCode = 429;
	CHECK(judged(answer, true, Verdict::Busy, IntakeResult::RateLimited, "rate_limit"));
	// 408 and 413 are the body refused, as the report workflow reads them: a desync report has no dump to leave out, so
	// it is refused for good.
	answer.request.statusCode = 408;
	CHECK(judged(answer, true, Verdict::Refused, IntakeResult::BodyRefused, "http_408"));
	answer.request.statusCode = 413;
	CHECK(judged(answer, true, Verdict::Refused, IntakeResult::BodyRefused, "http_413"));
	answer.request.statusCode = 403;
	answer.body = "{\"reason\":\"banned\"}";
	CHECK(judged(answer, true, Verdict::Refused, IntakeResult::Refused, "banned"));
	answer.body.clear();
	answer.request.statusCode = 0;
	answer.request.error = sf4e::HttpErrorKind::Timeout;
	CHECK(judged(answer, true, Verdict::Later, IntakeResult::TimedOut, "timeout"));

	// The record each answer settles, the same for both senders.
	sf4e::reports::Record record;
	SettleRecord(record, Judge(answer, true).answer);
	CHECK(record.status == sf4e::reports::Status::NotSent && record.reason == "timeout" && record.id.empty());
	answer.request.error = sf4e::HttpErrorKind::None;
	answer.request.statusCode = 429;
	SettleRecord(record, Judge(answer, true).answer);
	CHECK(record.status == sf4e::reports::Status::Refused && record.reason == "rate_limit");
	answer.request.ok = true;
	answer.request.statusCode = 202;
	answer.body = kAccepted;
	SettleRecord(record, Judge(answer, true).answer);
	CHECK(record.status == sf4e::reports::Status::Received && record.reason.empty() && record.id.size() == 32);
}

// A waiting report reaches the intake whole and redacted, and goes; the record of sent reports counts it.
void AReportIsSentAndDeleted()
{
	const fs::path settings = Folder("sent");
	CHECK(TurnReportsOn(settings.wstring()));
	Spool(settings, Report(kNow), L"1");
	FakeIntake intake;
	std::vector<std::string> lines;
	DesyncCourier courier(Setup(settings, intake, lines));
	courier.Pass(kNow + 5);
	const auto requests = intake.Requests();
	CHECK(requests.size() == 1);
	const std::string& sent = requests[0];
	CHECK(Contains(sent, "SFxT desync: build aaaaaaaaaaaa match m.1.1"));
	CHECK(Contains(sent, LogPart()));
	CHECK(Contains(sent, "detail line") && Contains(sent, "checkpoint: 90 00000000000000aa"));
	CHECK(!Contains(sent, "player1") && Contains(sent, "<user> joined"));
	CHECK(Contains(sent, "\"kind\":\"problem\"") && Contains(sent, "\"channel\":\"beta\""));
	CHECK(Waiting(SpoolFolder(settings.wstring())).empty());
	const History history = ReportHistory(settings / "sent-reports.json").Load();
	CHECK(history.readable && history.sent.size() == 1 && history.sent[0].status == Status::Received &&
		history.sent[0].automatic && history.sent[0].kind == "problem");
}

// A busy intake keeps the report for later, at most kTriesPerRun times in one courier's life; the next courier tries
// again and delivers it.
void ABusyIntakeKeepsItForLater()
{
	const fs::path settings = Folder("busy");
	CHECK(TurnReportsOn(settings.wstring()));
	Spool(settings, Report(kNow), L"1");
	FakeIntake intake;
	for (int i = 0; i < DesyncCourier::kTriesPerRun; ++i) intake.Answer(503, "{\"reason\":\"busy\"}");
	std::vector<std::string> lines;
	{
		DesyncCourier courier(Setup(settings, intake, lines));
		for (int pass = 0; pass < DesyncCourier::kTriesPerRun + 2; ++pass) courier.Pass(kNow + pass);
		CHECK(intake.Requests().size() == static_cast<std::size_t>(DesyncCourier::kTriesPerRun));
		CHECK(Waiting(SpoolFolder(settings.wstring())).size() == 1);
		// A busy intake spent none of the day's slots.
		const History history = ReportHistory(settings / "sent-reports.json").Load();
		CHECK(history.readable && history.sent.empty());
	}
	DesyncCourier next(Setup(settings, intake, lines));
	next.Pass(kNow + 10);
	CHECK(intake.Requests().size() == static_cast<std::size_t>(DesyncCourier::kTriesPerRun) + 1);
	CHECK(Waiting(SpoolFolder(settings.wstring())).empty());
}

// A busy answer is "try later": the report waits, the day's slot is given back, and the retry that is accepted uses one.
void ABusyAnswerThenAcceptedUsesOneSlot()
{
	const fs::path settings = Folder("busy-then-accepted");
	CHECK(TurnReportsOn(settings.wstring()));
	Spool(settings, Report(kNow), L"1");
	FakeIntake intake;
	intake.Answer(503, "{\"reason\":\"busy\"}");
	std::vector<std::string> lines;
	DesyncCourier courier(Setup(settings, intake, lines));
	courier.Pass(kNow);
	CHECK(ReportHistory(settings / "sent-reports.json").Load().sent.empty());
	courier.Pass(kNow + 1);
	CHECK(intake.Requests().size() == 2);
	CHECK(Waiting(SpoolFolder(settings.wstring())).empty());
	const History history = ReportHistory(settings / "sent-reports.json").Load();
	CHECK(history.readable && history.sent.size() == 1 && history.sent[0].status == Status::Received);
}

// A real refusal is final: the file goes, there is no second request, and the send counts.
void ARefusalIsFinal()
{
	const fs::path settings = Folder("refused");
	CHECK(TurnReportsOn(settings.wstring()));
	Spool(settings, Report(kNow), L"1");
	FakeIntake intake;
	intake.Answer(403, "{\"reason\":\"banned\"}");
	std::vector<std::string> lines;
	DesyncCourier courier(Setup(settings, intake, lines));
	courier.Pass(kNow);
	courier.Pass(kNow + 1);
	CHECK(intake.Requests().size() == 1);
	CHECK(Waiting(SpoolFolder(settings.wstring())).empty());
	const History history = ReportHistory(settings / "sent-reports.json").Load();
	CHECK(history.readable && history.sent.size() == 1 && history.sent[0].status == Status::Refused &&
		history.sent[0].reason == "banned");
}

// An intake that does not take the product's log yet gets the report once more, without it.
void AnIntakeWithoutTheLogGetsTheCommentAlone()
{
	const fs::path settings = Folder("nolog");
	CHECK(TurnReportsOn(settings.wstring()));
	Spool(settings, Report(kNow), L"1");
	FakeIntake intake;
	intake.Answer(400, "{\"reason\":\"unknown_log_filename\"}");
	std::vector<std::string> lines;
	DesyncCourier courier(Setup(settings, intake, lines));
	courier.Pass(kNow);
	const auto requests = intake.Requests();
	CHECK(requests.size() == 2);
	CHECK(Contains(requests[0], LogPart()) && !Contains(requests[1], LogPart()));
	CHECK(Contains(requests[1], "SFxT desync: build aaaaaaaaaaaa match m.1.1"));
	CHECK(Waiting(SpoolFolder(settings.wstring())).empty());
	CHECK(Contains(lines.back(), "without its log"));
}

// What is never sent goes unsent: a file over the size cap, one that is not a report, one older than a week; and every
// report while Send problem reports is off.
void WhatIsNeverSentIsDeleted()
{
	const fs::path settings = Folder("never");
	CHECK(TurnReportsOn(settings.wstring()));
	const fs::path folder = SpoolFolder(settings.wstring());
	Spool(settings, Report(kNow - kSpoolMaxAgeSeconds - 1), L"old");
	{
		std::ofstream big(folder / (std::to_wstring(kNow) + L"-big" + kSpoolExtension), std::ios::binary);
		big << std::string(static_cast<std::size_t>(DesyncCourier::kFileBytes) + 1, ' ');
		std::ofstream junk(folder / (std::to_wstring(kNow) + L"-junk" + kSpoolExtension), std::ios::binary);
		junk << "{\"schema\":2}";
	}
	FakeIntake intake;
	std::vector<std::string> lines;
	{
		DesyncCourier courier(Setup(settings, intake, lines));
		courier.Pass(kNow);
	}
	CHECK(intake.Requests().empty());
	CHECK(Waiting(folder).empty());

	const fs::path off = Folder("off");
	sf4e::netplay::SettingsStore store(off.wstring());
	std::string error;
	CHECK(store.SaveLauncher({{"sendProblemReportsWithDump", false}}, error));
	CHECK(ReportsOn(off.wstring()) == std::optional<bool>(false));
	Spool(off, Report(kNow), L"1");
	DesyncCourier courier(Setup(off, intake, lines));
	courier.Pass(kNow);
	CHECK(intake.Requests().empty());
	CHECK(Waiting(SpoolFolder(off.wstring())).empty());
}

// A product's default turns reports on once; a player who turns them off afterwards keeps them off.
// The launcher's last look as the game ends: Settle waits for a pass that began after it, which sends what the game wrote
// just before. Without a thread there is nothing to wait for.
void SettleSendsWhatTheGameJustWrote()
{
	const fs::path settings = Folder("settle");
	CHECK(TurnReportsOn(settings.wstring()));
	FakeIntake intake;
	std::vector<std::string> lines;
	DesyncCourier courier(Setup(settings, intake, lines));
	CHECK(!courier.Settle(std::chrono::milliseconds(50)));
	courier.Start();
	const std::int64_t now =
		std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	Spool(settings, Report(now), L"1");
	CHECK(courier.Settle(std::chrono::seconds(20)));
	CHECK(intake.Requests().size() == 1);
	CHECK(Waiting(SpoolFolder(settings.wstring())).empty());
}

void ReportsAreOnOnceByDefault()
{
	const fs::path settings = Folder("default");
	CHECK(ReportsOn(settings.wstring()) != std::optional<bool>(true));
	CHECK(TurnReportsOnOnce(settings.wstring(), "testReportsOnByDefault"));
	CHECK(ReportsOn(settings.wstring()) == std::optional<bool>(true));
	std::string error;
	CHECK(sf4e::netplay::SettingsStore(settings.wstring()).SaveLauncher({{"sendProblemReportsWithDump", false}}, error));
	CHECK(TurnReportsOnOnce(settings.wstring(), "testReportsOnByDefault"));
	CHECK(ReportsOn(settings.wstring()) == std::optional<bool>(false));
}

} // namespace

int main()
{
	WSADATA data;
	CHECK(WSAStartup(MAKEWORD(2, 2), &data) == 0);
	TheTitleAndTheLog();
	TheSpoolFile();
	TheIntakesAnswers();
	AReportIsSentAndDeleted();
	ABusyIntakeKeepsItForLater();
	ABusyAnswerThenAcceptedUsesOneSlot();
	ARefusalIsFinal();
	AnIntakeWithoutTheLogGetsTheCommentAlone();
	WhatIsNeverSentIsDeleted();
	SettleSendsWhatTheGameJustWrote();
	ReportsAreOnOnceByDefault();
	fs::remove_all(fs::temp_directory_path() / "desync-courier-test");
	WSACleanup();
	std::printf("desync_courier_test: all tests passed\n");
	return 0;
}
