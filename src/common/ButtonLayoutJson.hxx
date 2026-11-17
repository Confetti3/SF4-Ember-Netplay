#pragma once
#include "ButtonLayout.hxx"
#include <nlohmann/json.hpp>

namespace sf4e { namespace gamepads {
// A layout's fight table, bindings and extra button copies, as each entry holds them.
inline nlohmann::json LayoutEntryToJson(const LayoutProfile& layout) {
    nlohmann::json entry{{"buttons", layout.buttons}, {"extraButtons", layout.extras}};
    for (unsigned action = 0; action < BoundActionCount; ++action) entry[BoundActions[action].json] = layout.bound[action];
    for (unsigned button = 0; button < SystemButtonCount; ++button)
        if (layout.system[button]) entry[SystemButtons[button].json] = *layout.system[button];
    return entry;
}
inline nlohmann::json LayoutsToJson(const std::vector<StoredLayout>& layouts) {
    auto result = nlohmann::json::array();
    for (const auto& layout : layouts) {
        auto entry = LayoutEntryToJson(layout);
        entry.update({{"guid", layout.identity.guid}, {"serial", layout.identity.serial}, {"path", layout.identity.path},
            {"name", layout.identity.name}, {"edited", layout.edited}});
        result.push_back(std::move(entry));
    }
    return result;
}
struct LayoutLoadError {
    enum class Reason { Length, Mask, Integer } reason;
    std::uint64_t mask = 0;
};
// Reads an entry's fight table, bindings and extra button copies into
// layout. An entry without a table of ten fight masks is rejected (false);
// bindings and copies it cannot use fall back as the comments say.
template<class Rejected> bool ReadLayoutEntry(const nlohmann::json& entry, LayoutProfile& layout, unsigned current, const Rejected& rejected) {
    if (!entry.is_object() || !entry.contains("buttons") || !entry["buttons"].is_array() || entry["buttons"].size() != 10) {
        rejected(current, LayoutLoadError{LayoutLoadError::Reason::Length}); return false;
    }
    for (unsigned i = 0; i < 10; ++i) {
        const auto& button = entry["buttons"][i];
        if (!button.is_number_integer()) { rejected(current, LayoutLoadError{LayoutLoadError::Reason::Integer}); return false; }
        const auto mask = button.get<std::uint64_t>();
        if (mask & ~std::uint64_t(FightMask)) { rejected(current, LayoutLoadError{LayoutLoadError::Reason::Mask, mask}); return false; }
        layout.buttons[i] = static_cast<std::uint32_t>(mask);
    }
    // A missing or unusable binding is that action's default. A group with
    // a binding out of range, or two actions on one button, goes back to
    // its defaults (the game's menu buttons, no record or play, automatic
    // for the controls); the layout still loads.
    constexpr int InvalidBound = -3;
    const auto index = [&](const BoundActionInfo& action) {
        const auto field = entry.find(action.json);
        return field != entry.end() && field->is_number_integer() ? field->get<std::int64_t>() : action.unset;
    };
    for (unsigned group = 0; group < static_cast<unsigned>(BoundGroup::Count); ++group) {
        auto candidate = DefaultBoundButtons;
        for (unsigned action = 0; action < BoundActionCount; ++action) {
            if (!InGroup(action, static_cast<BoundGroup>(group))) continue;
            const auto value = index(BoundActions[action]);
            candidate[action] = BoundValueAllowed(action, value) ? static_cast<int>(value) : InvalidBound;
        }
        if (!ValidBoundGroup(candidate, static_cast<BoundGroup>(group))) continue;
        for (unsigned action = 0; action < BoundActionCount; ++action)
            if (InGroup(action, static_cast<BoundGroup>(group))) layout.bound[action] = candidate[action];
    }
    // Missing or unusable extra button copies leave every extra button off; the layout still loads.
    const auto extras = entry.find("extraButtons");
    if (extras != entry.end() && extras->is_array() && extras->size() == ExtraCount &&
        std::all_of(extras->begin(), extras->end(), [](const nlohmann::json& copy) {
            return copy.is_number_integer() && copy.get<std::int64_t>() >= -1 && copy.get<std::int64_t>() < CopyTargetCount;
        })) layout.extras = extras->get<ExtraCopies>();
    // A system button's function that is not a fight mask is dropped: the game keeps its own.
    for (unsigned button = 0; button < SystemButtonCount; ++button) {
        const auto field = entry.find(SystemButtons[button].json);
        if (field != entry.end() && field->is_number_unsigned() && !(field->get<std::uint64_t>() & ~std::uint64_t(FightMask)))
            layout.system[button] = static_cast<std::uint32_t>(field->get<std::uint64_t>());
    }
    return true;
}
template<class Rejected> std::vector<StoredLayout> ReadLayouts(const nlohmann::json& values, const Rejected& rejected) {
    std::vector<StoredLayout> layouts;
    const auto entries = values.find("buttonLayouts");
    if (entries == values.end() || !entries->is_array()) return layouts;
    unsigned index = 0;
    for (const auto& entry : *entries) {
        StoredLayout layout;
        if (!ReadLayoutEntry(entry, layout, index++, rejected)) continue;
        const auto text = [&](const char* key) { const auto field = entry.find(key); return field != entry.end() && field->is_string() ? field->get<std::string>() : std::string{}; };
        layout.identity = {text("guid"), text("serial"), text("path"), text("name")};
        if (entry.contains("edited") && entry["edited"].is_number_integer()) layout.edited = entry["edited"].get<std::int64_t>();
        UpsertLayout(layouts, std::move(layout));
    }
    return layouts;
}
inline nlohmann::json ProfilesToJson(const LayoutProfiles& profiles) {
    auto result = nlohmann::json::array();
    for (unsigned slot = 0; slot < ProfileSlots; ++slot) if (profiles[slot]) {
        auto entry = LayoutEntryToJson(*profiles[slot]);
        entry["slot"] = slot;
        result.push_back(std::move(entry));
    }
    return result;
}
// An entry with no slot in range, a slot an earlier entry took, or no usable
// fight table is skipped; the rest load.
inline LayoutProfiles ReadProfiles(const nlohmann::json& values) {
    LayoutProfiles profiles;
    const auto entries = values.find("layoutProfiles");
    if (entries == values.end() || !entries->is_array()) return profiles;
    unsigned index = 0;
    for (const auto& entry : *entries) {
        LayoutProfile profile;
        if (!ReadLayoutEntry(entry, profile, index++, [](unsigned, LayoutLoadError) {})) continue;
        const auto slot = entry.find("slot");
        if (slot == entry.end() || !slot->is_number_integer() || slot->get<std::int64_t>() < 0 || slot->get<std::int64_t>() >= static_cast<std::int64_t>(ProfileSlots)) continue;
        auto& place = profiles[slot->get<std::size_t>()];
        if (!place) place = profile;
    }
    return profiles;
}
} }
