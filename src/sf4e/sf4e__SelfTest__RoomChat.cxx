#include "sf4e__SelfTest__Online.hxx"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>

#include <windows.h>
#include <spdlog/spdlog.h>

#include "sf4e__BackgroundPlay.hxx"
#include "sf4e__FightChat.hxx"

// The room chat test's part over the live match (docs/design/FIGHT_CHAT.md):
// each side writes to the other in the fight's message box.
//
// Who presses the keys is the run's choice. By default the test posts the
// messages the game's window gets from a keyboard (WM_KEYDOWN, WM_CHAR and
// WM_KEYUP, with the key's scan code) and, once, the one that says the window
// has the focus: two copies of the game share a desktop here and the box is
// offered only with the focus. That does not go through Raw Input or the
// game's own pad input. With SF4E_SELFTEST_KEYS=real the test asks its
// runner for each key instead, in a log line ("SelfTest: KEYS tap Enter",
// "SelfTest: KEYS type <text>"), and the runner presses it on a keyboard
// (the laptop's chat-run.sh, on a virtual one): the keys then reach the game
// as a player's do, through the window's real focus, its key messages and
// Raw Input, and the test also says what the game was given for this side's
// fighter while they were pressed (NoteRoomChatInput).
//
// The host opens the box with its message key, types a line and sends it with
// Enter. The guest has to find it in the room's chat and answers the same
// way, and the host has to find the answer. The host then opens the box
// again, types and closes it with Escape, which must send nothing; and opens
// it once more and presses Enter alone, which must send the line Escape kept.
//
// The Key side is the guest with T as its message key (sf4e__SelfTest__Room.cxx
// saves it before the room): T opens the box, and the line it sends must not
// start with the letter that opened it.
//
// The Off side has Chat in matches off: its Enter is the game's, and no press
// may open the box. It writes and reads nothing, so its host is the room game test's.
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

// A side's part: its passes, the key its box opens on and whether the box is
// offered to it at all (where it is not, a pass only presses the key and the
// box must stay closed), and the other side's line with when this side has
// to have read it.
enum class Reads { Nothing, BeforeWriting, AfterFirstPass };
struct Part {
	const Pass* passes;
	std::size_t count;
	WPARAM opens;
	bool offered;
	Reads reads;
	const char* theirs;
	const char* received;
};
// No part for a test that is not the room chat test's: its chat is done before it starts.
Part PartOf(Test test) {
	switch (test) {
	case Test::RoomChatHost: return {kHostPasses, std::size(kHostPasses), VK_RETURN, true, Reads::AfterFirstPass, kGuestLine, "reply received"};
	case Test::RoomChatGuest: return {kGuestPasses, std::size(kGuestPasses), VK_RETURN, true, Reads::BeforeWriting, kHostLine, "message received"};
	case Test::RoomChatKeyGuest: return {kGuestPasses, std::size(kGuestPasses), 'T', true, Reads::BeforeWriting, kHostLine, "message received"};
	case Test::RoomChatOffGuest: return {kOffPasses, std::size(kOffPasses), VK_RETURN, false, Reads::Nothing, nullptr, nullptr};
	default: return {nullptr, 0, 0, false, Reads::Nothing, nullptr, nullptr};
	}
}

// Await: the other side's line, the guest's before its first pass and the
// host's after it. Control (real keys): the first line's letters typed with
// the box closed, to learn which of them the game takes for buttons. Shown:
// the first written box stands for a runner's picture (laptop-setup/linux/chat-run.sh).
enum class Stage { Settle, Await, Control, Open, Write, Shown, Close, Check, Done };
struct Chat : Steps<Stage> {
	std::size_t pass = 0;
	// Real keys: the buttons the game was given for this side's fighter with
	// the box closed and with it open, and how many reads in a row it has been open.
	unsigned closedInput = 0, openInput = 0;
	int openReads = 0;
} s_chat;

// A wait in seconds: a key the runner presses takes it a second or two to read, press and release.
int Wait(int seconds) { return RoomChatRealKeys() ? seconds * 3 : seconds; }

const char* KeyName(WPARAM key) { return key == VK_RETURN ? "Enter" : key == VK_ESCAPE ? "Esc" : key == 'T' ? "T" : "?"; }
std::string Hex(unsigned bits) { char text[16]; std::snprintf(text, sizeof(text), "0x%X", bits); return text; }

void Post(UINT message, WPARAM w, LPARAM l) { PostMessageW(BackgroundPlay::GameWindow(), message, w, l); }
// One press of `key`. Posted, it is what the window gets from a keyboard: the
// key down, the character it types if it types one, and the key up, each with its scan code.
void Press(WPARAM key) {
	if (RoomChatRealKeys()) { spdlog::info("SelfTest: KEYS tap {}", KeyName(key)); return; }
	const LPARAM scan = static_cast<LPARAM>(MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_VSC)) << 16;
	Post(WM_KEYDOWN, key, scan | 1);
	if (const UINT typed = MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_CHAR)) Post(WM_CHAR, typed >= 'A' && typed <= 'Z' ? typed + ('a' - 'A') : typed, scan | 1);
	Post(WM_KEYUP, key, scan | 0xC0000001);
}
void Type(const char* text) {
	if (RoomChatRealKeys()) { spdlog::info("SelfTest: KEYS type {}", text); return; }
	for (; *text; ++text) Post(WM_CHAR, static_cast<unsigned char>(*text), 1);
}

