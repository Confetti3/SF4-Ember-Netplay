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
// button: a layout button (an index into LayoutGlyphs), or CopiesView or CopiesStart for View or Start.
struct LayoutPress { std::optional<unsigned> button; LayoutCancel cancelled = LayoutCancel::None; };
// The presses a capture takes, by copy target (ExtraCopies): the layout
// buttons the pad has, and View and Start (the system buttons) for an attack's capture.
using CaptureTargetList = std::array<bool, CopyTargetCount>;
inline CaptureTargetList CaptureTargets(const ListedButtons& has, bool system) {
    CaptureTargetList targets{};
    std::copy(has.begin(), has.end(), targets.begin());
    for (const auto& button : SystemButtons) targets[button.target] = system;
    return targets;
}
class LayoutCapture {
public:
    // Seconds with no press before a capture cancels itself.
    static constexpr double Timeout = 10;
    void Begin(double now, const std::vector<std::string>& held) { active_ = true; armed_ = held.empty(); began_ = now; }
    bool Active() const { return active_; }
    // The part of the timeout still to run, 1 at Begin and 0 once it is spent or the capture ended.
    double Left(double now) const { return active_ ? (std::max)(0.0, 1 - (now - began_) / Timeout) : 0; }
    // targets: the presses taken (CaptureTargets); any other is ignored.
    LayoutPress Read(double now, const std::vector<std::string>& held, const CaptureTargetList& targets, LayoutCancel cancel = LayoutCancel::None) {
        if (!active_) return {};
        if (cancel == LayoutCancel::None && now - began_ >= Timeout) cancel = LayoutCancel::Timeout;
        if (cancel != LayoutCancel::None) { active_ = false; return {{}, cancel}; }
        if (!armed_) { armed_ = held.empty(); return {}; }
        const auto down = [&](const char* id) { return std::find(held.begin(), held.end(), id) != held.end(); };
        for (const auto* id : {"up", "down", "left", "right"}) if (down(id)) return Read(now, held, targets, LayoutCancel::Direction);
        for (unsigned target = 0; target < targets.size(); ++target) if (targets[target] && down(CopyTargetGlyph(static_cast<int>(target)))) {
            active_ = false; return {target, LayoutCancel::None};
        }
        return {};
    }
private:
    bool active_ = false, armed_ = false;
    double began_ = 0;
};
} }
