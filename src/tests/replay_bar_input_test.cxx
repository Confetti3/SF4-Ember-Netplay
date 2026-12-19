// The video editor's replay bar under the pad (ui/ReplayBarInput.hxx): what each button asks for on the timeline
// and on the panel, a frame back or on held, the marks a jump lands on and what Y does; and the panel's rows under
// the pad (ui/PanelPadFocus.hxx).

#include "../ui/PanelPadFocus.hxx"
#include "../ui/ReplayBarInput.hxx"

#include <cstring>
#include <vector>

#include "test_support.hxx"

using namespace sf4e::ui::replaybar;
using sf4e::ui::PanelPadFocus;
using std::strcmp;

namespace {

bool Is(const std::vector<Action>& got, std::initializer_list<Action> want) { return got == std::vector<Action>(want); }

using namespace sf4e::ui::replaybar::pad;

// Each of the bar's buttons once, left to right, on the timeline; held, a press acts once.
void TestTransportButtons() {
	BarPad bar;
	CHECK(Is(bar.Read(LT, 0, Focus::Timeline), {Action::Start}));
	CHECK(Is(bar.Read(LT, .01, Focus::Timeline), {}));
	CHECK(Is(bar.Read(LB, .02, Focus::Timeline), {Action::PrevMark}));
	CHECK(Is(bar.Read(X, .03, Focus::Timeline), {Action::PlayPause}));
	CHECK(Is(bar.Read(RB, .04, Focus::Timeline), {Action::NextMark}));
	CHECK(Is(bar.Read(RT, .05, Focus::Timeline), {Action::End}));
	CHECK(Is(bar.Read(RS, .06, Focus::Timeline), {Action::ToggleBar}));
	CHECK(Is(bar.Read(0, .07, Focus::Timeline), {}));
	CHECK(Is(bar.Read(Left, .08, Focus::Timeline), {Action::StepBack}));
	CHECK(Is(bar.Read(0, .09, Focus::Timeline), {}));
	CHECK(Is(bar.Read(Right, .1, Focus::Timeline), {Action::StepForward}));
	CHECK(Is(bar.Read(0, .11, Focus::Timeline), {}));
	// Pressed together they come in the bar's order, then the others.
	CHECK(Is(bar.Read(RT | LT | X | RS, .2, Focus::Timeline), {Action::Start, Action::PlayPause, Action::End, Action::ToggleBar}));
	CHECK(Is(bar.Read(0, .21, Focus::Timeline), {}));
	CHECK(Is(bar.Read(A, .3, Focus::Timeline), {Action::AddKey}));
	CHECK(Is(bar.Read(Y, .31, Focus::Timeline), {Action::DeleteKey}));
	CHECK(Is(bar.Read(Up, .32, Focus::Timeline), {Action::Panel}));
	CHECK(Is(bar.Read(LS, .33, Focus::Timeline), {Action::FreeCamera}));
	// B and Down have nothing to do on the timeline; Start and View stay the game's.
	for (std::uint32_t none : {B, Down, sf4e::input::xinput::Start, sf4e::input::xinput::View}) {
		CHECK(Is(bar.Read(none, .4, Focus::Timeline), {}));
		CHECK(Is(bar.Read(0, .41, Focus::Timeline), {}));
	}
	CHECK(!strcmp(GlyphOf(Action::PlayPause, Focus::Timeline), "X") && !strcmp(GlyphOf(Action::StepBack, Focus::Timeline), "left"));
	CHECK(GlyphOf(Action::StepBack, Focus::Panel) == nullptr && !strcmp(GlyphOf(Action::Timeline, Focus::Panel), "B"));
}

// On the panel the D-pad moves along the rows, A presses one and B goes back to the timeline; Y does nothing; the
// shoulders, triggers, X and the stick clicks still drive the bar.
void TestPanelFocus() {
	BarPad bar;
	CHECK(Is(bar.Read(Up, 0, Focus::Panel), {Action::RowUp}));
	CHECK(Is(bar.Read(Down, .01, Focus::Panel), {Action::RowDown}));
	CHECK(Is(bar.Read(Left, .02, Focus::Panel), {Action::RowLeft}));
	CHECK(Is(bar.Read(Right, .03, Focus::Panel), {Action::RowRight}));
	CHECK(Is(bar.Read(A, .04, Focus::Panel), {Action::RowPress}));
	CHECK(Is(bar.Read(Y, .05, Focus::Panel), {}));
	CHECK(Is(bar.Read(B, .1, Focus::Panel), {Action::Timeline}));
	CHECK(Is(bar.Read(LT | LB | X | RB | RT | RS | LS, .2, Focus::Panel),
		{Action::Start, Action::PrevMark, Action::PlayPause, Action::NextMark, Action::End, Action::ToggleBar, Action::FreeCamera}));
	// A direction held across the change does not repeat what it did on the other side.
	CHECK(Is(bar.Read(Left, 1, Focus::Panel), {Action::RowLeft}));
	CHECK(Is(bar.Read(Left, 2, Focus::Timeline), {}));
	CHECK(Is(bar.Read(Left, 3, Focus::Timeline), {}));
	CHECK(Is(bar.Read(0, 3.1, Focus::Timeline), {}));
	CHECK(Is(bar.Read(Left, 3.2, Focus::Timeline), {Action::StepBack}));
}

// A frame back or on repeats by the menus' rule (DirectionRepeat): once at the press, again after its RepeatDelay,
// then every RepeatInterval, one step a read at most; letting go stops it.
void TestRepeat() {
	using sf4e::ui::DirectionRepeat;
	constexpr double delay = DirectionRepeat::RepeatDelay, every = DirectionRepeat::RepeatInterval;
	BarPad bar;
	CHECK(Is(bar.Read(Left, 10, Focus::Timeline), {Action::StepBack}));
	CHECK(Is(bar.Read(Left, 10 + delay - .05, Focus::Timeline), {}));
	CHECK(Is(bar.Read(Left, 10 + delay + .001, Focus::Timeline), {Action::StepBack}));
	CHECK(Is(bar.Read(Left, 10 + delay + every / 2, Focus::Timeline), {}));
	CHECK(Is(bar.Read(Left, 10 + delay + every + .002, Focus::Timeline), {Action::StepBack}));
	// A long frame asks for one step, not for every repeat it covered.
	CHECK(Is(bar.Read(Left, 12, Focus::Timeline), {Action::StepBack}));
	CHECK(Is(bar.Read(Left, 12 + every / 2, Focus::Timeline), {}));
	CHECK(Is(bar.Read(0, 12.5, Focus::Timeline), {}));
	CHECK(Is(bar.Read(0, 13, Focus::Timeline), {}));
	CHECK(Is(bar.Read(Right, 14, Focus::Timeline), {Action::StepForward}));
	CHECK(Is(bar.Read(Right, 14 + delay + .001, Focus::Timeline), {Action::StepForward}));
	// The rows' Down repeats too, at the same pace.
	CHECK(Is(bar.Read(Down, 20, Focus::Panel), {Action::RowDown}));
	CHECK(Is(bar.Read(Down, 20 + delay + .001, Focus::Panel), {Action::RowDown}));
	// A diagonal moves along the rows, never changing the lit slider by accident.
	CHECK(Is(bar.Read(0, 21, Focus::Panel), {}));
	CHECK(Is(bar.Read(Up | Left, 22, Focus::Panel), {Action::RowUp}));
	// A button held as the pad starts over acts only when pressed again.
	bar.Reset(Right);
	CHECK(Is(bar.Read(Right, 15, Focus::Timeline), {}));
	CHECK(Is(bar.Read(Right, 16, Focus::Timeline), {}));
	CHECK(Is(bar.Read(0, 16.1, Focus::Timeline), {}));
	CHECK(Is(bar.Read(Right, 16.2, Focus::Timeline), {Action::StepForward}));
}

// The marks: the floor, each key at or after it, the round's last frame; the one under the playhead does not count.
void TestMarks() {
	const std::vector<int> keys{100, 300, 500};
	CHECK(PrevMark(400, keys, 0, 1000) == 300);
	CHECK(PrevMark(301, keys, 0, 1000) == 100);
	CHECK(PrevMark(300, keys, 0, 1000) == 100);
	CHECK(PrevMark(302, keys, 0, 1000) == 300);
	CHECK(PrevMark(50, keys, 0, 1000) == 0);
	// Keys before the floor cannot be reached: the floor is the first mark.
	CHECK(PrevMark(400, keys, 200, 1000) == 300 && PrevMark(250, keys, 200, 1000) == 200);
	CHECK(NextMark(0, keys, 0, 1000) == 100);
	CHECK(NextMark(100, keys, 0, 1000) == 300);
	CHECK(NextMark(99, keys, 0, 1000) == 300);
	CHECK(NextMark(98, keys, 0, 1000) == 100);
	CHECK(NextMark(600, keys, 0, 1000) == 999);
	CHECK(NextMark(0, {}, 0, 0) == 0 && PrevMark(5, {}, 0, 0) == 0);
	CHECK(KeyAt(300, keys) == 1 && KeyAt(301, keys) == -1);
}

// Y deletes the picked key; with none picked it brings the last deleted one back; else nothing.
void TestDeleteOrUndo() {
	CHECK(DeleteOrUndo(1, 3, true) == Removal::Delete);
	CHECK(DeleteOrUndo(-1, 3, true) == Removal::Undo);
	CHECK(DeleteOrUndo(-1, 3, false) == Removal::Nothing);
	CHECK(DeleteOrUndo(3, 3, false) == Removal::Nothing);
}

// The panel's rows: off the panel nothing is lit; Up and Down hold at the ends; a light past the last item drawn
// comes back to it; a reset puts it on the first.
void TestPanelRows() {
	PanelPadFocus focus;
	const auto frame = [&](bool on, int items) {
		int lit = -1;
		focus.Begin(on);
		for (int i = 0; i < items; ++i) if (focus.Next()) lit = i;
		focus.End();
		return lit;
	};
	CHECK(frame(false, 5) == -1);
	CHECK(frame(true, 5) == 0);
	focus.Move(1); focus.Move(1);
	CHECK(focus.TakeMoved() && !focus.TakeMoved());
	CHECK(frame(true, 5) == 2);
	focus.Move(-5);
	CHECK(frame(true, 5) == 0);
	focus.Move(9);
	CHECK(frame(true, 5) == 4);
	// A section shut under the light: fewer items, the light on the last.
	CHECK(frame(true, 3) == -1 && frame(true, 3) == 2);
	focus.Move(1);
	CHECK(frame(true, 3) == 2);
	// The editor opened again: the light is back on the first item.
	focus.Reset();
	CHECK(!focus.TakeMoved() && frame(true, 3) == 0);
}

}

int main() {
	TestTransportButtons();
	TestPanelFocus();
	TestRepeat();
	TestMarks();
	TestDeleteOrUndo();
	TestPanelRows();
	return 0;
}
