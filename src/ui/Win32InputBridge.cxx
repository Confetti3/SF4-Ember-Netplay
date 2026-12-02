#include "Win32InputBridge.hxx"
#include <cfloat>

namespace sf4e { namespace ui {
void MouseMap::AddPos(ImGuiIO& io, float x, float y) const {
    if (x <= -FLT_MAX || y <= -FLT_MAX) { io.AddMousePosEvent(x, y); return; }
    const ImVec2 at = ToDisplay(x, y);
    io.AddMousePosEvent(at.x, at.y);
}

namespace {
// The client area less a centred picture's margins; empty without a render size.
ImVec2 PictureIn(const RenderArea& area, ImVec2 client) {
    if (area.size.x <= 0 || area.size.y <= 0) return ImVec2(0, 0);
    const ImVec2 picture(client.x * (1 - 2 * area.margin.x), client.y * (1 - 2 * area.margin.y));
    return picture.x > 0 && picture.y > 0 ? picture : ImVec2(0, 0);
}
}

ImVec2 RenderArea::DisplaySize(ImVec2 client) const {
    return PictureIn(*this, client).x > 0 ? size : client;
}

MouseMap RenderArea::Mouse(ImVec2 client) const {
    const ImVec2 picture = PictureIn(*this, client);
    if (picture.x <= 0) return {};
    return {ImVec2(size.x / picture.x, size.y / picture.y), ImVec2(client.x * margin.x, client.y * margin.y)};
}

void ApplyWin32Input(ImGuiIO& io, const Win32Input& input, const MouseMap& mouse) {
    switch (input.kind) {
    case Win32Input::MouseSource: io.AddMouseSourceEvent(static_cast<ImGuiMouseSource>(input.a)); break;
    case Win32Input::MousePos:
        // -FLT_MAX means no mouse and stays that way.
        mouse.AddPos(io, input.x, input.y);
        break;
    case Win32Input::MouseButton: io.AddMouseButtonEvent(input.a, input.b != 0); break;
    case Win32Input::MouseWheel: io.AddMouseWheelEvent(input.x, input.y); break;
    case Win32Input::Key:
        io.AddKeyEvent(static_cast<ImGuiKey>(input.a), input.b != 0);
        if (input.nativeKey >= 0) io.SetKeyEventNativeData(static_cast<ImGuiKey>(input.a), input.nativeKey, -1);
        break;
    case Win32Input::Focus: io.AddFocusEvent(input.a != 0); break;
    case Win32Input::CharUTF16: io.AddInputCharacterUTF16(static_cast<ImWchar16>(input.a)); break;
    case Win32Input::Char: io.AddInputCharacter(static_cast<unsigned int>(input.a)); break;
    }
}

void DeliverWin32Input(Win32InputBridge* bridge, ImGuiIO& io, const Win32Input& input, const MouseMap& mouse) {
    if (bridge) bridge->Push(input);
    else ApplyWin32Input(io, input, mouse);
}

namespace { std::atomic<bool> cursorOwned{true}; }
bool Win32CursorOwned() { return cursorOwned; }
void SetWin32CursorOwned(bool owned) { cursorOwned = owned; }

void Win32InputBridge::Push(const Win32Input& input) {
    std::lock_guard<std::mutex> hold(lock_);
    if (queued_.size() >= MaxQueuedEvents) {
        Win32Input focus;
        bool focusQueued = false;
        for (const auto& event : queued_) if (event.kind == Win32Input::Focus) { focus = event; focusQueued = true; }
        queued_.clear();
        clear_ = true;
        if (focusQueued) queued_.push_back(focus);
        ++overflows_;
    }
    queued_.push_back(input);
}

void Win32InputBridge::RequestClear() {
    std::lock_guard<std::mutex> hold(lock_);
    queued_.clear();
    clear_ = true;
}

void Win32InputBridge::ApplyTo(ImGuiIO& io, const MouseMap& mouse) {
    std::vector<Win32Input> input;
    bool clear = false;
    {
        std::lock_guard<std::mutex> hold(lock_);
        input.swap(queued_);
        clear = clear_;
        clear_ = false;
    }
    if (clear) { io.ClearInputKeys(); io.ClearInputMouse(); }
    for (const auto& event : input) ApplyWin32Input(io, event, mouse);
}
} }
