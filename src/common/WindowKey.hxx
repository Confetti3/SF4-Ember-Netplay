#pragma once
// A window's key messages, for the headers that read them without Windows
// headers: the message numbers, and a key going down as WM_KEYDOWN says it.

namespace sf4e { namespace input {
// WM_KEYDOWN, WM_KEYUP and WM_CHAR. A key pressed with Alt arrives as a system
// key message instead (Alt+Enter, the window's full screen switch), which is none of them.
constexpr unsigned WindowKeyDown = 0x100, WindowKeyUp = 0x101, WindowChar = 0x102;
// What a message says of a key going down: whether it is one, and then its
// virtual key and whether the press is fresh or the repeat of a key still
// held (lParam's bit 30).
struct KeyPress {
    bool down = false;
    unsigned long long key = 0;
    bool fresh = false;
};
inline KeyPress KeyDownOf(unsigned message, unsigned long long key, long long lParam) {
    constexpr long long WasDown = 1LL << 30;
    if (message != WindowKeyDown) return {};
    return {true, key, !(lParam & WasDown)};
}
} }
