#pragma once
// The one way room and recovery code serializes JSON: every recovery dump and
// every message IrohRoom sends the helper, whether it carries a player's or a
// peer's text (a build, an invitation, a ticket, an account, a peer identity)
// or only numbers, so there is no message to remember as the safe one.

#include <cstddef>
#include <string>
#include <nlohmann/json.hpp>

namespace sf4e {

// json::dump() throws type_error 316 on a string that is not UTF-8, and a
// throw out of the room's game-thread tick ends the game. Here such bytes come
// out as U+FFFD, so a dump never throws. Digests, sizes and the bytes sent all
// come from this one function: a value that held bad bytes gives the same
// replaced text everywhere, and a value that held none gives exactly what
// dump() gives.
inline std::string DumpJson(const nlohmann::json& value) {
	return value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// DumpJson(object).size() when the value at `key` is already known to encode
// to `valueBytes`. The members are measured directly with DumpJson, including
// each key's escaping, so no sibling is copied or encoded again. Without `key`
// (or when `object` is not an object) it is DumpJson(object).size() and
// `valueBytes` is not used.
inline std::size_t DumpedObjectBytes(const nlohmann::json& object, const std::string& key, std::size_t valueBytes) {
	if (!object.is_object()) return DumpJson(object).size();
	std::size_t bytes = 2; // "{}"
	bool first = true;
	for (auto member = object.begin(); member != object.end(); ++member) {
		if (!first) ++bytes;
		first = false;
		bytes += DumpJson(nlohmann::json(member.key())).size() + 1;
		bytes += member.key() == key ? valueBytes : DumpJson(member.value()).size();
	}
	return bytes;
}

}
