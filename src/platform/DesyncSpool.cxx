#include "DesyncSpool.hxx"

#include <windows.h>

#include <algorithm>
#include <fstream>
#include <system_error>

namespace sf4e::reports::desync {

namespace {

bool IsReport(const std::filesystem::path& path)
{
	const std::wstring name = path.filename().wstring();
	const std::wstring extension = kSpoolExtension;
	return name.size() > extension.size() && name.compare(name.size() - extension.size(), extension.size(), extension) == 0;
}

} // namespace

std::filesystem::path SpoolFolder(const std::wstring& settingsDirectory)
{
	return std::filesystem::path(settingsDirectory) / kSpoolFolder;
}

std::vector<std::filesystem::path> Waiting(const std::filesystem::path& folder)
{
	std::vector<std::filesystem::path> waiting;
	std::error_code ec;
	for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
		if (IsReport(it->path())) waiting.push_back(it->path());
	}
	// Named by the time they were written: oldest first.
	std::sort(waiting.begin(), waiting.end());
	return waiting;
}

Written WriteSpool(const std::filesystem::path& folder, const Spooled& spooled, const std::wstring& tag, std::string& error)
{
	std::error_code ec;
	std::filesystem::create_directories(folder, ec);
	if (ec) {
		error = "the folder could not be made (" + ec.message() + ")";
		return Written::Failed;
	}
	if (Waiting(folder).size() >= kSpoolLimit) return Written::Full;
	const std::wstring stem = std::to_wstring(spooled.time) + L"-" + tag;
	const std::filesystem::path target = folder / (stem + kSpoolExtension);
	const std::filesystem::path partial = folder / (stem + L".tmp");
	{
		std::ofstream file(partial, std::ios::binary | std::ios::trunc);
		file << SpoolJson(spooled);
		file.close();
		if (!file) {
			std::filesystem::remove(partial, ec);
			error = "the file could not be written";
			return Written::Failed;
		}
	}
	if (!MoveFileExW(partial.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		error = "the file could not be named (Win32 " + std::to_string(GetLastError()) + ")";
		std::filesystem::remove(partial, ec);
		return Written::Failed;
	}
	return Written::Written;
}

} // namespace sf4e::reports::desync
