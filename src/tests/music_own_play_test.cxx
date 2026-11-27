#include "../common/PauseTell.hxx"
#include <optional>
#include <vector>

#include "test_support.hxx"

using namespace sf4e::music;
using Handles = std::vector<std::uint32_t>;

namespace {
void Pauses() {
    const std::optional<Players> menu = Players{Where::Menu, {11, 12}}, battle = Players{Where::Battle, {21}}, elsewhere;
    PauseTell tell;
    CHECK(tell.Tick(menu, false).pause.empty() && tell.Tick(menu, false).resume.empty());
    tell.Pause(true);
    CHECK(tell.Paused() && tell.Tick(menu, false).pause == Handles({11, 12}) && tell.Tick(menu, false).pause == Handles({11, 12}));
    // Paused at the main menu, Resume on another screen: nothing is called there, and the menu's
    // players go on as the menu is back, once.
    CHECK(tell.Tick(elsewhere, false).pause.empty());
    tell.Pause(false);
    auto calls = tell.Tick(elsewhere, false);
    CHECK(calls.resume.empty() && calls.pause.empty() && !tell.Paused());
    calls = tell.Tick(menu, false);
    CHECK(calls.resume == Handles({11, 12}) && calls.pause.empty() && tell.Tick(menu, false).resume.empty());
    // The same when a battle comes between: the battle's players are not the menu's.
    tell.Pause(true);
    tell.Tick(menu, false);
    tell.Pause(false);
    CHECK(tell.Tick(battle, false).resume.empty() && tell.Tick(menu, false).resume == Handles({11, 12}));
    // Held by a load of the menu's music: not told, and what is owed waits.
    tell.Pause(true);
    tell.Tick(menu, false);
    tell.Pause(false);
    CHECK(tell.Tick(menu, true).resume.empty() && tell.Tick(menu, false).resume == Handles({11, 12}));
    tell.Pause(true);
    CHECK(tell.Tick(menu, true).pause.empty());
    // A handle the game no longer holds there is not called; a battle's are forgotten with it.
    tell.Tick(menu, false);
    tell.Tick(battle, false);
    tell.Pause(false);
    tell.Forget(Where::Battle);
    CHECK(tell.Tick(Players{Where::Menu, {12, 13}}, false).resume == Handles({12}) && tell.Tick(battle, false).resume.empty());
}
}

int main() {
    Pauses();
    return TEST_EXIT_CODE();
}
