#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace sf4e { namespace gameconfig {

// The settings of the game's own config.ini that rollback depends on and the
// player must change. VSync is not here: the mod forces it off. Nor is
// RenderingThread, which Faster display turns off (RenderingThreadOverride).
// An empty value means the key was absent; it is not reported as a mismatch.
struct DisplaySettings {
    std::string frameRate, msaa;
    bool FrameRateOk() const { return frameRate.empty() || frameRate == "FIXED"; }
    bool MsaaOk() const { return msaa.empty() || msaa == "NONE"; }
    bool Recommended() const { return FrameRateOk() && MsaaOk(); }
};

// Keys are unique across the file's sections, so sections are ignored.
inline DisplaySettings ParseDisplaySettings(std::string_view ini) {
    DisplaySettings out;
    while (!ini.empty()) {
        const auto end = ini.find('\n');
        std::string_view line = ini.substr(0, end);
        ini.remove_prefix(end == std::string_view::npos ? ini.size() : end + 1);
        const auto equals = line.find('=');
        if (equals == std::string_view::npos) continue;
        // Values are single words, so whitespace anywhere is noise and case
        // is not significant: "MSAA = none" and "MSAA=NONE" are the same file.
        const auto normalize = [](std::string_view text) {
            std::string value(text);
            value.erase(std::remove_if(value.begin(), value.end(), [](unsigned char c) { return std::isspace(c); }), value.end());
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            return value;
        };
        const auto key = normalize(line.substr(0, equals));
        if (key == "FRAMERATE") out.frameRate = normalize(line.substr(equals + 1));
        else if (key == "MSAA") out.msaa = normalize(line.substr(equals + 1));
    }
    return out;
}

// SYSTEM/RenderingThread. ON draws each frame on a second thread while the
// game thread simulates the next one, so the picture reaches the screen a
// frame later. With the player's Faster display on, Ember turns the flag off
// before the game first stores it; with it off, the game keeps what
// config.ini says. The player's file is left as it was either way: the game
// writes the flag back into config.ini (on exit and from its display
// options), and that write is given the player's own value
// (sf4e__Platform.cxx). Parts of the game latch the flag during startup, so
// it holds for the session and must not change after.
class RenderingThreadOverride {
public:
    // The flag as config.ini set it, before the game stores it: remembered,
    // and turned off when fasterDisplay is on.
    void Apply(bool fasterDisplay, int& startup) {
        requested_ = startup; applied_ = true; enforced_ = fasterDisplay;
        if (enforced_) startup = 0;
    }
    // Applies the override to the startup parameters' flag, then runs the
    // game's startup routine, which copies the flag into Main and lets the
    // graphics device latch it. The order is the point: the override must be
    // in place before the routine reads the flag, never after.
    template <typename Original> decltype(auto) ApplyThenStart(bool fasterDisplay, int& startup, Original&& original) {
        Apply(fasterDisplay, startup);
        return original();
    }
    // Gives the flag the player's value for the game's config write
    // (DisplayConfigOverrides). Unenforced, the flag is the game's.
    void PutRequested(int& live) const { if (enforced_) live = requested_; }
    bool Applied() const { return applied_; }
    // Whether the game draws on its own thread this session.
    bool RenderThread() const { return requested_ != 0 && !enforced_; }
    // The startup log line after "Display: ".
    std::string Describe() const {
        const char* asked = requested_ ? "ON" : "OFF";
        return enforced_ ? std::string("rendering thread forced off (Faster display on; game setting asked for ") + asked + ")"
            : std::string("rendering thread left to the game (Faster display off; RenderingThread=") + asked + ")";
    }
private:
    int requested_ = 0;
    bool applied_ = false, enforced_ = false;
};

// The largest 16:9 area that fits a monitor, in whole steps of 16 by 9
// pixels so the picture is never stretched, centred on it. Borderless renders
// the game at this size. Empty when the monitor is smaller than one step.
struct Area {
    int x = 0, y = 0, width = 0, height = 0;
    bool Valid() const { return width > 0 && height > 0; }
};
inline Area Fit16By9(int width, int height) {
    const int step = (std::min)(width / 16, height / 9);
    if (step < 1) return {};
    return {(width - step * 16) / 2, (height - step * 9) / 2, step * 16, step * 9};
}

