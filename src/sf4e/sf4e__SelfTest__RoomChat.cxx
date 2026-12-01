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
//
// The Off side has Chat in matches off (sf4e__SelfTest__Room.cxx saves it
// before the room): its Enter is the game's, and no press may open the box.
// It writes and reads nothing, so its host is the room game test's.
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
constexpr Pass kOffPasses[] = {
	{nullptr, 0, nullptr, "Enter left to the game with Chat in matches off"},
};
// How long nothing may arrive after Escape, and how long Enter is pressed at a box that is
// not offered: past the outbox's longest retry (ChatOutbox::MaximumRetrySeconds).
constexpr int kQuietSeconds = 6;

// A side's part: its passes, whether the box is offered to it (where it is
// not, a pass only presses Enter and the box must stay closed), and the other
// side's line with when this side has to have read it.
enum class Reads { Nothing, BeforeWriting, AfterFirstPass };
struct Part {
	const Pass* passes;
	std::size_t count;
	bool offered;
	Reads reads;
	const char* theirs;
	const char* received;
};
// No part for a test that is not the room chat test's: its chat is done before it starts.
Part PartOf(Test test) {
	switch (test) {
	case Test::RoomChatHost: return {kHostPasses, std::size(kHostPasses), true, Reads::AfterFirstPass, kGuestLine, "reply received"};
	case Test::RoomChatGuest: return {kGuestPasses, std::size(kGuestPasses), true, Reads::BeforeWriting, kHostLine, "message received"};
	case Test::RoomChatOffGuest: return {kOffPasses, std::size(kOffPasses), false, Reads::Nothing, nullptr, nullptr};
	default: return {nullptr, 0, false, Reads::Nothing, nullptr, nullptr};
	}
}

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

// A pass is done: the next one, after the other side's line where this part reads it then.
void Passed(const Part& part, const Pass& pass) {
	Say(true, pass.step, pass.sends ? pass.sends : "");
	const bool first = s_chat.pass == 0;
	if (++s_chat.pass == part.count) s_chat.Enter(Stage::Done);
	else s_chat.Enter(first && part.reads == Reads::AfterFirstPass ? Stage::Await : Stage::Open);
}

}

bool TickRoomChat(Test test) {
	Chat& run = s_chat;
	run.waited++;
	const auto now = Now();
	const auto& room = now->Room();
	const Part part = PartOf(test);
	if (!part.count) return true;
	const Pass& pass = part.passes[run.pass < part.count ? run.pass : part.count - 1];
	switch (run.stage) {
	case Stage::Settle:
		// The round's opening first.
		if (!run.Late(3)) break;
		if (!BackgroundPlay::GameWindow()) { FailChat("box opened by Enter", "the game has no window to press keys in"); break; }
		Post(WM_ACTIVATEAPP, TRUE, 0);
		run.Enter(part.reads == Reads::BeforeWriting ? Stage::Await : Stage::Open);
		break;
	case Stage::Await:
		if (Said(room, false, part.theirs)) { Say(true, part.received, part.theirs); run.Enter(Stage::Open); }
		else if (run.Late(60)) FailChat(part.received, "the other side's line never reached this room's chat");
		break;
	case Stage::Open:
		if (!part.offered) {
			if (BoxOpen()) FailChat(pass.step, "the box opened");
			else if (run.Late(kQuietSeconds)) Passed(part, pass);
			else if (run.Every(2)) Press(VK_RETURN);
			break;
		}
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
		if (passed) Passed(part, pass);
		break;
	}
	case Stage::Done:
		break;
	}
	return run.stage == Stage::Done;
}

} }
