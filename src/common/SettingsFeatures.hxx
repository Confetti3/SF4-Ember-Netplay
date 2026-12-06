#pragma once
// The game features a Settings row sets that only some games have. A game's
// adapter names the ones it has (game::Capabilities::settingsFeatures); the
// shell leaves out the rows of the rest (ShellView::settingsFeatures and the
// Settings screens' one table of such rows). Every flag is off until the game
// sets it, by name; All() is SF4's, and the shell's default.

namespace ember {

struct SettingsFeatures {
    // Ember's fixes to how the game reads input and shows its frames: the
    // Player page's Lower input lag, Lower keyboard lag and Faster display.
    bool inputDisplayFixes = false;
    // The Player page's Borderless window: Ember makes the game's full-screen
    // request a window without a frame over its monitor. SF4 renders at the
    // monitor's 16:9 size with bars beside it and SFxT keeps the game's own
    // resolution, so each game names its row's detail (borderlessDetail,
    // a locale key).
    bool borderless = false;
    const char* borderlessDetail = "player.borderless_detail";
    // Ember's pad layer, which reads every controller for the game: the
    // Player page's Controllers, Button layout, Game's button settings and
    // Game reads controllers rows. The pad wizard inside it is
    // Capabilities::padSetup.
    bool padLayer = false;
    // The keyboard as a gameplay device: the Player page's Use keyboard.
    bool keyboard = false;
    // The announcer's call as an opponent readies (GameState::PlayChallengerCall):
    // Sounds' Ready sound, its volume and its test.
    bool challengerCall = false;
    // Full-length fighter pictures beside the portraits: Room layout's Pictures.
    bool characterPictures = false;
    // "F10 or Start" as Ember's menu closes: Help's Show shortcut hint.
    bool shortcutHint = false;
    // Theme folders for the game's own screens, sounds and battle HUD
    // (game::Themes): Interface's In-game themes rows.
    bool gameThemes = false;

    static constexpr SettingsFeatures All() {
        SettingsFeatures all;
        all.inputDisplayFixes = all.padLayer = all.keyboard = all.challengerCall = all.borderless = true;
        all.characterPictures = all.shortcutHint = all.gameThemes = true;
        return all;
    }
};

} // namespace ember
