#pragma once

// A product that sends problem reports, crashes' and desyncs', unless the player turns them off
// (docs/design/DESYNC_REPORTS.md). The library's default is off (PlayerPreferences::sendProblemReports: SF4 Ember asks
// first), and a player who ever saved their settings has that default saved too, so it cannot tell a choice from a
// default. Such a product's launcher therefore turns the setting on once, before its first game, and records that it
// did under its own marker; from then on it is the player's setting like any other, shown in Settings, Problem reports.

#include <string>

namespace sf4e::reports {

// Turns Send problem reports on in `settingsDirectory` once, unless the launcher settings hold `markerKey` already;
// then records `markerKey`. True when the setting is on afterwards, or was left as the player has it since. False when
// the settings cannot be read or saved (nothing else depends on it: the launcher logs it).
bool TurnReportsOnOnce(const std::wstring& settingsDirectory, const char* markerKey);

} // namespace sf4e::reports
