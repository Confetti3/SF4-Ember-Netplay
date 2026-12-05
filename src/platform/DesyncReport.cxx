#include "DesyncReport.hxx"

#include "ProblemReport.hxx"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <deque>

namespace sf4e::reports::desync {

namespace {

// The spool file's format: 2 since the library holds it (SFV Ember's own was 1, with "region_lines" for "detail").
constexpr int kSpoolSchema = 2;

// The last `bytes` bytes of `text` or fewer, starting at a line's start.
std::string_view LastLines(std::string_view text, std::size_t bytes)
{
	if (text.size() <= bytes) return text;
	text.remove_prefix(text.size() - bytes);
	const std::size_t newline = text.find('\n');
	return newline == std::string_view::npos ? std::string_view() : text.substr(newline + 1);
}

bool HexDigits(const std::string& text, std::size_t count)
{
	return text.size() == count && std::all_of(text.begin(), text.end(), [](char c) {
		return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
	});
}

} // namespace

std::string Title(std::string_view product, Seen seen, std::string_view buildId, std::string_view match)
{
	const char* kind = seen == Seen::Watcher ? " desync seen by a watcher: build " :
		seen == Seen::Test ? " desync (test): build " : " desync: build ";
	std::string title = std::string(product) + kind + std::string(buildId.substr(0, 12));
	if (!match.empty()) title += " match " + std::string(match);
	return title;
}

std::string FitComment(std::string text)
{
	std::size_t seen = 0;
	for (std::size_t i = 0; i < text.size(); ++i) {
		if ((static_cast<unsigned char>(text[i]) & 0xC0) == 0x80) continue; // a continuation byte
		if (seen++ == kCommentCharacters) {
			text.resize(i);
			break;
		}
	}
	return text;
}

std::string TailLines(std::string_view log, bool cut, std::string_view skip, std::size_t lines)
{
	if (cut) {
		const std::size_t newline = log.find('\n');
		log = newline == std::string_view::npos ? std::string_view() : log.substr(newline + 1);
	}
	std::deque<std::string_view> kept;
	while (!log.empty() && lines) {
		const std::size_t newline = log.find('\n');
		std::string_view line = log.substr(0, newline);
		log = newline == std::string_view::npos ? std::string_view() : log.substr(newline + 1);
		if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
		if (!skip.empty() && line.find(skip) != std::string_view::npos) continue;
		kept.push_back(line);
		if (kept.size() > lines) kept.pop_front();
	}
	std::string text;
	for (const std::string_view line : kept) {
		text.append(line);
		text += '\n';
	}
	return text;
}

std::string ReportLog(std::string_view comment, std::string_view detail, std::string_view redactedTail, std::string_view logName)
{
	std::string text(comment);
	text += "\n\n";
	text.append(detail);
	text += "\nThe last lines of ";
	text.append(logName);
	text += " before the desync (redacted):\n";
	if (text.size() >= kLogBytes) {
		// The detail's last lines go, whole lines only.
		const std::size_t end = text.rfind('\n', kLogBytes - 1);
		text.resize(end == std::string::npos ? 0 : end + 1);
		return text;
	}
	text.append(LastLines(redactedTail, kLogBytes - text.size()));
	return text;
}

std::string SpoolJson(const Spooled& spooled)
{
	const nlohmann::json value = {{"schema", kSpoolSchema}, {"time", spooled.time}, {"app_version", spooled.appVersion},
		{"build_id", spooled.buildId}, {"source_revision", spooled.sourceRevision}, {"watcher", spooled.watcher},
		{"comment", spooled.comment}, {"detail", spooled.detail}, {"log_tail", spooled.logTail}};
	// A log line that is not UTF-8 is written with U+FFFD rather than lost.
	return value.dump(1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::optional<Spooled> ParseSpool(std::string_view text)
{
	const nlohmann::json value = nlohmann::json::parse(text.begin(), text.end(), nullptr, false);
	if (!value.is_object() || !value.contains("schema") || value["schema"] != kSpoolSchema) return std::nullopt;
	Spooled spooled;
	const auto string = [&](const char* key, std::string& out) {
		if (!value.contains(key) || !value[key].is_string()) return false;
		out = value[key].get<std::string>();
		return true;
	};
	if (!value.contains("time") || !value["time"].is_number_integer() || !value.contains("watcher") ||
		!value["watcher"].is_boolean() || !string("app_version", spooled.appVersion) ||
		!string("build_id", spooled.buildId) || !string("source_revision", spooled.sourceRevision) ||
		!string("comment", spooled.comment) || !string("detail", spooled.detail) || !string("log_tail", spooled.logTail)) {
		return std::nullopt;
	}
	spooled.time = value["time"].get<std::int64_t>();
	spooled.watcher = value["watcher"].get<bool>();
	if (!HexDigits(spooled.buildId, 64) || spooled.comment.empty() || FitComment(spooled.comment).size() != spooled.comment.size()) {
		return std::nullopt;
	}
	return spooled;
}

Outcome Judge(const sf4e::HttpResponse& answer, bool withLog)
{
	Outcome outcome;
	const int status = answer.request.statusCode;
	if (answer.request.ok) {
		const nlohmann::json body = nlohmann::json::parse(answer.body, nullptr, false);
		const std::string id =
			body.is_object() && body.contains("id") && body["id"].is_string() ? body["id"].get<std::string>() : std::string();
		outcome.verdict = Verdict::Delivered;
		if (ValidReportId(id)) {
			outcome.id = id;
		} else {
			outcome.reason = "no_id";
		}
		return outcome;
	}
	if (answer.cancelled) {
		outcome.reason = "cancelled";
		return outcome;
	}
	// A 202 whose receipt broke off: the intake stored the report.
	if (status == 202) {
		outcome.verdict = Verdict::Delivered;
		outcome.reason = "incomplete";
		return outcome;
	}
	if (status == 0) {
		outcome.reason = answer.request.error == sf4e::HttpErrorKind::Timeout ? "timeout" : "no_connection";
		return outcome;
	}
	outcome.reason = IntakeReason(answer.body);
	if (outcome.reason.empty()) outcome.reason = "http_" + std::to_string(status);
	if (status == 400 && withLog && outcome.reason == "unknown_log_filename") {
		outcome.verdict = Verdict::WithoutLog;
	} else if (status == 408 || status == 429 || status >= 500) {
		outcome.verdict = Verdict::Later;
	} else {
		outcome.verdict = Verdict::Refused;
	}
	return outcome;
}

} // namespace sf4e::reports::desync
