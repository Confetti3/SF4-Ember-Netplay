#pragma once
#include "ButtonLayoutTypes.hxx"

namespace sf4e { namespace gamepads {
// A pad cancels with a direction or by waiting out the timeout. Start is not
// a cancel, so that it can be a button the layout gives an attack.
enum class LayoutCancel { None, Direction, Escape, Back, Timeout, State };
inline const char* CancelName(LayoutCancel reason) {
    switch (reason) {
    case LayoutCancel::Direction: return "direction";
    case LayoutCancel::Escape: return "escape";
    case LayoutCancel::Back: return "back";
    case LayoutCancel::Timeout: return "timeout";
    case LayoutCancel::State: return "state";
    default: return "";
    }
}
// button: a layout button (an index into LayoutGlyphs), or CopiesView for View.
struct LayoutPress { std::optional<unsigned> button; LayoutCancel cancelled = LayoutCancel::None; };
class LayoutCapture {
public:
    // Seconds with no press before a capture cancels itself.
    static constexpr double Timeout = 10;
    void Begin(double now, const std::vector<std::string>& held) { active_ = true; armed_ = held.empty(); began_ = now; }
    bool Active() const { return active_; }
    // The part of the timeout still to run, 1 at Begin and 0 once it is spent or the capture ended.
    double Left(double now) const { return active_ ? (std::max)(0.0, 1 - (now - began_) / Timeout) : 0; }
    // takesView: View is taken as a press (an attack's capture); else it is ignored.
    LayoutPress Read(double now, const std::vector<std::string>& held, const ListedButtons& listed,
        LayoutCancel cancel = LayoutCancel::None, bool takesView = false) {
        if (!active_) return {};
        if (cancel == LayoutCancel::None && now - began_ >= Timeout) cancel = LayoutCancel::Timeout;
        if (cancel != LayoutCancel::None) { active_ = false; return {{}, cancel}; }
        if (!armed_) { armed_ = held.empty(); return {}; }
        const auto down = [&](const char* id) { return std::find(held.begin(), held.end(), id) != held.end(); };
        for (const auto* id : {"up", "down", "left", "right"}) if (down(id)) return Read(now, held, listed, LayoutCancel::Direction);
        for (unsigned i = 0; i < LayoutGlyphs.size(); ++i) if (listed[i] && down(LayoutGlyphs[i])) {
            active_ = false; return {i, LayoutCancel::None};
        }
        if (takesView && down("View")) { active_ = false; return {static_cast<unsigned>(CopiesView), LayoutCancel::None}; }
        return {};
    }
private:
    bool active_ = false, armed_ = false;
    double began_ = 0;
};
} }
