#pragma once
#include <algorithm>

// The game's own Options music volume, which the music controls step: a
// level 0..9 in the options' sound settings (OptionSoundSetting +4). The game
// rejects a higher one and puts every sound setting back to its default.
// The game applies it as SetCategoryVolume(0, LevelVolume(level)): silent at
// 0, else a tenth per level above it. C++11: MusicPanel.hxx includes it.
namespace sf4e { namespace music {
const int TopVolumeLevel = 9;
inline float LevelVolume(int level) { return level <= 0 ? 0.f : static_cast<float>((std::min)(level, TopVolumeLevel) + 1) * 0.1f; }
// As the controls show it: the share of full volume, 0, 20 ... 100.
inline int LevelPercent(int level) { return static_cast<int>(LevelVolume(level) * 100.f + .5f); }
// Left or Right from `level`, held at either end.
inline int SteppedLevel(int level, int delta) { return (std::max)(0, (std::min)(TopVolumeLevel, level + delta)); }
} }
