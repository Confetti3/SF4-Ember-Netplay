#pragma once
#include "PlayerPreferences.hxx"
#include <nlohmann/json.hpp>
#include <string>

namespace sf4e { namespace netplay {
// Fight chat is one object in the netplay section: {"scope": "table" | "everyone"
// | "off", "key": "enter" | "t" | "y" | "off"}. A profile from before it has
// none; a field that is missing, of another type or unknown loads as its
// default, and the other fields load as saved. The "quickLines" and "slots" of
// 1.7.0 to 1.7.2, whose quick lines are gone, are left unread and are not written again.
inline FightChatPreferences ReadFightChatPreferences(const nlohmann::json& saved) {
    FightChatPreferences value;
    if (!saved.is_object()) return value;
    const auto found = saved.find("fightChat");
    if (found == saved.end() || !found->is_object()) return value;
    const auto scope = found->find("scope");
    if (scope != found->end() && scope->is_string()) value.scope = choices::FromWord(FightChatScopes, scope->get<std::string>(), value.scope);
    const auto key = found->find("key");
    if (key != found->end() && key->is_string()) value.key = choices::FromWord(FightChatKeys, key->get<std::string>(), value.key);
    return value;
}
inline void WriteFightChatPreferences(const PlayerPreferences& value, nlohmann::json& saved) {
    const auto& chat = value.fightChat;
    saved["fightChat"] = {{"scope", choices::RowOf(FightChatScopes, chat.scope).word}, {"key", choices::RowOf(FightChatKeys, chat.key).word}};
}
} }
