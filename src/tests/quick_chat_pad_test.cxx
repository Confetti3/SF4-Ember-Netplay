#include <cstdio>
#include <cstdlib>
#include "../common/FightChatInput.hxx"

// The pad's chord and the keyboard's keys that send quick lines (QuickChatPad.hxx).
using namespace sf4e::input;
static void Check(bool pass, const char* why) {
    if (!pass) { std::fprintf(stderr, "FAIL: %s\n", why); std::exit(1); }
}
constexpr std::uint32_t Back = PhysicalBack, Up = PhysicalUp, Right = PhysicalRight, Down = PhysicalDown, Left = PhysicalLeft;

int main() {
    {
        // Each direction with Back held sends its slot, once per press.
        const std::uint32_t pressed[4] = {Up, Right, Down, Left};
        for (int slot = 0; slot < 4; ++slot) {
            QuickChatChord chord;
            Check(chord.Update(true, 0).slots == 0, "An idle pad sent a line");
            Check(chord.Update(true, Back).slots == 0, "Back alone sent a line");
            Check(chord.Update(true, Back | pressed[slot]).slots == (1u << slot), "A direction did not send its slot");
            Check(chord.Update(true, Back | pressed[slot]).slots == 0, "A held direction sent again");
            Check(chord.Update(true, Back).slots == 0, "Letting a direction go sent a line");
            Check(chord.Update(true, Back | pressed[slot]).slots == (1u << slot), "A second press did not send again");
        }
    }
    {
        // Nothing without Back, and a direction held before Back is not a press.
        QuickChatChord chord;
        Check(chord.Update(true, Up).slots == 0 && chord.Update(true, Up).native == 0, "A direction alone sent a line or was withheld");
        const auto held = chord.Update(true, Up | Back);
        Check(held.slots == 0 && held.native == NativeChord, "A direction held before Back sent a line, or Back's chord was not withheld");
        Check(chord.Update(true, Up | Right | Back).slots == (1u << 1), "A second direction under the chord did not send");
    }
    {
        // Back and the directions are withheld while Back is held, and that ends with it.
        QuickChatChord chord;
        Check(chord.Update(true, 0).native == 0, "An idle pad withheld a button");
        const auto down = chord.Update(true, Back);
        Check(down.native == NativeChord, "Back did not withhold the chord");
        Check((down.native & NativeDirections) == NativeDirections && (down.native & NativeSelect) == NativeSelect, "The chord left a native button");
        const auto up = chord.Update(true, 0);
        Check(up.native == 0 && up.slots == 0, "A released chord kept its buttons");
    }
    {
        // Disabled: nothing is withheld or sent, and a chord held when it is disabled ends there.
        QuickChatChord chord;
        const auto off = chord.Update(false, Back | Up);
        Check(off.slots == 0 && off.native == 0, "A disabled chord withheld or sent");
        Check(chord.Update(true, Back | Up | Right).slots == 0, "A Back held since before the chord was allowed began one");
        chord.Update(true, 0);
        chord.Update(true, Back);
        Check(chord.Update(true, Back | Down).slots == (1u << 2), "A chord pressed afresh did not send");
        const auto ended = chord.Update(false, Back | Down);
        Check(ended.slots == 0 && ended.native == 0, "A held chord kept its buttons once disabled");
        Check(chord.Update(true, Back | Down | Left).slots == 0, "A chord that ended came back without a fresh Back");
    }
    {
        // F1 to F4 as window messages.
        constexpr unsigned KeyDown = WindowKeyDown, KeyUp = WindowKeyUp;
        constexpr unsigned long long F1 = 0x70, F4 = 0x73, F5 = 0x74;
        for (unsigned long long key = F1; key <= F4; ++key) {
            const auto fresh = QuickLineKey(KeyDown, key, 1, true);
            Check(fresh.keep && fresh.slot == static_cast<int>(key - F1), "A fresh F key did not send its slot and stay out of the game");
            const auto repeat = QuickLineKey(KeyDown, key, (1LL << 30) | 1, true);
            Check(repeat.keep && repeat.slot == -1, "A repeat sent again or reached the game");
            const auto inactive = QuickLineKey(KeyDown, key, 1, false);
            Check(!inactive.keep && inactive.slot == -1, "An F key was taken outside a fight");
        }
        Check(!QuickLineKey(KeyDown, F5, 1, true).keep && !QuickLineKey(KeyDown, 0x41, 1, true).keep, "A key past F4 was taken");
        Check(!QuickLineKey(KeyUp, F1, 1, true).keep && !QuickLineKey(0x104, F1, 1, true).keep, "A key release or system key was taken");
        Check(!QuickLineKey(KeyDown, 0x6F, 1, true).keep, "A key before F1 was taken");
    }
    {
        // The message box (FightCompose.hxx): its key going down opens it where a frame offered it, and only there.
        constexpr unsigned KeyDown = WindowKeyDown, KeyUp = WindowKeyUp, SystemKeyDown = 0x104;
        constexpr unsigned Enter = 0x0D;
        constexpr long long WasDown = 1LL << 30;
        FightCompose box;
        Check(!box.TakeKey(KeyDown, Enter, 1) && !box.Open(), "Enter opened a box nothing offered");
        box.Offer(Enter);
        Check(!box.Open(), "An offered box opened by itself");
        Check(!box.TakeKey(KeyUp, Enter, 1) && !box.TakeKey(KeyDown, 0x41, 1) && !box.Open(), "A release or another key was the box's");
        // Alt+Enter is the window's full screen switch, not the box's.
        Check(!box.TakeKey(SystemKeyDown, Enter, 1) && !box.Open(), "Alt+Enter was the box's");
        Check(box.TakeKey(KeyDown, Enter, 1) && box.Open(), "Enter did not open the offered box");
        // Closed by its Enter, which is still held: the repeats stay out of the game and open nothing.
        box.Follow(Enter, true);
        Check(box.TakeKey(KeyDown, Enter, WasDown | 1) && !box.Open(), "A held Enter opened the box again or reached the game");
        Check(box.TakeKey(KeyDown, Enter, 1) && box.Open(), "A fresh Enter did not open the box again");
        // No longer offered: the box closes there, and Enter is the game's again.
        box.Offer(0);
        Check(!box.Open() && !box.TakeKey(KeyDown, Enter, 1) && !box.Open(), "A box no longer offered stayed open or took Enter");
        // What a frame says of the box: offered and left open, or closed by its Enter or Escape and still offered.
        box.Follow(Enter, false);
        Check(!box.Open() && box.TakeKey(KeyDown, Enter, 1) && box.Open(), "A box a frame offered did not open");
        box.Follow(Enter, false);
        Check(box.Open(), "A frame that still offered the box closed it");
        box.Follow(Enter, true);
        Check(!box.Open() && box.TakeKey(KeyDown, Enter, 1) && box.Open(), "A box closed by its frame stayed open, or was not offered again");
        box.Follow(0, false);
        Check(!box.Open(), "A box a frame no longer offered stayed open");
    }
    {
        // The pad's update as every game makes it (FightChatInput::SamplePad): live, the chord posts its line and the
        // F keys follow; under Ember's capture it sends nothing and withholds nothing; not live, neither does.
        constexpr unsigned long long F3 = 0x72;
        FightChatInput chat;
        Check(chat.SamplePad(true, false, Back).native == NativeChord && !chat.TakeQuickLines(), "Back alone did not hold the chord, or sent");
        Check(chat.SamplePad(true, false, Back | Left).native == NativeChord && chat.TakeQuickLines() == (1u << 3), "Back and Left did not post slot 3");
        Check(chat.TakeKey(WindowKeyDown, F3, 1, true) && chat.TakeQuickLines() == (1u << 2), "F3 did not follow the pad's live quick lines");
        const auto captured = chat.SamplePad(true, true, Back | Up);
        Check(captured.native == 0 && captured.slots == 0 && !chat.TakeQuickLines(), "The chord acted while Ember held the game's input");
        const auto off = chat.SamplePad(false, false, 0);
        Check(off.native == 0 && !chat.TakeKey(WindowKeyDown, F3, 1, true) && !chat.TakeQuickLines(), "F3 was taken with quick lines off");
    }
    {
        // The window's keys as fight chat takes them (FightChatInput::TakeKey): only while nothing of Ember's
        // holds the keys, F1 to F4 where quick lines are live, and Enter where the message box is offered.
        constexpr unsigned long long F2 = 0x71;
        constexpr unsigned Enter = 0x0D, T = 0x54;
        FightChatInput chat;
        Check(!chat.TakeKey(WindowKeyDown, F2, 1, true) && !chat.TakeKey(WindowKeyDown, Enter, 1, true) && !chat.TakeQuickLines() && !chat.Box().Open(),
            "A key was fight chat's with quick lines off and no box offered");
        chat.SetQuickLinesLive(true); chat.Box().Offer(Enter);
        Check(!chat.TakeKey(WindowKeyDown, F2, 1, false) && !chat.TakeKey(WindowKeyDown, Enter, 1, false) && !chat.TakeQuickLines() && !chat.Box().Open(),
            "A key was fight chat's while Ember held the window's keys");
        Check(chat.TakeKey(WindowKeyDown, F2, 1, true) && chat.TakeQuickLines() == (1u << 1) && !chat.TakeQuickLines() && !chat.Box().Open(),
            "F2 did not post its quick line once, or opened the box");
        Check(chat.TakeKey(WindowKeyDown, Enter, 1, true) && chat.Box().Open() && !chat.TakeQuickLines(), "Enter did not open the box, or posted a quick line");
        Check(!chat.TakeKey(WindowKeyUp, Enter, 1, true) && !chat.TakeKey(WindowKeyDown, 0x41, 1, true), "A release or another key was fight chat's");
    }
    {
        // Another message key (T, scan code 0x14): it opens the box where Enter no longer does, and what its press
        // still sends while held, the letter it types and its repeats, is the opening's and never the message's,
        // though the box holds the window's keys by then. Its release, and everything after it, is typing.
        constexpr unsigned Enter = 0x0D, T = 0x54;
        constexpr long long Scan = 0x14LL << 16, WasDown = 1LL << 30, OtherScan = 0x15LL << 16;
        FightChatInput chat;
        chat.Box().Offer(T);
        Check(!chat.TakeKey(WindowKeyDown, Enter, 0x1CLL << 16, true) && !chat.Box().Open(), "Enter opened a box offered on T");
        Check(chat.TakeKey(WindowKeyDown, T, Scan, true) && chat.Box().Open(), "T did not open the box offered on it");
        Check(chat.TakeKey(WindowChar, 't', Scan, false), "The letter of the key that opened the box was left for the message");
        Check(chat.TakeKey(WindowKeyDown, T, Scan | WasDown, false) && chat.TakeKey(WindowChar, 't', Scan | WasDown, false), "A held opening key typed into the message");
        Check(!chat.TakeKey(WindowChar, 'y', OtherScan, false), "Another key's letter was taken from the message");
        Check(!chat.TakeKey(WindowKeyUp, T, Scan, false), "The opening key's release was kept from the window");
        Check(!chat.TakeKey(WindowChar, 't', Scan, false) && !chat.TakeKey(WindowKeyDown, T, Scan, false), "A T typed into the open box was taken as the opening");
        // A release the window never saw (the focus went with the key down): the next fresh press is a press again.
        chat.Box().Follow(T, true);
        Check(chat.TakeKey(WindowKeyDown, T, Scan, true) && chat.Box().Open(), "T did not open the box again");
        chat.Box().Follow(T, true);
        Check(chat.TakeKey(WindowKeyDown, T, Scan, true) && chat.Box().Open(), "A press after a lost release did not open the box");
        // A press with no scan code opens the box and has no opening to follow: a character with none is typing.
        chat.Box().Follow(T, true);
        Check(chat.TakeKey(WindowKeyDown, T, 1, true) && chat.Box().Open() && !chat.TakeKey(WindowChar, 'g', 1, false), "A key with no scan code took the typing after it");
        // The offer taken back ends the opening with it.
        chat.Box().Offer(0);
        Check(!chat.TakeKey(WindowChar, 't', Scan, false) && !chat.TakeKey(WindowKeyDown, T, Scan, true), "A box no longer offered still took its key");
    }
    std::puts("quick_chat_pad_test: ok");
    return 0;
}
