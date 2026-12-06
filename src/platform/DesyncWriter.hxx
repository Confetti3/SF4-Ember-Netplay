#pragma once

// The game's side of a desync report (docs/design/DESYNC_REPORTS.md), the part every product shares: the product's
// verifier gathers what its game holds as it finds the battle's first mismatch and hands the writer the report, and a
// thread of the writer's own does everything that may wait on a disk: it asks whether Send problem reports is on
// (ReportFacts; nothing is written while it is off, nor past the spool's limit), hashes the game module (the one this
// code is linked into) for the build id, reads the tail of the product's game log and writes the file the launcher's
// DesyncCourier sends (DesyncSpool). Nothing there can stall or end the game: every failure is a log line and no report.
//
// A product keeps only what its game knows: the comment (DesyncReport.hxx's Title first), the match id it logs, the
// detail lines (none for a product whose checkpoints carry one hash) and who saw the desync.

#include "DesyncReport.hxx"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace sf4e::reports::desync {

// The product's part, the same for every report.
struct WriterSetup {
	std::string appVersion, sourceRevision;
	// The game log whose tail a report carries: its path (empty: no tail) and a call that puts what the log queued on
	// disk first (may be empty).
	std::wstring logPath;
	std::function<void()> flushLog;
	// The writer's lines, for the game log (either thread).
	std::function<void(const std::string&)> log;
};

// One desync as the product found it.
struct Found {
	Seen seen = Seen::Fighter;
	std::string match;  // the match id, for the log lines
	std::wstring tag;   // tells two reports of one second apart (WriteSpool): the process and the checkpoint
	std::string detail; // the detail lines (a region list); empty for none
	// The comment, made on the writer's thread once the build id its title names is read.
	std::function<std::string(std::string_view buildId)> comment;
};

// How much of the game log is read for the tail: kTailLines lines and room to spare.
constexpr std::size_t kLogReadBytes = 256 * 1024;
// Reports handed over and not yet written; more are dropped (a verifier reports at most one desync a battle, so this is
// never reached in play).
constexpr std::size_t kWriterQueue = 2;

// The queue and the writer's setup (DesyncWriter.cxx).
struct WriterState;

class DesyncWriter {
public:
	explicit DesyncWriter(WriterSetup setup);

	// Game thread: `found` queued for the writer's thread (started at the first). False, and a log line, when it is
	// dropped: the queue is full or no thread could be made.
	bool Submit(Found found);

private:
	// The thread holds it too: it may still be waiting as the game exits.
	std::shared_ptr<WriterState> state_;
};

} // namespace sf4e::reports::desync
