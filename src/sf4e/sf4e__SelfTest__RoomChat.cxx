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
// Who presses the keys is the run's choice (Hands). By default the test posts
// the messages the game's window gets from a keyboard (WM_KEYDOWN, WM_CHAR
// and WM_KEYUP, with the key's scan code) and, once, the one that says the
// window has the focus: two copies of the game share a desktop here and the
// box is offered only with the focus. That does not go through Raw Input or
// the game's own pad input. With SF4E_SELFTEST_KEYS=real the test asks its
// runner for each key instead, in a log line ("SelfTest: KEYS tap enter",
// "SelfTest: KEYS type <text>"), and the runner presses it on a keyboard
// (the laptop's chat-run.sh, on a virtual one): the keys then reach the game
// as a player's do, through the window's real focus, its key messages and
// Raw Input, the fighter is on the keyboard (sf4e__SelfTest__Room.cxx), and
// the test also says what the game was given for the fighter while they were
// pressed (NoteRoomChatInput).
//
// The host opens the box with its message key, types a line and sends it with
// Enter. The guest has to find it in the room's chat and answers the same
// way, and the host has to find the answer. The host then opens the box
// again, types and closes it with Escape, which must send nothing; and opens
// it once more and presses Enter alone, which must send the line Escape kept.
//
// The Key side is the guest with T as its message key (saved before the
// room): T opens the box, and the line it sends must not start with the
// letter that opened it.
//
// The Off side has Chat in matches off: its Enter is the game's, and no press
// may open the box. It writes and reads nothing, so its host is the room game test's.
namespace sf4e { namespace selftest {
namespace {

using online::Now;
using Key = netplay::FightChatPreferences::Key;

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

// A side's part: its passes, its message key and whether the box is offered
// to it at all (where it is not, a pass only presses the key and the box must
// stay closed), and the other side's line with when this side has to have read it.
enum class Reads { Nothing, BeforeWriting, AfterFirstPass };
struct Part {
	const Pass* passes;
	std::size_t count;
	Key key;
	bool offered;
	Reads reads;
	const char* theirs;
	const char* received;
};
// No part for a test that is not the room chat test's: its chat is done before it starts.
Part PartOf(Test test) {
	switch (test) {
	case Test::RoomChatHost: return {kHostPasses, std::size(kHostPasses), Key::Enter, true, Reads::AfterFirstPass, kGuestLine, "reply received"};
	case Test::RoomChatGuest: return {kGuestPasses, std::size(kGuestPasses), Key::Enter, true, Reads::BeforeWriting, kHostLine, "message received"};
	case Test::RoomChatKeyGuest: return {kGuestPasses, std::size(kGuestPasses), Key::T, true, Reads::BeforeWriting, kHostLine, "message received"};
	case Test::RoomChatOffGuest: return {kOffPasses, std::size(kOffPasses), Key::Enter, false, Reads::Nothing, nullptr, nullptr};
	default: return {nullptr, 0, Key::Enter, false, Reads::Nothing, nullptr, nullptr};
	}
}

// Await: the other side's line, the guest's before its first pass and the
// host's after it. Control (a runner's keys only): the first line's letters
// typed with the box closed, to learn which of them the game takes for
// buttons. Shown: the first written box stands for a runner's picture
// (laptop-setup/linux/chat-run.sh).
enum class Stage { Settle, Await, Control, Open, Write, Shown, Close, Check, Done };
struct Chat : Steps<Stage> {
	std::size_t pass = 0;
	// A runner's keys: the buttons the game was given for this side's fighter with
	// the box closed and with it open, and how many reads in a row it has been open.
	unsigned closedInput = 0, openInput = 0;
	int openReads = 0;
} s_chat;

void Post(UINT message, WPARAM w, LPARAM l) { PostMessageW(BackgroundPlay::GameWindow(), message, w, l); }

// Who presses this side's keys, chosen once for the run: its runner, on a
// keyboard, or the test itself, which posts the window's messages.
struct Hands {
	bool runner;
	// The window that takes the keys has the focus: the runner's to see to with real keys, said to the window with posted ones.
	void Focus() const { if (!runner) Post(WM_ACTIVATEAPP, TRUE, 0); }
	// One press of `key`, which the runner knows by `word`. Posted, it is what the window gets from a keyboard:
	// the key down, the character it types if it types one, and the key up, each with its scan code.
	void Press(WPARAM key, const char* word) const {
		if (runner) { spdlog::info("SelfTest: KEYS tap {}", word); return; }
		const LPARAM scan = static_cast<LPARAM>(MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_VSC)) << 16;
		Post(WM_KEYDOWN, key, scan | 1);
		if (const UINT typed = MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_CHAR)) Post(WM_CHAR, typed >= 'A' && typed <= 'Z' ? typed + ('a' - 'A') : typed, scan | 1);
		Post(WM_KEYUP, key, scan | 0xC0000001);
	}
	void Type(const std::string& text) const {
		if (runner) { spdlog::info("SelfTest: KEYS type {}", text); return; }
		for (const char letter : text) Post(WM_CHAR, static_cast<unsigned char>(letter), 1);
	}
	// A wait in seconds: a key the runner presses takes it a second or two to read, press and release.
	int Wait(int seconds) const { return runner ? seconds * 3 : seconds; }
	// How long a typed line takes to be in the field.
	int TypingSeconds() const { return runner ? 7 : 1; }
	// Whether the opening key is pressed on this tick of a box still closed. Posted, again every two seconds.
	// A runner presses it once: its late second press would land in the open box, where Enter sends and T is typed.
	bool OpensNow(const Chat& run) const { return runner ? run.waited == 1 : run.Every(2); }
};
const Hands& Keys() {
	static const Hands hands{RoomChatRealKeys()};
	return hands;
}

// A key the passes close a box with, as the runner knows it.
const char* WordOf(WPARAM closes) { return closes == VK_ESCAPE ? "esc" : "enter"; }
std::string Hex(unsigned bits) { char text[16]; std::snprintf(text, sizeof(text), "0x%X", bits); return text; }

// The control's text: `line` without the letter the message key types, which with the box closed would open it.
std::string ControlOf(const char* line, const netplay::FightChatKeyRow& key) {
	std::string control = line;
	const char typed = key.virtualKey >= 'A' && key.virtualKey <= 'Z' ? static_cast<char>(key.virtualKey + ('a' - 'A')) : ' ';
	if (typed != ' ') control.erase(std::remove(control.begin(), control.end(), typed), control.end());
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

// A runner's keys, once a typed line was sent: nothing the keyboard typed into the open box may have reached the fighter.
void SayInputHeld() {
	const std::string control = s_chat.closedInput ? "the same letters gave the game " + Hex(s_chat.closedInput) + " with the box closed" :
		"none of the letters is a game button on this keyboard, so there was nothing to hold back";
	Say(!s_chat.openInput, "typing held back from the fighter", s_chat.openInput ? "the game was given " + Hex(s_chat.openInput) + " with the box open" : control);
}

// A pass is done: the next one, after the other side's line where this part reads it then.
void Passed(const Part& part, const Pass& pass) {
	Say(true, pass.step, pass.sends ? pass.sends : "");
	const bool first = s_chat.pass == 0;
	if (first && Keys().runner && pass.types) SayInputHeld();
	if (++s_chat.pass == part.count) s_chat.Enter(Stage::Done);
	else s_chat.Enter(first && part.reads == Reads::AfterFirstPass ? Stage::Await : Stage::Open);
}

}

bool RoomChatRealKeys() {
	static const bool real = Environment(L"SF4E_SELFTEST_KEYS") == L"real";
	return real;
}

netplay::FightChatPreferences::Key RoomChatKey(Test test) { return PartOf(test).key; }

void NoteRoomChatInput(unsigned mapped, unsigned raw) {
	Chat& run = s_chat;
	if (!Keys().runner || run.stage == Stage::Settle || run.stage == Stage::Done) return;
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
	const Hands& keys = Keys();
	const auto& opener = choices::RowOf(netplay::FightChatKeys, part.key);
	const std::string opened = std::string("box opened by ") + opener.word;
	switch (run.stage) {
	case Stage::Settle:
		// The round's opening first.
		if (!run.Late(3)) break;
		if (!BackgroundPlay::GameWindow()) { FailChat(opened, "the game has no window to press keys in"); break; }
		keys.Focus();
		run.Enter(part.reads == Reads::BeforeWriting ? Stage::Await : Stage::Control);
		break;
	case Stage::Await:
		if (Said(room, false, part.theirs)) { Say(true, part.received, part.theirs); run.Enter(run.pass == 0 ? Stage::Control : Stage::Open); }
		else if (run.Late(60)) FailChat(part.received, "the other side's line never reached this room's chat");
		break;
	case Stage::Control:
		// Posted keys never reach the fighter, so only a runner's have a control to type.
		if (!keys.runner || !part.offered || !pass.types) { run.Enter(Stage::Open); break; }
		if (run.waited == 1) keys.Type(ControlOf(pass.types, opener));
		if (BoxOpen()) FailChat(opened, "a letter that is not its key opened the box");
		else if (run.Late(keys.Wait(2))) run.Enter(Stage::Open);
		break;
	case Stage::Open:
		if (!part.offered) {
			if (BoxOpen()) FailChat(pass.step, "the box opened");
			else if (run.Late(keys.Wait(kQuietSeconds))) Passed(part, pass);
			else if (run.Every(2)) keys.Press(opener.virtualKey, opener.word);
			break;
		}
		if (BoxOpen()) { if (run.pass == 0) Say(true, opened); run.Enter(Stage::Write); }
		else if (keys.OpensNow(run)) keys.Press(opener.virtualKey, opener.word);
		else if (run.Late(keys.Wait(10))) FailChat(opened, "it never opened");
		break;
	case Stage::Write:
		// The field takes the keyboard a few frames after the box opens.
		if (pass.types && run.waited == kSecond / 2) keys.Type(pass.types);
		if (run.Late(keys.TypingSeconds())) run.Enter(run.pass == 0 ? Stage::Shown : Stage::Close);
		break;
	case Stage::Shown:
		if (run.waited == 1) Say(BoxOpen(), "chat box open", pass.types);
		if (run.Late(3)) run.Enter(Stage::Close);
		break;
	case Stage::Close:
		// The key means what the pass says only in a box that is still open.
		if (!BoxOpen()) { FailChat(pass.step, "the box closed before its key was pressed"); break; }
		keys.Press(pass.closes, WordOf(pass.closes));
		run.Enter(Stage::Check);
		break;
	case Stage::Check: {
		const bool sent = Said(room, true, pass.sends ? pass.sends : pass.types);
		bool passed = false;
		if (pass.sends) {
			// The room has the line exactly as it was typed, and the box is closed.
			passed = !BoxOpen() && sent;
			if (!passed && run.Late(keys.Wait(10))) { FailChat(pass.step, BoxOpen() ? "Enter left the box open" : "the room's chat never had the line as it was typed"); break; }
		} else {
			if (sent) { FailChat(pass.step, "the line was sent"); break; }
			if (run.Late(keys.Wait(1)) && BoxOpen()) { FailChat(pass.step, "the box stayed open"); break; }
			passed = run.Late(keys.Wait(kQuietSeconds));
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
