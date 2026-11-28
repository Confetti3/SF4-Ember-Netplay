#pragma once
#include <cstring>

// Ultra music (Training > Data > Ultra music, on by default). Every battle frame
// (0x5e1c50) the game picks one of three tracks of the stage's music and hands it
// to the battle's sound unit (vslot 14, 0x591670): 0 the stage's own, 1 while all
// fighters' Revenge gauges are at least half full, 2 when time or vitality runs
// low. The three play together and a switch only cross-fades them. Training keeps
// the Revenge gauges full, so the second track plays all the time; with the
// setting off, Training asks for the stage's own instead. Music is not part of
// the battle's state: no save state or state hash holds it.
namespace sf4e { namespace ultra_music {
constexpr int StageTrack = 0, UltrasTrack = 1;
// The track the sound unit is handed for the one the game asked for.
inline int Track(int asked, bool training, bool ultraMusic) {
	return training && !ultraMusic && asked == UltrasTrack ? StageTrack : asked;
}
// The sound unit's track setter's first whole instructions in this game build
// (Sound::Unit::SetTrack, RVA 0x191670): push ebp; mov ebp, esp; cmp dword [ecx+8], 0.
constexpr unsigned char Native[] = {0x55, 0x8B, 0xEC, 0x83, 0x79, 0x08, 0x00};
inline bool IsNative(const unsigned char* at) { return std::memcmp(at, Native, sizeof Native) == 0; }

// Hooks the setter, unless it holds other bytes (logged once). Inside DetourTransaction.
void Install();
// The saved setting. Any thread.
void Use(bool on);
// Whether the hook is on, so the setting does something; the Data page greys it otherwise.
bool Available();
} }
