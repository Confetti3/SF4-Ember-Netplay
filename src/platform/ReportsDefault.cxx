#include "ReportsDefault.hxx"

#include "ReportWorkflow.hxx"

#include "../netplay/SettingsStore.hxx"

#include <nlohmann/json.hpp>

namespace sf4e::reports {

bool TurnReportsOnOnce(const std::wstring& settingsDirectory, const char* markerKey)
{
	if (settingsDirectory.empty()) return false;
	const netplay::SettingsStore store(settingsDirectory);
	nlohmann::json saved;
	std::string error;
	if (!store.LoadLauncher(saved, error)) return false;
	if (saved.is_object() && saved.value(markerKey, false)) return true;
	if (!TurnReportsOn(settingsDirectory)) return false;
	return store.SaveLauncher({{markerKey, true}}, error);
}

} // namespace sf4e::reports
