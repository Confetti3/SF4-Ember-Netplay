// The video editor's replay bar (ui/ReplayBarInput.hxx): the marks a jump lands on and what Delete does.

#include "../ui/ReplayBarInput.hxx"

#include <vector>

#include "test_support.hxx"

using namespace sf4e::ui::replaybar;

namespace {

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

// Delete deletes the picked key; with none picked it brings the last deleted one back; else nothing.
void TestDeleteOrUndo() {
	CHECK(DeleteOrUndo(1, 3, true) == Removal::Delete);
	CHECK(DeleteOrUndo(-1, 3, true) == Removal::Undo);
	CHECK(DeleteOrUndo(-1, 3, false) == Removal::Nothing);
	CHECK(DeleteOrUndo(3, 3, false) == Removal::Nothing);
}

}

int main() {
	TestMarks();
	TestDeleteOrUndo();
	return 0;
}