// The control's text: `line` without the letter of the key that opens the box, which typed with the box closed would open it.
std::string ControlOf(const char* line, WPARAM opens) {
	std::string control = line;
	const char opener = opens >= 'A' && opens <= 'Z' ? static_cast<char>(opens + ('a' - 'A')) : '\0';
	control.erase(std::remove(control.begin(), control.end(), opener), control.end());
	return control;
}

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

// Real keys, once a typed line was sent: nothing the keyboard typed into the open box may have reached the fighter.
void SayInputHeld() {
	const std::string control = s_chat.closedInput ? "the same letters gave the game " + Hex(s_chat.closedInput) + " with the box closed" :
		"none of the letters is a game button on this keyboard, so there was nothing to hold back";
	Say(!s_chat.openInput, "typing held back from the fighter", s_chat.openInput ? "the game was given " + Hex(s_chat.openInput) + " with the box open" : control);
}

// A pass is done: the next one, after the other side's line where this part reads it then.
void Passed(const Part& part, const Pass& pass) {
	Say(true, pass.step, pass.sends ? pass.sends : "");
	const bool first = s_chat.pass == 0;
	if (first && RoomChatRealKeys() && pass.types) SayInputHeld();
	if (++s_chat.pass == part.count) s_chat.Enter(Stage::Done);
	else s_chat.Enter(first && part.reads == Reads::AfterFirstPass ? Stage::Await : Stage::Open);
}

}

bool RoomChatRealKeys() {
	static const bool real = Environment(L"SF4E_SELFTEST_KEYS") == L"real";
	return real;
}

void NoteRoomChatInput(unsigned mapped, unsigned raw) {
	Chat& run = s_chat;
	if (!RoomChatRealKeys() || run.stage == Stage::Settle || run.stage == Stage::Done) return;
	// The game thread reads the pads a frame or two after the window's thread opened the box.
	constexpr int kSettled = 4;
	run.openReads = BoxOpen() ? run.openReads + 1 : 0;
	if (!BoxOpen()) run.closedInput |= mapped | raw;
	else if (run.openReads > kSettled) run.openInput |= mapped | raw;
}

bool TickRoomChat(Test test) {
	Chat& run = s_chat;
	run.waited++;
	const auto now = Now();
	const auto& room = now->Room();
	const Part part = PartOf(test);
	if (!part.count) return true;
	const Pass& pass = part.passes[run.pass < part.count ? run.pass : part.count - 1];
	const std::string opened = std::string("box opened by ") + KeyName(part.opens);
	switch (run.stage) {
	case Stage::Settle:
		// The round's opening first.
		if (!run.Late(3)) break;
		if (!BackgroundPlay::GameWindow()) { FailChat(opened, "the game has no window to press keys in"); break; }
		// Real keys go to the window that has the focus, which is the runner's to see to.
		if (!RoomChatRealKeys()) Post(WM_ACTIVATEAPP, TRUE, 0);
		run.Enter(part.reads == Reads::BeforeWriting ? Stage::Await : Stage::Control);
		break;
	case Stage::Await:
		if (Said(room, false, part.theirs)) { Say(true, part.received, part.theirs); run.Enter(run.pass == 0 ? Stage::Control : Stage::Open); }
		else if (run.Late(60)) FailChat(part.received, "the other side's line never reached this room's chat");
		break;
	case Stage::Control:
		if (!RoomChatRealKeys() || !part.offered || !pass.types) { run.Enter(Stage::Open); break; }
		if (run.waited == 1) Type(ControlOf(pass.types, part.opens).c_str());
		if (BoxOpen()) FailChat(opened, "a letter that is not its key opened the box");
		else if (run.Late(Wait(2))) run.Enter(Stage::Open);
		break;
	case Stage::Open:
		if (!part.offered) {
			if (BoxOpen()) FailChat(pass.step, "the box opened");
			else if (run.Late(Wait(kQuietSeconds))) Passed(part, pass);
			else if (run.Every(2)) Press(part.opens);
			break;
		}
		// The key again only while the box is still closed, and never from a runner, whose late
		// second press would land in the open box: there Enter would send and T would be typed.
		if (BoxOpen()) { if (run.pass == 0) Say(true, opened); run.Enter(Stage::Write); }
		else if (RoomChatRealKeys() ? run.waited == 1 : run.Every(2)) Press(part.opens);
		else if (run.Late(Wait(10))) FailChat(opened, "it never opened");
		break;
	case Stage::Write:
		// The field takes the keyboard a few frames after the box opens.
		if (pass.types && run.waited == kSecond / 2) Type(pass.types);
		if (run.Late(Wait(1) + (RoomChatRealKeys() ? 4 : 0))) run.Enter(run.pass == 0 ? Stage::Shown : Stage::Close);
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
			if (!passed && run.Late(Wait(10))) { FailChat(pass.step, BoxOpen() ? "Enter left the box open" : "the room's chat never had the line as it was typed"); break; }
		} else {
			if (sent) { FailChat(pass.step, "the line was sent"); break; }
			if (run.Late(Wait(1)) && BoxOpen()) { FailChat(pass.step, "the box stayed open"); break; }
			passed = run.Late(Wait(kQuietSeconds));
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
