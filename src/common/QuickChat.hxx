#pragma once
// Quick lines (docs/design/FIGHT_CHAT.md): the few room chat messages 1.7.0 to
// 1.7.2 sent mid-fight without typing. This build sends none; the room still
// takes them from those versions, and every reader still shows them.
// A line travels as its id (room::Action::quick, room::ChatMessage::quick) and
// with its English words as the message text, so each reader shows it in their
// own language and anything that does not know the id still reads the text.
#include <cstdint>

namespace sf4e {

enum class QuickLine : std::uint8_t { None, GoodGame, OneMore, Lag, Sorry, Nice, Thanks, GoodLuck, CloseOne };

namespace quickchat {
// Each line in id order (Table[i].line is QuickLine(i + 1)): its catalog key
// and the English text the room carries.
struct Row { QuickLine line; const char* key; const char* english; };
constexpr int Count = 8;
constexpr Row Table[Count] = {
	{QuickLine::GoodGame, "chat.quick.gg", "GG"},
	{QuickLine::OneMore, "chat.quick.one_more", "One more?"},
	{QuickLine::Lag, "chat.quick.lag", "Lag?"},
	{QuickLine::Sorry, "chat.quick.sorry", "Sorry!"},
	{QuickLine::Nice, "chat.quick.nice", "Nice!"},
	{QuickLine::Thanks, "chat.quick.thanks", "Thanks!"},
	{QuickLine::GoodLuck, "chat.quick.good_luck", "Good luck!"},
	{QuickLine::CloseOne, "chat.quick.close_one", "Close one!"},
};
// The row of a line, or null for None and anything past the table.
inline const Row* FindRow(QuickLine line) {
	const int index = static_cast<int>(line) - 1;
	return index >= 0 && index < Count ? &Table[index] : nullptr;
}
// The table is in the enum's order, so a line from it is its own index.
constexpr bool InEnumOrder(int index = 0) {
	return index == Count || (static_cast<int>(Table[index].line) == index + 1 && InEnumOrder(index + 1));
}
static_assert(InEnumOrder(), "the quick line table is in QuickLine's order");
// The line a wire id names; None for 0 and anything past the table.
inline QuickLine FromWire(long long id) {
	return id >= 1 && id <= Count ? static_cast<QuickLine>(id) : QuickLine::None;
}
}

}
