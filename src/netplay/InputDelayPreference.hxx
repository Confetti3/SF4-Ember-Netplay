#pragma once
#include "PlayerPreferences.hxx"
#include <cstdint>
#include <nlohmann/json.hpp>

namespace sf4e { namespace netplay {

// How a saved profile's input delay loads. The launcher (netplay_persist.cxx)
// reads only the number, through ReadSavedInputDelay; the game reads both.
// The number and Auto are stored apart, so neither stands for the other:
// "inputDelay" is the chosen number and "autoInputDelay" is whether Auto is
// on. The game always writes both (OverlayPrefs::QueuePlayerPreferences).
//
// - "inputDelay" is a whole number from MinimumInputDelay to
//   MaximumInputDelay; a 0 from an older build loads as MinimumInputDelay, and
//   one from a build that allowed more (up to InputDelayWireCeiling) as
//   MaximumInputDelay. With Lower input lag on, the game raises it to
//   SafeInputDelay(true) (RaiseDelaysToFloor). Anything else
//   (missing, another type, a fraction, out of range) is DefaultInputDelay,
//   never 0: the type and range are checked before the value is converted
//   to int.
// - A profile from before Auto (1.0.2 and older) has no "autoInputDelay": it
//   is on Auto, whatever number it kept, 0 included. Auto never readies with
//   that number (AutoInputDelay), and leaving Auto starts at the floor
//   whatever it was (StepInputDelay).
// - "autoInputDelay": true is Auto; false is the saved number, as chosen.
// - Anything else under "autoInputDelay" is not a choice the game wrote, so
//   the profile is on Auto, as one from before Auto is.
inline int ReadSavedInputDelay(const nlohmann::json& saved) {
    // find is end() for anything but an object. An unsigned number past the
    // signed range reads as negative, so it is out of range too.
    const auto delay = saved.find("inputDelay");
    const std::int64_t number = delay != saved.end() && delay->is_number_integer() ? delay->get<std::int64_t>() : -1;
    return number < 0 || number > InputDelayWireCeiling ? DefaultInputDelay :
        FloorInputDelay(static_cast<int>(number), false);
}

// Holds the chosen delay, and the opponent's when it is a number, to the floor
// (SafeInputDelay): at Lower input lag's turning on, and when delays load.
inline void RaiseDelaysToFloor(PlayerPreferences& value, bool lowerInputLag) {
    value.inputDelay = FloorInputDelay(value.inputDelay, lowerInputLag);
    if (value.opponentDelay != SafeOpponentDelayChoice) value.opponentDelay = FloorInputDelay(value.opponentDelay, lowerInputLag);
}

inline void ReadInputDelayPreference(const nlohmann::json& saved, PlayerPreferences& value) {
    if (!saved.is_object()) return;
    value.inputDelay = ReadSavedInputDelay(saved);
    const auto automatic = saved.find("autoInputDelay");
    value.autoInputDelay = automatic == saved.end() || !automatic->is_boolean() || automatic->get<bool>();
    // Auto's style is Balanced unless a style this build knows is saved.
    const auto style = saved.find("autoDelayStyle");
    const std::int64_t number = style != saved.end() && style->is_number_integer() ? style->get<std::int64_t>() : -1;
    value.autoDelayStyle = number >= 0 && number < AutoDelayStyles ? static_cast<int>(number) : 0;
    // The opponent's least delay is Safe unless a number this build can hold is saved.
    const auto opponent = saved.find("opponentDelay");
    const std::int64_t asked = opponent != saved.end() && opponent->is_number_integer() ? opponent->get<std::int64_t>() : -1;
    value.opponentDelay = asked >= 0 && asked <= MaximumInputDelay ? static_cast<int>(asked) : SafeOpponentDelayChoice;
    // A stored 0 (or a 1 with Lower input lag on) loads as the floor.
    const auto lower = saved.find("lowerInputLag");
    RaiseDelaysToFloor(value, lower != saved.end() && lower->is_boolean() ? lower->get<bool>() : value.lowerInputLag);
}

} }
