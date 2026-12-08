#include <cstdio>
#include <cstdlib>
#include "../common/FightCompose.hxx"

// The message box over a fight (FightCompose.hxx) and the window messages it takes.
using namespace sf4e::input;
static void Check(bool pass, const char* why) {
    if (!pass) { std::fprintf(stderr, "FAIL: %s\n", why); std::exit(1); }
}

int main() {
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
        // The window's messages as fight chat takes them (FightCompose::TakeMessage): the message key only while
        // nothing of Ember's holds the window's keys, and only where the box is offered. F1 to F4 are the game's.
        constexpr unsigned long long F2 = 0x71;
        constexpr unsigned Enter = 0x0D;
        FightCompose chat;
        Check(!chat.TakeMessage(WindowKeyDown, F2, 1, true) && !chat.TakeMessage(WindowKeyDown, Enter, 1, true) && !chat.Open(),
            "A key was fight chat's with no box offered");
        chat.Offer(Enter);
        Check(!chat.TakeMessage(WindowKeyDown, Enter, 1, false) && !chat.Open(), "A key was fight chat's while Ember held the window's keys");
        Check(!chat.TakeMessage(WindowKeyDown, F2, 1, true) && !chat.Open(), "F2 was fight chat's, or opened the box");
        Check(chat.TakeMessage(WindowKeyDown, Enter, 1, true) && chat.Open(), "Enter did not open the box");
        Check(!chat.TakeMessage(WindowKeyUp, Enter, 1, true) && !chat.TakeMessage(WindowKeyDown, 0x41, 1, true), "A release or another key was fight chat's");
    }
    {
        // Another message key (T, scan code 0x14): it opens the box where Enter no longer does, and what its press
        // still sends while held, the letter it types and its repeats, is the opening's and never the message's,
        // though the box holds the window's keys by then. Its release, and everything after it, is typing.
        constexpr unsigned Enter = 0x0D, T = 0x54;
        constexpr long long Scan = 0x14LL << 16, WasDown = 1LL << 30, OtherScan = 0x15LL << 16;
        FightCompose chat;
        chat.Offer(T);
        Check(!chat.TakeMessage(WindowKeyDown, Enter, 0x1CLL << 16, true) && !chat.Open(), "Enter opened a box offered on T");
        Check(chat.TakeMessage(WindowKeyDown, T, Scan, true) && chat.Open(), "T did not open the box offered on it");
        Check(chat.TakeMessage(WindowChar, 't', Scan, false), "The letter of the key that opened the box was left for the message");
        Check(chat.TakeMessage(WindowKeyDown, T, Scan | WasDown, false) && chat.TakeMessage(WindowChar, 't', Scan | WasDown, false), "A held opening key typed into the message");
        Check(!chat.TakeMessage(WindowChar, 'y', OtherScan, false), "Another key's letter was taken from the message");
        Check(!chat.TakeMessage(WindowKeyUp, T, Scan, false), "The opening key's release was kept from the window");
        Check(!chat.TakeMessage(WindowChar, 't', Scan, false) && !chat.TakeMessage(WindowKeyDown, T, Scan, false), "A T typed into the open box was taken as the opening");
        // A release the window never saw (the focus went with the key down): the next fresh press is a press again.
        chat.Follow(T, true);
        Check(chat.TakeMessage(WindowKeyDown, T, Scan, true) && chat.Open(), "T did not open the box again");
        chat.Follow(T, true);
        Check(chat.TakeMessage(WindowKeyDown, T, Scan, true) && chat.Open(), "A press after a lost release did not open the box");
        // A press with no scan code opens the box and has no opening to follow: a character with none is typing.
        chat.Follow(T, true);
        Check(chat.TakeMessage(WindowKeyDown, T, 1, true) && chat.Open() && !chat.TakeMessage(WindowChar, 'g', 1, false), "A key with no scan code took the typing after it");
        // The offer taken back ends the opening with it.
        chat.Offer(0);
        Check(!chat.TakeMessage(WindowChar, 't', Scan, false) && !chat.TakeMessage(WindowKeyDown, T, Scan, true), "A box no longer offered still took its key");
    }
    std::puts("fight_compose_test: ok");
    return 0;
}
