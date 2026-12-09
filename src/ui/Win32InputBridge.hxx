#pragma once
#include <imgui.h>
#include <atomic>
#include <mutex>
#include <vector>

namespace sf4e { namespace ui {
// One ImGui input event the Win32 backend read from a window message.
struct Win32Input {
    enum Kind { MouseSource, MousePos, MouseButton, MouseWheel, Key, Focus, CharUTF16, Char } kind;
    int a = 0, b = 0;
    int nativeKey = -1; // Key only; modifier keys (ImGuiMod_*) have none
    float x = 0.0f, y = 0.0f;
    static Win32Input Of(Kind kind, int a = 0, int b = 0, float x = 0.0f, float y = 0.0f) {
        Win32Input input; input.kind = kind; input.a = a; input.b = b; input.x = x; input.y = y;
        return input;
    }
    static Win32Input KeyEvent(ImGuiKey key, bool down, int nativeKey) {
        Win32Input input = Of(Key, key, down); input.nativeKey = nativeKey;
        return input;
    }
};
// Maps window client coordinates to ImGui's display coordinates. They differ
// when the game draws at another size than its window, or into part of it
// (fullscreen with the picture placed on the screen): the picture starts at `offset`.
struct MouseMap {
    ImVec2 scale = ImVec2(1, 1), offset = ImVec2(0, 0);
    ImVec2 ToDisplay(float x, float y) const { return ImVec2((x - offset.x) * scale.x, (y - offset.y) * scale.y); }
    ImVec2 ToClient(float x, float y) const { return ImVec2(x / scale.x + offset.x, y / scale.y + offset.y); }
    // A mouse position in client coordinates; -FLT_MAX (no mouse) stays that way.
    void AddPos(ImGuiIO& io, float x, float y) const;
};

// What the game draws at, given to the backend (ImGui_ImplWin32_SetRenderSize):
// its size, and the share of the client area left black on each side of a
// centred picture. A zero size means the client area itself.
struct RenderArea {
    ImVec2 size = ImVec2(0, 0), margin = ImVec2(0, 0);
    // ImGui lays out in the render size, and the mouse is mapped onto the
    // part of the client area the picture covers.
    ImVec2 DisplaySize(ImVec2 client) const;
    MouseMap Mouse(ImVec2 client) const;
};
void ApplyWin32Input(ImGuiIO& io, const Win32Input& input, const MouseMap& mouse = MouseMap());

// SF4 can deliver window messages on another thread than the one that draws.
// Handed this bridge (ImGui_ImplWin32_SetInputBridge), the Win32 backend keeps
// its Win32 work on the message thread and puts the ImGui input it reads here;
// the drawing thread applies it, in order, at the start of its NewFrame. The
// lock covers only the queue, never a Win32 call, so a window procedure that
// Windows enters again from inside the backend (WM_CAPTURECHANGED during
// ReleaseCapture) never waits on it.
class Win32InputBridge {
public:
    // A drawing thread that stops taking input (a long stall, a lost device)
    // must not let the queue grow without end. At the bound the queued input is
    // dropped and every key and button released, as RequestClear does, so no
    // dropped release can leave a key held; the window's focus is kept.
    static constexpr std::size_t MaxQueuedEvents = 4096;
    void Push(const Win32Input& input);
    // How many times the bound dropped input.
    std::size_t Overflows() const { return overflows_; }
    // Releases every key and button. Input queued before is dropped; input
    // queued after still applies.
    void RequestClear();
    // Drawing thread.
    void ApplyTo(ImGuiIO& io, const MouseMap& mouse = MouseMap());
private:
    std::mutex lock_;
    std::vector<Win32Input> queued_;
    bool clear_ = false;
    std::atomic<std::size_t> overflows_{0};
};
// The backend's route for one event: into the bridge when it has one,
// otherwise straight to io.
void DeliverWin32Input(Win32InputBridge* bridge, ImGuiIO& io, const Win32Input& input, const MouseMap& mouse = MouseMap());

// Whether the backend may set the OS cursor. Set from either thread, so it is
// kept here rather than in io.ConfigFlags.
bool Win32CursorOwned();
void SetWin32CursorOwned(bool owned);
} }
