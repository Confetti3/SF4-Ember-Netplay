#pragma once

// How a replay's noted players show on a caption: each side's class as a band, and what Watch
// draws over a replay while it plays. A display rule beside the request, not part of it.

#include <string>

#include "ReplayRequest.hxx"
#include "SkillBadge.hxx"

namespace sf4e { namespace replay {

// The classes a replay noted (platform::replays::ArchivedReplay::classes) put
// on an export's caption as bands, when the player shows class emblems;
// nothing else changes. Only a class has a band: anything else stays 0.
inline void SetCaptionClasses(Caption& caption, const SkillBadge (&classes)[2], bool emblems) {
	for (int side = 0; side < 2; ++side)
		caption.band[side] = emblems && classes[side].HasClass() && classes[side].Valid() ? classes[side].band : 0;
}
// Keep the replay's names for games that supply their own plates. By default
// Watch only draws a caption when a named player has a class to show.
inline Caption WatchCaption(const std::string (&names)[2], const SkillBadge (&classes)[2], bool emblems) {
	Caption caption;
	SetCaptionClasses(caption, classes, emblems);
	for (int side = 0; side < 2; ++side) {
		caption.name[side] = names[side];
		if (names[side].empty()) caption.band[side] = 0;
		if (caption.band[side]) caption.names = true;
	}
	return caption;
}

} }
