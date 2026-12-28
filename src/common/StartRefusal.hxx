#pragma once

// Why a process the launcher starts (the game, the networking helper) was
// refused, as the player is told. Win32 2 (and 226, ERROR_VIRUS_DELETED) mean
// the file is gone from the folder, 225 (ERROR_VIRUS_INFECTED) that Windows
// refused to run it: in reports both were security software, and the bare
// error number told players nothing. 740 (ERROR_ELEVATION_REQUIRED) means the
// file is marked to run as administrator. A bare access denied (5) proves
// nothing about its cause and stays Other.
#include <cstdint>

namespace sf4e { namespace netplay {

enum class StartRefusal { ElevationRequired, Missing, Blocked, Other };

inline StartRefusal ClassifyStartRefusal(std::uint32_t win32) {
    switch (win32) {
    case 740: return StartRefusal::ElevationRequired;
    case 2: case 226: return StartRefusal::Missing;
    case 225: return StartRefusal::Blocked;
    default: return StartRefusal::Other;
    }
}

} }
