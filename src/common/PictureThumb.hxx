#pragma once

#include <cstdint>
#include <cstdlib>
#include <vector>

// A small grey copy of a picture the game presented, so the in-game self-test
// can tell which frame was on the screen (sf4e__SelfTest__Picture.cxx). The
// battle's state can be right while the picture still shows an older frame.
namespace sf4e { namespace picture {

struct Thumb {
	unsigned width = 0, height = 0;
	std::vector<std::uint8_t> luma;
	bool Empty() const { return luma.empty(); }
};

// From rows of 32-bit pixels, blue first (D3DFMT_X8R8G8B8 / A8R8G8B8).
inline Thumb FromBgra(const void* pixels, int pitch, unsigned width, unsigned height) {
	Thumb thumb;
	thumb.width = width; thumb.height = height;
	thumb.luma.resize(static_cast<std::size_t>(width) * height);
	for (unsigned y = 0; y < height; ++y) {
		const auto* row = static_cast<const std::uint8_t*>(pixels) + static_cast<std::ptrdiff_t>(y) * pitch;
		for (unsigned x = 0; x < width; ++x) {
			const std::uint8_t* p = row + x * 4;
			thumb.luma[static_cast<std::size_t>(y) * width + x] = static_cast<std::uint8_t>((p[0] * 29 + p[1] * 150 + p[2] * 77) >> 8);
		}
	}
	return thumb;
}

// The mean difference a pixel, 0 to 255; -1 when the two are not the same size.
inline float Difference(const Thumb& a, const Thumb& b) {
	if (a.Empty() || a.width != b.width || a.height != b.height || a.luma.size() != b.luma.size()) return -1.f;
	unsigned long long sum = 0;
	for (std::size_t i = 0; i < a.luma.size(); ++i) sum += static_cast<unsigned>(std::abs(int(a.luma[i]) - int(b.luma[i])));
	return static_cast<float>(sum) / static_cast<float>(a.luma.size());
}

} }
