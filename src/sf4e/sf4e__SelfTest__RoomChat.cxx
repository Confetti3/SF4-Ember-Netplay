#include "sf4e__SelfTest__Online.hxx"

#include <iterator>

#include <windows.h>

#include "sf4e__BackgroundPlay.hxx"
#include "sf4e__FightChat.hxx"

// The room chat test's part over the live match (docs/design/FIGHT_CHAT.md):
// each side writes to the other in the fight's message box. It posts the
// messages the game's window gets from a keyboard (WM_KEYDOWN, WM_KEYUP and
// WM_CHAR) and, once, the one that says the window has the focus: two copies
// of the game share a desktop here and the box is offered only with the
// focus. It does not go through Raw Input or the game's own pad input, so
// what the game is given while a box is open is not this test's to say
// (overlay_pad_capture_test, InputOwners.hxx).
//
// The host opens the box with Enter, types a line and sends it with Enter.
// The guest has to find it in the room's chat and answers the same way, and
// the host has to find the answer. The host then opens the box again, types
// and closes it with Escape, which must send nothing; and opens it once
// more and presses Enter alone, which must send the line Escape kept.
namespace sf4e { namespace selftest {
namespace {

using online::Now;

constexpr const char* kHostLine = "gg from the host";
constexpr const char* kGuestLine = "gg from the guest";
constexpr const char* kKeptLine = "kept by Escape";

// One use of the box: the line typed into it (none: only the draft it kept),
// the key that closes it, and the line the room's chat must then hold from
// this side (none: nothing may be sent).
struct Pass {
	const char* types;
	WPARAM closes;
	const char* sends;
	const char* step;
};
constexpr Pass kHostPasses[] = {
	{kHostLine, VK_RETURN, kHostLine, "message sent from the box"},
	{kKeptLine, VK_ESCAPE, nullptr, "Escape closed the box and sent nothing"},
	{nullptr, VK_RETURN, kKeptLine, "the line Escape kept was sent by the next Enter"},
};
constexpr Pass kGuestPasses[] = {
	{kGuestLine, VK_RETURN, kGuestLine, "message sent from the box"},
};
// How long nothing may arrive after Escape: past the outbox's longest retry (ChatOutbox::MaximumRetrySeconds).
constexpr int kQuietSeconds = 6;

// Await: the other side's line, the guest's before its first pass and the
// host's after it. Shown: the first written box stands for a runner's
// picture (laptop-setup/linux/chat-run.sh).
enum class Stage { Settle, Await, Open, Write, Shown, Close, Check, Done };
struct Chat : Steps<Stage> {
	std::size_t pass = 0;
} s_chat;

void Post(UINT message, WPARAM w, LPARAM l) { PostMessageW(BackgroundPlay::GameWindow(), message, w, l); }
void Press(WPARAM key) { Post(WM_KEYDOWN, key, 1); Post(WM_KEYUP, key, 0xC0000001); }
void Type(const char* text) { for (; *text; ++text) Post(WM_CHAR, static_cast<unsigned char>(*text), 1); }

bool BoxOpen() { return overlay::FightChat().Box().Open(); }

// The room's chat holds `text`, said by this side (`own`) or by another member.
bool Said(const room::Snapshot& room, bool own, const char* text) {
	for (const auto& message : room.chat)
		if ((message.sender == room.localMember) == own && message.text == text) return true;
	return false;
}

// A failed step ends this side's chat, not the run: the room is still played and left.
void FailChat(const std::string& step, const std::string& detail) {
	Say(false, step, detail);
	s_chat.Enter(Stage::Done);
}

}

bool TickRoomChat(bool host) {
	Chat& run = s_chat;
	run.waited++;
	const auto now = Now();
	const auto& room = now->Room();
	const Pass* passes = host ? kHostPasses : kGuestPasses;
	const std::size_t count = host ? std::size(kHostPasses) : std::size(kGuestPasses);
	const Pass& pass = passes[run.pass < count ? run.pass : count - 1];
	// The other side's line: the guest reads the host's before it writes, the host the guest's after its first pass.
	const char* theirs = host ? kGuestLine : kHostLine;
	switch (run.stage) {
	case Stage::Settle:
		// The round's opening first.
		if (!run.Late(3)) break;
		if (!BackgroundPlay::GameWindow()) { FailChat("box opened by Enter", "the game has no window to press keys in"); break; }
		Post(WM_ACTIVATEAPP, TRUE, 0);
		run.Enter(host ? Stage::Open : Stage::Await);
		break;
	case Stage::Await:
		if (Said(room, false, theirs)) { Say(true, host ? "reply received" : "message received", theirs); run.Enter(Stage::Open); }
		else if (run.Late(60)) FailChat(host ? "reply received" : "message received", "the other side's line never reached this room's chat");
		break;
	case Stage::Open:
		// Enter again only while the box is still closed: one into an open box would send.
		if (BoxOpen()) { if (run.pass == 0) Say(true, "box opened by Enter"); run.Enter(Stage::Write); }
		else if (run.Every(2)) Press(VK_RETURN);
		else if (run.Late(10)) FailChat("box opened by Enter", "it never opened");
		break;
	case Stage::Write:
		// The field takes the keyboard a few frames after the box opens.
		if (pass.types && run.waited == kSecond / 2) Type(pass.types);
		if (run.Late(1)) run.Enter(run.pass == 0 ? Stage::Shown : Stage::Close);
		break;
	case Stage::Shown:
		if (run.waited == 1) Say(BoxOpen(), "chat box open", pass.types);
		if (run.Late(3)) run.Enter(Stage::Close);
		break;
	case Stage::Close:
		// The key means what the pass says only in a box that is still open.
		if (!BoxOpen()) { FailChat(pass.step, "the box closed before its key was pressed"); break; }
		Press(pass.closes);
		run.Enter(Stage::Check);
		break;
	case Stage::Check: {
		const bool sent = Said(room, true, pass.sends ? pass.sends : pass.types);
		bool passed = false;
		if (pass.sends) {
			// The room has the line exactly as it was typed, and the box is closed.
			passed = !BoxOpen() && sent;
			if (!passed && run.Late(10)) { FailChat(pass.step, BoxOpen() ? "Enter left the box open" : "the room's chat never had the line as it was typed"); break; }
		} else {
			if (sent) { FailChat(pass.step, "the line was sent"); break; }
			if (run.Late(1) && BoxOpen()) { FailChat(pass.step, "the box stayed open"); break; }
			passed = run.Late(kQuietSeconds);
		}
		if (!passed) break;
		Say(true, pass.step, pass.sends ? pass.sends : "");
		const bool first = run.pass == 0;
		if (++run.pass == count) run.Enter(Stage::Done);
		else run.Enter(host && first ? Stage::Await : Stage::Open);
		break;
	}
	case Stage::Done:
		break;
	}
	return run.stage == Stage::Done;
}

} }
