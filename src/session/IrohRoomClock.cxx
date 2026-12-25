// IrohRoom: the helper's clock check of this PC against Ember's server
// (sf4-net service/clock.rs), read into the line the game logs.
#include "IrohRoom.hxx"
#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <nlohmann/json.hpp>

namespace sf4e { namespace session {
using nlohmann::json;

IrohRoom::ClockReport IrohRoom::ReadClockReport(const json& event) {
	const bool off = event.at("off").get<bool>();
	return {off, fmt::format("Clock check: this PC's clock ran {:+.2f}% against Ember's server over {} s{}",
		event.at("drift_ppm").get<std::int32_t>() / 1e4, event.at("span_secs").get<std::uint32_t>(),
		off ? "; every opponent gets heavy rollback until it is fixed (CPU or BIOS clock settings back to default)" : "")};
}

void IrohRoom::LogClockReport(const json& event) {
	const auto clock = ReadClockReport(event);
	spdlog::log(clock.off ? spdlog::level::warn : spdlog::level::info, "{}", clock.line);
}

} }
