// Input delay as saved settings: what each settings version left loads as the
// same delay in the launcher and the game (InputDelayPreference.hxx). Split
// from settings_store_test.cxx, which keeps the store's own checks.
#include "../netplay/SettingsStore.hxx"
#include "../netplay/InputDelayPreference.hxx"
#include "../netplay/PlayerPreferences.hxx"
#include "../common/InputDelay.hxx"
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <string>

#include "test_support.hxx"
#include "temp_root.hxx"
using Json = nlohmann::json;
using Path = std::filesystem::path;
using sf4e::netplay::SettingsStore;

// A profile's input delay as the launcher and the game both load it from a
// fresh settings folder holding `saved` (InputDelayPreference.hxx).
static sf4e::netplay::PlayerPreferences LoadDelay(const Path& root, const std::wstring& name, const Json& saved) {
    const auto folder = root / name;
    CHECK(std::filesystem::create_directory(folder));
    SettingsStore store(folder.wstring());
    std::string error;
    CHECK(store.SaveLauncher(saved, error));
    Json loaded;
    CHECK(store.LoadLauncher(loaded, error));
    sf4e::netplay::PlayerPreferences value;
    sf4e::netplay::ReadInputDelayPreference(loaded, value);
    return value;
}

// Auto is kept apart from the number, so a saved 0 and Auto never stand for
// one another. Each case is a settings folder as that version left it.
static void InputDelayMigrations(const Path& root) {
    using sf4e::netplay::PlayerPreferences;
    // 1.0.x saved 0 with no Auto flag: Auto, as it has loaded since 1.1.0,
    // never a chosen 0. Auto never readies with the number beside it.
    const auto zero = LoadDelay(root, L"delay-zero", {{"inputDelay", 0}});
    CHECK(zero.autoInputDelay && zero.Valid());
    // 1.0.x saved a number: Auto until a number is chosen again; the number is kept.
    const auto four = LoadDelay(root, L"delay-four", {{"inputDelay", 4}});
    CHECK(four.autoInputDelay && four.inputDelay == 4 && four.Valid());
    // Auto chosen, or a new profile saved: Auto, whatever number sits beside it.
    const auto automatic = LoadDelay(root, L"delay-auto", {{"inputDelay", 1}, {"autoInputDelay", true}});
    CHECK(automatic.autoInputDelay && automatic.inputDelay == 1);
    // A number chosen after Auto existed stays that number: the flag tells
    // a chosen number from a 1.0.x one. A 0 chosen while builds offered it
    // loads as the least delay there is now, still chosen.
    for (int chosen : {0, 1, 2, 3, sf4e::MaximumInputDelay}) {
        const auto manual = LoadDelay(root, L"delay-chosen-" + std::to_wstring(chosen), {{"inputDelay", chosen}, {"autoInputDelay", false}});
        CHECK(!manual.autoInputDelay && manual.inputDelay == (std::max)(chosen, sf4e::MinimumInputDelay) && manual.Valid());
    }
    // An earlier build let a fighter choose up to the wire ceiling: those
    // load as the choice limit, in the game and in the launcher.
    for (int saved = sf4e::MaximumInputDelay + 1; saved <= sf4e::InputDelayWireCeiling; ++saved) {
        const auto clamped = LoadDelay(root, L"delay-saved-" + std::to_wstring(saved), {{"inputDelay", saved}, {"autoInputDelay", false}});
        CHECK(!clamped.autoInputDelay && clamped.inputDelay == sf4e::MaximumInputDelay && clamped.Valid());
        CHECK(sf4e::netplay::ReadSavedInputDelay({{"inputDelay", saved}}) == sf4e::MaximumInputDelay);
    }
    // A value the game never writes under autoInputDelay is Auto.
    const auto odd = LoadDelay(root, L"delay-odd", {{"inputDelay", 3}, {"autoInputDelay", 0}});
    CHECK(odd.autoInputDelay && odd.inputDelay == 3);
    // Out of range, a fraction or the wrong type is the default number, never
    // 0, even where a careless conversion would truncate or wrap to 0.
    for (const Json& malformed : {Json(99), Json(-1), Json(11), Json(256), Json(4294967296LL), Json(-4294967296LL),
             Json(18446744073709551615ULL), Json(0.0), Json(0.7), Json(1.5), Json("0"), Json("3"), Json(false), Json(nullptr), Json::array({0})}) {
        PlayerPreferences fallback;
        fallback.inputDelay = 7;
        sf4e::netplay::ReadInputDelayPreference({{"inputDelay", malformed}, {"autoInputDelay", false}}, fallback);
        CHECK(fallback.inputDelay == sf4e::DefaultInputDelay && !fallback.autoInputDelay);
        CHECK(sf4e::netplay::ReadSavedInputDelay({{"inputDelay", malformed}}) == sf4e::DefaultInputDelay);
    }
    // The launcher's reader: a chosen 0 is the least delay, and a settings file that is not an object is the default.
    CHECK(sf4e::netplay::ReadSavedInputDelay({{"inputDelay", 0}, {"autoInputDelay", false}}) == sf4e::MinimumInputDelay);
    CHECK(sf4e::netplay::ReadSavedInputDelay(Json::array()) == sf4e::DefaultInputDelay);
    PlayerPreferences missing;
    missing.inputDelay = 7;
    sf4e::netplay::ReadInputDelayPreference({{"autoInputDelay", false}}, missing);
    CHECK(missing.inputDelay == sf4e::DefaultInputDelay && !missing.autoInputDelay);
    // Auto's style loads only as a style this build knows; anything else is Balanced.
    for (const Json style : {Json(1), Json(2)}) {
        PlayerPreferences styled; sf4e::netplay::ReadInputDelayPreference({{"autoDelayStyle", style}}, styled);
        CHECK(styled.autoDelayStyle == style.get<int>());
    }
    for (const Json style : {Json(3), Json(-1), Json(1.5), Json("2"), Json(18446744073709551615ull)}) {
        PlayerPreferences styled; styled.autoDelayStyle = 2; sf4e::netplay::ReadInputDelayPreference({{"autoDelayStyle", style}}, styled);
        CHECK(styled.autoDelayStyle == 0);
    }
    // The opponent's least delay is Safe unless a delay is saved: a profile
    // from before it, and anything this build cannot hold, load as Safe.
    CHECK(PlayerPreferences().opponentDelay == sf4e::SafeOpponentDelayChoice);
    for (const int asked : {0, 1, 3, sf4e::MaximumInputDelay}) {
        PlayerPreferences chosen; sf4e::netplay::ReadInputDelayPreference({{"opponentDelay", asked}}, chosen);
        CHECK(chosen.opponentDelay == sf4e::FloorInputDelay(asked, false));
    }
    // A stored 0 (or a 1 with Lower input lag on) loads as the floor, never 0,
    // for both rows; turning Lower input lag on raises a held 1 to 2.
    {
        PlayerPreferences off; sf4e::netplay::ReadInputDelayPreference({{"inputDelay", 0}, {"autoInputDelay", false}, {"opponentDelay", 0}, {"lowerInputLag", false}}, off);
        CHECK(off.inputDelay == 1 && off.opponentDelay == 1);
        PlayerPreferences on; sf4e::netplay::ReadInputDelayPreference({{"inputDelay", 1}, {"autoInputDelay", false}, {"opponentDelay", 1}, {"lowerInputLag", true}}, on);
        CHECK(on.inputDelay == 2 && on.opponentDelay == 2);
        PlayerPreferences zeroOn; sf4e::netplay::ReadInputDelayPreference({{"inputDelay", 0}, {"opponentDelay", 0}, {"lowerInputLag", true}}, zeroOn);
        CHECK(zeroOn.inputDelay == 2 && zeroOn.opponentDelay == 2);
        PlayerPreferences safe; safe.inputDelay = 1; safe.opponentDelay = sf4e::SafeOpponentDelayChoice;
        sf4e::netplay::RaiseDelaysToFloor(safe, true);
        CHECK(safe.inputDelay == 2 && safe.opponentDelay == sf4e::SafeOpponentDelayChoice);
        PlayerPreferences held; held.inputDelay = 4; held.opponentDelay = 1;
        sf4e::netplay::RaiseDelaysToFloor(held, true);
        CHECK(held.inputDelay == 4 && held.opponentDelay == 2);
    }
    for (const Json asked : {Json(-1), Json(-2), Json(sf4e::MaximumInputDelay + 1), Json(1.5), Json("3"), Json(nullptr), Json(18446744073709551615ull)}) {
        PlayerPreferences odd; odd.opponentDelay = 5; sf4e::netplay::ReadInputDelayPreference({{"opponentDelay", asked}}, odd);
        CHECK(odd.opponentDelay == sf4e::SafeOpponentDelayChoice);
    }
    {
        PlayerPreferences none; none.opponentDelay = 5; sf4e::netplay::ReadInputDelayPreference({{"inputDelay", 2}}, none);
        CHECK(none.opponentDelay == sf4e::SafeOpponentDelayChoice);
    }
    // Saving and loading keeps each choice as it was: the game writes both
    // keys, 0 frames included.
    for (const bool on : {true, false}) for (int number : {0, 1, 3}) {
        const auto again = LoadDelay(root, L"delay-round-" + std::to_wstring(on) + L"-" + std::to_wstring(number),
            {{"inputDelay", number}, {"autoInputDelay", on}});
        CHECK(again.autoInputDelay == on && again.inputDelay == (std::max)(number, sf4e::MinimumInputDelay));
    }
}

int main() {
    // Each run owns a fresh temporary subtree; never consult real AppData.
    const auto root = MakeTempRoot(L"sf4e-delay-settings-test-");
    CHECK(std::filesystem::create_directory(root));
    InputDelayMigrations(root);
    RemoveTempRoot(root);
    std::cout << "Input delay settings load the same delay from every saved version\n";
}
