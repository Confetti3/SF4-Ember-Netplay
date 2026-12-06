#pragma once

// What a report reads from this PC and the player's settings, and nothing of the install: the Send problem reports
// setting (netplay/BoolPreferences.hxx), the names redaction removes, the Windows version and a multipart boundary. A
// sender that only sends what the game wrote down (DesyncCourier, ReportsDefault) links this alone; the report
// workflow (ReportWorkflow.hxx), which prepares reports from the install's files, builds on it.

#include "ProblemReport.hxx"

#include <chrono>
#include <functional>
#include <optional>
#include <string>

namespace sf4e { namespace reports {

// Send problem reports as saved in `settingsDirectory`, or nothing when the settings cannot be read; TurnReportsOn saves
// it on, as Always send asks.
std::optional<bool> ReportsOn(const std::wstring& settingsDirectory);
bool TurnReportsOn(const std::wstring& settingsDirectory);

// What redaction needs to know about the player, or that it could not be read.
struct Identity {
    bool ok = false;
    Account account;
};
// The player name from the settings in `settingsDirectory` and the Windows account. Settings busy in another process
// are tried again until `wait` is spent; anything still unread fails the whole identity, so a report is never prepared
// without the names it must remove.
Identity CollectIdentity(const std::wstring& settingsDirectory, const std::function<bool()>& cancelled,
    std::chrono::milliseconds wait = std::chrono::milliseconds(3000));

// "Windows <major>.<minor> build <n>" as the report's metadata names this PC's Windows.
std::string WindowsVersion();
// A multipart boundary no report is likely to hold ("EmberReport" and a GUID's digits); throws when no GUID can be made.
std::string ReportBoundary();

} } // namespace sf4e::reports
