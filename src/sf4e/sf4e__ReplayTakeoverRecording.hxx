#pragma once
// SF4's part of replay takeover's model (common/ReplayTakeover.hxx), in SF4's
// replay format (common/ReplayInputs.hxx, the game's "#BRP" records): one
// round's recorded inputs, frame by frame, which the takeover follows
// (sf4e__ReplayTakeover.cxx) and its self-test plays
// (sf4e__SelfTest__Takeover.cxx), and the directions of the pad word the
// battle reads, in which the other fighter's word is made
// (takeover::OtherWord). Header only, so ReplayTakeoverTest covers it.
#include <algorithm>
#include <cstdint>
#include <vector>

#include "../common/ReplayInputs.hxx"
#include "../common/ReplayTakeover.hxx"

namespace sf4e { namespace replaytakeover {

// The pad word's directions, the screen's (ReplayInputs.hxx: PadWord keeps
// them as recorded).
constexpr takeover::DirectionBits kPadDirections{replayinputs::Left, replayinputs::Right, replayinputs::Down};

// One round's recorded inputs, frame by frame (ReplayInputs::ReadStream).
class Recording {
public:
	Recording() = default;
	explicit Recording(const replayinputs::Round& round) : runs_(round.runs) {
		std::uint32_t start = 0;
		for (const auto& run : runs_) { starts_.push_back(start); start += run.frames; }
		frames_ = start;
	}
	std::uint32_t Frames() const { return frames_; }
	// The recorded bits of `side` on `frame`; nothing past the round's end.
	std::uint16_t At(int side, std::uint32_t frame) const {
		if (frame >= frames_ || side < 0 || side > 1) return 0;
		const auto at = std::upper_bound(starts_.begin(), starts_.end(), frame) - starts_.begin() - 1;
		return runs_[static_cast<std::size_t>(at)].inputs[side];
	}
private:
	std::vector<replayinputs::Run> runs_;
	std::vector<std::uint32_t> starts_;
	std::uint32_t frames_ = 0;
};

} }
