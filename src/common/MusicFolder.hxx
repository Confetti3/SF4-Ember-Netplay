#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "MusicPlan.hxx"

// The player's own music folder (docs/design/MUSIC_PLAYER.md): its MP3s, at
// the top and in every subfolder, play on Ember's own voice. Plain code:
// what is in the folder and what each file is called.
namespace sf4e { namespace music {
// The id of the file at `relative`, its path from the folder.
TrackId OwnId(const std::filesystem::path& relative);
// Every .mp3 (in any case) in the folder and its subfolders, in their ids'
// order. A folder that is not there, or a file or subfolder that cannot be
// read, is skipped.
std::vector<OwnFile> ScanFolder(const std::filesystem::path& folder);
// The name an MP3's tags give it, from its first bytes (an ID3v2.3 or 2.4
// tag) or else its last 128 (ID3v1): "title · artist", or the one there
// is; empty without either.
std::string TagTitle(const std::vector<std::uint8_t>& head, const std::vector<std::uint8_t>& tail);
} }
