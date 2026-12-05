#pragma once

// The folder a product's desync reports wait in between the game, which writes one down as the desync is found (it may
// not reach the network, and must never stall on it), and the launcher's DesyncCourier, which sends them
// (docs/design/DESYNC_REPORTS.md). One JSON file per report (DesyncReport.hxx, SpoolJson), named so the oldest sorts
// first. Any thread; nothing here throws.

#include "DesyncReport.hxx"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace sf4e::reports::desync {

// The folder under the product's settings folder, and the files' extension.
constexpr const wchar_t* kSpoolFolder = L"desync-reports";
constexpr const wchar_t* kSpoolExtension = L".desync.json";
// At most this many wait; a desync past them is not written down.
constexpr std::size_t kSpoolLimit = 8;
// One older than this is never sent: its build is likely gone.
constexpr std::int64_t kSpoolMaxAgeSeconds = 7 * 24 * 60 * 60;

// `settingsDirectory`'s spool folder.
std::filesystem::path SpoolFolder(const std::wstring& settingsDirectory);

// The reports waiting in `folder`, oldest first; none when it cannot be listed.
std::vector<std::filesystem::path> Waiting(const std::filesystem::path& folder);

enum class Written {
	Written,
	Full,   // kSpoolLimit reports wait already
	Failed, // the folder or the file could not be made (`error` says why)
};
// `spooled` as one file in `folder` (made if missing), whole or not at all: written under a temporary name, then named
// "<time>-<tag><kSpoolExtension>", which the courier alone takes. `tag` tells two reports of one second apart (the
// process and the checkpoint).
Written WriteSpool(const std::filesystem::path& folder, const Spooled& spooled, const std::wstring& tag, std::string& error);

} // namespace sf4e::reports::desync
