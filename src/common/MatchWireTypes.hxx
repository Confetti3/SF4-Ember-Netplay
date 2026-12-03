#pragma once
// The two plain structs a room's match carries on the session wire: the
// round time and each fighter's pick. SF4's engine headers alias them
// (Dimps__Math.hxx, Dimps__GameEvents.hxx), so the engine and the wire share
// this one definition and SF4's bytes and JSON are what they were. Another
// game fills the same fields from its own roster: charaID is its roster
// index, costume and color its own, and the SF4-only fields stay 0
// (EMBER_LIBRARY.md section 6: the wire keeps today's field names).
// A seat's payload, which rides beside a pick (SeatPayload.hxx), has its
// wire form here too.
#include <nlohmann/json.hpp>

#include "SeatPayload.hxx"
#include "SelectionValue.hxx"

#include <string>

namespace sf4e { namespace wire {

struct FixedPoint {
	unsigned short fractional;
	short integral;
};
static_assert(sizeof(FixedPoint) == 4, "SF4's engine reads FixedPoint in place");
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(FixedPoint, fractional, integral);

struct ConfirmedCharaConditions {
	unsigned char charaID;
	unsigned char costume;
	unsigned char color;
	unsigned char _unused;
	unsigned char personalAction;
	unsigned char winQuote;
	unsigned char ultraCombo;
	unsigned char handicap;
	unsigned char unc_edition;
};
static_assert(sizeof(ConfirmedCharaConditions) == 9, "SF4's engine reads the pick in place");

inline void to_json(nlohmann::json& j, const ConfirmedCharaConditions& c) {
	j = {{"charaID", c.charaID}, {"costume", c.costume}, {"color", c.color},
		{"_unused", c._unused}, {"personalAction", c.personalAction}, {"winQuote", c.winQuote},
		{"ultraCombo", c.ultraCombo}, {"handicap", c.handicap}, {"unc_edition", c.unc_edition}};
}

inline void from_json(const nlohmann::json& j, ConfirmedCharaConditions& c) {
	using sf4e::selection::ReadByte;
	// Decode into a temporary so a malformed field never partially changes a pick.
	ConfirmedCharaConditions decoded{};
	decoded.charaID = ReadByte(j.at("charaID"));
	decoded.costume = ReadByte(j.at("costume"));
	decoded.color = ReadByte(j.at("color"));
	decoded._unused = ReadByte(j.at("_unused"));
	decoded.personalAction = ReadByte(j.at("personalAction"));
	decoded.winQuote = ReadByte(j.at("winQuote"));
	decoded.ultraCombo = ReadByte(j.at("ultraCombo"));
	decoded.handicap = ReadByte(j.at("handicap"));
	decoded.unc_edition = ReadByte(j.at("unc_edition"));
	c = decoded;
}

} } // namespace sf4e::wire

namespace sf4e { namespace selection {

// A seat's payload on the wire: its bytes as lowercase hex, two digits a byte.
// Only a payload that is there is written (the messages that carry one leave
// the key out when it is empty), so a game whose seats carry none sends what
// it always sent.
inline void to_json(nlohmann::json& j, const SeatPayload& payload) {
	static const char digits[] = "0123456789abcdef";
	std::string text;
	for (const std::uint8_t byte : payload) {
		text += digits[byte >> 4];
		text += digits[byte & 15];
	}
	j = text;
}

// Anything but lowercase hex of at most MaxSeatPayloadBytes bytes is refused
// whole, as ReadByte refuses a pick's field.
inline void from_json(const nlohmann::json& j, SeatPayload& payload) {
	const auto refuse = [&j]() {
		throw nlohmann::json::out_of_range::create(406, "A seat payload must be lowercase hex of at most 32 bytes", &j);
	};
	if (!j.is_string()) refuse();
	const std::string& text = j.get_ref<const std::string&>();
	if (text.size() % 2 != 0 || text.size() > 2 * MaxSeatPayloadBytes) refuse();
	const auto nibble = [&refuse](char digit) -> std::uint8_t {
		if (digit >= '0' && digit <= '9') return static_cast<std::uint8_t>(digit - '0');
		if (digit >= 'a' && digit <= 'f') return static_cast<std::uint8_t>(digit - 'a' + 10);
		refuse();
		return 0;
	};
	std::uint8_t bytes[MaxSeatPayloadBytes] = {};
	for (std::size_t i = 0; i < text.size() / 2; ++i)
		bytes[i] = static_cast<std::uint8_t>((nibble(text[2 * i]) << 4) | nibble(text[2 * i + 1]));
	payload.Assign(bytes, text.size() / 2);
}

} } // namespace sf4e::selection
