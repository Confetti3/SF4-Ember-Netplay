#pragma once

// A netplay desync's report, the parts every product shares (docs/design/DESYNC_REPORTS.md): the report's title, its
// log, the file the game writes it down in for the launcher, and how the intake's answer is read. A product supplies what
// differs: its name in the title, the match's id, the comment's body (the fighters, the checkpoint) and any detail lines
// (a region list). Nothing here reads a file, the clock or the network (DesyncSpool writes and lists the files,
// DesyncCourier sends them).
//
// A report is a "problem" report: the intake (server/ember-reports) makes its comment the Bugsink event's message, and
// Bugsink groups problems by the message's first line, so that line is a fixed title: the product, the kind of copy that
// saw it, the build and the match, so both players' reports of one desync land in one issue.

#include "ProblemReport.hxx"

#include "../common/sf4e__NetUtil.hxx"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace sf4e::reports::desync {

// The intake's limits a report keeps to (ProblemReport.hxx).
constexpr std::size_t kCommentCharacters = 2000;
constexpr std::size_t kLogBytes = 192 * 1024;
// The game log's lines before the desync a report carries.
constexpr std::size_t kTailLines = 300;

// Who saw the desync: a fighter, a watcher (whose mismatch is a diagnostic only), or a developer's forced desync.
enum class Seen { Fighter, Watcher, Test };

// The comment's first line, which Bugsink groups by: "<product> desync: build <first 12 digits of the build id> match
// <match>", with "desync seen by a watcher:" or "desync (test):" for the other two; " match <match>" only with a match.
std::string Title(std::string_view product, Seen seen, std::string_view buildId, std::string_view match);

// `text` cut to kCommentCharacters UTF-8 characters, never inside one.
std::string FitComment(std::string text);

// The last `lines` lines of a game log before the report was written, leaving out each line that holds `skip` (the
// detail lines the report carries already; empty: none left out). `cut`: the text starts somewhere inside the log, so
// its first line is partial and goes.
std::string TailLines(std::string_view log, bool cut, std::string_view skip, std::size_t lines = kTailLines);

// The report's log, `logName` (the product's game log): the comment, the detail lines, then as much of the log's
// already redacted tail as fits in kLogBytes, its oldest lines going first.
std::string ReportLog(std::string_view comment, std::string_view detail, std::string_view redactedTail, std::string_view logName);

// What the game writes down for the launcher (DesyncSpool, DesyncCourier): one JSON file per desync.
struct Spooled {
	std::int64_t time = 0; // unix seconds, when it was written
	std::string appVersion, buildId, sourceRevision;
	bool watcher = false;
	// The detail lines (SFV's region hashes; empty for a product that has none) and the log's tail as the log has it,
	// not redacted.
	std::string comment, detail, logTail;
};
std::string SpoolJson(const Spooled& spooled);
// The file's report, or nothing when it is not one this code writes (a field missing or of the wrong kind, a build id
// that is not 64 hex digits, an empty or too long comment).
std::optional<Spooled> ParseSpool(std::string_view text);

// What one upload's answer (ReadIntakeAnswer, the reader every sender shares) means for a report's file.
enum class Verdict {
	Delivered,  // Received or Incomplete: the intake has it: the file goes
	WithoutLog, // refused as unknown_log_filename while it carried the log: the intake does not take the product's log
	            // yet: send it once more without the log
	Later,      // no answer (TimedOut, NoConnection, Cancelled): the file stays for a later try, and the send counts
	Busy,       // RateLimited or Unavailable: the intake cannot take it now: the file stays, the send does not count
	Refused,    // BodyRefused or Refused: the intake refused the report or its body: the file goes
};
// `withLog`: the upload carried the report's log.
Verdict VerdictOf(const reports::IntakeAnswer& answer, bool withLog);
// One upload: the intake's answer as read, which the record of sent reports takes (SettleRecord), and its verdict.
struct Outcome {
	Verdict verdict = Verdict::Later;
	reports::IntakeAnswer answer;
};
Outcome Judge(const sf4e::HttpResponse& response, bool withLog);

} // namespace sf4e::reports::desync
