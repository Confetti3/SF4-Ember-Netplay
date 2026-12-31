#pragma once

// Validation helpers shared by the room model translation units. Not part of the
// public room interface.

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <nlohmann/json.hpp>

#include "RoomModel.hxx"
#include "../common/Utf8Text.hxx"

namespace sf4e { namespace room { namespace detail {

constexpr std::uint64_t ResultDisputeTimeoutMs = 30000;

// Practice can end in a knockout. Settle the match without awarding games or rotating seats.
inline bool ScoresGames(const Snapshot& room, const Table& table) {
	return !room.practice && !TrainingTable(table);
}

template <typename T>
bool InRange(T value, T low, T high) { return value >= low && value <= high; }

// `value` plus `elapsed`, held at `maximum`: an age past its deadline only
// needs to stay past it.
inline std::uint64_t AddCapped(std::uint64_t value, std::uint64_t elapsed, std::uint64_t maximum) {
	return value >= maximum || elapsed >= maximum - value ? maximum : value + elapsed;
}

// Room text is well-formed UTF-8 without NUL.
inline bool IsValidUtf8(const std::string& text) {
	return text.find('\0') == std::string::npos && IsWellFormedUtf8(text);
}

inline bool IsSingleLineText(const std::string& text) {
	for (const unsigned char byte : text) if (byte < 0x20 || byte == 0x7f) return false;
	return true;
}

// A new spectator of `table`, from the next game while one is being played.
inline void AddSpectator(Table& table, MemberId member) {
	(table.phase == TablePhase::Playing ? table.watchingNext : table.spectators).push_back(member);
}

inline bool IsTableAction(ActionKind kind) {
	return kind == ActionKind::Queue || kind == ActionKind::Unqueue ||
		kind == ActionKind::Watch || kind == ActionKind::Unwatch ||
	kind == ActionKind::Ready || kind == ActionKind::Unready ||
	kind == ActionKind::SetRules || kind == ActionKind::RecordResult ||
		kind == ActionKind::MatchFinished || kind == ActionKind::CancelResult || kind == ActionKind::AbortMatch ||
		kind == ActionKind::AcknowledgeTerminal || kind == ActionKind::PermitReady ||
		kind == ActionKind::Rematch || kind == ActionKind::NewOpponent;
}

inline int ReadInt(const nlohmann::json& object, const char* key, int low, int high) {
	const auto& value = object.at(key);
	if (!value.is_number_integer()) throw std::invalid_argument("room integer field");
	if(value.is_number_unsigned()&&value.get<std::uint64_t>()>static_cast<std::uint64_t>(high))
		throw std::out_of_range("room integer field");
	const long long parsed = value.get<long long>();
	if (parsed < low || parsed > high) throw std::out_of_range("room integer field");
	return static_cast<int>(parsed);
}

inline std::uint64_t ReadU64(const nlohmann::json& object, const char* key) {
	const auto& value = object.at(key);
	if (!value.is_number_unsigned()) throw std::invalid_argument("room unsigned field");
	return value.get<std::uint64_t>();
}

inline std::uint64_t ReadU64Range(const nlohmann::json& object, const char* key, std::uint64_t maximum) {
	const auto value = ReadU64(object, key);
	if (value > maximum) throw std::out_of_range("room bounded unsigned field");
	return value;
}

inline std::string ReadText(const nlohmann::json& object, const char* key, std::size_t maximum, bool allowEmpty = true) {
	const auto& value = object.at(key);
	if (!value.is_string()) throw std::invalid_argument("room text field");
	const auto text = value.get<std::string>();
	if ((!allowEmpty && text.empty()) || text.size() > maximum || !IsValidUtf8(text) || !IsSingleLineText(text)) {
		throw std::invalid_argument("room text bounds");
	}
	return text;
}

template <typename T>
void ReadMemberList(const nlohmann::json& object, const char* key, std::vector<T>& value, std::size_t maximum) {
	const auto& input = object.at(key);
	if (!input.is_array() || input.size() > maximum) throw std::out_of_range("room member list bounds");
	input.get_to(value);
}

inline void ValidateMemberIds(const std::vector<MemberId>& ids) {
	std::set<MemberId> seen;
	for (const auto id : ids) if (id == 0 || !seen.insert(id).second) throw std::invalid_argument("room duplicate member");
}

// A choice written by its number under `key` only when it is not `absent` (`valid`: ValidTeams, ValidPairPlay):
// `absent` without the key; a number that is no choice throws.
template <class Choice> Choice ReadChoice(const nlohmann::json& json, const char* key, Choice absent, bool (*valid)(long long)) {
	if (!json.contains(key)) return absent;
	const int number = ReadInt(json, key, 0, UINT8_MAX);
	if (!valid(number)) throw std::out_of_range("room choice field");
	return static_cast<Choice>(number);
}
// A room's or table's Teams ("teams", written only for Pairs): Singles when absent.
inline Teams ReadTeams(const nlohmann::json& json) { return ReadChoice(json, "teams", Teams::Singles, ValidTeams); }

// A table of pairs' partner seats as Table's JSON writes them: each list two long, each delay one a room can record.
inline PartnerSeats ReadPartnerSeats(const nlohmann::json& json) {
	if (!json.is_object()) throw std::invalid_argument("room partners");
	const auto pairOf = [&](const char* key) -> const nlohmann::json& {
		const auto& value = json.at(key);
		if (!value.is_array() || value.size() != 2) throw std::invalid_argument("room partners");
		return value;
	};
	PartnerSeats seats;
	const auto& members = pairOf("members");
	const auto& ready = pairOf("ready");
	const auto& delay = pairOf("input_delay");
	const auto& lowerLag = pairOf("lower_lag");
	for (std::size_t side = 0; side < 2; ++side) {
		if (!members.at(side).is_number_unsigned() || !ready.at(side).is_boolean() || !lowerLag.at(side).is_boolean() ||
			!delay.at(side).is_number_unsigned() || delay.at(side).get<std::uint64_t>() > static_cast<std::uint64_t>(InputDelayWireCeiling))
			throw std::invalid_argument("room partners");
		seats.member[side] = members.at(side).get<MemberId>();
		seats.ready[side] = ready.at(side).get<bool>();
		seats.inputDelay[side] = static_cast<std::uint8_t>(delay.at(side).get<std::uint64_t>());
		seats.lowerLag[side] = lowerLag.at(side).get<bool>();
	}
	return seats;
}

} } }
