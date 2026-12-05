#pragma once
// A seat's payload: a few bytes a game defines, which ride beside the seat's
// pick from the member who owns the seat, through the room's authority, into
// the match data every participant receives (docs/design/SEAT_PAYLOAD.md).
// SFxT's custom colours are one: ten palette ids for each of a team's two
// fighters. The library never reads the bytes; the game's catalog says how
// many it uses and judges them (GameCatalog::seatPayloadBytes,
// validSeatPayload), and its GameState hands the local player's
// (SeatPayloadFor). A game that uses none (SF4, SFV) sends none, and its
// messages are what they were.
//
// C++11 and no game header: the Linux room host compiles it with g++ alone.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace sf4e { namespace selection {

// The most bytes a seat's payload holds: SFxT's record (20 bytes of colours
// and 12 of gems) fills it; another game's small record (SFV's cosmetics,
// say) fits without a new limit. Bounded so that a payload stays a small part
// of the message that carries it: at most 64 hex characters a seat.
constexpr std::size_t MaxSeatPayloadBytes = 32;

// At most MaxSeatPayloadBytes bytes, held by value. Empty by default.
class SeatPayload {
public:
	SeatPayload() = default;
	// Takes the `size` bytes at `data`. False when they do not fit (more than
	// MaxSeatPayloadBytes), and the payload is then unchanged.
	bool Assign(const std::uint8_t* data, std::size_t size) {
		if (size > MaxSeatPayloadBytes) return false;
		bytes_.fill(0);
		std::copy(data, data + size, bytes_.begin());
		size_ = size;
		return true;
	}
	std::size_t size() const { return size_; }
	bool empty() const { return size_ == 0; }
	const std::uint8_t* data() const { return bytes_.data(); }
	const std::uint8_t* begin() const { return bytes_.data(); }
	const std::uint8_t* end() const { return bytes_.data() + size_; }
	std::uint8_t operator[](std::size_t index) const { return bytes_[index]; }
	bool operator==(const SeatPayload& other) const {
		return size_ == other.size_ && std::equal(begin(), end(), other.begin());
	}
	bool operator!=(const SeatPayload& other) const { return !(*this == other); }

private:
	std::array<std::uint8_t, MaxSeatPayloadBytes> bytes_{};
	std::size_t size_ = 0;
};

} }
