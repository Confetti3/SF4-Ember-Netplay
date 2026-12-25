#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
#include "ButtonLayoutTypes.hxx"
#include "MenuButtons.hxx"
#include "SystemChord.hxx"
#include "TrainingShortcutFlags.hxx"
#include "PadKind.hxx"
#include "TrainingCallInput.hxx"

// The assigned pad in offline Training, outside Ember's own menu input. It
// reads the physical Back and Start bits, which the native pad layer gives the
// same masks for an Xbox pad's View and Start and for a DirectInput pad's
// configured Select and Start (F-002 in
// docs/reports/2026-09-08_reverse-USF4-menu-input-report.md):
// - Back tapped, let go within half a second, resets the position;
// - Back held half a second saves it as it is let go, so a press that
//   becomes a chord or a corner late is never also a save;
// - Back pressed with Left or Right held resets to that side's corner, as
//   SF6's Select with a direction does: the saved position moved to the wall
//   with the dummy's back to it, or the player's with Down held too
//   (training::CornerPlace). The direction counts only as Back goes down,
//   and that Back then neither resets nor saves when it is let go. Left
//   and Right together are no direction: Back is a tap or a hold as ever;
// - Start pressed while Back is held opens the training controls, or closes
//   them if they were open when Back went down. Back then neither resets nor
//   saves when it is let go; a Start later than half a second comes after
//   the save, which stands.
// On the dummy's standby the chord that would open the controls starts the
// recording instead, as the same buttons do in SF6, so a pad alone can
// record (TrainingPadInput). While recording it opens them as ever, which
// ends the recording and keeps it.
//
// Start alone, in a Training fight with no call and no pause up, is Ember's
// first: let go within half a second it opens the Training menu (startTap),
// or closes it when it was open as Start went down. Held half a second it is
// the game's (startHold): from that sample Start is no longer the gesture's,
// so the game sees it go down and opens its own pause menu. While it is held
// short of that, startHeld counts the seconds for the HUD's fill
// (StartHoldShown, StartHoldFill). With the menu open there is no hold: the
// release closes it. A Back pressed under such a Start does nothing here and
// the Start then opens nothing either; it stays the gesture's until let go.
// Under the call and under the pause Start is the game's, as ever, except
// that a tap still closes the menu when it is open over the pause (Ember holds
// every button then, so the game never had that Start). A Back that goes down while the game is
// paused is its menu's, and neither resets nor saves however it ends. With
// the controls open, Back alone does nothing here: inside them the menu's
// own Back button goes back.
//
// Called back from Training by a room (TRAINING_IN_ROOMS.md), the controls
// stay shut, so Back with Start opens nothing. While the call's banner offers
// go now on this pad, a fresh Back press is go now and nothing else: it
// neither resets, saves nor opens, however long it is held and whatever
// Start does after it. A Back already held when the call came is not go now;
// it ends as the tap or hold it began as. Behind another window the gesture
// is read only while the call offers go now, for go now: its reset, save and
// controls are refused without the focus.
//
// On an Xbox pad the player's controls button (gamepads::TrainingControlsButton,
// from the button layout page; R3, the right stick's click, unless changed or
// off) is the quick way: a press opens the controls, or closes them, on its
// own; it does nothing under the call, and on standby it starts the recording
// as the chord does. Only an Xbox pad has one (TrainingButtons). The game
// never takes the button: Training's fight table leaves it out
// (gamepads::TrainingTable). With it off, the chord and F6 still work.
//
// A Start that goes down while the gesture's Back is held is the gesture's
// whether or not it opens anything (TrainingPadEvents::owned), so the game
// never takes it for its pause, under the call too.
//
// While Back is the fight's (gamepads::BackFights: Training's "View on the
// pad" is off, or the layout gives Back an attack) its tap and hold
// neither reset nor save, and it is not go now: the player's own reset and
// save buttons do those, and Enter goes now. Back held, then Start, is still
// the chord, whose Start is the gesture's, as ever.
namespace sf4e { namespace input {
// One bound action's physical button for one device, 0 for none, and the name
// the pad gives it, empty for none.
struct BoundPadButton { std::uint32_t mask = 0; std::string name; };
// The buttons of the Training actions (gamepads::BoundGroup::Training) for one
// device, by gamepads::BoundAction: record, play, reset, save and the
// controls' own button. The menu actions' entries stay empty. viewFights:
// the layout gives View an attack (gamepads::ViewFights); with Training's
// "View on the pad" it says whether Back is the fight's (gamepads::BackFights).
struct TrainingButtons {
    std::array<BoundPadButton, gamepads::BoundActionCount> bound;
    bool viewFights = false;
    BoundPadButton& operator[](std::size_t action) { return bound[action]; }
    const BoundPadButton& operator[](std::size_t action) const { return bound[action]; }
};
// Called: the room calls the player back and the controls stay shut. GoNow:
// also, the banner offers go now on this pad.
enum class TrainingCall { None, Called, GoNow };
struct TrainingPadEvents {
    // down: Back went down with the controls shut; a save keeps where the
    // fighters stand at this moment, in case the game moves them on the press.
    bool down = false, reset = false, save = false, open = false, close = false, goNow = false;
    // The game's menu buttons (common/MenuInputCapture.hxx: NativeStart) and
    // the controls button this sample belongs to the gesture; Start is cleared
    // from the game's input where it publishes it, down, held and let go.
    std::uint32_t owned = 0;
    // Back went down this sample, whatever the press turns out to be: the
    // moment the press takes its owner (TrainingPadInput).
    bool pressed = false;
    // The chord on standby: Record, as F7 is there (TrainingPadInput); it opens nothing.
    bool record = false;
    // Back went down with a direction held: the corner's wall, 1 the right
    // and -1 the left, 0 for none; backToWall: Down was held too, so the
    // player, not the dummy, has its back to it.
    int wall = 0;
    bool backToWall = false;
    // Start alone: let go under half a second (it is also open or close), or
    // held half a second (the game's from then on). startHeld: the seconds a
    // Start that may still be a tap has been down, -1 for none.
    bool startTap = false, startHold = false;
    double startHeld = -1;
    // The fill of the HUD's "Hold for game menu" bar, 0 to 1 (StartHoldFill).
    float startFill = 0;
    bool Any() const { return down || reset || save || open || close || goNow || record || wall; }
};
// A shortcut that is Off does nothing: the View press's reset, save, corner and
// record (the chord and the player's own button) are dropped from the events.
inline void ApplyShortcutFlags(TrainingPadEvents& events, const ShortcutFlags& flags) {
    if (!flags.padBack) events.reset = events.save = false;
    if (events.wall && !(events.backToWall ? flags.cornerYou : flags.cornerDummy)) { events.wall = 0; events.backToWall = false; }
    if (!flags.record) events.record = false;
}
// The HUD shows a Start that may still be a tap once it has been down this long,
// and fills its bar from then to TrainingPadGesture::HoldSeconds.
constexpr double StartHoldShowSeconds = .12;
inline bool StartHoldShown(double held) { return held >= StartHoldShowSeconds; }
inline float StartHoldFill(double held) {
    const double fill = (held - StartHoldShowSeconds) / (.5 - StartHoldShowSeconds);
    return static_cast<float>(fill < 0 ? 0 : fill > 1 ? 1 : fill);
}
class TrainingPadGesture {
public:
    static constexpr double HoldSeconds = .5;
    // physical: the pad's physical buttons now; open: the controls are open;
    // call: whether a room is calling the player back; paused: the game's
    // pause menu is up; controls: the physical button that opens and closes
    // the controls on its own, 0 for none; backFights: Back is the fight's.
    TrainingPadEvents Update(std::uint32_t physical, bool open, double now, TrainingCall call = TrainingCall::None, bool paused = false,
        std::uint32_t controls = 0, bool backFights = false) {
        TrainingPadEvents events;
        const bool back = (physical & PhysicalBack) != 0, start = (physical & PhysicalStart) != 0;
        if (back && !back_) {
            downAt_ = now; openAtPress_ = open; events.pressed = true;
            if (call == TrainingCall::GoNow && !open && !start && !backFights) { events.goNow = true; used_ = true; armed_ = false; }
            else {
                used_ = open || start || paused || backFights; armed_ = !start; events.down = !used_;
                // A direction as Back goes down is the corner's, and the press's whole use.
                const bool left = (physical & PhysicalLeft) != 0, right = (physical & PhysicalRight) != 0;
                if (events.down && left != right) { events.wall = right ? 1 : -1; events.backToWall = (physical & PhysicalDown) != 0; used_ = true; }
            }
        }
        // Start going down under the gesture's own Back, held first, is the
        // gesture's until it is let go, whatever the chord does (SystemChord).
        if (chord_.Update(physical)) startOwned_ = true;
        if (back && start && !start_ && armed_) {
            // Under the call the chord opens nothing, and its Back still
            // neither resets nor saves.
            if (call == TrainingCall::None) (openAtPress_ ? events.close : events.open) = true;
            used_ = true; armed_ = false;
        }
        // Let go alone: under half a second a reset, else a save, also when
        // the release is the first sample past it. Neither fires while held.
        const bool held = now - downAt_ >= HoldSeconds;
        if (!back && back_ && !used_) (held ? events.save : events.reset) = true;
        if (startOwned_) events.owned |= PhysicalStart;
        if (!start) startOwned_ = false;
        StartAlone(events, back, start, open, now, call, paused);
        const bool quick = (physical & controls) != 0;
        if (quick && !quick_ && !back && call == TrainingCall::None) { (open ? events.close : events.open) = true; events.pressed = true; }
        if (quick) events.owned |= controls;
        back_ = back; start_ = start; quick_ = quick;
        return events;
    }
    // Shortcut Settings: with taps off a Start alone is the game's (the menu is
    // still closed by it); with the hold off a Start is a tap however long it is held.
    void SetStartRules(bool taps, bool holds) { startTaps_ = taps; startHolds_ = holds; }
    // The pad changed, lost focus or left Training: a press under way is
    // dropped, and a button still held counts only once it is pressed again.
    void Reset() { const bool taps = startTaps_, holds = startHolds_; *this = TrainingPadGesture{}; back_ = start_ = used_ = quick_ = true; chord_.Reset(); startTaps_ = taps; startHolds_ = holds; }
private:
    // Start pressed with Back up: a tap or a hold (see the top of this file).
    void StartAlone(TrainingPadEvents& events, bool back, bool start, bool open, double now, TrainingCall call, bool paused) {
        if (start && !start_ && !back && call == TrainingCall::None && (!paused || open) && (startTaps_ || open)) {
            alone_ = true; aloneOpen_ = open; aloneSpent_ = false; aloneAt_ = now; events.pressed = true;
        }
        if (!alone_) return;
        if (back) aloneSpent_ = true;
        if (start) {
            const double held = now - aloneAt_;
            if (startHolds_ && !aloneOpen_ && !aloneSpent_ && held >= HoldSeconds) { events.startHold = true; alone_ = false; return; }
            events.owned |= PhysicalStart;
            if (startHolds_ && !aloneOpen_ && !aloneSpent_) { events.startHeld = held; events.startFill = StartHoldFill(held); }
            return;
        }
        // Let go: a tap, unless Back came under it.
        events.owned |= PhysicalStart;
        if (!aloneSpent_) { events.startTap = true; (aloneOpen_ ? events.close : events.open) = true; }
        alone_ = false;
    }
    // alone_: a Start pressed alone is under way; aloneOpen_: the menu was open
    // as it went down; aloneSpent_: Back came under it, so it opens nothing.
    bool alone_ = false, aloneOpen_ = false, aloneSpent_ = false, startTaps_ = true, startHolds_ = true;
    double aloneAt_ = 0;
    bool back_ = false, start_ = false, armed_ = false, used_ = false, openAtPress_ = false, quick_ = false;
    // startOwned_: the Start held now went down under the gesture's Back.
    SystemChord chord_;
    bool startOwned_ = false;
    double downAt_ = 0;
};

// What the gesture asked for, one at a time and in order, for the drawing
// thread: a position reset or save, or Record or Play (the chord on standby,
// or the player's own buttons); each with the Training battle (its generation) and
// the pad owner (epoch) it was pressed under. A save keeps where the fighters
// stood as its Back, or the player's own Save button, went down.
struct TrainingPadEvent {
    enum class Kind : std::uint8_t { Reset, Save, Record, Play, Corner };
    Kind kind = Kind::Reset;
    std::uint64_t generation = 0;
    std::uint32_t epoch = 0;
    float place[2] = {0, 0};
    // Corner: TrainingPadEvents::wall and backToWall.
    int wall = 0;
    bool backToWall = false;
};
// The training controls' one controller, shared by the game thread, the
// drawing thread and the window procedure. It holds, under one lock:
// - whether the window has the focus, and the focus period and pad owner as
//   one epoch. LoseFocus and GainFocus each end the epoch, and Invalidate
//   ends it on a change of pad or context. Anything that would open the
//   controls first samples a Token, before it reads any input or decides
//   anything, and opens them only while that token's epoch is still the
//   current one and the window has the focus: a pad poll or a frame that
//   began before the focus went, or in the focus period before this one,
//   can never open them;
// - whether the controls are meant to be open. Closing them needs no token.
//   The pad's chord decides open or close against them, accepted only under
//   the epoch it was pressed under, so two chords before a frame open and
//   then close. Whether Ember takes the game's input follows them directly
//   (InputOwners.hxx: CapturesInput), with nothing latched beside it;
// - the position events the pad posts, in order, for the drawing thread.
//   Bounded: past the bound an event is dropped, never merged into another.
//   An event posted or applied under an owner that has gone is dropped.
class TrainingControls {
public:
    static constexpr std::size_t MostEvents = 16;
    // The focus period and pad owner an input was sampled under.
    struct Token { std::uint32_t epoch = 0; bool focused = false; };
    Token Sample() const { std::lock_guard<std::mutex> lock(mutex_); return Token{epoch_, focused_}; }
    bool Open() const { std::lock_guard<std::mutex> lock(mutex_); return open_; }
    // F6, the HUD's chip, F7's recordings: open under token, or nothing.
    bool Open(const Token& token) { std::lock_guard<std::mutex> lock(mutex_); return OpenUnder(token.epoch, token.focused); }
    // F6: closed if open, otherwise opened under token.
    bool Toggle(const Token& token) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (open_) { open_ = false; return true; }
        return OpenUnder(token.epoch, token.focused);
    }
    // The controls' own Back, the call, leaving Training.
    void Close() { std::lock_guard<std::mutex> lock(mutex_); open_ = false; }
    // View's go now on the call, pressed under epoch while call was offered:
    // put to the call's gate only while that epoch is still current and that
    // call is still the one offered, decided in the same step as the press,
    // so a View sampled in a focus period that has ended, or under a call
    // since replaced, never reaches a call. Unlike the controls it needs no
    // focus: the pad goes now behind another window too, through this same
    // gesture, whose reset, save and controls still need it.
    bool PressGoNow(std::uint32_t epoch, const CallIdentity& call, GoNowGate& gate, GoNowGate::Source source, bool free) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (epoch != epoch_) return false;
        return gate.Press(source, free, call);
    }
    // The pad's chord, pressed under epoch: false, changing nothing, when that
    // owner has gone, or when it would open them without the focus.
    bool Accept(bool open, std::uint32_t epoch) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!open) { if (epoch != epoch_) return false; open_ = false; return true; }
        return OpenUnder(epoch, true);
    }
    std::uint32_t Epoch() const { std::lock_guard<std::mutex> lock(mutex_); return epoch_; }
    // How long a Start that may still be a tap has been down (TrainingPadEvents::startHeld),
    // for the HUD's "Hold for game menu" bar; -1 for none. Set by the game thread each poll.
    void SetStartHeld(double seconds) { std::lock_guard<std::mutex> lock(mutex_); startHeld_ = seconds; }
    double StartHeld() const { std::lock_guard<std::mutex> lock(mutex_); return startHeld_; }
    bool Focused() const { std::lock_guard<std::mutex> lock(mutex_); return focused_; }
    void Invalidate() { std::lock_guard<std::mutex> lock(mutex_); ++epoch_; events_.clear(); startHeld_ = -1; }
    // The window procedure's, on WM_ACTIVATEAPP. Losing the focus closes the
    // controls in the same step that ends the epoch.
    void LoseFocus() { std::lock_guard<std::mutex> lock(mutex_); ++epoch_; events_.clear(); open_ = false; focused_ = false; startHeld_ = -1; }
    void GainFocus() { std::lock_guard<std::mutex> lock(mutex_); ++epoch_; events_.clear(); focused_ = true; }
    // False when it is dropped: posted under an owner that has gone, or full.
    bool Post(const TrainingPadEvent& event) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (event.epoch != epoch_ || events_.size() >= MostEvents) return false;
        events_.push_back(event);
        return true;
    }
    std::vector<TrainingPadEvent> Take() {
        std::vector<TrainingPadEvent> taken;
        std::lock_guard<std::mutex> lock(mutex_);
        taken.swap(events_);
        return taken;
    }
    // Whether a taken event's owner is still the pad's, checked as each is
    // applied: one taken just before the owner changed is not applied.
    bool Current(const TrainingPadEvent& event) const { return event.epoch == Epoch(); }
