#pragma once
#include <variant>

#include "MusicChoices.hxx"

namespace sf4e { namespace music {

// What the music player (Settings, the F12 panel, the phone) asks of the game
// (commands::Music): a choice set, a track added to My mix or taken out, one of
// its buttons, a track of the library to play next, a level of the game's
// music volume (MusicVolume.hxx), or the folder picker opened. The folder
// itself is set only by the picker's answer.
struct Change { Setting setting = Setting::Menu; int value = 0; };
struct ToggleMix { TrackId track; };
// The player's buttons, and for the own music folder: open it in Explorer, read it again.
enum class Button : unsigned char { Pause, Play, Next, Previous, OpenFolder, Rescan };
struct PlayNext { TrackId track; };
// 0..TopVolumeLevel.
struct Volume { int level = 0; };
struct PickFolder {};
using Request = std::variant<Change, ToggleMix, Button, PlayNext, Volume, PickFolder>;

// The track a request names, if it names one.
inline const TrackId* TrackOf(const Request& request) {
    if (const auto* mix = std::get_if<ToggleMix>(&request)) return &mix->track;
    if (const auto* next = std::get_if<PlayNext>(&request)) return &next->track;
    return nullptr;
}

// A change applied to the choices as they are now, so two senders never write
// over each other's. False for anything out of range.
inline bool Apply(const Change& change, Choices& choices) { return choices.Set(change.setting, change.value); }
inline bool Apply(const ToggleMix& mix, Choices& choices) {
    if (!Find(mix.track) && !mix.track.IsOwn()) return false;
    choices.ToggleMix(mix.track);
    return true;
}

} }
