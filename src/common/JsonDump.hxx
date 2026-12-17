#pragma once
// The one way room and recovery code serializes JSON: every recovery dump and
// every message IrohRoom sends the helper, whether it carries a player's or a
// peer's text (a build, an invitation, a ticket, an account, a peer identity)
// or only numbers, so there is no message to remember as the safe one.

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
// to `valueBytes`, without copying or encoding that value again: the object is
// encoded once with null in its place, and null's length is swapped for the
// value's. Without `key` (or when `object` is not an object) it is
// DumpJson(object).size() and `valueBytes` is not used.
inline std::size_t DumpedObjectBytes(const nlohmann::json& object, const std::string& key, std::size_t valueBytes) {
	if (object.find(key) == object.end()) return DumpJson(object).size();
	nlohmann::json withNull = nlohmann::json::object();
	for (auto member = object.begin(); member != object.end(); ++member)
		withNull[member.key()] = member.key() == key ? nlohmann::json(nullptr) : member.value();
	return DumpJson(withNull).size() - DumpJson(nlohmann::json(nullptr)).size() + valueBytes;
}

}