private:
    bool OpenUnder(std::uint32_t epoch, bool focused) {
        if (!focused || !focused_ || epoch != epoch_) return false;
        open_ = true;
        return true;
    }
    mutable std::mutex mutex_;
    bool open_ = false;
    // The window starts with the focus, as the overlay assumes.
    bool focused_ = true;
    std::uint32_t epoch_ = 0;
    double startHeld_ = -1;
    std::vector<TrainingPadEvent> events_;
};


// Who a Back press belongs to: the Training battle (its generation) and the
// pad owner (the epoch of the TrainingControls token its poll took first) it
// went down under.
struct PadOwner {
    std::uint64_t generation = 0;
    std::uint32_t epoch = 0;
    bool operator==(const PadOwner& other) const { return generation == other.generation && epoch == other.epoch; }
    bool operator!=(const PadOwner& other) const { return !(*this == other); }
};
// The gesture with its owner, on the game thread. Each Back press takes the
// owner current as it goes down and keeps it to the end: when the battle or
// the pad owner changes before the gesture ends (focus lost and back between
// two polls, another battle), the gesture is dropped, so nothing it would ask
// for, a reset, a save or the controls, acts under another owner. The chord
// opens or closes the controls, accepted only for the owner it was pressed
// under: one whose owner went during the update (focus lost) is refused. On
// standby it opens nothing and is Record instead, the
// one place that choice is made.
class TrainingPadInput {
public:
    struct Result {
        TrainingPadEvents events;
        // The owner and the fighters' places the press went down with.
        PadOwner owner;
        float place[2] = {0, 0};
    };
    // standby: the dummy is on standby for a recording, as the game thread
    // last published it (training::ChordStartsRecording); paused: the game's
    // pause menu is up (TrainingPadGesture); controlsButton: the physical
    // button that opens the controls on its own, backFights: Back is the
    // fight's (TrainingPadGesture::Update).
    Result Update(std::uint32_t physical, TrainingControls& controls, double now, TrainingCall call, const PadOwner& current, const float (&place)[2],
        bool standby = false, bool paused = false, std::uint32_t controlsButton = 0, bool backFights = false) {
        if (held_ && current != owner_) gesture_.Reset();
        Result result;
        result.events = gesture_.Update(physical, controls.Open(), now, call, paused, controlsButton, backFights);
        if (result.events.pressed) { owner_ = current; place_[0] = place[0]; place_[1] = place[1]; }
        held_ = (physical & (PhysicalBack | PhysicalStart)) != 0;
        // Start alone opens the menu on standby too; the chord and the controls button record there.
        if (result.events.open && standby && !result.events.startTap) { result.events.open = false; result.events.record = true; }
        else if ((result.events.open || result.events.close) && !controls.Accept(result.events.open, owner_.epoch))
            result.events.open = result.events.close = false;
        result.owner = owner_; result.place[0] = place_[0]; result.place[1] = place_[1];
        return result;
    }
    // The pad changed, lost focus or left Training (TrainingPadGesture::Reset).
    void Reset() { gesture_.Reset(); held_ = false; }
    // Shortcut Settings' Start rules (TrainingPadGesture::SetStartRules).
    void SetStartRules(bool taps, bool holds) { gesture_.SetStartRules(taps, holds); }
private:
    TrainingPadGesture gesture_;
    PadOwner owner_;
    float place_[2] = {0, 0};
    bool held_ = false;
};

