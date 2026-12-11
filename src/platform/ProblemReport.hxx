#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>
#include "../common/UpdateChannel.hxx"
#include "../common/sf4e__NetUtil.hxx"

namespace sf4e { namespace reports {
constexpr std::size_t LogLimit = 192 * 1024;
constexpr std::size_t DumpLimit = 4 * 1024 * 1024;
constexpr std::size_t HeaderLimit = 256;
constexpr std::size_t BodyLimit = 5 * 1024 * 1024;
struct Metadata {
    std::string kind = "problem", appVersion, channel, buildId, sourceRevision, windowsVersion;
    std::optional<std::uint32_t> exitCode, exceptionCode;
    std::optional<std::uint64_t> crashAddress;
    // For a report about one run of the game (kind crash or start_failure):
    // whether sf4e.log is the log of that run, as "this_session",
    // "earlier_session" (left out: written before the run began) or "absent".
    // Empty for a typed problem report, whose log is the one on disk.
    std::string gameLog;
    // For kind start_failure: how far start-up got ("before_signal" or
    // "after_signal", the Sidecar signal to the launcher) and what the
    // launcher knew about why, as a comma list of short codes
    // ("steam_appid_missing", "outside_steam"). They travel in the report
    // header, and a start failure's wire kind is crash (MetaJson).
    std::string phase, hint;
};
struct Log { std::string name, text; };
struct Report {
    Metadata meta;
    std::vector<Log> logs;
    std::string minidump;
};
struct CrashContext {
    std::optional<std::uint32_t> exitCode, exceptionCode;
    std::optional<std::uint64_t> address;
    std::filesystem::path smallDump;
    // Set when the game ended during its own start-up (common/CrashReport.hxx,
    // ClassifyStartFailure): the report is a start failure, not a crash.
    std::string startPhase, startHint;
    std::filesystem::file_time_type started = (std::filesystem::file_time_type::max)();
};
// A report the player sends from its preview. The small dump goes with it
// unless the player turns Small dump off for this report. A report sent
// without a press is not a Submission (ReportWorkflow.hxx: AutomaticCrash).
struct Submission {
    std::string comment;
    bool includeDump = true;
    std::shared_ptr<const Report> preview;
};
struct Multipart { std::string contentType, body; };
// The player's Windows account and Ember name, read on the report worker:
// the user name, the profile folder's name in its long and 8.3 forms, the PC
// name and the player name. Each that stands alone in a log line becomes
// <user>, however short, under Unicode case folding and in any script, written
// plainly or inside a JSON string (escaped quotes and backslashes, and
// four-digit hex escapes).
struct Account { std::vector<std::string> names; };
std::string RedactLine(std::string_view line, const Account& account = {});
std::string Utf8Tail(std::string_view bytes, std::size_t limit = LogLimit);
std::size_t CharacterCount(std::string_view text);
nlohmann::json MetaJson(const Metadata& meta, const std::string& comment);
// The first line of launcher.log in a report about one run of the game, with
// the facts the metadata has no field for:
//   report: kind=start_failure phase=before_signal hint=steam_appid_missing game_log=earlier_session
// kind is crash or start_failure, and phase, hint and game_log appear when
// set. The metadata keeps the first release's schema, so every service accepts
// the report and a newer one reads the line. Empty for a typed report; at most
// HeaderLimit bytes with the fields BuildMultipart accepts.
std::string ReportHeader(const Metadata& meta);
bool BuildMultipart(const Report& report, const Submission& submission, const std::string& boundary,
    Multipart& result, std::string& error);
// The intake's name for the channel this build updates from.
const char* ReportChannel(updates::UpdateChannel channel);
// `afterRead` runs after each log's tail is read; tests change the log there.
Report Collect(const std::filesystem::path& logsDirectory, Metadata meta, const CrashContext& crash,
    const std::function<bool()>& cancelled, const Account& account = {},
    const std::function<void(const std::filesystem::path&)>& afterRead = {});

// The record of the reports this PC sent (ReportHistory.hxx). Pending: a
// send was reserved and has not finished, as when its upload was cut off.
// Received: the intake stored it. Refused: it answered, but not with 202.
// NotSent: no answer came, such as no connection or a cancel.
enum class Status { Pending, Received, Refused, NotSent };
struct Record {
    std::int64_t time = 0;  // seconds since 1970, UTC, when the send was reserved
    Status status = Status::Pending;
    // kind: "crash" or "problem" (a start failure counts as "crash"); id: 32 lowercase hex digits or empty;
    // reason: a short code of a-z, 0-9 and '_', or empty; attempt: 16
    // lowercase hex digits that tie the outcome to its reservation.
    std::string kind = "crash", id, reason, attempt;
    bool dump = false;       // the small dump went with it
    bool automatic = false;  // it went without a press
};
constexpr std::size_t SentKept = 50;
constexpr std::size_t SentFileLimit = 64 * 1024;
// Oldest first, at most SentKept.
void Append(std::vector<Record>& sent, Record record);
std::string SentJson(const std::vector<Record>& sent);
// The record as this code writes it, or nothing when the text is anything
// else: a damaged record is never read as a shorter one.
std::optional<std::vector<Record>> ParseSent(std::string_view text);

// How one upload ended. A complete answer (the intake's 202, PostReport) is Received. Otherwise a cancel comes first,
// then a 429. Once a status line exists the exchange had written the whole request, dump included, so the status decides
// whatever then timed out: a 202 whose answer did not arrive whole is Incomplete (the intake stored the report and only
// the receipt was lost), a 408 or 413 is BodyRefused (the body, a dump if it had one, may be the cause), a 5xx is
// Unavailable (the intake could not take it now) and any other status is Refused. Only a transfer that never got a
// status line is TimedOut, or NoConnection when it did not time out either.
enum class IntakeResult { Received, Cancelled, RateLimited, TimedOut, Incomplete, BodyRefused, Unavailable, Refused, NoConnection };
// The intake's answer to one upload, read once by the one reader every sender uses (the report workflow, the desync
// courier), which then decides only what the answer means to it.
struct IntakeAnswer {
    IntakeResult result = IntakeResult::NoConnection;
    int status = 0;     // the HTTP status, 0 when no status line came
    std::string id;     // the report id of a Received answer (32 lowercase hex digits), or empty when it held none
    // The short code the record of sent reports keeps: empty for a Received answer with an id, "no_id" for one
    // without, "incomplete", "cancelled", "rate_limit", "timeout" and "no_connection"; for a BodyRefused, Unavailable
    // or Refused answer the intake's own (a-z, 0-9 and '_', at most 40), else "http_<status>".
    std::string reason;
    std::string retryAfter; // the answer's Retry-After header, as sent
};
// `cancelled`: the sender's own cancel, which ends the upload like the answer's.
IntakeAnswer ReadIntakeAnswer(const HttpResponse& answer, bool cancelled);
// `record`, the counted send, settled by `answer`: Received for Received and Incomplete (the intake holds it), Refused
// for a rate limit, a body refused, an intake unavailable or a refusal, NotSent when no answer came; its reason and id.
void SettleRecord(Record& record, const IntakeAnswer& answer);

// With Send problem reports on, at most this many reports a day go without a
// press, so a game that crashes at every start cannot keep sending.
constexpr int AutomaticPerDay = 3;
// The two kinds a record of sent reports holds ("crash", "problem").
enum class ReportKind { Crash, Problem };
ReportKind KindOf(const Record& record);
// A day's automatic reports. Problem reports (the desync courier's) share the
// crash budget while `problems` is 0; above 0 they have a budget of their own,
// and each kind counts only its own reports (Branding::problemReportsPerDay).
struct AutomaticBudget {
    int crashes = AutomaticPerDay;
    int problems = 0;
};
// Every report the budget counts that was sent in the last day counts, pending
// ones too, and so does one dated after `now`.
bool AutomaticAllowed(const std::vector<Record>& sent, std::int64_t now, ReportKind kind, AutomaticBudget budget);
} }