// Where the picture goes in exclusive fullscreen when the game does not fill
// the monitor (sf4e__FullscreenFit.hxx). The game keeps only modes of shape
// 1.25 to 1.8 (0x772040), so on a 21:9 or 32:9 monitor it switches to a 16:9
// mode the screen then stretches. Instead the device takes the monitor's own
// mode and the picture is drawn at the largest size of its own shape,
// centred, with black beside it. With the player's Actual size the picture
// keeps its own pixels, centred, on any monitor larger than it (1920x1080 on
// a 2560x1440 one) instead of the screen scaling it up. A multisampled
// picture is resolved by the copy, which cannot also scale it, so it keeps
// its own pixels or is not placed. Empty where the game fills the monitor.
inline Area FullscreenFit(int pictureWidth, int pictureHeight, int monitorWidth, int monitorHeight, bool actualSize, bool multisampled) {
    if (pictureWidth <= 0 || pictureHeight <= 0 || monitorWidth <= 0 || monitorHeight <= 0) return {};
    if (pictureWidth == monitorWidth && pictureHeight == monitorHeight) return {};
    const bool fits = pictureWidth <= monitorWidth && pictureHeight <= monitorHeight;
    const Area own{(monitorWidth - pictureWidth) / 2, (monitorHeight - pictureHeight) / 2, pictureWidth, pictureHeight};
    if (actualSize && fits) return own;
    if (monitorWidth * 5 <= monitorHeight * 9) return {};
    // Wider than the picture's shape: full height, width in proportion.
    const int width = static_cast<int>((static_cast<long long>(pictureWidth) * monitorHeight + pictureHeight / 2) / pictureHeight);
    if (width > monitorWidth) return {};
    if (multisampled && (width != pictureWidth || monitorHeight != pictureHeight)) return fits ? own : Area{};
    return {(monitorWidth - width) / 2, 0, width, monitorHeight};
}

// The width, height and fullscreen flag of one of the game's display blocks
// (read and written in sf4e__Borderless.cxx).
struct DisplayMode {
    uint32_t width = 0, height = 0, fullScreen = 0;
    bool operator==(const DisplayMode& other) const { return width == other.width && height == other.height && fullScreen == other.fullScreen; }
};

// DISPLAY/Resolution and DISPLAY/FullScreen with the player's Borderless on.
// Ember builds the device in a window at its monitor's 16:9 size. The game copies
// its device's settings into Main's (0x68F8E0, applying the brightness
// option) and sizes its window from Main's (0x782CF0), so both hold the
// Borderless mode, and the config write is given the player's own, as
// RenderingThreadOverride does for its flag. Any other mode in the device was
// put there by the game's display options and is the player's new choice.
// Choosing a window at exactly the Borderless size looks like no change, so
// the mode saved before stays.
class BorderlessOverride {
public:
    // Before the game builds its present parameters, from the device's mode:
    // the mode both copies get.
    DisplayMode Apply(const DisplayMode& device, uint32_t width, uint32_t height) {
        const DisplayMode borderless{width, height, 0};
        if (!applied_ || !(device == borderless)) requested_ = device;
        applied_ = true;
        return borderless;
    }
    // The player's mode for both copies, so the next build is the game's
    // own, and later writes are left to the game. Empty when never applied.
    std::optional<DisplayMode> Restore() {
        if (!applied_) return std::nullopt;
        applied_ = false;
        return requested_;
    }
    // Gives the config write the player's mode (DisplayConfigOverrides).
    // Unapplied, the mode is the game's.
    void PutRequested(DisplayMode& live) const { if (applied_) live = requested_; }
private:
    DisplayMode requested_;
    bool applied_ = false;
};

// The game writes config.ini from Main's live values (fMain::WriteDisplayConfig).
// Each override gives the write the player's own value, and the live ones are
// back once it returns. putMode stores a mode in Main's display block, so
// liveMode is a copy taken before.
struct DisplayConfigOverrides {
    RenderingThreadOverride renderingThread;
    BorderlessOverride borderless;
    template <typename PutMode, typename Write>
    void WriteRequested(int& flag, const DisplayMode liveMode, PutMode&& putMode, Write&& write) const {
        const int liveFlag = flag;
        DisplayMode mode = liveMode;
        renderingThread.PutRequested(flag);
        borderless.PutRequested(mode);
        putMode(mode);
        write();
        putMode(liveMode);
        flag = liveFlag;
    }
};

} }
