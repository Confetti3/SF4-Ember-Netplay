#pragma once
#include <windows.h>
#include "Win32InputBridge.hxx"
#include "../common/TrainingCallInput.hxx"

// Ember's addition to the vendored Win32 backend (src/ui/backends): with a
// bridge, the window procedure's ImGui input is applied on the drawing thread.
IMGUI_API void ImGui_ImplWin32_SetInputBridge(sf4e::ui::Win32InputBridge* bridge);
// The size the game draws at, when it can differ from the window's client area,
// and where in it the picture lies (RenderArea): ImGui then lays out in those
// pixels and the mouse is mapped to match. An empty size: the client area.
IMGUI_API void ImGui_ImplWin32_SetRenderSize(const sf4e::ui::RenderArea& area);

namespace sf4e { namespace ui {
// Decided once per frame after the layers, dropped on focus loss. Ember owns the
// cursor while its menu or the chip takes the mouse, and, while focused, to hide it in a fight
// (HiddenPointer) or after a pad press (PadPointer) until the mouse moves. A watched game
// shows it instead (ShowFreeCursor).
void SetOverlayCursorOwnership(bool capture);
// For a game this PC only watches: Ember owns the cursor and shows it, and
// the clip the game put on it is released, so it can leave for another monitor.
// Called each frame, as the game may clip it again.
void ShowFreeCursor();
struct PointerFrame;
class OverlayPointer;
// Inside the frame, on the drawing thread, once: the pointer for `frame`
// (OverlayPointer, OverlayPresentation.hxx) with the mouse where ImGui has it,
// then shown free, owned or given back, and hidden.
void KeepOverlayPointer(OverlayPointer& pointer, const PointerFrame& frame);
// Who the F10 key is for, published once a frame for the window procedure:
// Ember's menu when it can open, the way back to the room in a room's
// Training, else the game. Where it is Ember's the game never sees it; left
// to the game it is Windows' menu key, which could put the window in menu
// mode and swallow the next key.
enum class F10Owner { Game, Menu, RoomTraining };
// Nonzero means the native game must not process this message again.
// `capture` takes every input (an open menu); `pointer` takes only the mouse
// and cursor (the pointer over the training HUD's chip), leaving keys and
// the pads to the game.
LRESULT HandleOverlayMessage(HWND window, UINT message, WPARAM w, LPARAM l,
                             bool capture, F10Owner f10, bool pointer = false);

// The click that brings an inactive window forward is only a request to
// focus it. The shell stays drawn while the game is behind another window, so
// that click would land on whatever row lies under the pointer. Windows sends
// WM_MOUSEACTIVATE, naming the button message that follows, only for a click
// that activates; this swallows that press and its release and nothing else, so
// returning by keyboard costs the player no click.
class ActivationClickFilter {
public:
    // True for the press or release the caller must not deliver to the overlay.
    bool Swallow(UINT message, LPARAM l);
    // Forget a pending activation, when the window loses activation again.
    void Reset() { down_ = up_ = 0; }
private:
    UINT down_ = 0;  // the button-down message awaited after WM_MOUSEACTIVATE
    UINT up_ = 0;    // the matching button-up, once the press was swallowed
};

// Go now's Enter on the call back from Training (common/TrainingCallInput.hxx),
// decided in the window procedure before Ember's menu or the game sees the
// key. A fresh press the gate takes is the call's alone, and so are its
// repeats and its character; its release goes on, which leaves nothing held
// in the game. Any other Enter goes on as it came. free: as GoNowGate::Press.
class GoNowKey {
public:
    // True for a message the caller keeps from the overlay and the game.
    bool Take(UINT message, WPARAM w, LPARAM l, input::GoNowGate& gate, bool free) {
        if (message == WM_KEYUP && w == VK_RETURN) { taken_ = false; return false; }
        if (message == WM_CHAR && w == L'\r') return taken_;
        if (message != WM_KEYDOWN || w != VK_RETURN) return false;
        // Bit 30: the key was already down, a repeat of the press before.
        if (l & (1L << 30)) return taken_;
        taken_ = gate.Press(input::GoNowGate::Source::Keyboard, free);
        return taken_;
    }
    // Focus went: the next Enter is fresh whatever came before.
    void Reset() { taken_ = false; }
private:
    bool taken_ = false;
};

// Alt+Enter, the game's switch between a window and exclusive fullscreen. The
// switch stops the game's loop for over a second, past the backlog at which P1
// drops a spectator (SpectatorPolicy), so while this PC watches a stream its
// press and release are kept from the game. Bit 29 of l: Alt is down.
inline bool KeepsAltEnter(UINT message, WPARAM w, LPARAM l, bool watching) {
    return watching && (message == WM_SYSKEYDOWN || message == WM_SYSKEYUP) && w == VK_RETURN && (l & (1L << 29));
}
} }
