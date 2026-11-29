#include "sf4e__SelfTest__Online.hxx"

#include <windows.h>

#include "sf4e__FightChat.hxx"
#include "sf4e__Overlay.hxx"

// The room chat test's part over the live match (docs/design/FIGHT_CHAT.md):
// each side writes to the other in the fight's message box, with the window
// messages a keyboard makes. The host opens the box with Enter, types a line
// and sends it with Enter; the guest has to read it in the room's chat and
// answers the same way; the host has to read the answer, and then opens the
// box once more, types and closes it with Escape, which must send nothing.
// While a box is open the game's input has to be Ember's.
namespace sf4e { namespace selftest {
namespace {

using online::Now;

constexpr const char* kHostLine = "gg from the host";
constexpr const char* kGuestLine = "gg from the guest";
constexpr const char* kDropped = "never sent";

// Await: the guest waits for the host's line. Reply: the host waits for the
// guest's. Shown: the written box stands for the runner's picture.
enum class Stage { Settle, Await, Open, Write, Shown, Send, Reply, Escape, Done };
struct Chat : Steps<Stage> {
	// What the Escape step did so far: Enter, the line, Escape.
	int pressed = 0;
} s_chat;

// The game's window: this process's largest visible window nobody owns.
HWND GameWindow() {
	struct Found { HWND window = nullptr; LONG area = 0; } found;
	EnumWindows([](HWND window, LPARAM out) -> BOOL {
		DWORD process = 0;
		GetWindowThreadProcessId(window, &process);
		RECT client{};
		if (process != GetCurrentProcessId() || !IsWindowVisible(window) || GetWindow(window, GW_OWNER) || !GetClientRect(window, &client)) return TRUE;
		auto& best = *reinterpret_cast<Found*>(out);
		const LONG area = client.right * client.bottom;
		if (area > best.area) { best.window = window; best.area = area; }
		return TRUE;
	}, reinterpret_cast<LPARAM>(&found));
	return found.window;
}

// A key pressed and let go, as the keyboard posts it. Two copies of the game
// share one desktop in this test and only one has its focus, so the window is
// told it has the focus first: the box is offered only there.
void Press(WPARAM key) {
	const HWND window = GameWindow();
	PostMessageW(window, WM_ACTIVATEAPP, TRUE, 0);
	PostMessageW(window, WM_KEYDOWN, key, 1);
	PostMessageW(window, WM_KEYUP, key, 0xC0000001);
}

void Type(const char* text) {
	const HWND window = GameWindow();
	for (; *text; ++text) PostMessageW(window, WM_CHAR, static_cast<unsigned char>(*text), 1);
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

}

bool TickRoomChat(bool host) {
	Chat& run = s_chat;
	run.waited++;
	const auto now = Now();
	const auto& room = now->Room();
	const char* line = host ? kHostLine : kGuestLine;
	switch (run.stage) {
	case Stage::Settle:
		// The round's opening first.
		if (run.Late(3)) run.Enter(host ? Stage::Open : Stage::Await);
		break;
	case Stage::Await:
		if (Said(room, false, kHostLine)) { Say(true, "message received", kHostLine); run.Enter(Stage::Open); }
		else if (run.Late(90)) FailChat("message received", "the host's line never reached this room's chat");
		break;
	case Stage::Open:
		if (BoxOpen()) {
			Say(true, "box opened by Enter");
			Say(Overlay::CapturesMenuInput(), "game input held while the box is open");
			run.Enter(Stage::Write);
		}
		else if (run.Every(2)) Press(VK_RETURN);
		else if (run.Late(10)) FailChat("box opened by Enter", "it never opened");
		break;
	case Stage::Write:
		// The field takes the keyboard a few frames after the box opens.
		if (run.waited == kSecond / 2) Type(line);
		if (run.Late(1)) { Say(BoxOpen(), "chat box open", line); run.Enter(Stage::Shown); }
		break;
	case Stage::Shown:
		if (run.Late(3)) { Press(VK_RETURN); run.Enter(Stage::Send); }
		break;
	case Stage::Send:
		if (!BoxOpen() && Said(room, true, line)) { Say(true, "message sent from the box", line); run.Enter(host ? Stage::Reply : Stage::Done); }
		else if (run.Late(10)) FailChat("message sent from the box", BoxOpen() ? "Enter left the box open" : "the room's chat never had the line as it was typed");
		break;
	case Stage::Reply:
		if (Said(room, false, kGuestLine)) { Say(true, "reply received", kGuestLine); run.Enter(Stage::Escape); }
		else if (run.Late(90)) FailChat("reply received", "the guest's line never reached this room's chat");
		break;
	case Stage::Escape:
		// Enter, the line once the field has the keyboard, Escape, and then nothing may have gone.
		if (run.pressed == 0 && !BoxOpen() && run.Every(2)) Press(VK_RETURN);
		else if (run.pressed == 0 && BoxOpen()) { run.pressed = 1; run.waited = 0; }
		else if (run.pressed == 1 && run.waited == kSecond / 2) { Type(kDropped); run.pressed = 2; }
		else if (run.pressed == 2 && run.waited == kSecond) { Press(VK_ESCAPE); run.pressed = 3; }
		else if (run.pressed == 3 && run.waited == 3 * kSecond) {
			Say(!BoxOpen() && !Said(room, true, kDropped), "Escape closed the box and sent nothing", BoxOpen() ? "the box stayed open" : "");
			Say(!Overlay::CapturesMenuInput(), "game input returned once the box closed");
			run.Enter(Stage::Done);
		}
		else if (run.pressed == 0 && run.Late(10)) FailChat("Escape closed the box and sent nothing", "the box never opened again");
		break;
	case Stage::Done:
		break;
	}
	return run.stage == Stage::Done;
}

} }
