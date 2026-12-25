#pragma once
#include <cstddef>
#include <cstdint>

namespace sf4e { namespace input {
// Which of the pad's Training shortcuts are on (Shortcut Settings, training.json
// "shortcuts"). menuTap and gameMenu steer the gesture (SetStartRules);
// padBack also gives View back to the game while it is Off (BackFights); the
// rest only drop an event the gesture made (ApplyShortcutFlags in TrainingPad.hxx).
struct ShortcutFlags {
    bool menuTap = true, gameMenu = true, padBack = true, cornerDummy = true, cornerYou = true, record = true, play = true, hud = true;
    bool operator==(const ShortcutFlags& other) const {
        return menuTap == other.menuTap && gameMenu == other.gameMenu && padBack == other.padBack
            && cornerDummy == other.cornerDummy && cornerYou == other.cornerYou && record == other.record && play == other.play && hud == other.hud;
    }
    // One bit each, for the game thread to read from an atomic.
    std::uint32_t Bits() const {
        const bool all[] = {menuTap, gameMenu, padBack, cornerDummy, cornerYou, record, play, hud};
        std::uint32_t bits = 0;
        for (std::size_t i = 0; i < sizeof(all) / sizeof(*all); ++i) if (all[i]) bits |= 1u << i;
        return bits;
    }
    static ShortcutFlags FromBits(std::uint32_t bits) {
        const auto on = [bits](int i) { return (bits >> i & 1u) != 0; };
        ShortcutFlags flags;
        flags.menuTap = on(0); flags.gameMenu = on(1); flags.padBack = on(2); flags.cornerDummy = on(3);
        flags.cornerYou = on(4); flags.record = on(5); flags.play = on(6); flags.hud = on(7);
        return flags;
    }
};
} }