// The event each Training action's own button posts, as F7, F8 and View's
// tap and hold do. The controls' button is not here: the gesture reads it.
struct TrainingPress { gamepads::BoundAction action; TrainingPadEvent::Kind kind; };
constexpr std::array<TrainingPress, 4> TrainingPresses = {{
    {gamepads::TrainingRecordButton, TrainingPadEvent::Kind::Record}, {gamepads::TrainingPlayButton, TrainingPadEvent::Kind::Play},
    {gamepads::TrainingResetButton, TrainingPadEvent::Kind::Reset}, {gamepads::TrainingSaveButton, TrainingPadEvent::Kind::Save}}};
// The player's own Training buttons (TrainingPresses, bound on the button
// layout page), on the game thread beside the gesture: each fresh press is its
// event. They act only with the controls shut, no call, no gesture's Back held
// (a Back that is the fight's is just held) and the fight holding the pad
// (live); a button held through any of those counts once pressed again.
class TrainingButtonPresses {
public:
    // The events pressed this sample, in TrainingPresses order; backFights:
    // Back is the fight's (gamepads::BackFights).
    std::vector<TrainingPadEvent::Kind> Update(std::uint32_t physical, const TrainingButtons& buttons, bool open, TrainingCall call, bool live,
        bool backFights = false) {
        const bool ready = live && !open && call == TrainingCall::None && (backFights || !(physical & PhysicalBack));
        std::vector<TrainingPadEvent::Kind> pressed;
        for (std::size_t i = 0; i < TrainingPresses.size(); ++i) {
            const auto mask = buttons[TrainingPresses[i].action].mask;
            const bool down = mask && (physical & mask);
            if (ready && down && !held_[i]) pressed.push_back(TrainingPresses[i].kind);
            held_[i] = down;
        }
        return pressed;
    }
    // The pad changed, lost focus or left Training: a button still held counts only once pressed again.
    void Reset() { held_.fill(true); }
private:
    std::array<bool, TrainingPresses.size()> held_{};
};
// Every Training action but the controls' has a row in TrainingPresses, so a
// button bound to one, which Training's fight table drops, always does something.
constexpr bool TrainingPressesComplete() {
    for (unsigned action = 0; action < gamepads::BoundActionCount; ++action) {
        if (!gamepads::InGroup(action, gamepads::BoundGroup::Training) || action == gamepads::TrainingControlsButton) continue;
        bool listed = false;
        for (std::size_t i = 0; i < TrainingPresses.size(); ++i) listed = listed || TrainingPresses[i].action == action;
        if (!listed) return false;
    }
    return true;
}
static_assert(TrainingPressesComplete(), "a Training action has no event in TrainingPresses");
} }
