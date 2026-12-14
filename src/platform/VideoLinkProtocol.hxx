#pragma once

#include "VideoLink.hxx"

#include <windows.h>
#include <algorithm>
#include <cstddef>
#include <string>

// What the game's end of the video link (VideoLink.cxx) and the encoder's
// (VideoLinkServe.cxx) share: the shared memory's layout and the clock both
// stamp pictures with. VideoLink.hxx says how the link works.
namespace sf4e { namespace platform {

namespace video {
// The performance counter in 100 ns units: the clock of the encoder's Frame
// time, read by the game when it sends a picture and by the encoder for its sound.
inline long long Clock() {
	LARGE_INTEGER counter, frequency;
	QueryPerformanceCounter(&counter); QueryPerformanceFrequency(&frequency);
	return counter.QuadPart / frequency.QuadPart * 10000000 + counter.QuadPart % frequency.QuadPart * 10000000 / frequency.QuadPart;
}
}

namespace videolink {

constexpr unsigned kSlots = 4;
// The most sound one picture carries in a fast export, in 48 kHz stereo
// sample frames (ExportSoundClock.hxx: kMostPerPicture, with room to spare).
constexpr unsigned kSoundPerSlot = 2048;

// A real-time mixer cannot wait for video slots or the next Present. The game
// serializes producers; the encoder drains published stereo frames on every
// wake, on its timer, and at close. A power of two makes cursor wrap exact.
// 2^19 frames at 48 kHz covers the full ten-second encoder stall budget.
struct MixerStream {
	static constexpr unsigned Capacity = 1u << 19;
	volatile LONG written, consumed;
	float samples[2 * Capacity];

	template<class Mix>
	bool Write(unsigned frames, Mix mix) {
		const unsigned begin = static_cast<unsigned>(written);
		const unsigned used = begin - static_cast<unsigned>(InterlockedCompareExchange(&consumed, 0, 0));
		if (frames > Capacity - used) return false;
		for (unsigned i = 0; i < frames; ++i)
			mix(i, samples + 2 * ((begin + i) % Capacity));
		InterlockedExchange(&written, static_cast<LONG>(begin + frames));
		return true;
	}

	template<class Sink>
	void Drain(Sink sink) {
		unsigned at = static_cast<unsigned>(consumed);
		const unsigned end = static_cast<unsigned>(InterlockedCompareExchange(&written, 0, 0));
		while (at != end) {
			const unsigned pos = at % Capacity;
			const unsigned count = (std::min)({end - at, Capacity - pos, kSoundPerSlot});
			sink(samples + 2 * pos, count);
			at += count;
			InterlockedExchange(&consumed, static_cast<LONG>(at));
		}
	}
};

// The start of the shared memory; the slots follow. One side writes each
// counter: the game sent and stop, the encoder taken, opened and the notes.
struct Shared {
	// stop: 0 while running, 1 to finish, -1 to discard a failed capture.
	volatile LONG sent, taken, stop;
	// 0 while the encoder opens, then 1, or -1 when it could not.
	volatile LONG opened;
	UINT32 width, height;
	DWORD game;
	LONGLONG times[kSlots];
	// The encoder writes `file` and, once it holds a video, renames it to `final`.
	wchar_t file[1024], final[1024];
	char openedAs[256], closedAs[256];
	Sound source;
	UINT32 soundFrames[kSlots];
	float sound[kSlots][kSoundPerSlot * 2];
};

inline size_t FrameBytes(const Shared* shared) { return static_cast<size_t>(shared->width) * shared->height * 3 / 2; }
inline BYTE* Slot(Shared* shared, LONG index) { return reinterpret_cast<BYTE*>(shared + 1) + (index % kSlots) * FrameBytes(shared); }
// Only Sound::Mixer reserves this extra tail, after all picture slots.
inline MixerStream& MixerOf(Shared* shared) {
	return *reinterpret_cast<MixerStream*>(reinterpret_cast<BYTE*>(shared + 1) + kSlots * FrameBytes(shared));
}
// The event the game sets after each picture and on stop, named after the shared memory.
inline std::wstring WakeName(const std::wstring& link) { return link + L"-wake"; }

}

} }
